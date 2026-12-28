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
#include <shellapi.h>

using namespace ESRDS1600;

namespace
{

const char* const FIRST_DISPLAY_NAME = "Exeter Radar";
const char* const DISPLAY_NAME = "RDS1600 Radar";		// for the other airports
const char* const BLANK_RESOURCE = "BLANK";		// the map file for an airport that has none
const char* const SECTOR_SETTING = "SectorFile";
const char* const SECTOR_COMMAND = ".rds sector";
const char* const UPDATE_SETTING = "Updates";
const char* const UPDATE_COMMAND = ".rds update";
enum : int { QFE_ENTER = 1, QFE_RESET, QFE_ENTERED };		// functions of the menu for the QFE
const UINT TICK_MS = 200;
const ULONGLONG SOONEST_MS = 250;		// between two looks at all of the traffic
const ULONGLONG LATEST_MS = 1000;
const ULONGLONG RUNWAYS_MS = 5000;		// EuroScope tells of its runway dialog, but not of another sector file

CESRDS1600Plugin* g_Plugin = NULL;

HMODULE ThisModule()
{
	HMODULE module = NULL;
	GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
		reinterpret_cast<LPCSTR>(&ThisModule), &module);
	return module;
}

std::string BesidePlugin(const std::string& file)
{
	char path[MAX_PATH] = "";
	GetModuleFileNameA(ThisModule(), path, MAX_PATH);
	return DirectoryOf(path) + "\\" + file;
}

// Gives the files from when the plugin was called ESExeter their new names, or the maps that the user has
// changed would be gone. One that is there under both names is left alone.
void RenameOldFiles()
{
	std::vector<std::string> files;
	WIN32_FIND_DATAA found;
	const HANDLE search = FindFirstFileA(BesidePlugin("ESExeter_*.txt").c_str(), &found);
	if (search == INVALID_HANDLE_VALUE)
		return;
	do
		files.push_back(found.cFileName);
	while (FindNextFileA(search, &found));
	FindClose(search);
	for (const std::string& file : files)
		if (!NewNameOf(file).empty())
			MoveFileA(BesidePlugin(file).c_str(), BesidePlugin(NewNameOf(file)).c_str());
}

// The map file of Exeter has a number, and the others have the code of the airport.
std::string InsidePlugin(const std::string& name)
{
	const HRSRC found = FindResourceA(ThisModule(), name == FIRST_AIRPORT ? MAKEINTRESOURCEA(IDR_MAPS) : name.c_str(), MAKEINTRESOURCEA(10));	// RT_RCDATA
	const HGLOBAL loaded = found == NULL ? NULL : LoadResource(ThisModule(), found);
	const char* const bytes = loaded == NULL ? NULL : static_cast<const char*>(LockResource(loaded));
	return bytes == NULL ? std::string() : std::string(bytes, SizeofResource(ThisModule(), found));
}

// The file beside the plugin when there is one, otherwise the copy inside it. It may be a copy of the one
// for airports that have none.
std::string MapDefinitions(const std::string& airport)
{
	std::string text;
	if (ReadWholeFile(BesidePlugin(MapFileOf(airport)), text) && !text.empty())
		return FillIn(text, airport);
	text = InsidePlugin(airport);
	return text.empty() ? FillIn(InsidePlugin(BLANK_RESOURCE), airport) : text;
}

// Whether the line is this command, and what comes behind it.
bool IsCommand(const std::string& line, const char* command, std::string& given)
{
	const std::size_t length = std::strlen(command);
	if (_strnicmp(line.c_str(), command, length) != 0 || (line.size() != length && line[length] != ' '))
		return false;
	given = Trim(line.substr(length));
	return true;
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
	dialog.lpstrTitle = "Sector file for the radar maps";
	dialog.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
	return GetOpenFileNameA(&dialog) ? path : std::string();
}

} // namespace

CESRDS1600Plugin::CESRDS1600Plugin()
	: EuroScopePlugIn::CPlugIn(
		EuroScopePlugIn::COMPATIBILITY_CODE,
		"ESRDS1600",
		VERSION,
		"George Complin",
		"Copyright (C) 2026 George Complin")
	, m_Editor({ [this](const std::vector<MapPlan>& plans) { ChangeMaps(plans); }, [this](int number) { if (m_Edited != NULL) m_Edited->ShowMap(number); } })
{
	g_Plugin = this;
	// No radar content of EuroScope's own, but its zoom, pan and coordinates.
	RegisterDisplayType(FIRST_DISPLAY_NAME, false, true, true, true);
	RegisterDisplayType(DISPLAY_NAME, false, true, true, true);
	RenameOldFiles();
	LoadMaps(false);
	m_Timer = SetTimer(NULL, 0, TICK_MS, &CESRDS1600Plugin::Tick);
}

CESRDS1600Plugin::~CESRDS1600Plugin()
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

std::vector<AirportName> CESRDS1600Plugin::Airports() const
{
	std::vector<std::string> codes = { FIRST_AIRPORT };
	EnumResourceNamesA(ThisModule(), MAKEINTRESOURCEA(10), [](HMODULE, LPCSTR, LPSTR name, LONG_PTR list) -> BOOL
	{
		if (!IS_INTRESOURCE(name) && IsAirportCode(name))
			reinterpret_cast<std::vector<std::string>*>(list)->push_back(name);
		return TRUE;
	}, reinterpret_cast<LONG_PTR>(&codes));
	WIN32_FIND_DATAA found;
	const HANDLE search = FindFirstFileA(BesidePlugin("ESRDS1600_*.txt").c_str(), &found);
	if (search != INVALID_HANDLE_VALUE)
	{
		do
			codes.push_back(AirportOfFile(found.cFileName));
		while (FindNextFileA(search, &found));
		FindClose(search);
	}
	std::sort(codes.begin(), codes.end());
	codes.erase(std::unique(codes.begin(), codes.end()), codes.end());
	std::vector<AirportName> airports;
	for (const std::string& code : codes)
		if (!code.empty())
			airports.push_back({ code, NameIn(MapDefinitions(code), code) });
	return airports;
}

std::string CESRDS1600Plugin::UsualAirport() const
{
	const std::string airport = AirportOfProfile(FindActiveProfile(), Airports());
	return airport.empty() ? FIRST_AIRPORT : airport;
}

bool CESRDS1600Plugin::IsAirport(const std::string& airport) const
{
	if (!IsAirportCode(airport))
		return false;
	const std::vector<AirportName> airports = Airports();
	return std::any_of(airports.begin(), airports.end(), [&](const AirportName& one) { return one.code == airport; })
		|| (m_Sector != nullptr && m_Sector->runways.count(airport) != 0);
}

CESRDS1600Plugin::Definitions CESRDS1600Plugin::ReadDefinitions(const std::string& airport)
{
	Definitions definitions;
	definitions.text = MapDefinitions(airport);
	definitions.originals = ReadPlans(definitions.text);
	const std::string path = BesidePlugin(ChangesFileOf(airport));
	definitions.stamp = FileStamp(path);
	std::string changes;
	// One that is there but cannot be read just now must not be written over.
	if (!ReadWholeFile(path, changes))
		definitions.stamp = 0;
	definitions.plans = ReadPlans(definitions.text + "\n" + changes);
	definitions.originalQfe = ReadQfe(definitions.text);
	definitions.qfe = ReadQfe(changes);
	return definitions;
}

std::shared_ptr<const MapSet> CESRDS1600Plugin::BuildMaps(const Definitions& definitions, const SectorData* sector)
{
	// The last line of the kind counts.
	const std::string qfe = definitions.qfe < 0 ? "" : "\nQFE:" + std::to_string(definitions.qfe) + "\n";
	return BuildMapSet(definitions.text + qfe, definitions.plans, sector);
}

CESRDS1600Plugin::Made CESRDS1600Plugin::Make(const std::string& airport, const SectorData* sector)
{
	Made made;
	made.definitions = ReadDefinitions(airport);
	made.maps = BuildMaps(made.definitions, sector);
	return made;
}

// Makes the maps when it is the first time.
CESRDS1600Plugin::Airport& CESRDS1600Plugin::Use(const std::string& airport)
{
	const auto known = m_Airports.find(airport);
	if (known != m_Airports.end())
		return known->second;
	Airport& added = m_Airports[airport];
	added.made = Make(airport, m_Sector.get());
	m_RunwaysTime = 0;
	return added;
}

std::shared_ptr<const MapSet> CESRDS1600Plugin::Maps(const std::string& airport)
{
	return Use(airport).made.maps;
}

const std::vector<std::string>& CESRDS1600Plugin::Arrivals(const std::string& airport)
{
	return Use(airport).arrivals;
}

void CESRDS1600Plugin::TrafficChanged()
{
	for (auto& airport : m_Airports)
		airport.second.trafficTime = 0;
}

void CESRDS1600Plugin::ShowInEditor()
{
	if (m_EditedAirport.empty())
		return;
	const Made& made = Use(m_EditedAirport).made;
	m_Editor.SetMaps(made.maps, m_Sector, made.definitions.originals);
}

void CESRDS1600Plugin::EditMaps(CExeterScreen& screen)
{
	// Written by hand, or by another EuroScope.
	if (FileStamp(BesidePlugin(ChangesFileOf(screen.Airport()))) != Use(screen.Airport()).made.definitions.stamp)
		LoadMaps(false);
	m_Edited = &screen;
	if (m_EditedAirport != screen.Airport())
	{
		m_EditedAirport = screen.Airport();
		ShowInEditor();
	}
	const HWND active = GetActiveWindow();
	m_Editor.Open(active == NULL ? NULL : GetAncestor(active, GA_ROOTOWNER), screen.MapNumber());
}

// For the map editor, which shows what comes of it at once.
void CESRDS1600Plugin::ChangeMaps(const std::vector<MapPlan>& plans)
{
	const std::string message = SaveChanges(m_EditedAirport, plans, Use(m_EditedAirport).made.definitions.qfe);
	if (!message.empty())
		m_Editor.Tell(message);
}

std::string CESRDS1600Plugin::SaveChanges(const std::string& airport, const std::vector<MapPlan>& plans, int qfe)
{
	const std::string file = ChangesFileOf(airport), path = BesidePlugin(file);
	Made& made = Use(airport).made;
	if (FileStamp(path) != made.definitions.stamp)
	{
		LoadMaps(false);
		return file + " was changed by something else and is being read again. Please make this change once more.";
	}
	const bool saved = WriteWholeFile(path, WriteChanges(plans, made.definitions.originals, qfe));
	made.definitions.plans = plans;
	made.definitions.qfe = qfe;
	made.definitions.stamp = FileStamp(path);
	made.maps = BuildMaps(made.definitions, m_Sector.get());
	if (airport == m_EditedAirport)
		ShowInEditor();
	for (CExeterScreen* screen : m_Screens)
		if (screen->Airport() == airport)
			screen->ShowMap(screen->MapNumber());
	// What is being loaded now may have been read before this.
	m_LoadAgain = m_LoadAgain || m_Loading.valid();
	return saved ? "" : "Could not save " + path + ". What you change lasts until EuroScope is closed.";
}

void CESRDS1600Plugin::OpenQfeMenu(const std::string& airport, POINT point)
{
	const Definitions& definitions = Use(airport).made.definitions;
	const int qfe = definitions.qfe >= 0 ? definitions.qfe : definitions.originalQfe;
	const auto describe = [](int less) { return less < 0 ? "not set" : less == 0 ? "QNH" : "QNH - " + std::to_string(less); };
	const std::string title = "QFE: " + describe(qfe), reset = "Back to " + describe(definitions.originalQfe);
	m_QfeStep = QfeStep::Menu;
	m_QfeAirport = airport;
	m_QfePoint = point;
	OpenPopupList({ point.x, point.y, point.x + 160, point.y + 80 }, title.c_str(), 1);
	AddPopupListElement("Enter hPa below QNH", "", QFE_ENTER, true);
	AddPopupListElement(reset.c_str(), "", QFE_RESET, false, EuroScopePlugIn::POPUP_ELEMENT_NO_CHECKBOX, definitions.qfe < 0);
}

void CESRDS1600Plugin::OnFunctionCall(int FunctionId, const char* sItemString, POINT, RECT)
{
	if (FunctionId == QFE_ENTER && m_QfeStep == QfeStep::Menu)
	{
		const Definitions& definitions = Use(m_QfeAirport).made.definitions;
		const int qfe = definitions.qfe >= 0 ? definitions.qfe : definitions.originalQfe;
		m_QfeStep = QfeStep::Entry;
		OpenPopupEdit({ m_QfePoint.x, m_QfePoint.y, m_QfePoint.x + 80, m_QfePoint.y + 20 }, QFE_ENTERED, qfe < 0 ? "" : std::to_string(qfe).c_str());
	}
	else if (FunctionId == QFE_RESET && m_QfeStep == QfeStep::Menu)
		ChangeQfe(-1);
	else if (FunctionId == QFE_ENTERED && m_QfeStep == QfeStep::Entry)
	{
		const std::string entered = sItemString == NULL ? "" : sItemString;
		const int qfe = QfeOf(entered);
		if (qfe >= 0)
			return ChangeQfe(qfe);
		m_QfeStep = QfeStep::None;
		if (entered.find_first_not_of(" \t") != std::string::npos)
			Tell("The QFE stays as it was: \"" + entered + "\" is not a whole number from 0 to " + std::to_string(LARGEST_QFE)
				+ ". Enter how many hPa the QFE is below the QNH.", "QFE");
	}
}

// Of the airport that the menu was opened for. What is as in the map file is not kept.
void CESRDS1600Plugin::ChangeQfe(int qfe)
{
	m_QfeStep = QfeStep::None;
	const Definitions& definitions = Use(m_QfeAirport).made.definitions;
	if (qfe == definitions.originalQfe)
		qfe = -1;
	if (qfe == definitions.qfe)
		return;
	const std::string message = SaveChanges(m_QfeAirport, std::vector<MapPlan>(definitions.plans), qfe);
	if (!message.empty())
		Tell(message, "QFE");
}

// The sector file takes a moment, and the plugin is loaded while EuroScope is starting. The user
// is told where the maps are from when they ask, and when it is not what the profile says.
void CESRDS1600Plugin::LoadMaps(bool tell)
{
	if (m_Loading.valid())
	{
		m_LoadAgain = true;
		return;
	}
	const char* const setting = GetDataFromSettings(SECTOR_SETTING);
	const std::string chosen = setting == NULL ? "" : setting;
	const std::string profile = FindActiveProfile();
	std::vector<std::string> airports;
	for (const auto& airport : m_Airports)
		airports.push_back(airport.first);
	m_Loading = std::async(std::launch::async, [chosen, profile, airports, tell]
	{
		const SectorSource source = FindSector(chosen, profile, PackSectorFolders(profile));
		const std::shared_ptr<const SectorData> sector = source.path.empty() ? nullptr : LoadSector(source.path);
		Loaded loaded;
		loaded.sector = sector;
		for (const std::string& airport : airports)
			loaded.airports[airport] = Make(airport, sector.get());
		if (sector == nullptr && !source.path.empty())
			loaded.message = "Could not read " + source.path + ". Type .rds sector to choose another sector file.";
		else if (tell || !source.missing.empty() || source.from == SectorSource::From::Pack || source.from == SectorSource::From::Nowhere)
			loaded.message = Describe(source, profile);
		return loaded;
	});
}

void CESRDS1600Plugin::Tell(const std::string& message, const char* about)
{
	DisplayUserMessage("ESRDS1600", about, message.c_str(), true, true, false, false, false);
}

// Nothing given opens a dialog, and "auto" goes back to the sector file of the profile. The
// choice is kept with the plug-in settings of the profile.
void CESRDS1600Plugin::ChooseSector(const std::string& given)
{
	const bool automatic = _stricmp(given.c_str(), "auto") == 0;
	const std::string path = automatic ? "" : given.empty() ? AskForSector() : given;
	if (path.empty() && !automatic)
		return;
	if (!automatic && !FileExists(path))
		return Tell("There is no " + path);
	SaveDataToSettings(SECTOR_SETTING, "Sector file for the radar maps", path.c_str());
	LoadMaps(true);
}

EuroScopePlugIn::CRadarScreen* CESRDS1600Plugin::OnRadarScreenCreated(const char* sDisplayName, bool, bool, bool, bool)
{
	const bool first = std::strcmp(sDisplayName, FIRST_DISPLAY_NAME) == 0;
	if (!first && std::strcmp(sDisplayName, DISPLAY_NAME) != 0)
		return NULL;
	CExeterScreen* const screen = new CExeterScreen(*this, first ? FIRST_AIRPORT : UsualAirport(), first);
	m_Screens.push_back(screen);
	return screen;
}

void CESRDS1600Plugin::Forget(CExeterScreen* screen)
{
	m_Screens.erase(std::remove(m_Screens.begin(), m_Screens.end(), screen), m_Screens.end());
	if (screen != m_Edited)
		return;
	m_Edited = NULL;
	m_Editor.Close();
}

void CESRDS1600Plugin::OnNewMetarReceived(const char* sStation, const char* sFullMetar)
{
	// Of every station, as a display for it may be opened later.
	if (sStation == NULL || sFullMetar == NULL)
		return;
	Report& report = m_Reports[sStation];
	const int qnh = QnhOfMetar(sFullMetar);
	if (qnh > 0)
	{
		report.qnh = qnh;
		report.time = TimeOfMetar(sFullMetar);
	}
	report.wind = WindOfMetar(sFullMetar);
	report.weather = WeatherOfMetar(sFullMetar);
}

void CESRDS1600Plugin::OnAirportRunwayActivityChanged(void)
{
	m_RunwaysTime = 0;
}

void CESRDS1600Plugin::LookUpRunways()
{
	using namespace EuroScopePlugIn;
	m_RunwaysTime = GetTickCount64();
	for (auto& airport : m_Airports)
		airport.second.arrivals.clear();
	SelectActiveSectorfile();
	for (CSectorElement runway = SectorFileElementSelectFirst(SECTOR_ELEMENT_RUNWAY); runway.IsValid();
		runway = SectorFileElementSelectNext(runway, SECTOR_ELEMENT_RUNWAY))
	{
		// The name of the airport comes after its code, as in the sector file.
		const char* const airport = runway.GetAirportName();
		const auto known = airport == NULL ? m_Airports.end() : m_Airports.find(std::string(airport, strnlen(airport, 4)));
		if (known == m_Airports.end())
			continue;
		for (int end = 0; end < 2; ++end)
		{
			const char* const name = runway.GetRunwayName(end);
			if (name != NULL && runway.IsElementActive(false, end))
				known->second.arrivals.push_back(name);
		}
	}
}

void CESRDS1600Plugin::OnRadarTargetPositionUpdate(EuroScopePlugIn::CRadarTarget)
{
	for (auto& airport : m_Airports)
		airport.second.trafficMoved = true;
}

const Traffic& CESRDS1600Plugin::CurrentTraffic(const std::string& airport)
{
	Airport& own = Use(airport);
	const ULONGLONG age = GetTickCount64() - own.trafficTime;
	if (age >= LATEST_MS || (own.trafficMoved && age >= SOONEST_MS))
	{
		own.traffic = CollectTraffic(*this, own.made.maps->radar);
		own.trafficTime = GetTickCount64();
		own.trafficMoved = false;
	}
	return own.traffic;
}

Status CESRDS1600Plugin::CurrentStatus(const std::string& airport) const
{
	Status status;
	status.connected = GetConnectionType() != EuroScopePlugIn::CONNECTION_TYPE_NO;
	if (status.connected)
	{
		const char* const position = ControllerMyself().GetPositionId();
		status.position = position == NULL ? "" : position;
	}
	const auto report = m_Reports.find(airport);
	if (report != m_Reports.end())
	{
		status.metarQnh = report->second.qnh;
		status.metarTime = report->second.time;
		status.wind = report->second.wind;
		status.weather = report->second.weather;
	}
	status.loading = m_Loading.valid();
	status.sectorFound = m_Sector != nullptr;
	status.dfConnected = m_DirectionFinder.IsConnected();
	return status;
}

bool CESRDS1600Plugin::OnCompileCommand(const char* sCommandLine)
{
	const std::string command = sCommandLine == NULL ? "" : Trim(sCommandLine);
	std::string given;
	if (_stricmp(command.c_str(), ".rds reload") == 0)
		LoadMaps(true);
	else if (IsCommand(command, SECTOR_COMMAND, given))
		ChooseSector(given);
	else if (IsCommand(command, UPDATE_COMMAND, given))
		return RunUpdate(given);
	else
		return false;
	return true;
}

// EuroScope's own, once a second. It begins when EuroScope has started.
void CESRDS1600Plugin::OnTimer(int)
{
	if (!m_Started)
	{
		m_Started = true;
		const char* const setting = GetDataFromSettings(UPDATE_SETTING);
		if (setting == NULL || std::strcmp(setting, "off") != 0)
			m_Update.Start();
	}
	TellUpdate();
}

// Nothing given looks for a new version now. "on" and "off" are for the look at the start, and are
// kept with the plug-in settings of the profile.
bool CESRDS1600Plugin::RunUpdate(const std::string& given)
{
	const bool on = _stricmp(given.c_str(), "on") == 0;
	if (given.empty())
	{
		m_UpdateAsked = true;
		m_Update.Start();
		return true;
	}
	if (!on && _stricmp(given.c_str(), "off") != 0)
		return false;
	SaveDataToSettings(UPDATE_SETTING, "Look for a new version of the RDS1600 display", on ? "" : "off");
	Tell(on ? "ESRDS1600 looks for a new version when EuroScope starts." : "ESRDS1600 no longer looks for a new version. To do it by hand, type .rds update", "Updates");
	return true;
}

// Only a newer version is worth a word, unless the user has asked.
void CESRDS1600Plugin::TellUpdate()
{
	std::string version;
	if (!m_Update.Finished(version))
		return;
	const bool asked = m_UpdateAsked;
	m_UpdateAsked = false;
	if (UpdateCheck::IsNewer(version, VERSION))
	{
		Tell("ESRDS1600 " + version + " is available. You have " + VERSION
			+ (asked ? ". Its page opens in your browser: " : ". Type .rds update to open its page: ") + RELEASES, "Updates");
		if (asked)
			ShellExecuteA(NULL, "open", RELEASES, NULL, NULL, SW_SHOWNORMAL);
	}
	else if (asked)
		Tell(version.empty() ? std::string("GitHub did not say which version is the latest. You have ") + VERSION : std::string("ESRDS1600 ") + VERSION + " is the latest version.", "Updates");
}

void CALLBACK CESRDS1600Plugin::Tick(HWND, UINT, UINT_PTR, DWORD)
{
	if (g_Plugin != NULL)
		g_Plugin->OnTick();
}

void CESRDS1600Plugin::OnTick()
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
			m_Sector = loaded.sector;
			for (auto& airport : m_Airports)
			{
				// The first display for it may have come while this was being loaded.
				const auto made = loaded.airports.find(airport.first);
				airport.second.made = made != loaded.airports.end() ? made->second : Make(airport.first, m_Sector.get());
			}
			ShowInEditor();
			if (!loaded.message.empty())
				Tell(loaded.message);
		}
	}
	if (m_Edited != NULL)
	{
		if (m_EditedAirport != m_Edited->Airport())
		{
			m_EditedAirport = m_Edited->Airport();
			ShowInEditor();
		}
		m_Editor.Follow(m_Edited->MapNumber());
	}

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
