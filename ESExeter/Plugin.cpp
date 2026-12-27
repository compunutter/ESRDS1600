#include "Plugin.hpp"

#include "Metar.hpp"
#include "Paths.hpp"
#include "ProfileFinder.hpp"
#include "RadarScreen.hpp"
#include "Resource.h"
#include "TrafficSource.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>

#include <commdlg.h>

using namespace ESExeter;

namespace
{

const char* const DISPLAY_NAME = "Exeter Radar";
const char* const MAP_FILE = "ESExeter_Maps.txt";
const char* const MY_MAP_FILE = "ESExeter_MyMaps.txt";		// what the map editor writes
const char* const SECTOR_SETTING = "SectorFile";
const char* const SECTOR_COMMAND = ".rds sector";
const UINT TICK_MS = 200;
const ULONGLONG SOONEST_MS = 250;		// between two looks at all of the traffic
const ULONGLONG LATEST_MS = 1000;
const ULONGLONG RUNWAYS_MS = 5000;		// EuroScope tells of its runway dialog, but not of another sector file

CESExeterPlugin* g_Plugin = NULL;

HMODULE ThisModule()
{
	HMODULE module = NULL;
	GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCSTR>(&ThisModule), &module);
	return module;
}

std::string BesidePlugin(const char* file)
{
	char path[MAX_PATH] = "";
	GetModuleFileNameA(ThisModule(), path, MAX_PATH);
	return DirectoryOf(path) + "\\" + file;
}

// The file beside the plugin when there is one, otherwise the copy inside it.
std::string MapDefinitions()
{
	std::string text;
	if (ReadWholeFile(BesidePlugin(MAP_FILE), text) && !text.empty())
		return text;
	const HRSRC found = FindResourceA(ThisModule(), MAKEINTRESOURCEA(IDR_MAPS), MAKEINTRESOURCEA(10));	// RT_RCDATA
	const HGLOBAL loaded = found == NULL ? NULL : LoadResource(ThisModule(), found);
	const char* const bytes = loaded == NULL ? NULL : static_cast<const char*>(LockResource(loaded));
	return bytes == NULL ? std::string() : std::string(bytes, SizeofResource(ThisModule(), found));
}

// Empty when the user changes their mind.
std::string AskForSector()
{
	char path[2048] = "";
	OPENFILENAMEA dialog = {};
	dialog.lStructSize = sizeof(dialog);
	dialog.hwndOwner = GetActiveWindow();
	dialog.lpstrFilter = "Sector files (*.sct)\0*.sct;*.sct2\0All files\0*.*\0";
	dialog.lpstrFile = path;
	dialog.nMaxFile = sizeof(path);
	dialog.lpstrTitle = "Sector file for the Exeter radar maps";
	dialog.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	return GetOpenFileNameA(&dialog) ? path : std::string();
}

} // namespace

CESExeterPlugin::CESExeterPlugin()
	: EuroScopePlugIn::CPlugIn(
		EuroScopePlugIn::COMPATIBILITY_CODE,
		"ESExeter",
		"0.2.1",
		"George Complin",
		"Copyright (C) 2026 George Complin")
	, m_Editor({ [this](const std::vector<MapPlan>& plans) { ChangeMaps(plans); }, [this](int number) { if (m_Edited != NULL) m_Edited->ShowMap(number); } })
{
	g_Plugin = this;
	Loaded first;
	first.definitions = ReadDefinitions();
	first.maps = BuildMapSet(first.definitions.text, first.definitions.plans, nullptr);
	Take(first);
	// No radar content of EuroScope's own, but its zoom, pan and coordinates.
	RegisterDisplayType(DISPLAY_NAME, false, true, true, true);
	LoadMaps(false);
	m_Timer = SetTimer(NULL, 0, TICK_MS, &CESExeterPlugin::Tick);
}

CESExeterPlugin::~CESExeterPlugin()
{
	if (m_Timer != 0)
		KillTimer(NULL, m_Timer);
	g_Plugin = NULL;
	m_Editor.Close();
	for (CExeterScreen* screen : m_Screens)
		screen->ReleaseCursor();
	m_DirectionFinder.Stop();
	if (m_Loading.valid())
		m_Loading.wait();
}

CESExeterPlugin::Definitions CESExeterPlugin::ReadDefinitions()
{
	Definitions definitions;
	definitions.text = MapDefinitions();
	definitions.originals = ReadPlans(definitions.text);
	const std::string path = BesidePlugin(MY_MAP_FILE);
	definitions.stamp = FileStamp(path);
	std::string changes;
	// One that is there but cannot be read just now must not be written over.
	if (!ReadWholeFile(path, changes))
		definitions.stamp = 0;
	definitions.plans = ReadPlans(definitions.text + "\n" + changes);
	return definitions;
}

void CESExeterPlugin::Take(const Loaded& loaded)
{
	m_Definitions = loaded.definitions;
	m_Sector = loaded.sector;
	m_Maps = loaded.maps;
	m_Editor.SetMaps(m_Maps, m_Sector, m_Definitions.originals);
}

void CESExeterPlugin::EditMaps(CExeterScreen& screen)
{
	// Written by hand, or by another EuroScope.
	if (FileStamp(BesidePlugin(MY_MAP_FILE)) != m_Definitions.stamp)
		LoadMaps(false);
	m_Edited = &screen;
	const HWND active = GetActiveWindow();
	m_Editor.Open(active == NULL ? NULL : GetAncestor(active, GA_ROOTOWNER), screen.MapNumber());
}

// For the map editor, which shows what comes of it at once.
void CESExeterPlugin::ChangeMaps(const std::vector<MapPlan>& plans)
{
	const std::string path = BesidePlugin(MY_MAP_FILE);
	if (FileStamp(path) != m_Definitions.stamp)
	{
		LoadMaps(false);
		return m_Editor.Tell(std::string(MY_MAP_FILE) + " was changed by something else and is being read again. Please make this change once more.");
	}
	const bool saved = WriteWholeFile(path, WritePlans(plans, m_Definitions.originals));
	Loaded changed = { m_Definitions, m_Sector, BuildMapSet(m_Definitions.text, plans, m_Sector.get()), std::string() };
	changed.definitions.plans = plans;
	changed.definitions.stamp = FileStamp(path);
	Take(changed);
	// What is being loaded now may have been read before this.
	m_LoadAgain = m_LoadAgain || m_Loading.valid();
	if (!saved)
		m_Editor.Tell("Could not save " + path + ". What you change lasts until EuroScope is closed.");
}

// The sector file takes a moment, and the plugin is loaded while EuroScope is starting. The user
// is told where the maps are from when they ask, and when it is not what the profile says.
void CESExeterPlugin::LoadMaps(bool tell)
{
	if (m_Loading.valid())
	{
		m_LoadAgain = true;
		return;
	}
	const char* const setting = GetDataFromSettings(SECTOR_SETTING);
	const std::string chosen = setting == NULL ? "" : setting;
	const std::string profile = FindActiveProfile();
	m_Loading = std::async(std::launch::async, [chosen, profile, tell]
	{
		const SectorSource source = FindSector(chosen, profile, PackSectorFolders(profile));
		const std::shared_ptr<const SectorData> sector = source.path.empty() ? nullptr : LoadSector(source.path);
		Loaded loaded;
		loaded.definitions = ReadDefinitions();
		loaded.sector = sector;
		loaded.maps = BuildMapSet(loaded.definitions.text, loaded.definitions.plans, sector.get());
		if (sector == nullptr && !source.path.empty())
			loaded.message = "Could not read " + source.path + ". Type .rds sector to choose another sector file.";
		else if (tell || !source.missing.empty() || source.from == SectorSource::From::Pack || source.from == SectorSource::From::Nowhere)
			loaded.message = Describe(source, profile);
		return loaded;
	});
}

void CESExeterPlugin::Tell(const std::string& message)
{
	DisplayUserMessage("ESExeter", "Maps", message.c_str(), true, true, false, false, false);
}

// Nothing given opens a dialog, and "auto" goes back to the sector file of the profile. The
// choice is kept with the plug-in settings of the profile.
void CESExeterPlugin::ChooseSector(const std::string& given)
{
	const bool automatic = _stricmp(given.c_str(), "auto") == 0;
	const std::string path = automatic ? "" : given.empty() ? AskForSector() : given;
	if (path.empty() && !automatic)
		return;
	if (!automatic && !FileExists(path))
		return Tell("There is no " + path);
	SaveDataToSettings(SECTOR_SETTING, "Sector file for the Exeter radar maps", path.c_str());
	LoadMaps(true);
}

EuroScopePlugIn::CRadarScreen* CESExeterPlugin::OnRadarScreenCreated(const char* sDisplayName, bool, bool, bool, bool)
{
	if (std::strcmp(sDisplayName, DISPLAY_NAME) != 0)
		return NULL;
	CExeterScreen* const screen = new CExeterScreen(*this);
	m_Screens.push_back(screen);
	return screen;
}

void CESExeterPlugin::Forget(CExeterScreen* screen)
{
	m_Screens.erase(std::remove(m_Screens.begin(), m_Screens.end(), screen), m_Screens.end());
	if (screen != m_Edited)
		return;
	m_Edited = NULL;
	m_Editor.Close();
}

void CESExeterPlugin::OnNewMetarReceived(const char* sStation, const char* sFullMetar)
{
	if (sStation == NULL || sFullMetar == NULL || m_Maps->airfieldName != sStation)
		return;
	const int qnh = QnhOfMetar(sFullMetar);
	if (qnh > 0)
	{
		m_MetarQnh = qnh;
		m_MetarTime = TimeOfMetar(sFullMetar);
	}
	m_Wind = WindOfMetar(sFullMetar);
	m_Weather = WeatherOfMetar(sFullMetar);
}

void CESExeterPlugin::OnAirportRunwayActivityChanged(void)
{
	m_RunwaysTime = 0;
}

void CESExeterPlugin::LookUpRunways()
{
	using namespace EuroScopePlugIn;
	m_RunwaysTime = GetTickCount64();
	m_Arrivals.clear();
	const std::string& airfield = m_Maps->airfieldName;
	if (airfield.empty())
		return;
	SelectActiveSectorfile();
	for (CSectorElement runway = SectorFileElementSelectFirst(SECTOR_ELEMENT_RUNWAY); runway.IsValid();
		runway = SectorFileElementSelectNext(runway, SECTOR_ELEMENT_RUNWAY))
	{
		// The name of the airport comes after its code, as in the sector file.
		const char* const airport = runway.GetAirportName();
		if (airport == NULL || airfield.compare(0, std::string::npos, airport, strnlen(airport, airfield.size())) != 0)
			continue;
		for (int end = 0; end < 2; ++end)
		{
			const char* const name = runway.GetRunwayName(end);
			if (name != NULL && runway.IsElementActive(false, end))
				m_Arrivals.push_back(name);
		}
	}
}

void CESExeterPlugin::OnRadarTargetPositionUpdate(EuroScopePlugIn::CRadarTarget)
{
	m_TrafficMoved = true;
}

const Traffic& CESExeterPlugin::CurrentTraffic()
{
	const ULONGLONG age = GetTickCount64() - m_TrafficTime;
	if (age >= LATEST_MS || (m_TrafficMoved && age >= SOONEST_MS))
	{
		m_Traffic = CollectTraffic(*this, m_Maps->radar);
		m_TrafficTime = GetTickCount64();
		m_TrafficMoved = false;
	}
	return m_Traffic;
}

Status CESExeterPlugin::CurrentStatus() const
{
	Status status;
	status.connected = GetConnectionType() != EuroScopePlugIn::CONNECTION_TYPE_NO;
	if (status.connected)
	{
		const char* const position = ControllerMyself().GetPositionId();
		status.position = position == NULL ? "" : position;
	}
	status.metarQnh = m_MetarQnh;
	status.metarTime = m_MetarTime;
	status.wind = m_Wind;
	status.weather = m_Weather;
	status.loading = m_Loading.valid();
	status.sectorFound = m_Sector != nullptr;
	status.dfConnected = m_DirectionFinder.IsConnected();
	return status;
}

bool CESExeterPlugin::OnCompileCommand(const char* sCommandLine)
{
	const std::string command = sCommandLine == NULL ? "" : Trim(sCommandLine);
	const std::size_t length = std::strlen(SECTOR_COMMAND);
	if (_stricmp(command.c_str(), ".rds reload") == 0)
		LoadMaps(true);
	else if (_strnicmp(command.c_str(), SECTOR_COMMAND, length) == 0 && (command.size() == length || command[length] == ' '))
		ChooseSector(Trim(command.substr(length)));
	else
		return false;
	return true;
}

void CALLBACK CESExeterPlugin::Tick(HWND, UINT, UINT_PTR, DWORD)
{
	if (g_Plugin != NULL)
		g_Plugin->OnTick();
}

void CESExeterPlugin::OnTick()
{
	if (m_Loading.valid() && m_Loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
	{
		const Loaded loaded = m_Loading.get();
		if (m_LoadAgain)
		{
			m_LoadAgain = false;
			LoadMaps(true);
		}
		else
		{
			Take(loaded);
			if (!loaded.message.empty())
				Tell(loaded.message);
		}
	}
	if (m_Edited != NULL)
		m_Editor.Follow(m_Edited->MapNumber());

	if (!m_Screens.empty() && (m_RunwaysTime == 0 || GetTickCount64() - m_RunwaysTime >= RUNWAYS_MS))
		LookUpRunways();

	bool listen = false;
	for (CExeterScreen* screen : m_Screens)
	{
		screen->OnTick();
		listen = listen || screen->WantsDirectionFinder();
	}
	if (listen)
		m_DirectionFinder.Start();
	else
		m_DirectionFinder.Stop();
}
