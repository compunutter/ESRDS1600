#include <algorithm>
// A stand-in for EuroScope that the finished plugin is run in: just enough of its interface to
// open a display, move the aircraft, click and save.
//   run <ESRDS1600.dll> <sector file> <folder for pictures> [display|maps]
#include <windows.h>
#include <commctrl.h>
#include <winhttp.h>

#include "EuroScopePlugIn.h"		// a copy that exports instead of imports, made by build.ps1

#include "../../ESRDS1600/Geo.hpp"
#include "../../ESRDS1600/Layout.hpp"
#include "../../ESRDS1600/SettingsWindow.hpp"
#include "../../ESRDS1600/Updates.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using ESRDS1600::GeoPoint;

namespace
{

struct Aircraft
{
	std::string callsign, squawk, type, destination;
	std::vector<GeoPoint> places;		// newest first
	int level = 0, rate = 0, speed = 0;
	double track = 0.0;
	bool planned = false, mine = false;
	int state = EuroScopePlugIn::FLIGHT_PLAN_STATE_NON_CONCERNED;
	int cleared = 0;
};

struct Object
{
	int type;
	std::string id;
	RECT area;
	bool moveable;
};

struct Runway
{
	std::string airport, names[2];
	bool arrivals[2], departures[2];
};

struct Element			// of a menu
{
	std::string text;
	int function;
	bool disabled;
};

struct World
{
	std::vector<Aircraft> aircraft;
	std::map<std::string, std::string> asr;
	std::map<std::string, std::string> settings;
	std::vector<std::string> messages;
	std::string version, about;		// that the plugin gives, and what its last message is about
	std::vector<Object> objects;
	std::vector<std::string> log;
	std::string asel;
	RECT window = { 0, 0, 1600, 940 };
	int toolbar = 28, chat = 820;
	double middleLat = 53.0, middleLon = -2.0, scale = 1.0;		// pixels per nm
	bool refresh = false, connected = true;
	int stored = 0;				// values given for the .asr
	// Two airfields with the same runway, as Exeter and Bournemouth are.
	std::vector<Runway> runways = { { "EGHH Bournemouth", { "08", "26" }, { true, false }, { true, false } },
		{ "EGTE Exeter", { "08", "26" }, { false, true }, { true, false } } };
	bool sectorSelected = false;
	std::map<std::string, std::vector<bool>> displays;		// the types, each with its four flags
	EuroScopePlugIn::CPlugIn* plugin = nullptr;
	// The menu that is open, and what the plugin asks the user to type.
	std::string menu;
	std::vector<Element> elements;
	int entry = 0, entries = 0;	// the function that gets it, and how often it was asked
	std::string entered;
};

World g_World;
int g_Failed = 0, g_Checked = 0;

#define CHECK(condition) \
	do { ++g_Checked; if (!(condition)) { ++g_Failed; std::printf("FAILED line %d: %s\n", __LINE__, #condition); } } while (false)

const double NM_PER_LON = 36.06;
const DWORD APPROACH = 0x16E296;		// of the RNP fixes, as in the bitmap

// Handles are one more than the number of the aircraft, so that none of them is null.
Aircraft* Of(void* handle) { return handle == nullptr ? nullptr : &g_World.aircraft[reinterpret_cast<std::size_t>(handle) - 1]; }
void* HandleOf(const std::string& callsign)
{
	for (std::size_t i = 0; i < g_World.aircraft.size(); ++i)
		if (g_World.aircraft[i].callsign == callsign)
			return reinterpret_cast<void*>(i + 1);
	return nullptr;
}

// As EuroScope 3.2 has them: the radar is between the toolbar and the chat, and the last pixel
// is left out. Before there is a toolbar, the radar has no height at all.
RECT RadarArea() { return { 0, g_World.toolbar, g_World.window.right - 1, g_World.toolbar == 0 ? 0 : g_World.chat }; }


} // namespace

// The members of these classes are private, but each of them is only a handle or two.
template <typename Class> Class WithHandle(void* first, void* second = nullptr)
{
	Class object;
	void* const handles[2] = { first, second };
	std::memcpy(&object, handles, sizeof(Class) < sizeof handles ? sizeof(Class) : sizeof handles);
	return object;
}
template <typename Class> void* HandleIn(const Class& object, int which = 0)
{
	void* handle;
	std::memcpy(&handle, reinterpret_cast<const char*>(&object) + which * sizeof handle, sizeof handle);
	return handle;
}

namespace EuroScopePlugIn
{

CPosition CRadarTargetPositionData::GetPosition(void) const
{
	const GeoPoint place = Of(HandleIn(*this))->places[reinterpret_cast<std::size_t>(HandleIn(*this, 1)) - 1];
	CPosition position;
	position.m_Latitude = place.lat;
	position.m_Longitude = place.lon;
	return position;
}
int CRadarTargetPositionData::GetRadarFlags(void) const { return Of(HandleIn(*this))->squawk.empty() ? RADAR_POSITION_PRIMARY : 7; }
int CRadarTargetPositionData::GetReportedGS(void) const { return Of(HandleIn(*this))->speed; }
int CRadarTargetPositionData::GetFlightLevel(void) const { return Of(HandleIn(*this))->level; }
bool CRadarTargetPositionData::GetTransponderC(void) const { return !Of(HandleIn(*this))->squawk.empty(); }
bool CRadarTargetPositionData::GetTransponderI(void) const { return false; }
const char* CRadarTargetPositionData::GetSquawk(void) const { return Of(HandleIn(*this))->squawk.c_str(); }

const char* CFlightPlanData::GetDestination(void) const { return Of(HandleIn(*this))->destination.c_str(); }
const char* CFlightPlanData::GetAircraftFPType(void) const { return Of(HandleIn(*this))->type.c_str(); }

bool CFlightPlan::StartTracking(void) { g_World.log.push_back("track " + Of(HandleIn(*this))->callsign); Of(HandleIn(*this))->mine = true; return true; }
bool CFlightPlan::EndTracking(void) { g_World.log.push_back("release " + Of(HandleIn(*this))->callsign); Of(HandleIn(*this))->mine = false; return true; }
void CFlightPlan::AcceptHandoff(void) { g_World.log.push_back("accept " + Of(HandleIn(*this))->callsign); Of(HandleIn(*this))->mine = true; Of(HandleIn(*this))->state = FLIGHT_PLAN_STATE_ASSUMED; }
bool CFlightPlan::GetTrackingControllerIsMe(void) const { return Of(HandleIn(*this))->mine; }
int CFlightPlan::GetState(void) const { return Of(HandleIn(*this))->state; }
int CFlightPlan::GetClearedAltitude(void) const { return Of(HandleIn(*this))->cleared; }
CFlightPlanData CFlightPlan::GetFlightPlanData(void) const { return WithHandle<CFlightPlanData>(HandleIn(*this)); }

const char* CRadarTarget::GetCallsign(void) const { return Of(HandleIn(*this))->callsign.c_str(); }
double CRadarTarget::GetTrackHeading(void) const { return Of(HandleIn(*this))->track; }
int CRadarTarget::GetVerticalSpeed(void) const { return Of(HandleIn(*this))->rate; }
CRadarTargetPositionData CRadarTarget::GetPosition(void) const { return WithHandle<CRadarTargetPositionData>(HandleIn(*this), reinterpret_cast<void*>(1)); }
CRadarTargetPositionData CRadarTarget::GetPreviousPosition(const CRadarTargetPositionData Current) const
{
	const std::size_t next = reinterpret_cast<std::size_t>(HandleIn(Current, 1)) + 1;
	return next > Of(HandleIn(*this))->places.size() ? CRadarTargetPositionData()
		: WithHandle<CRadarTargetPositionData>(HandleIn(*this), reinterpret_cast<void*>(next));
}
CFlightPlan CRadarTarget::GetCorrelatedFlightPlan(void) const { return Of(HandleIn(*this))->planned ? WithHandle<CFlightPlan>(HandleIn(*this)) : CFlightPlan(); }

const char* CController::GetPositionId(void) const { return "TEN"; }

CPlugIn::CPlugIn(int CompatibilityCode, const char* sPlugInName, const char* sVersionNumber, const char*, const char*) : m_pPluginData(NULL)
{
	CHECK(CompatibilityCode == COMPATIBILITY_CODE);
	CHECK(std::string(sPlugInName) == "ESRDS1600");
	g_World.version = sVersionNumber;
}
CPlugIn::~CPlugIn(void) {}
void CPlugIn::RegisterDisplayType(const char* sDisplayName, bool NeedRadarContent, bool GeoReferenced, bool CanBeSaved, bool CanBeCreated)
{
	g_World.displays[sDisplayName] = { NeedRadarContent, GeoReferenced, CanBeSaved, CanBeCreated };
}
const char* CPlugIn::GetDataFromSettings(const char* sVariableName)
{
	const auto found = g_World.settings.find(sVariableName);
	return found == g_World.settings.end() ? NULL : found->second.c_str();
}
void CPlugIn::SaveDataToSettings(const char* sVariableName, const char*, const char* sValue) { g_World.settings[sVariableName] = sValue; }
void CPlugIn::DisplayUserMessage(const char*, const char* sFrom, const char* sMessage, bool, bool, bool, bool, bool) { g_World.messages.push_back(sMessage); g_World.about = sFrom; }
int CPlugIn::GetConnectionType(void) const { return g_World.connected ? CONNECTION_TYPE_DIRECT : CONNECTION_TYPE_NO; }
CController CPlugIn::ControllerMyself(void) const { return CController(); }
CRadarTarget CPlugIn::RadarTargetSelect(const char* sCallsign) const { return WithHandle<CRadarTarget>(HandleOf(sCallsign)); }
CRadarTarget CPlugIn::RadarTargetSelectASEL(void) const { return WithHandle<CRadarTarget>(HandleOf(g_World.asel)); }
CRadarTarget CPlugIn::RadarTargetSelectFirst(void) const { return WithHandle<CRadarTarget>(g_World.aircraft.empty() ? nullptr : reinterpret_cast<void*>(1)); }
CRadarTarget CPlugIn::RadarTargetSelectNext(CRadarTarget CurrentTarget) const
{
	const std::size_t next = reinterpret_cast<std::size_t>(HandleIn(CurrentTarget)) + 1;
	return WithHandle<CRadarTarget>(next > g_World.aircraft.size() ? nullptr : reinterpret_cast<void*>(next));
}
CFlightPlan CPlugIn::FlightPlanSelect(const char* sCallsign) const
{
	void* const handle = HandleOf(sCallsign);
	return handle != nullptr && Of(handle)->planned ? WithHandle<CFlightPlan>(handle) : CFlightPlan();
}
void CPlugIn::OpenPopupList(RECT Area, const char* sTitle, int ColumnNumber)
{
	CHECK(Area.right > Area.left && Area.bottom > Area.top && ColumnNumber == 1);
	g_World.menu = sTitle;
	g_World.elements.clear();
}
void CPlugIn::AddPopupListElement(const char* sString1, const char*, int FunctionId, bool, int, bool Disabled, bool)
{
	CHECK(!g_World.menu.empty());
	g_World.elements.push_back({ sString1, FunctionId, Disabled });
}
void CPlugIn::OpenPopupEdit(RECT Area, int FunctionId, const char* sInitialValue)
{
	CHECK(Area.right > Area.left && Area.bottom > Area.top);
	g_World.entry = FunctionId;
	++g_World.entries;
	g_World.entered = sInitialValue;
}
void CPlugIn::SetASELAircraft(const CRadarTarget RadarTarget) { g_World.asel = Of(HandleIn(RadarTarget))->callsign; }

void CPlugIn::SelectActiveSectorfile(void) { g_World.sectorSelected = true; }
CSectorElement CPlugIn::SectorFileElementSelectFirst(int ElementType) const
{
	CSectorElement element;
	element.m_ElementType = ElementType;
	element.m_Position = g_World.sectorSelected && ElementType == SECTOR_ELEMENT_RUNWAY && !g_World.runways.empty() ? 0 : -1;
	return element;
}
CSectorElement CPlugIn::SectorFileElementSelectNext(CSectorElement CurrentElement, int ElementType) const
{
	CHECK(ElementType == CurrentElement.m_ElementType);
	if (++CurrentElement.m_Position >= static_cast<int>(g_World.runways.size()))
		CurrentElement.m_Position = -1;
	return CurrentElement;
}
const char* CSectorElement::GetAirportName(void) const { return g_World.runways[m_Position].airport.c_str(); }
const char* CSectorElement::GetRunwayName(int Index) const { return g_World.runways[m_Position].names[Index].c_str(); }
bool CSectorElement::IsElementActive(bool Departure, int Index)
{
	return (Departure ? g_World.runways[m_Position].departures : g_World.runways[m_Position].arrivals)[Index];
}

CRadarScreen::CRadarScreen(void) : m_pRadarView(NULL), m_pPlugIn(g_World.plugin) {}
RECT CRadarScreen::GetRadarArea(void) { return RadarArea(); }
RECT CRadarScreen::GetToolbarArea(void) { return { 0, 0, g_World.window.right - 1, g_World.toolbar }; }
RECT CRadarScreen::GetChatArea(void) { return { 0, g_World.toolbar == 0 ? 0 : g_World.chat, g_World.window.right - 1, g_World.window.bottom }; }
POINT CRadarScreen::ConvertCoordFromPositionToPixel(CPosition Pos)
{
	const RECT area = RadarArea();
	return { std::lround((area.left + area.right) / 2.0 + (Pos.m_Longitude - g_World.middleLon) * NM_PER_LON * g_World.scale),
		std::lround((area.top + area.bottom) / 2.0 - (Pos.m_Latitude - g_World.middleLat) * 60.0 * g_World.scale) };
}
void CRadarScreen::GetDisplayArea(CPosition* pLeftDown, CPosition* pRightUp)
{
	const RECT area = RadarArea();
	const double lat = (area.bottom - area.top) / 2.0 / g_World.scale / 60.0, lon = (area.right - area.left) / 2.0 / g_World.scale / NM_PER_LON;
	pLeftDown->m_Latitude = g_World.middleLat - lat;
	pLeftDown->m_Longitude = g_World.middleLon - lon;
	pRightUp->m_Latitude = g_World.middleLat + lat;
	pRightUp->m_Longitude = g_World.middleLon + lon;
}
void CRadarScreen::SetDisplayArea(CPosition LeftDown, CPosition RightUp)
{
	const RECT area = RadarArea();
	g_World.middleLat = (LeftDown.m_Latitude + RightUp.m_Latitude) / 2.0;
	g_World.middleLon = (LeftDown.m_Longitude + RightUp.m_Longitude) / 2.0;
	g_World.scale = std::min((area.bottom - area.top) / ((RightUp.m_Latitude - LeftDown.m_Latitude) * 60.0),
		(area.right - area.left) / ((RightUp.m_Longitude - LeftDown.m_Longitude) * NM_PER_LON));
	g_World.refresh = true;
}
void CRadarScreen::RequestRefresh(void) { g_World.refresh = true; }
void CRadarScreen::AddScreenObject(int ObjectType, const char* sObjectId, RECT Area, bool Moveable, const char*)
{
	g_World.objects.push_back({ ObjectType, sObjectId, Area, Moveable });
}
void CRadarScreen::SaveDataToAsr(const char* sVariableName, const char* sVariableDescription, const char* sValue)
{
	CHECK(std::string(sValue).find(':') == std::string::npos && std::string(sVariableName).find(':') == std::string::npos && *sVariableDescription != '\0');
	g_World.asr[sVariableName] = sValue;
	++g_World.stored;
}
const char* CRadarScreen::GetDataFromAsr(const char* sVariableName)
{
	const auto found = g_World.asr.find(sVariableName);
	return found == g_World.asr.end() ? NULL : found->second.c_str();
}
void CRadarScreen::StartTagFunction(const char* sCallsign, const char* sItemPlugInName, int, const char*, const char* sFunctionPlugInName,
	int FunctionId, POINT, RECT)
{
	CHECK(sItemPlugInName == NULL && sFunctionPlugInName == NULL);
	g_World.log.push_back("popup " + std::to_string(FunctionId) + " " + sCallsign);
}

} // namespace EuroScopePlugIn

namespace
{

EuroScopePlugIn::CRadarScreen* g_Screen = nullptr;
HDC g_Context = NULL;
void* g_Bits = nullptr;

void Draw()
{
	g_World.refresh = false;
	g_World.objects.clear();
	for (int phase = 0; phase <= 3; ++phase)
		g_Screen->OnRefresh(g_Context, phase);
}

int g_Keys = 0;

// Lets time pass as EuroScope does, with its timers and a new picture when one was asked for.
void Wait(int milliseconds)
{
	const ULONGLONG end = GetTickCount64() + milliseconds;
	while (GetTickCount64() < end)
	{
		MSG message;
		while (PeekMessageA(&message, NULL, 0, 0, PM_REMOVE))
		{
			// EuroScope would take a key for itself.
			g_Keys += message.message >= WM_KEYFIRST && message.message <= WM_KEYLAST ? 1 : 0;
			DispatchMessageA(&message);
		}
		if (g_World.refresh && g_Screen != nullptr)
			Draw();
		Sleep(5);
	}
}

void Save(const std::string& path)
{
	GdiFlush();
	BITMAPFILEHEADER file = {};
	BITMAPINFOHEADER info = { sizeof info, g_World.window.right, -g_World.window.bottom, 1, 32 };
	file.bfType = 0x4D42;
	file.bfOffBits = sizeof file + sizeof info;
	file.bfSize = file.bfOffBits + g_World.window.right * g_World.window.bottom * 4;
	std::ofstream output(path, std::ios::binary);
	output.write(reinterpret_cast<const char*>(&file), sizeof file).write(reinterpret_cast<const char*>(&info), sizeof info);
	output.write(static_cast<const char*>(g_Bits), g_World.window.right * g_World.window.bottom * 4);
}

// A window that is not on the screen.
void SaveWindow(HWND window, const std::string& path)
{
	RECT place;
	GetWindowRect(window, &place);
	const int width = place.right - place.left, height = place.bottom - place.top;
	BITMAPFILEHEADER file = {};
	BITMAPINFOHEADER info = { sizeof info, width, -height, 1, 32 };
	void* bits = nullptr;
	const HDC context = CreateCompatibleDC(NULL);
	const HBITMAP bitmap = CreateDIBSection(context, reinterpret_cast<BITMAPINFO*>(&info), DIB_RGB_COLORS, &bits, NULL, 0);
	const HGDIOBJ before = SelectObject(context, bitmap);
	SendMessageA(window, WM_PRINT, reinterpret_cast<WPARAM>(context), PRF_CLIENT | PRF_NONCLIENT | PRF_ERASEBKGND | PRF_CHILDREN);
	GdiFlush();
	file.bfType = 0x4D42;
	file.bfOffBits = sizeof file + sizeof info;
	file.bfSize = file.bfOffBits + width * height * 4;
	std::ofstream output(path, std::ios::binary);
	output.write(reinterpret_cast<const char*>(&file), sizeof file).write(reinterpret_cast<const char*>(&info), sizeof info);
	output.write(static_cast<const char*>(bits), width * height * 4);
	SelectObject(context, before);
	DeleteObject(bitmap);
	DeleteDC(context);
}

ESRDS1600::Settings g_Looks;		// as the display should have them
bool g_Menu = false;			// whether the menu is open, where it can be closed
ESRDS1600::Layout Panel() { return ESRDS1600::MakeLayout(RadarArea(), g_Looks, g_Menu); }

POINT MiddleOf(const RECT& area) { return { (area.left + area.right) / 2, (area.top + area.bottom) / 2 }; }

// The last object under the point, as if on top.
bool Hit(POINT point, Object& hit)
{
	for (auto object = g_World.objects.rbegin(); object != g_World.objects.rend(); ++object)
		if (PtInRect(&object->area, point))
		{
			hit = *object;
			return true;
		}
	g_World.log.push_back("nothing there");
	return false;
}

void Click(POINT point, int button = EuroScopePlugIn::BUTTON_LEFT)
{
	Object hit;
	if (!Hit(point, hit))
		return;
	g_Screen->OnClickScreenObject(hit.type, hit.id.c_str(), point, hit.area, button);
	Draw();
}

// Windows gives every message its time, which the plugin tells them apart by.
void NextMessage()
{
	Sleep(20);
	PostThreadMessageA(GetCurrentThreadId(), WM_NULL, 0, 0);
	MSG message;
	while (PeekMessageA(&message, NULL, WM_NULL, WM_NULL, PM_REMOVE)) {}
}

// Quick presses on one place. It is not known which way EuroScope tells of the second, so all of
// them are tried: as a click like any other, as a double click, or as both.
enum class Second { Click, Double, DoubleThenClick, BothAtOnce };
void PressQuickly(POINT point, int times, Second second)
{
	const int left = EuroScopePlugIn::BUTTON_LEFT;
	for (int i = 0; i < times; ++i)
	{
		Object hit;
		if (!Hit(point, hit))
			return;
		const bool twice = i % 2 == 1 && second != Second::Click;
		NextMessage();
		if (!twice)
			g_Screen->OnButtonDownScreenObject(hit.type, hit.id.c_str(), point, hit.area, left);
		else if (second != Second::BothAtOnce)
			g_Screen->OnDoubleClickScreenObject(hit.type, hit.id.c_str(), point, hit.area, left);
		NextMessage();
		if (!twice || second != Second::Double)
			g_Screen->OnClickScreenObject(hit.type, hit.id.c_str(), point, hit.area, left);
		if (twice && second == Second::BothAtOnce)
			g_Screen->OnDoubleClickScreenObject(hit.type, hit.id.c_str(), point, hit.area, left);
		Draw();
	}
}

void Cell(int index) { Click(MiddleOf(Panel().cells[index])); }

// The buttons of the main menu, and the one that leads back to it.
enum { MAPS, QNH_ENTRY, CODE_CALLSIGN, PAGE_SELECT, FILTER_SELECT, FILTER_SETUP, LABELS, CHAN_SELECT, RANGE_PLUS, RANGE_MINUS, CURSOR_CONTROL,
	TRAILS_VECTORS, TARGET, DEFAULT, ALARM_ACK, ENG };
const int MAIN = 15;

// The mouse, which the plugin asks Windows for. It is taken from here instead, so that the real one
// is left alone.
bool g_Mouse = false;
POINT g_MouseAt = {};
HWND g_MouseWindow = NULL;

BOOL WINAPI MousePosition(POINT* point)
{
	*point = g_MouseAt;
	return g_Mouse;
}

HWND WINAPI MouseWindow(POINT) { return g_MouseWindow; }

// Has a module call another function in place of one that it imports by name.
bool Replace(HMODULE module, const char* name, void* function)
{
	BYTE* const base = reinterpret_cast<BYTE*>(module);
	const auto headers = reinterpret_cast<IMAGE_NT_HEADERS*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
	auto library = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + headers->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress);
	for (; library->Name != 0; ++library)
	{
		auto import = reinterpret_cast<IMAGE_THUNK_DATA*>(base + library->OriginalFirstThunk);
		auto address = reinterpret_cast<void**>(base + library->FirstThunk);
		for (; import->u1.AddressOfData != 0; ++import, ++address)
		{
			if (IMAGE_SNAP_BY_ORDINAL(import->u1.Ordinal)
				|| std::strcmp(reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + import->u1.AddressOfData)->Name, name) != 0)
				continue;
			DWORD before = 0;
			VirtualProtect(address, sizeof *address, PAGE_READWRITE, &before);
			*address = function;
			VirtualProtect(address, sizeof *address, before, &before);
			return true;
		}
	}
	return false;
}

DWORD PixelAt(LONG x, LONG y)
{
	GdiFlush();
	return static_cast<const DWORD*>(g_Bits)[y * g_World.window.right + x] & 0xFFFFFF;
}

// How many pixels in an area have a colour, which is red, green and blue here.
int Count(const RECT& area, DWORD color)
{
	GdiFlush();
	int count = 0;
	for (LONG y = area.top; y < area.bottom; ++y)
		for (LONG x = area.left; x < area.right; ++x)
			count += (static_cast<const DWORD*>(g_Bits)[y * g_World.window.right + x] & 0xFFFFFF) == color ? 1 : 0;
	return count;
}

DWORD ColorAt(const GeoPoint& place)
{
	EuroScopePlugIn::CPosition position;
	position.m_Latitude = place.lat;
	position.m_Longitude = place.lon;
	const POINT at = g_Screen->ConvertCoordFromPositionToPixel(position);
	return PixelAt(at.x, at.y);
}

const Object* Find(int type, const char* id)
{
	for (const Object& object : g_World.objects)
		if (object.type == type && object.id == id)
			return &object;
	return nullptr;
}

// ---- the map editor, which is a window of its own ----

HWND Editor()
{
	HWND found = NULL;
	EnumThreadWindows(GetCurrentThreadId(), [](HWND window, LPARAM result) -> BOOL
	{
		char name[64] = "";
		GetClassNameA(window, name, sizeof name);
		if (std::strcmp(name, "ESRDS1600MapEditor") == 0)
			*reinterpret_cast<HWND*>(result) = window;
		return TRUE;
	}, reinterpret_cast<LPARAM>(&found));
	return found;
}

// In the order in which the window makes them.
enum { MAP_TEXT = 100, MAP_LIST, NEW_BUTTON, COPY_BUTTON, NAME_TEXT, NAME_FIELD, REMOVE_BUTTON, FIND_TEXT, FIND_FIELD, TICK_TREE, NOTE_TEXT, UNDO_BUTTON, CLOSE_BUTTON };

HWND Part(int id) { return GetDlgItem(Editor(), id); }

std::string TextOf(HWND window)
{
	char text[512] = "";
	GetWindowTextA(window, text, sizeof text);
	return text;
}

void Push(int id)
{
	SendMessageA(Part(id), BM_CLICK, 0, 0);
	Wait(30);
}

void Key(HWND window, WPARAM key)
{
	PostMessageA(window, WM_KEYDOWN, key, 1);
	PostMessageA(window, WM_KEYUP, key, 0xC0000001);
	Wait(30);
}

void Type(HWND window, const char* text)
{
	for (; *text != '\0'; ++text)
		PostMessageA(window, WM_CHAR, static_cast<unsigned char>(*text), 1);
	Wait(30);
}

void Look(const char* words)
{
	SetWindowTextA(Part(FIND_FIELD), words);
	Wait(350);
}

std::string LabelOf(HTREEITEM item)
{
	char text[256] = "";
	TVITEMA found = {};
	found.mask = TVIF_TEXT;
	found.hItem = item;
	found.pszText = text;
	found.cchTextMax = sizeof text;
	SendMessageA(Part(TICK_TREE), TVM_GETITEMA, 0, reinterpret_cast<LPARAM>(&found));
	return text;
}

// The first of this name from top to bottom. Groups are opened to look into them, and closed again.
HTREEITEM Item(const std::string& name, HTREEITEM from = NULL)
{
	const HWND tree = Part(TICK_TREE);
	for (HTREEITEM item = from == NULL ? TreeView_GetRoot(tree) : TreeView_GetChild(tree, from); item != NULL; item = TreeView_GetNextSibling(tree, item))
	{
		// A group has the number of things that are in it behind its name.
		const std::string label = LabelOf(item);
		if (label == name || label.compare(0, name.size() + 3, name + "  (") == 0)
			return item;
		const bool open = (TreeView_GetItemState(tree, item, TVIS_EXPANDED) & TVIS_EXPANDED) != 0;
		if (!open)
			TreeView_Expand(tree, item, TVE_EXPAND);
		const HTREEITEM inside = Item(name, item);
		if (!open)
			TreeView_Expand(tree, item, TVE_COLLAPSE);
		if (inside != NULL)
			return inside;
	}
	return NULL;
}

// 0 is without a tick, 1 with a part of what is in it, 2 with a tick.
int TickOf(const std::string& name)
{
	const HTREEITEM item = Item(name);
	return item == NULL ? -1 : static_cast<int>((TreeView_GetItemState(Part(TICK_TREE), item, TVIS_STATEIMAGEMASK) >> 12) - 1);
}

void Tick(const std::string& name)
{
	const HWND tree = Part(TICK_TREE);
	const HTREEITEM item = Item(name);
	CHECK(item != NULL);
	TreeView_SelectItem(tree, item);
	Key(tree, VK_SPACE);
}

DWORD g_MessageAt = 0;
DWORD WINAPI MessagePosition() { return g_MessageAt; }

// The settings window, from where the plugin has put its title.
ESRDS1600::SettingsWindow::Place Window()
{
	ESRDS1600::SettingsWindow window;
	const Object* const title = Find(6, "settings title");
	CHECK(title != nullptr);
	if (title != nullptr)
		window.MoveTo(RadarArea(), { title->area.left, title->area.top });
	return window.PlaceOn(RadarArea());
}

double Range()
{
	return Panel().Radius() / g_World.scale;
}

bool Centred(const GeoPoint& place)
{
	EuroScopePlugIn::CPosition position;
	position.m_Latitude = place.lat;
	position.m_Longitude = place.lon;
	const POINT at = g_Screen->ConvertCoordFromPositionToPixel(position), middle = Panel().Centre();
	return std::abs(at.x - middle.x) <= 2 && std::abs(at.y - middle.y) <= 2;
}

// The place in the middle of the map.
GeoPoint PlaceInMiddle()
{
	const RECT area = RadarArea();
	const POINT middle = Panel().Centre();
	return { g_World.middleLat - (middle.y - (area.top + area.bottom) / 2.0) / 60.0 / g_World.scale,
		g_World.middleLon + (middle.x - (area.left + area.right) / 2.0) / NM_PER_LON / g_World.scale };
}

// Whether the symbol of an RNP fix is at that place on the screen.
bool FixAtPixel(POINT at)
{
	GdiFlush();
	int found = 0;
	for (int y = at.y - 3; y <= at.y + 3; ++y)
		for (int x = at.x - 3; x <= at.x + 3; ++x)
			found += (static_cast<const DWORD*>(g_Bits)[y * g_World.window.right + x] & 0xFFFFFF) == APPROACH ? 1 : 0;
	return found > 8;
}

bool FixAt(const GeoPoint& place, bool inset = false)
{
	EuroScopePlugIn::CPosition position;
	position.m_Latitude = place.lat;
	position.m_Longitude = place.lon;
	if (!inset)
		return FixAtPixel(g_Screen->ConvertCoordFromPositionToPixel(position));
	// The inset is on the airfield, 20 miles to its nearest edge, and true to scale.
	const RECT area = Panel().inset;
	const GeoPoint field = { 50.734167, -3.413889 };
	const double pixels = std::min(area.right - area.left, area.bottom - area.top) / 2.0 / 20.0;
	const double bearing = ESRDS1600::Bearing(field, place) * 3.14159265358979 / 180.0, distance = ESRDS1600::DistanceNm(field, place) * pixels;
	return FixAtPixel({ std::lround((area.left + area.right) / 2.0 + distance * std::sin(bearing)),
		std::lround((area.top + area.bottom) / 2.0 - distance * std::cos(bearing)) });
}

std::string LastLog() { return g_World.log.empty() ? "" : g_World.log.back(); }

void Add(const char* callsign, const char* squawk, double bearing, double distance, double track, int speed, int level, int rate, bool planned)
{
	Aircraft aircraft;
	aircraft.callsign = callsign;
	aircraft.squawk = squawk;
	const GeoPoint place = ESRDS1600::Destination({ 50.734167, -3.413889 }, bearing, distance);
	for (int i = 0; i < 9; ++i)
		aircraft.places.push_back(ESRDS1600::Destination(place, track + 180.0, speed * 5.0 * i / 3600.0));
	aircraft.track = track;
	aircraft.speed = speed;
	aircraft.level = level;
	aircraft.rate = rate;
	aircraft.planned = planned;
	aircraft.type = "B738";
	aircraft.destination = "EGTE";
	g_World.aircraft.push_back(aircraft);
}

} // namespace

// What EuroScope has of a setting, once the plugin has had time to say so.
std::string saved(const char* name)
{
	Wait(250);
	return g_World.asr[name];
}

// What is in the file of the map editor.
std::string Written(const std::string& mine)
{
	std::ifstream input(mine, std::ios::binary);
	return std::string(std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>());
}

bool Has(const std::string& mine, const char* line) { return Written(mine).find(line) != std::string::npos; }

void TestDisplay(const std::string& folder, const GeoPoint& head)
{
	// Range from the menu, and by EuroScope's own zoom.
	Cell(RANGE_MINUS);
	CHECK(std::fabs(Range() - 50.0) < 0.2 && Centred(head));
	Cell(RANGE_PLUS);
	Cell(RANGE_PLUS);
	CHECK(std::fabs(Range() - 30.0) < 0.15 && Centred(head));
	Cell(ENG);
	Cell(0);
	Cell(3);
	CHECK(std::fabs(Range() - 20.0) < 0.1 && Centred(head));
	for (int i = 0; i < 20; ++i)
		Cell(i % 2 == 0 ? 0 : 10);
	Cell(MAIN);
	CHECK(std::fabs(Range() - 120.0) < 0.6 && Centred(head));
	CHECK(g_Screen->OnCompileCommand(".rds range 25") && std::fabs(Range() - 25.0) < 0.1);
	CHECK(!g_Screen->OnCompileCommand(".rds") && !g_Screen->OnCompileCommand(".other range 25") && !g_Screen->OnCompileCommand(""));
	g_World.scale /= 1.25;
	Draw();
	CHECK(std::fabs(Range() - 31.25) < 0.1);

	// Selecting an aircraft and giving it orders.
	Click(MiddleOf(Find(3, "BEE52F")->area));
	CHECK(g_World.asel == "BEE52F");
	Cell(0);
	CHECK(LastLog() == "accept BEE52F");
	Cell(2);
	CHECK(LastLog() == "release BEE52F");
	Cell(0);
	CHECK(LastLog() == "track BEE52F");
	const int functions[] = { 11, 14, 12, 31 };
	for (int i = 0; i < 4; ++i)
	{
		Cell(4 + i);
		CHECK(LastLog() == "popup " + std::to_string(functions[i]) + " BEE52F");
	}
	Click(MiddleOf(Find(3, "EXS4PB")->area), EuroScopePlugIn::BUTTON_RIGHT);
	CHECK(LastLog() == "popup 8 EXS4PB" && g_World.asel == "EXS4PB");
	Save(folder + "\\adapter_selected.bmp");
	// The level in the label of the selected aircraft, which is its second line.
	RECT label = Find(4, "EXS4PB")->area;
	Click({ label.left + 8, label.top + (label.bottom - label.top) * 3 / 8 });
	CHECK(LastLog() == "popup 11 EXS4PB");
	Cell(8);
	CHECK(Centred(g_World.aircraft[0].places[0]));

	// A label stays where it is put, relative to the aircraft.
	label = Find(4, "EXS4PB")->area;
	OffsetRect(&label, 70, -90);
	g_Screen->OnMoveScreenObject(4, "EXS4PB", { label.left, label.top }, label, true);
	Draw();
	CHECK(std::abs(Find(4, "EXS4PB")->area.left - label.left) <= 1 && std::abs(Find(4, "EXS4PB")->area.top - label.top) <= 1);
	g_Screen->OnMoveScreenObject(4, "UNKNOWN", { 0, 0 }, label, true);

	// Selected elsewhere in EuroScope.
	g_World.asel = "GBNVD";
	Wait(300);
	Draw();
	Cell(5);
	CHECK(LastLog() == "popup 14 GBNVD");
	Cell(MAIN);
	Cell(TARGET);
	Cell(7);
	CHECK(LastLog() == "popup 31 GBNVD");
	Cell(MAIN);

	// A range and bearing line takes the whole map until both ends are marked.
	Cell(CURSOR_CONTROL);
	Cell(0);
	CHECK(g_World.objects.size() == 1 && Find(2, "map") != nullptr);
	Click({ 900, 300 });
	Click({ 1100, 500 });
	CHECK(Find(2, "map") == nullptr && Find(1, "panel") != nullptr);
	Save(folder + "\\adapter_line.bmp");
	Cell(0);
	Click({ 900, 300 }, EuroScopePlugIn::BUTTON_RIGHT);
	CHECK(Find(2, "map") == nullptr);
	Cell(15);

	// The settings window. Until it is open there is nothing of it.
	CHECK(Find(5, "settings") == nullptr && Find(6, "settings title") == nullptr);
	CHECK(!g_Screen->OnCompileCommand(".rds setting") && !g_World.plugin->OnCompileCommand(".rds settings"));
	CHECK(g_Screen->OnCompileCommand(".rds settings"));
	Draw();
	CHECK(Find(5, "settings") != nullptr && Find(6, "settings title") != nullptr && Find(6, "settings title")->moveable);
	const double shown = Range();
	int percent = 100;
	// As EuroScope 3.2 does, without telling the plugin that it is going to save.
	Click(MiddleOf(Window().rows[3].more));
	CHECK(saved("ExeterLabelText") == "110");
	Click(MiddleOf(Window().rows[3].more), EuroScopePlugIn::BUTTON_RIGHT);
	CHECK(saved("ExeterLabelText") == "110");
	for (Second second : { Second::Click, Second::Double, Second::DoubleThenClick, Second::BothAtOnce })
	{
		PressQuickly(MiddleOf(Window().rows[2].more), 4, second);
		CHECK(saved("ExeterMapText") == std::to_string(percent += 40));
		Wait(600);
		PressQuickly(MiddleOf(Window().rows[2].less), 3, second);
		CHECK(saved("ExeterMapText") == std::to_string(percent -= 30));
		Wait(600);
	}
	// The digits of the keypad have the same trouble.
	Cell(QNH_ENTRY);
	PressQuickly(MiddleOf(Panel().keys[9]), 1, Second::Click);
	PressQuickly(MiddleOf(Panel().keys[1]), 1, Second::Click);
	Wait(600);
	PressQuickly(MiddleOf(Panel().keys[1]), 2, Second::DoubleThenClick);
	Click(MiddleOf(Panel().accept));
	Save(folder + "\\adapter_settings.bmp");
	CHECK(saved("ExeterMapText") == std::to_string(percent));

	// The panel grows with its text, and the range stays.
	Click(MiddleOf(Window().rows[1].more));
	g_Looks.panelText = 110;
	CHECK(saved("ExeterPanelText") == "110" && std::fabs(Range() - shown) < 0.1);
	Cell(0);
	Cell(15);

	// Dragged over the panel, it is still in reach, and the panel beside it as well.
	RECT title = Find(6, "settings title")->area;
	const LONG wide = title.right - title.left, high = title.bottom - title.top;
	title = { 40, 300, 40 + wide, 300 + high };
	g_Screen->OnMoveScreenObject(6, "settings title", { 60, 310 }, title, false);
	Draw();
	CHECK(Find(6, "settings title")->area.left == 40 && Find(6, "settings title")->area.top == 300);
	const RECT whole = Window().whole;
	for (const Object& object : g_World.objects)
	{
		RECT common;
		CHECK(object.type >= 5 || !IntersectRect(&common, &object.area, &whole));
	}
	Object hit;
	CHECK(Hit({ 60, 310 }, hit) && hit.type == 6 && Hit({ 10, 310 }, hit) && hit.type == 1);

	// Over an aircraft, which then cannot be clicked through it.
	Click(MiddleOf(Find(3, "BEE52F")->area));
	const RECT plot = Find(3, "BEE52F")->area;
	title = { plot.left - 60, plot.top - 60, plot.left - 60 + wide, plot.top - 60 + high };
	g_Screen->OnMoveScreenObject(6, "settings title", { plot.left, plot.top }, title, true);
	Draw();
	CHECK(Find(3, "BEE52F") == nullptr);
	Save(folder + "\\adapter_settings_moved.bmp");

	// It works while a place is to be marked.
	Cell(MAIN);
	Cell(CURSOR_CONTROL);
	Cell(0);
	CHECK(Find(2, "map") != nullptr && Find(1, "panel") == nullptr);
	Click(MiddleOf(Window().rows[1].less));
	g_Looks.panelText = 100;
	CHECK(saved("ExeterPanelText") == "100" && Find(2, "map") != nullptr);
	Click({ 1300, 700 }, EuroScopePlugIn::BUTTON_RIGHT);
	CHECK(Find(1, "panel") != nullptr);
	Cell(15);

	// The shape of the real monitor: the same range around the same place, and nothing beside it.
	const GeoPoint inMiddle = PlaceInMiddle();
	Click(MiddleOf(Window().rows[8].more));
	g_Looks.monitor = true;
	CHECK(saved("ExeterMonitor") == "1" && std::fabs(Range() - shown) < 0.1);
	CHECK(Find(1, "panel")->area.left == Panel().area.left && Panel().area.left > 100);
	CHECK(Centred(inMiddle));
	Save(folder + "\\adapter_monitor.bmp");
	Click({ 20, 400 });
	CHECK(LastLog() == "nothing there");

	// The radar is put in the middle of what the panel leaves.
	Cell(CURSOR_CONTROL);
	Cell(4);
	CHECK(Centred(head) && std::fabs(Range() - shown) < 0.1);
	CHECK(std::abs((Panel().Centre().x - Panel().panel.right) - (Panel().area.right - Panel().Centre().x)) <= 1);
	Save(folder + "\\adapter_monitor_centred.bmp");
	// It stays there when EuroScope zooms, also twice at once.
	const World centred = g_World;
	g_World.scale /= 1.25;
	Draw();
	CHECK(!Centred(head));
	Wait(500);
	CHECK(Centred(head) && std::fabs(Range() - shown * 1.25) < 0.15);
	for (int i = 0; i < 2; ++i)
	{
		g_World.scale *= 1.5;
		Draw();
	}
	Wait(500);
	CHECK(Centred(head) && std::fabs(Range() - shown * 1.25 / 2.25) < 0.15);
	// The button counts when it is pressed right after a zoom.
	g_World.middleLat += 0.1;
	Draw();
	g_World.scale /= 1.5;
	Draw();
	Cell(4);
	Wait(500);
	CHECK(Centred(head));
	// A moved map stays moved, and so does one that is zoomed about the mouse and not the middle.
	g_World.middleLat += 0.1;
	Draw();
	Wait(500);
	CHECK(!Centred(head));
	g_World.middleLat += 0.1;
	g_World.scale *= 1.25;
	const double middleLat = g_World.middleLat;
	Draw();
	Wait(500);
	CHECK(std::fabs(g_World.middleLat - middleLat) < 1e-9);
	g_World.middleLat = centred.middleLat;
	g_World.middleLon = centred.middleLon;
	g_World.scale = centred.scale;
	Draw();
	Wait(500);
	Cell(15);

	// On a tall screen larger text takes room from the map.
	Click(MiddleOf(Window().rows[8].less));
	g_Looks.monitor = false;
	const World landscape = g_World;
	g_World.window.right = 700;
	Draw();
	Wait(300);
	const double tall = Range();
	const RECT map = Panel().map;
	for (int i = 0; i < 4; ++i)
		Click(MiddleOf(Window().rows[1].more));
	g_Looks.panelText = 140;
	const RECT less = Panel().map;
	CHECK(less.bottom < map.bottom && saved("ExeterPanelText") == "140" && std::fabs(Range() - tall) < 0.1);
	g_World.window = landscape.window;
	g_World.scale = landscape.scale;
	g_World.middleLat = landscape.middleLat;
	g_World.middleLon = landscape.middleLon;
	Draw();

	Click(MiddleOf(Window().reset));
	g_Looks = ESRDS1600::Settings();
	CHECK(saved("ExeterPanelText") == "100" && saved("ExeterMapText") == "100" && saved("ExeterMonitor") == "0");
	Click(MiddleOf(Window().close));
	CHECK(Find(5, "settings") == nullptr && Find(6, "settings title") == nullptr);
	CHECK(g_Screen->OnCompileCommand(".rds settings"));
	Draw();
	CHECK(Find(6, "settings title") != nullptr);
	CHECK(g_Screen->OnCompileCommand(".rds settings"));
	Draw();
	CHECK(Find(6, "settings title") == nullptr);
	Cell(ENG);
	Cell(2);
	CHECK(Find(6, "settings title") != nullptr);
	Cell(2);
	CHECK(Find(6, "settings title") == nullptr);
	Cell(MAIN);

}

// The text on the map keeps its size when the chat of EuroScope is opened or closed on a large screen.
void TestChat()
{
	const World before = g_World;
	g_World.window = { 0, 0, 2560, 1400 };
	std::vector<SIZE> labels;
	std::vector<int> texts;
	for (const int chat : { 1400, 1180, 1380, 1400 })
	{
		g_World.chat = chat;
		Draw();
		Wait(300);
		Draw();
		const Object* const label = Find(4, "EXS4PB");
		CHECK(label != nullptr && Find(1, "panel") != nullptr && Find(1, "panel")->area.bottom <= chat);
		if (label != nullptr)
			labels.push_back({ label->area.right - label->area.left, label->area.bottom - label->area.top });
		texts.push_back(Panel().text);
	}
	CHECK(labels.size() == 4 && texts[1] < texts[0] && texts[3] == texts[0]);
	for (const SIZE& label : labels)
		CHECK(label.cx == labels[0].cx && label.cy == labels[0].cy);
	g_World.window = before.window;
	g_World.chat = before.chat;
	g_World.scale = before.scale;
	g_World.middleLat = before.middleLat;
	g_World.middleLon = before.middleLon;
	Draw();
	Wait(300);
	Draw();
	CHECK(Find(4, "EXS4PB")->area.bottom - Find(4, "EXS4PB")->area.top < labels[0].cy);
}

// The displays beside the radar, and all that comes after them.
void TestMore(const std::string& folder, const GeoPoint& head)
{
	Object hit;
	// The wind display. It is over the map, and what is under it cannot be clicked.
	CHECK(Find(7, "wind") == nullptr && g_Screen->OnCompileCommand(".rds wind"));
	Draw();
	Save(folder + "\\adapter_wind.bmp");
	CHECK(saved("ExeterWind") == "1" && Find(7, "wind") != nullptr && Find(7, "wind")->moveable);
	RECT wind = Find(7, "wind")->area;
	const LONG windWide = wind.right - wind.left, windHigh = wind.bottom - wind.top;
	CHECK(wind.right == RadarArea().right && wind.top == RadarArea().top);
	const auto moveWind = [&](LONG x, LONG y)
	{
		g_Screen->OnMoveScreenObject(7, "wind", { x + 5, y + 5 }, { x, y, x + windWide, y + windHigh }, false);
		Draw();
	};
	const auto overlaps = [&](int type)
	{
		int count = 0;
		RECT common;
		for (const Object& object : g_World.objects)
			for (const Object& over : g_World.objects)
				count += over.type == type && object.type != type && IntersectRect(&common, &object.area, &over.area) ? 1 : 0;
		return count;
	};
	const RECT bee = Find(3, "BEE52F")->area;
	moveWind(bee.left - 40, bee.top - 40);
	CHECK(Find(7, "wind")->area.left == bee.left - 40 && Find(7, "wind")->area.top == bee.top - 40);
	CHECK(Find(3, "BEE52F") == nullptr && overlaps(7) == 0);
	g_World.asel.clear();
	const std::size_t before7 = g_World.log.size();
	for (int button : { EuroScopePlugIn::BUTTON_LEFT, EuroScopePlugIn::BUTTON_RIGHT, EuroScopePlugIn::BUTTON_MIDDLE })
		Click(MiddleOf(bee), button);
	PressQuickly(MiddleOf(bee), 2, Second::DoubleThenClick);
	CHECK(g_World.asel.empty() && g_World.log.size() == before7);
	// Over the panel its buttons cannot be pressed through it, and those beside it can.
	const RECT cell = Panel().cells[5];
	moveWind(cell.left + 2, cell.top + 2);
	CHECK(overlaps(7) == 0 && Find(1, "panel") != nullptr && Hit({ cell.left + 1, cell.top + 1 }, hit) && hit.type == 1 && Hit(MiddleOf(cell), hit) && hit.type == 7);
	const RECT flag = Panel().flags[4];
	moveWind(flag.left - 20, flag.top - 20);
	Click(MiddleOf(flag));
	PressQuickly(MiddleOf(flag), 1, Second::Click);
	Wait(250);
	CHECK(g_World.asr["ExeterOverride"] != "1");
	// Under the settings window, which stays in reach as a whole.
	CHECK(g_Screen->OnCompileCommand(".rds settings"));
	Draw();
	const RECT over = Window().whole;
	moveWind(over.left - 60, over.top - 60);
	CHECK(Find(7, "wind") != nullptr && !Find(7, "wind")->moveable && overlaps(5) == 0 && overlaps(6) == 0 && overlaps(7) == 0);
	CHECK(Hit({ over.left - 50, over.top - 50 }, hit) && hit.type == 7 && Hit({ over.left + 5, over.top + 5 }, hit) && hit.type == 6);
	Save(folder + "\\adapter_wind_under.bmp");
	Click(MiddleOf(Window().rows[4].more));
	CHECK(saved("ExeterWindSize") == "110" && overlaps(7) == 0);
	Click(MiddleOf(Window().rows[9].more));
	CHECK(saved("ExeterWind") == "0" && Find(7, "wind") == nullptr);
	Click(MiddleOf(Window().rows[9].more));
	Click(MiddleOf(Window().rows[4].less));
	Click(MiddleOf(Window().close));
	// While a place has to be marked, it is cut out of the map.
	Cell(CURSOR_CONTROL);
	Cell(0);
	CHECK(Find(2, "map") != nullptr && Find(7, "wind") != nullptr && overlaps(7) == 0);
	for (int i = 0; i < 3; ++i)
		Click(MiddleOf(Find(7, "wind")->area));
	CHECK(Find(2, "map") != nullptr && Find(1, "panel") == nullptr);
	Click({ wind.left + 20, 600 }, EuroScopePlugIn::BUTTON_RIGHT);
	Cell(15);
	// What it shows changes with the METAR of Exeter and with the runway, and with nothing else.
	const auto face = [&](const char* name = "wind")
	{
		Draw();
		GdiFlush();
		const RECT area = Find(7, name)->area;
		std::vector<DWORD> pixels;
		for (LONG y = area.top; y < area.bottom; ++y)
			for (LONG x = area.left; x < area.right; ++x)
				pixels.push_back(static_cast<const DWORD*>(g_Bits)[y * g_World.window.right + x] & 0xFFFFFF);
		return pixels;
	};
	const std::vector<DWORD> first = face();
	g_World.plugin->OnNewMetarReceived("EGHH", "EGHH 241050Z 01035KT 9999 09/05 Q0999");
	CHECK(face() == first);
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241050Z 29018G30KT 9999 09/05 Q1009");
	const std::vector<DWORD> second = face();
	CHECK(second != first && face() == second);
	std::swap(g_World.runways[1].arrivals[0], g_World.runways[1].arrivals[1]);
	g_World.plugin->OnAirportRunwayActivityChanged();
	Wait(1300);
	CHECK(face() != second);
	std::swap(g_World.runways[1].arrivals[0], g_World.runways[1].arrivals[1]);
	g_World.plugin->OnAirportRunwayActivityChanged();
	Wait(1300);
	CHECK(face() == second);
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241020Z 25012KT 9999 FEW020 09/05 Q1009");
	CHECK(face() == first);
	// The time beside the QNH is that of the METAR, or when it was entered.
	const auto time = [&]
	{
		Draw();
		const RECT status = Panel().status;
		std::vector<DWORD> pixels;
		for (LONG y = status.top + (status.bottom - status.top) * 60 / 100; y < status.top + (status.bottom - status.top) * 74 / 100; ++y)
			for (LONG x = status.left + (status.right - status.left) * 68 / 100; x < status.right - 4; ++x)
				pixels.push_back(PixelAt(x, y));
		return pixels;
	};
	const auto written = [](const std::vector<DWORD>& pixels) { return std::count(pixels.begin(), pixels.end(), DWORD(255 << 16 | 178 << 8 | 214)); };
	const std::vector<DWORD> twenty = time();
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241050Z 25012KT 9999 FEW020 09/05 Q1009");
	CHECK(written(twenty) > 40 && time() != twenty);
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241020Z 25012KT 9999 FEW020 09/05 Q1009");
	CHECK(time() == twenty);
	CHECK(g_Screen->OnCompileCommand(".rds qnh 1009") && written(time()) > 40 && time() != twenty);
	Cell(QNH_ENTRY);
	Click(MiddleOf(Panel().accept));
	CHECK(time() == twenty);
	// The other two, each with what it takes from the METAR.
	CHECK(g_Screen->OnCompileCommand(".rds pressure") && g_Screen->OnCompileCommand(".rds rvr") && !g_Screen->OnCompileCommand(".rds rvr 5"));
	const std::vector<DWORD> pressure = face("pressure"), rvr = face("rvr");
	Save(folder + "\\adapter_instruments.bmp");
	CHECK(saved("ExeterPressure") == "1" && saved("ExeterRvr") == "1" && Find(7, "pressure")->moveable && Find(7, "rvr")->moveable && overlaps(7) == 0);
	g_World.plugin->OnNewMetarReceived("EGHH", "EGHH 241050Z 25012KT 0300 R26/0300 FG 01/01 Q0999");
	CHECK(face("pressure") == pressure && face("rvr") == rvr);
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241020Z 25012KT 0400 R26/0550U FG OVC001 09/05 Q1009");
	const std::vector<DWORD> foggy = face("rvr");
	CHECK(face("pressure") == pressure && foggy != rvr);
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241020Z 25012KT 0400 R26/0600U FG OVC001 09/05 Q1009");
	CHECK(face("rvr") != foggy);
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241020Z 25012KT 0400 R26/0550U FG OVC001 09/05 Q1009");
	CHECK(face("rvr") == foggy);
	std::swap(g_World.runways[1].arrivals[0], g_World.runways[1].arrivals[1]);
	g_World.plugin->OnAirportRunwayActivityChanged();
	Wait(1300);
	CHECK(face("rvr") != foggy && face("pressure") == pressure);
	std::swap(g_World.runways[1].arrivals[0], g_World.runways[1].arrivals[1]);
	g_World.plugin->OnAirportRunwayActivityChanged();
	Wait(1300);
	CHECK(face("rvr") == foggy);
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241020Z 25012KT 9999 FEW020 10/05 Q1009");
	CHECK(face("pressure") != pressure && face("rvr") == rvr);
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241020Z 25012KT 9999 FEW020 09/05 Q1009");
	CHECK(face("pressure") == pressure && face() == first);
	// The one that was moved or clicked last is on top of the others, and can be dragged.
	const auto move = [&](const char* name, LONG x, LONG y)
	{
		g_Screen->OnMoveScreenObject(7, name, { x + 5, y + 5 }, { x, y, x + windWide, y + windHigh }, false);
		Draw();
	};
	const auto apart = [&]
	{
		int count = 0;
		RECT common;
		for (const Object& object : g_World.objects)
			for (const Object& over : g_World.objects)
				count += &object != &over && over.type == 7 && IntersectRect(&common, &object.area, &over.area) ? 1 : 0;
		return count == 0;
	};
	const std::string windY = saved("ExeterWindY");
	const RECT at = Find(7, "pressure")->area;
	move("wind", at.left - 60, at.top - 60);
	CHECK(apart() && Find(7, "wind")->moveable && !Find(7, "pressure")->moveable && face() == first);
	CHECK(Hit({ at.right - 5, at.bottom - 5 }, hit) && hit.id == "pressure" && Hit({ at.left + 5, at.top + 5 }, hit) && hit.id == "wind");
	Click({ at.right - 5, at.bottom - 5 });
	CHECK(apart() && Find(7, "pressure")->moveable && !Find(7, "wind")->moveable && face("pressure") == pressure && EqualRect(&Find(7, "pressure")->area, &at));
	CHECK(Hit({ at.left + 5, at.top + 5 }, hit) && hit.id == "pressure");
	Save(folder + "\\adapter_stack.bmp");
	move("rvr", at.left - 30, at.top + 30);
	CHECK(apart() && Find(7, "rvr")->moveable && face("rvr") == rvr && saved("ExeterWindY") != windY && !saved("ExeterRvrY").empty());
	g_Screen->OnMoveScreenObject(7, NULL, {}, {}, false);
	g_Screen->OnMoveScreenObject(7, "other", {}, {}, false);
	Cell(ENG);
	Cell(4);
	Cell(5);
	Cell(MAIN);
	CHECK(saved("ExeterPressure") == "0" && saved("ExeterRvr") == "0" && Find(7, "rvr") == nullptr && Find(7, "pressure") == nullptr && Find(7, "wind")->moveable);
	moveWind(900, 100);
	CHECK(face() == first && saved("ExeterWind") == "1" && !saved("ExeterWindX").empty());
	g_World.log.clear();

	// The RNP fixes are those of the runway in use at Exeter, not at Bournemouth, and for landing.
	const GeoPoint west = { 50.673767, -3.795261 }, east = { 50.708683, -3.059942 };		// EBOBA and BATSU
	CHECK(g_Screen->OnCompileCommand(".rds map 4") && g_Screen->OnCompileCommand(".rds range 40"));
	Cell(PAGE_SELECT);
	Cell(2);
	Cell(8);
	Wait(300);
	CHECK(FixAt(east) && !FixAt(west) && FixAt(east, true) && !FixAt(west, true));
	Save(folder + "\\adapter_rnp_26.bmp");
	std::swap(g_World.runways[1].arrivals[0], g_World.runways[1].arrivals[1]);
	g_World.plugin->OnAirportRunwayActivityChanged();
	Wait(1300);
	CHECK(FixAt(west) && !FixAt(east) && FixAt(west, true) && !FixAt(east, true));
	// The inset keeps to its own map, and the main map to what is chosen for it.
	Cell(14);
	Cell(1);
	CHECK(saved("ExeterInsetMap") == "1" && FixAt(west) && !FixAt(west, true) && !FixAt(east, true));
	Save(folder + "\\adapter_inset_map.bmp");
	Cell(MAIN);
	Cell(MAPS);
	Cell(13);
	Cell(3);
	CHECK(saved("ExeterRnp") == "3" && FixAt(west) && FixAt(east) && !FixAt(west, true));
	Cell(4);
	CHECK(saved("ExeterRnp") == "4" && !FixAt(west) && !FixAt(east));
	Cell(0);
	// Without its dialog, another sector file is noticed all the same.
	g_World.runways[1].arrivals[0] = false;
	Wait(6500);
	CHECK(!FixAt(west) && !FixAt(east));
	g_World.runways[1].arrivals[1] = true;
	g_World.plugin->OnAirportRunwayActivityChanged();
	Cell(2);
	CHECK(FixAt(east) && !FixAt(west) && saved("ExeterRnp") == "2");
	Cell(15);

	// The base of Berry Head CTA 2, and that of the airway, which is not behind the name of DAWLY.
	const auto base = [&](const GeoPoint& place, LONG from, LONG to)
	{
		Draw();
		EuroScopePlugIn::CPosition position;
		position.m_Latitude = place.lat;
		position.m_Longitude = place.lon;
		const POINT at = g_Screen->ConvertCoordFromPositionToPixel(position);
		return Count({ at.x - 20, at.y + from, at.x + 20, at.y + to }, 146 << 16 | 186 << 8 | 244);
	};
	const GeoPoint conditional = { 50.960900, -3.118000 }, dawly = { 50.571100, -3.467600 };
	CHECK(base(conditional, -6, 7) > 20 && base(dawly, -5, 5) < 5 && base(dawly, -40, 41) > 20);
	CHECK(g_Screen->OnCompileCommand(".rds map 3") && base(conditional, -6, 7) == 0 && base(dawly, -40, 41) == 0);
	CHECK(g_Screen->OnCompileCommand(".rds map 4") && base(conditional, -6, 7) > 20);

	// Dartmoor is filled where it is active, and what is active is saved.
	const DWORD active = 158 << 16 | 38 << 8 | 98, background = 6 << 16 | 10 << 8 | 128;
	const GeoPoint dartmoor[] = { { 50.672, -3.995 }, { 50.632, -4.062 }, { 50.597, -4.020 } };
	CHECK(ColorAt(dartmoor[0]) == active && ColorAt(dartmoor[1]) == active && ColorAt(dartmoor[2]) == active);
	Cell(MAPS);
	Cell(12);
	Cell(1);
	CHECK(ColorAt(dartmoor[0]) == active && ColorAt(dartmoor[1]) == background && ColorAt(dartmoor[2]) == active && saved("ExeterDangerAreas") == "5");
	Save(folder + "\\adapter_danger.bmp");
	Cell(MAIN);

	// The messages: the box is there only with one in it, and one that was acknowledged comes back
	// when it happens again.
	const DWORD yellow = 255 << 16 | 208 << 8 | 96, pink = 255 << 16 | 160 << 8 | 205;
	const auto message = [&](DWORD color) { Draw(); return Count(Panel().message, color); };
	CHECK(message(yellow) == 0 && message(pink) == 0);
	g_World.connected = false;
	CHECK(message(yellow) > 50 && message(pink) > 500);
	Cell(ALARM_ACK);
	CHECK(message(yellow) == 0 && message(pink) == 0);
	g_World.connected = true;
	CHECK(message(yellow) == 0);
	g_World.connected = false;
	CHECK(message(yellow) > 50);
	g_World.connected = true;

	// The prompt is about the buttons while the mouse is over them, and about aircraft elsewhere.
	const auto promptAt = [&](POINT point)
	{
		g_Mouse = true;
		g_MouseAt = point;
		Wait(300);
		Draw();
		std::vector<DWORD> pixels;
		const RECT area = Panel().prompt;
		for (LONG y = area.top; y < area.bottom; ++y)
			for (LONG x = area.left; x < area.right; ++x)
				pixels.push_back(PixelAt(x, y));
		return pixels;
	};
	const POINT middle = { 1100, 640 };
	const std::vector<DWORD> target = promptAt(middle), function = promptAt(MiddleOf(Panel().cells[5]));
	Save(folder + "\\adapter_function.bmp");
	const DWORD value = 40 << 16 | 224 << 8 | 224;
	CHECK(function != target && promptAt(MiddleOf(Panel().flags[1])) == function && promptAt(MiddleOf(Panel().message)) == target);
	CHECK(promptAt(middle) == target && Count(Panel().status, value) > 50);
	promptAt(MiddleOf(Panel().cells[0]));
	CHECK(Count(Panel().status, value) == 0);
	// Not through what lies over them.
	moveWind(Panel().cells[5].left, Panel().cells[5].top);
	CHECK(promptAt({ Panel().cells[5].left + 30, Panel().cells[5].top + 30 }) == target);
	moveWind(900, 100);
	g_Mouse = false;
	Wait(300);

	// The filter page takes the place of the inset, and a code that is left out takes its aircraft away.
	const DWORD ordinary = 84 << 16 | 190 << 8 | 240, levels = 255 << 16 | 178 << 8 | 214;
	const auto drawn = [&](int row, int column, DWORD color) { Draw(); return Count(Panel().FilterCell(row, column), color); };
	const auto press = [&](int row, int column) { Click(MiddleOf(Panel().FilterCell(row, column))); };
	Cell(PAGE_SELECT);
	Cell(12);
	CHECK(saved("ExeterInset") == "4" && drawn(0, 0, levels) > 10 && drawn(2, 1, ordinary) > 10 && drawn(19, 0, ordinary) > 10 && drawn(12, 2, ordinary) == 0);
	CHECK(promptAt(MiddleOf(Panel().inset)) == function);
	g_Mouse = false;
	Cell(MAIN);
	CHECK(Find(4, "VIR26C") != nullptr && Find(3, "VIR26C") != nullptr && Find(4, "BEE52F") != nullptr);
	const RECT jet = Find(3, "VIR26C")->area;
	press(3, 1);
	Click(MiddleOf(Panel().keys[3]));
	Click(MiddleOf(Panel().keys[1]));		// there is no 8
	Click(MiddleOf(Panel().keys[3]));
	Click(MiddleOf(Panel().keys[11]));
	Click(MiddleOf(Panel().keys[5]));
	Save(folder + "\\adapter_code.bmp");
	Click(MiddleOf(Panel().accept));
	press(3, 2);
	CHECK(saved("ExeterCode02") == "4486" && saved("ExeterCode02Out") == "1" && Find(3, "VIR26C") != nullptr);
	press(3, 3);
	Draw();
	CHECK(saved("ExeterCode02On") == "1" && Find(3, "VIR26C") == nullptr && Find(4, "VIR26C") == nullptr && Find(4, "BEE52F") != nullptr);
	Click(MiddleOf(jet));
	CHECK(g_World.asel != "VIR26C");
	Save(folder + "\\adapter_filters.bmp");
	// One that is selected elsewhere shows all the same, and so do all with O'RIDE.
	g_World.asel = "VIR26C";
	Wait(300);
	Draw();
	CHECK(Find(3, "VIR26C") != nullptr);
	g_World.asel = "GBNVD";
	Wait(300);
	Draw();
	CHECK(Find(3, "VIR26C") == nullptr);
	Click(MiddleOf(Panel().flags[4]));
	Draw();
	CHECK(Find(3, "VIR26C") != nullptr);
	Click(MiddleOf(Panel().flags[4]));
	Cell(MAIN);
	// By command, several at once for a code filter only.
	CHECK(g_Screen->OnCompileCommand(".rds cf3 04aa out on") && saved("ExeterCode03") == "488" && saved("ExeterCode03Out") == "1" && saved("ExeterCode03On") == "1");
	Draw();
	CHECK((Find(3, "EXS4PB") != nullptr) == g_World.aircraft[0].mine && Find(3, "BEE52F") != nullptr);
	CHECK(g_Screen->OnCompileCommand(".rds cf3 off") && saved("ExeterCode03On") == "0");
	CHECK(!g_Screen->OnCompileCommand(".rds range 40 60") && !g_Screen->OnCompileCommand(".rds cf11 7000"));
	Cell(MAIN);

	// An aircraft that leaves while it is selected and has a line.
	g_World.aircraft.erase(g_World.aircraft.begin() + 2);
	g_World.asel.clear();
	Wait(1200);
	Draw();
	CHECK(Find(3, "GBNVD") == nullptr);

	// Saved, closed and opened again: the same settings, and EuroScope's own view is left alone.
	Cell(TRAILS_VECTORS);
	Cell(5);
	CHECK(saved("ExeterPrimaryTrail") == "0" && g_World.asr.size() > 15);
	g_World.stored = 0;
	Wait(600);
	CHECK(g_World.stored == 0);
	Click(MiddleOf(Panel().flags[0]));
	Click(MiddleOf(Panel().flags[0]));
	Click(MiddleOf(Panel().flags[4]));
	CHECK(saved("ExeterOverride") == "1" && g_World.stored <= 3);
	Click(MiddleOf(Panel().flags[4]));
	Wait(250);
	g_Screen->OnAsrContentToBeClosed();
	g_Screen = nullptr;
	Wait(300);
	const double range = Range();
	g_Screen = g_World.plugin->OnRadarScreenCreated("Exeter Radar", false, true, true, true);
	g_Screen->OnAsrContentLoaded(true);
	Draw();
	CHECK(FixAt(east) && !FixAt(west) && !FixAt(east, true));
	CHECK(drawn(3, 1, ordinary) > 10 && drawn(0, 0, levels) > 10 && Find(3, "VIR26C") == nullptr && Find(3, "BEE52F") != nullptr);
	CHECK(ColorAt(dartmoor[0]) == active && ColorAt(dartmoor[1]) == background);
	CHECK(Find(7, "wind") != nullptr && std::abs(Find(7, "wind")->area.left - 900) <= 1 && std::abs(Find(7, "wind")->area.top - 100) <= 1);
	g_World.stored = 0;
	Wait(700);
	CHECK(std::fabs(Range() - range) < 1e-9 && g_World.stored == 0);
	g_World.asr.clear();
	g_Screen->OnAsrContentToBeSaved();
	CHECK(g_World.asr["ExeterPrimaryTrail"] == "0");
	g_World.connected = false;
	Draw();
	Save(folder + "\\adapter_offline.bmp");

	// The usual settings again, in the usual place, with today's danger areas and the wind display.
	CHECK(g_Screen->OnCompileCommand(".rds range 90") && g_Screen->OnCompileCommand(".rds map 2"));
	Cell(DEFAULT);
	CHECK(saved("ExeterRange") == "90" && saved("ExeterMap") == "2");
	Cell(0);
	CHECK(std::fabs(Range() - 40.0) < 0.15 && Centred(head) && saved("ExeterMap") == "4" && saved("ExeterPrimaryTrail") == "25");
	CHECK(saved("ExeterDangerAreas") == "5" && saved("ExeterWind") == "1" && Find(7, "wind") != nullptr);
	CHECK(saved("ExeterCode02On") == "0" && saved("ExeterInset") != "4" && Find(3, "VIR26C") != nullptr);

	// A window with no room, and a second display beside the first.
	const World before = g_World;
	g_World.window = { 0, 0, 60, 60 };
	g_World.chat = 50;
	Draw();
	g_World.window = before.window;
	g_World.chat = before.chat;
	EuroScopePlugIn::CRadarScreen* const other = g_World.plugin->OnRadarScreenCreated("Exeter Radar", false, true, true, true);
	other->OnAsrContentLoaded(false);
	Wait(300);
	other->OnAsrContentToBeClosed();
	Draw();
}

void TestEditor(HMODULE module, const std::string& folder, const std::string& mine)
{
	// The map editor, from its button. Its owner is not shown here, and so it is not either.
	const auto picture = [&]
	{
		Draw();
		GdiFlush();
		// The map alone, as the clock in the panel goes on.
		std::vector<DWORD> pixels;
		const RECT map = Panel().map;
		for (int y = map.top; y < map.bottom; ++y)
		{
			const DWORD* const row = static_cast<const DWORD*>(g_Bits) + y * g_World.window.right;
			pixels.insert(pixels.end(), row + Panel().panel.right, row + map.right);
		}
		return pixels;
	};
	// A handoff blinks, which would make two pictures of the same map different.
	g_World.aircraft[1].state = EuroScopePlugIn::FLIGHT_PLAN_STATE_NON_CONCERNED;
	Wait(1200);
	SetFocus(g_MouseWindow);
	Cell(MAPS);
	CHECK(Editor() == NULL && Written(mine).empty());
	Cell(11);
	CHECK(Editor() != NULL && !IsWindowVisible(Editor()) && GetWindow(Editor(), GW_OWNER) == g_MouseWindow);
	CHECK(TextOf(Part(MAP_LIST)) == "4   STD 40 MILE PLUS" && TextOf(Part(NAME_FIELD)) == "STD 40 MILE PLUS");
	CHECK(TextOf(Part(REMOVE_BUTTON)) == "&Restore original" && !IsWindowEnabled(Part(REMOVE_BUTTON)) && !IsWindowEnabled(Part(UNDO_BUTTON)));
	CHECK(TreeView_GetCount(Part(TICK_TREE)) == 28 && TickOf("Exeter layers") == 1 && TickOf("Coastline") == 2 && TickOf("Delegated areas") == 0);
	CHECK((TreeView_GetItemState(Part(TICK_TREE), Item("Exeter layers"), TVIS_EXPANDED) & TVIS_EXPANDED) != 0);
	SaveWindow(Editor(), folder + "\\editor_layers.bmp");

	// A key that is meant for it does not get to EuroScope. What is ticked is on the radar at once.
	const std::vector<DWORD> usual = picture();
	CHECK(picture() == usual);
	g_Keys = 0;
	Tick("Coastline");
	CHECK(g_Keys == 0 && TickOf("Coastline") == 0 && picture() != usual);
	CHECK(Has(mine, "\r\nMAP:4:STD 40 MILE PLUS:zones,centreline,") && !Has(mine, "MAP:3:") && TextOf(Part(MAP_LIST)) == "4   STD 40 MILE PLUS   (changed)");
	Save(folder + "\\adapter_no_coast.bmp");
	Push(UNDO_BUTTON);
	CHECK(TickOf("Coastline") == 2 && picture() == usual && Written(mine).empty() && GetFileAttributesA(mine.c_str()) == INVALID_FILE_ATTRIBUTES);
	CHECK(!IsWindowEnabled(Part(UNDO_BUTTON)));

	// Searching, and one thing out of a layer. The same fix is in the list of the sector file.
	Look("exmor");
	CHECK(TickOf("EXMOR") == 2 && TickOf("Main fixes") == 2 && Item("Coastline") == NULL && TreeView_GetCount(Part(TICK_TREE)) < 20);
	SaveWindow(Editor(), folder + "\\editor_search.bmp");
	Tick("EXMOR");
	CHECK(TickOf("EXMOR") == 0 && TickOf("Fixes") == 0 && Has(mine, "WITHOUT:FIX:EXMOR\r\n") && picture() != usual);
	Look("nothing like this");
	CHECK(TreeView_GetCount(Part(TICK_TREE)) == 0 && TextOf(Part(NOTE_TEXT)).find("nothing like this") != std::string::npos);
	Look("");
	CHECK(TickOf("Main fixes") == 1 && TickOf("EXMOR") == 0);

	// With the mouse on its box. The position of the message is the only thing that is made up.
	{
		const HWND tree = Part(TICK_TREE);
		const HTREEITEM item = Item("Delegated areas");
		TreeView_EnsureVisible(tree, item);
		RECT text = {};
		CHECK(TreeView_GetItemRect(tree, item, &text, TRUE) != FALSE);
		POINT at = { text.left - 8, (text.top + text.bottom) / 2 };
		const LPARAM place = MAKELPARAM(at.x, at.y);
		ClientToScreen(tree, &at);
		g_MessageAt = MAKELONG(at.x, at.y);
		CHECK(Replace(module, "GetMessagePos", reinterpret_cast<void*>(&MessagePosition)));
		for (int state : { 2, 0, 2 })
		{
			PostMessageA(tree, WM_LBUTTONDOWN, MK_LBUTTON, place);
			PostMessageA(tree, WM_LBUTTONUP, 0, place);
			Wait(50);
			CHECK(TickOf("Delegated areas") == state);
		}
		PostMessageA(tree, WM_LBUTTONDBLCLK, MK_LBUTTON, place);
		PostMessageA(tree, WM_LBUTTONUP, 0, place);
		Wait(50);
		CHECK(TickOf("Delegated areas") == 0);
	}

	// The maps of the radar and the window go together.
	Cell(0);
	Wait(250);
	CHECK(TextOf(Part(NAME_FIELD)) == "COAST ONLY" && TickOf("Main fixes") == 0 && TickOf("Coastline") == 2);
	SendMessageA(Part(MAP_LIST), CB_SETCURSEL, 1, 0);
	SendMessageA(Editor(), WM_COMMAND, MAKEWPARAM(MAP_LIST, CBN_SELCHANGE), reinterpret_cast<LPARAM>(Part(MAP_LIST)));
	Wait(250);
	CHECK(saved("ExeterMap") == "2" && TextOf(Part(NAME_FIELD)) == "STD 20 MILE");

	// A map of the user. What is typed is its name, in capitals and without a colon.
	Push(NEW_BUTTON);
	CHECK(TextOf(Part(NAME_FIELD)) == "MAP 10" && GetFocus() == Part(NAME_FIELD) && TickOf("Exeter layers") == 0);
	g_Keys = 0;
	Type(Part(NAME_FIELD), "my: map");
	Key(Part(NAME_FIELD), VK_RETURN);
	CHECK(g_Keys == 0 && TextOf(Part(NAME_FIELD)) == "MY MAP" && Has(mine, "\r\nMAP:10:MY MAP:\r\n") && TextOf(Part(REMOVE_BUTTON)) == "&Delete map");
	Wait(250);
	CHECK(saved("ExeterMap") == "10");
	Tick("Coastline");
	Look("bristol");
	Tick("Airspace (ARTCC)");
	Look("airspace bases");
	Tick("Free text");
	Look("");
	CHECK(Has(mine, "\r\nMAP:10:MY MAP:coast\r\nWITH:LINES:AIRSPACE:") && Has(mine, "WITH:TEXTS:Airspace Bases:PLAIN:base") && TickOf("Airspace (ARTCC)") == 1);
	Draw();
	Save(folder + "\\adapter_own_map.bmp");
	SaveWindow(Editor(), folder + "\\editor_own_map.bmp");
	const std::string kept = Written(mine);

	// Closed with a key and opened with a command, with the same maps, also after they were read again.
	Key(Part(TICK_TREE), VK_ESCAPE);
	CHECK(Editor() == NULL);
	Draw();
	CHECK(g_Screen->OnCompileCommand(".rds edit") && Editor() != NULL && TextOf(Part(NAME_FIELD)) == "MY MAP");
	CHECK(g_World.messages.empty() && g_World.plugin->OnCompileCommand(".rds reload"));
	Wait(1500);
	g_World.messages.clear();
	CHECK(Written(mine) == kept && TextOf(Part(NAME_FIELD)) == "MY MAP" && TickOf("Coastline") == 2 && !IsWindowEnabled(Part(UNDO_BUTTON)));

	// Something else had the file when it was read. The maps in it are not lost with the next change.
	const HANDLE taken = CreateFileA(mine.c_str(), GENERIC_READ, 0, NULL, OPEN_EXISTING, 0, NULL);
	CHECK(taken != INVALID_HANDLE_VALUE && g_World.plugin->OnCompileCommand(".rds reload"));
	Wait(1500);
	CHECK(TextOf(Part(NAME_FIELD)) == "COAST ONLY");
	CloseHandle(taken);
	Tick("Coastline");
	CHECK(Written(mine) == kept);
	Wait(1500);
	g_World.messages.clear();
	Cell(9);
	Wait(250);
	CHECK(Written(mine) == kept && TextOf(Part(NAME_FIELD)) == "MY MAP" && TickOf("Coastline") == 2);

	// The file was changed by hand in the meantime. That is not written over.
	Sleep(20);
	const std::string added = "WITH:FIX:EXMOR:fix:OPEN:PLAIN\r\nWITH:FIX:GONE:fix:OPEN:PLAIN\r\n";
	std::ofstream(mine, std::ios::binary | std::ios::app) << added;
	Tick("Coastline");
	CHECK(Written(mine) == kept + added && TextOf(Part(NOTE_TEXT)).find("once more") != std::string::npos);
	Wait(1500);
	CHECK(TickOf("Coastline") == 2 && TickOf("EXMOR") == 2);
	// What is not in the sector file has a place of its own, to be taken off.
	CHECK(TickOf("Not found, or too far away") == 2 && Item("FIX:GONE:fix:OPEN:PLAIN") != NULL);
	Tick("FIX:GONE:fix:OPEN:PLAIN");
	CHECK(TickOf("Not found, or too far away") == -1 && !Has(mine, "GONE"));
	Tick("Coastline");
	CHECK(TickOf("Coastline") == 0 && Has(mine, "WITH:FIX:EXMOR:fix:OPEN:PLAIN\r\n"));

	// It cannot be written, which is said, and the change is there all the same.
	SetFileAttributesA(mine.c_str(), FILE_ATTRIBUTE_READONLY);
	Tick("Coastline");
	CHECK(TickOf("Coastline") == 2 && TextOf(Part(NOTE_TEXT)).find("Could not save ") == 0);
	SetFileAttributesA(mine.c_str(), FILE_ATTRIBUTE_NORMAL);

	// Back to how the maps came, and no file is left.
	Push(REMOVE_BUTTON);
	CHECK(TextOf(Part(NAME_FIELD)) == "DELEGATED AREAS" && !Has(mine, "MAP:10:") && Has(mine, "MAP:4:"));
	Cell(3);
	Wait(250);
	CHECK(TextOf(Part(NAME_FIELD)) == "STD 40 MILE PLUS" && IsWindowEnabled(Part(REMOVE_BUTTON)));
	Push(REMOVE_BUTTON);
	CHECK(TickOf("Main fixes") == 2 && picture() == usual);
	CHECK(GetFileAttributesA(mine.c_str()) == INVALID_FILE_ATTRIBUTES);
	CHECK(GetFocus() == Part(TICK_TREE) && g_World.messages.empty());
	Push(CLOSE_BUTTON);
	Wait(50);
	CHECK(Editor() == NULL);
	Cell(MAIN);
}

std::vector<DWORD> PixelsOf(const RECT& area)
{
	GdiFlush();
	std::vector<DWORD> pixels;
	for (LONG y = area.top; y < area.bottom; ++y)
	{
		const DWORD* const row = static_cast<const DWORD*>(g_Bits) + y * g_World.window.right;
		pixels.insert(pixels.end(), row + area.left, row + area.right);
	}
	return pixels;
}

// A display that EuroScope opens, with what is in the .asr now.
EuroScopePlugIn::CRadarScreen* Open(const char* type)
{
	g_Screen = g_World.plugin->OnRadarScreenCreated(type, false, true, true, true);
	CHECK(g_Screen != nullptr);
	g_Screen->OnAsrContentLoaded(!g_World.asr.empty());
	Draw();
	Wait(300);
	return g_Screen;
}

void Close(EuroScopePlugIn::CRadarScreen* screen)
{
	screen->OnAsrContentToBeClosed();
	g_Screen = nullptr;
}

// Other airports than Exeter. The profile is one of Yeovilton.
void TestAirports(const std::string& folder, const GeoPoint& head)
{
	const GeoPoint yeovilton = { 51.008269, -2.645494 }, southend = { 51.56889, 0.70056 }, teesside = { 54.51167, -1.41167 }, bournemouth = { 50.78, -1.8425 };
	const auto is = [](double lat, double lon, const GeoPoint& place) { return ESRDS1600::DistanceNm({ lat, lon }, place) < 0.5; };
	const auto middleIs = [&](const GeoPoint& place) { const GeoPoint middle = PlaceInMiddle(); return is(middle.lat, middle.lon, place); };
	// The view moves with the next picture.
	const auto goTo = [](const char* airport)
	{
		const bool known = g_Screen->OnCompileCommand((std::string(".rds airport ") + airport).c_str());
		Wait(400);
		return known;
	};
	const ESRDS1600::Settings exeter;
	ESRDS1600::Settings box;
	box.panel = ESRDS1600::PanelPlace::Box;
	box.insetPlace = ESRDS1600::InsetPlace::ModeS;

	// A new display is for the airport that the profile is named after, once the sector file is read.
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241020Z 25012KT 9999 FEW020 09/05 Q1009");
	g_Looks = box;
	EuroScopePlugIn::CRadarScreen* const first = Open("RDS1600 Radar");
	Wait(1200);
	CHECK(middleIs(yeovilton) && std::fabs(Range() - 20.0) < 0.1);
	CHECK(saved("ExeterAirport") == "EGDY" && saved("ExeterPanel") == "2" && saved("ExeterCompass") == "0" && saved("ExeterRange") == "20");
	CHECK(g_World.messages.empty());
	// The status has the QNH of Yeovilton and not that of Exeter.
	const RECT status = Panel().status;
	const LONG pitch = (status.bottom - status.top) * 2 / 15;
	const RECT pressure = { status.left, status.top + pitch * 4 + pitch / 3, status.right, status.top + pitch * 5 + pitch / 3 };
	const std::vector<DWORD> without = PixelsOf(pressure);
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241050Z 25012KT 9999 FEW020 09/05 Q1011");
	Draw();
	CHECK(PixelsOf(pressure) == without);
	g_World.plugin->OnNewMetarReceived("EGDY", "EGDY 241050Z 25012KT 9999 FEW020 09/05 Q1013");
	Draw();
	CHECK(PixelsOf(pressure) != without);
	Save(folder + "\\airport_egdy.bmp");

	// The menu opens and closes with a click on the status. Without it the map is there.
	const RECT menu = ESRDS1600::MakeLayout(RadarArea(), box, true).menu;
	Object hit;
	const std::size_t clicks = g_World.log.size();
	CHECK(!Hit(MiddleOf(menu), hit) && g_World.log.size() == clicks + 1);
	Click(MiddleOf(Panel().status));
	g_Menu = true;
	CHECK(Hit(MiddleOf(menu), hit) && hit.id == "panel");
	Save(folder + "\\airport_menu.bmp");
	Cell(RANGE_MINUS);
	CHECK(std::fabs(Range() - 30.0) < 0.15 && middleIs(yeovilton));
	Cell(ENG);
	Cell(6);
	// The codes from A to Z: EGDY, EGMC, EGNV and EGTE.
	Save(folder + "\\airport_choice.bmp");
	Cell(1);
	Wait(400);
	g_Menu = false;
	CHECK(middleIs(southend) && std::fabs(Range() - 20.0) < 0.1 && saved("ExeterAirport") == "EGMC");
	Click(MiddleOf(Panel().status));
	Click(MiddleOf(Panel().status));
	CHECK(middleIs(southend) && !Hit(MiddleOf(menu), hit));
	Save(folder + "\\airport_egmc.bmp");

	// By the command, which takes small letters too.
	g_Looks = exeter;
	g_Looks.panel = ESRDS1600::PanelPlace::Right;
	CHECK(goTo("egnv") && middleIs(teesside) && std::fabs(Range() - 40.0) < 0.15);
	CHECK(saved("ExeterAirport") == "EGNV" && saved("ExeterPanel") == "1" && saved("ExeterCompass") == "1");
	Save(folder + "\\airport_egnv.bmp");
	Cell(RANGE_MINUS);
	CHECK(std::fabs(Range() - 50.0) < 0.2);
	// Exeter has everything as it was.
	g_Looks = exeter;
	CHECK(goTo("EGTE") && Centred(head) && std::fabs(Range() - 40.0) < 0.15);
	CHECK(saved("ExeterAirport") == "EGTE" && saved("ExeterMap") == "4" && saved("ExeterPanel") == "0" && saved("ExeterInset") == "1");
	Save(folder + "\\airport_egte.bmp");
	// One without a file, and one that there is not.
	CHECK(goTo("EGHH") && middleIs(bournemouth) && g_World.messages.empty());
	Save(folder + "\\airport_eghh.bmp");
	CHECK(goTo("ZZZZ") && middleIs(bournemouth) && saved("ExeterAirport") == "EGHH");
	CHECK(g_World.messages.size() == 1 && g_World.messages[0].find("There is no airport ZZZZ") == 0);
	CHECK(goTo("Exeter") && g_World.messages.size() == 2 && saved("ExeterAirport") == "EGHH");
	g_World.messages.clear();

	// One that the user has made a file for, beside the plugin.
	const std::string own = folder + "\\ESRDS1600_EGHI.txt";
	std::ofstream(own, std::ios::binary) << "NAME:Solent\nRADAR:50.95:-1.35:60\nAIRFIELD:{ICAO}\nSET:Range:25\nLAYER:line\nCENTRELINE:{ICAO}:10:line\nMAP:1:ONE:line\n";
	CHECK(goTo("EGHI") && middleIs({ 50.95, -1.35 }) && std::fabs(Range() - 25.0) < 0.1);

	// The map editor has the maps of the airport, and a file for each.
	const std::string mine = folder + "\\ESRDS1600_EGDY_MyMaps.txt", exeters = folder + "\\ESRDS1600_MyMaps.txt";
	DeleteFileA(mine.c_str());
	g_Looks = box;
	CHECK(goTo("EGDY") && middleIs(yeovilton));
	CHECK(g_Screen->OnCompileCommand(".rds edit") && Editor() != NULL && TextOf(Editor()) == "Yeovilton Radar - Edit Maps");
	CHECK(TextOf(Part(NAME_FIELD)) == "YEOVILTON" && TickOf("Yeovilton layers") == 1 && TickOf("Minimum altitudes") == 2);
	SaveWindow(Editor(), folder + "\\airport_editor.bmp");
	const std::vector<DWORD> usual = PixelsOf(Panel().map);
	Tick("Minimum altitudes");
	Wait(100);
	CHECK(TickOf("Minimum altitudes") == 0 && Has(mine, "MAP:1:YEOVILTON:") && !Has(mine, "smaa,") && Has(mine, ",smaamore,") && PixelsOf(Panel().map) != usual);
	CHECK(GetFileAttributesA(exeters.c_str()) == INVALID_FILE_ATTRIBUTES);
	// It goes along with the display.
	g_Looks = exeter;
	CHECK(goTo("EGTE"));
	Wait(300);
	CHECK(TextOf(Editor()) == "Exeter Radar - Edit Maps" && TickOf("Exeter layers") == 1 && TextOf(Part(NAME_FIELD)) == "STD 40 MILE PLUS");
	g_Looks = box;
	CHECK(goTo("EGDY"));
	Wait(300);
	CHECK(TextOf(Editor()) == "Yeovilton Radar - Edit Maps" && TickOf("Minimum altitudes") == 0);
	Push(CLOSE_BUTTON);

	// A right click on the pressure display opens a menu for the QFE. Yeovilton comes with one.
	CHECK(g_Screen->OnCompileCommand(".rds pressure"));
	Draw();
	const auto readings = [&] { return PixelsOf(Find(7, "pressure")->area); };
	const auto openMenu = [&](const char* title)
	{
		g_World.menu.clear();
		g_World.elements.clear();
		Click(MiddleOf(Find(7, "pressure")->area));
		CHECK(g_World.menu.empty());
		Click(MiddleOf(Find(7, "pressure")->area), EuroScopePlugIn::BUTTON_RIGHT);
		CHECK(g_World.menu == title && g_World.elements.size() == 2 && !g_World.elements[0].disabled);
	};
	// It is not known whether EuroScope tells the plugin or the display, or both.
	int told = 1;
	const auto tell = [&](int function, const std::string& text)
	{
		if ((told & 1) != 0)
			g_World.plugin->OnFunctionCall(function, text.c_str(), {}, {});
		if ((told & 2) != 0)
			g_Screen->OnFunctionCall(function, text.c_str(), {}, {});
		Wait(400);
	};
	const auto enter = [&](const char* initial, const char* text)
	{
		const int entries = g_World.entries;
		tell(g_World.elements[0].function, g_World.elements[0].text);
		CHECK(g_World.entries == entries + 1 && g_World.entered == initial);
		tell(g_World.entry, text);
	};
	const std::vector<DWORD> original = readings();
	for (told = 1; told <= 3; ++told)
	{
		openMenu("QFE: QNH - 2");
		CHECK(g_World.elements[1].disabled && g_World.elements[1].text == "Back to QNH - 2");
		enter("2", "3");
		CHECK(Has(mine, "\r\nQFE:3\r\n") && Has(mine, "MAP:1:YEOVILTON:") && readings() != original);
		const std::vector<DWORD> three = readings();
		openMenu("QFE: QNH - 3");
		Save(folder + "\\airport_qfe.bmp");
		enter("3", "0");
		CHECK(Has(mine, "\r\nQFE:0\r\n") && !Has(mine, "QFE:3") && readings() != original && readings() != three);
		// One that makes no sense changes nothing, and nor does an empty one or one that nobody asked for.
		openMenu("QFE: QNH");
		CHECK(g_World.messages.empty());
		enter("0", "1010");
		CHECK(g_World.messages.size() == 1 && g_World.about == "QFE" && g_World.messages[0].find("\"1010\" is not a whole number from 0 to 200") != std::string::npos);
		g_World.messages.clear();
		openMenu("QFE: QNH");
		enter("0", " ");
		tell(g_World.entry, "9");
		tell(g_World.elements[0].function, "");
		tell(g_World.elements[1].function, "");
		CHECK(g_World.messages.empty() && Has(mine, "\r\nQFE:0\r\n"));
		openMenu("QFE: QNH");
		CHECK(!g_World.elements[1].disabled && g_World.elements[1].text == "Back to QNH - 2");
		tell(g_World.elements[1].function, g_World.elements[1].text);
		CHECK(!Has(mine, "QFE:") && Has(mine, "MAP:1:YEOVILTON:") && readings() == original);
	}
	told = 1;
	// The map editor keeps it, and it does not need a map that was changed.
	openMenu("QFE: QNH - 2");
	enter("2", "6");
	CHECK(g_Screen->OnCompileCommand(".rds edit") && TickOf("Minimum altitudes") == 0);
	Tick("Minimum altitudes");
	Wait(100);
	CHECK(TickOf("Minimum altitudes") == 2 && Has(mine, "\r\nQFE:6\r\n") && !Has(mine, "MAP:"));
	Push(CLOSE_BUTTON);
	// What was written by hand in the meantime is not lost.
	std::ofstream(mine, std::ios::binary) << "QFE:5\r\nNOMAP:3\r\n";
	openMenu("QFE: QNH - 6");
	enter("6", "4");
	CHECK(g_World.messages.size() == 1 && g_World.messages[0].find("was changed by something else") != std::string::npos && Has(mine, "QFE:5"));
	g_World.messages.clear();
	Wait(1500);
	openMenu("QFE: QNH - 5");
	enter("5", "4");
	CHECK(Has(mine, "\r\nQFE:4\r\n") && Has(mine, "NOMAP:3") && g_World.messages.empty());
	// Southend comes without.
	const std::string southends = folder + "\\ESRDS1600_EGMC_MyMaps.txt";
	CHECK(goTo("EGMC") && middleIs(southend));
	g_World.plugin->OnNewMetarReceived("EGMC", "EGMC 241050Z 25012KT 9999 FEW020 09/05 Q1013");
	Draw();
	const std::vector<DWORD> none = readings();
	openMenu("QFE: not set");
	CHECK(g_World.elements[1].disabled && g_World.elements[1].text == "Back to not set");
	enter("", "3");
	CHECK(Has(southends, "\r\nQFE:3\r\n") && Has(mine, "\r\nQFE:4\r\n") && readings() != none);
	openMenu("QFE: QNH - 3");
	CHECK(!g_World.elements[1].disabled && g_World.elements[1].text == "Back to not set");
	tell(g_World.elements[1].function, g_World.elements[1].text);
	CHECK(GetFileAttributesA(southends.c_str()) == INVALID_FILE_ATTRIBUTES && readings() == none);
	// Exeter has one of its own, in its own file.
	g_Looks = exeter;
	CHECK(goTo("EGTE"));
	openMenu("QFE: QNH - 3");
	CHECK(g_World.elements[1].disabled && g_World.elements[1].text == "Back to QNH - 3");
	const std::vector<DWORD> usualQfe = readings();
	enter("3", "4");
	CHECK(Has(exeters, "\r\nQFE:4\r\n") && readings() != usualQfe);
	openMenu("QFE: QNH - 4");
	enter("4", "3");
	CHECK(GetFileAttributesA(exeters.c_str()) == INVALID_FILE_ATTRIBUTES && readings() == usualQfe);
	CHECK(g_Screen->OnCompileCommand(".rds pressure"));
	g_Looks = box;
	CHECK(goTo("EGDY"));
	DeleteFileA(mine.c_str());

	// Another display for Exeter at the same time, of the type that has always been for it. A view that
	// was saved when there was no other airport says nothing of one.
	const std::map<std::string, std::string> kept = g_World.asr;
	g_World.asr = { { "ExeterRange", "60" }, { "ExeterMap", "2" }, { "ExeterInset", "1" } };
	g_World.stored = 0;
	g_Looks = exeter;
	const double scale = Panel().Radius() / 60.0;
	g_World.middleLat = head.lat;
	g_World.scale = scale;
	EuroScopePlugIn::CRadarScreen* const second = Open("Exeter Radar");
	Wait(300);
	CHECK(g_World.stored == 0 && g_World.scale == scale && g_World.asr.count("ExeterAirport") == 0);
	CHECK(second->OnCompileCommand(".rds range 45") && saved("ExeterRange") == "45" && g_World.asr.count("ExeterAirport") == 0);
	second->OnAsrContentToBeSaved();
	CHECK(saved("ExeterAirport") == "EGTE");
	Close(second);
	Close(first);

	// The saved display says what it is for, whatever the profile and the type.
	for (const char* type : { "RDS1600 Radar", "Exeter Radar" })
	{
		g_World.asr = kept;
		g_World.asr["ExeterAirport"] = "EGMC";
		g_World.asr["ExeterRange"] = "35";
		g_World.stored = 0;
		g_Looks = box;
		g_World.scale = Panel().Radius() / 35.0;
		EuroScopePlugIn::CRadarScreen* const again = Open(type);
		CHECK(again->OnCompileCommand(".rds edit") && TextOf(Editor()) == "Southend Radar - Edit Maps");
		CHECK(g_World.stored == 0 && g_World.asr["ExeterAirport"] == "EGMC");
		Close(again);
		CHECK(Editor() == NULL);
	}
	CHECK(g_World.messages.empty());
	DeleteFileA(own.c_str());
	DeleteFileA(mine.c_str());
}

// Unloading does not wait long and leaves nothing behind that could still run.
void Unload(HMODULE module)
{
	const auto exit = reinterpret_cast<void (*)()>(GetProcAddress(module, "EuroScopePlugInExit"));
	const ULONGLONG start = GetTickCount64();
	exit();
	CHECK(GetTickCount64() - start < 1000);
	CHECK(FreeLibrary(module));
	CHECK(GetModuleHandleA("ESRDS1600.dll") == NULL);
	Wait(500);
	CHECK(Editor() == NULL);
	WNDCLASSA kind;
	CHECK(!GetClassInfoA(module, "ESRDS1600MapEditor", &kind));
}

// Where the sector file comes from, and what the user is told of it.
void TestSector(const std::string& profile, const std::string& sector)
{
	const std::string from = "The maps are from ";
	const auto said = [&](const char* command)
	{
		g_World.messages.clear();
		CHECK(g_World.plugin->OnCompileCommand(command));
		Wait(1200);
		return g_World.messages.size() == 1 ? g_World.messages[0] : std::string();
	};
	CHECK(said(".rds reload") == from + sector);

	// The profile names a folder that is gone. The maps then come from the controller pack, where
	// there is one, and otherwise the user is told how to choose.
	std::ofstream(profile, std::ios::binary) << "Settings\tsector\tC:\\Users\\nobody\\Documents\\EuroScope\\UK\\Data\\Sector\\UK.sct\r\n";
	const std::string moved = said(".rds reload");
	std::printf("%s\n", moved.c_str());
	CHECK(moved.find("There is no C:\\Users\\nobody") == 0);
	CHECK(moved.find(from) != std::string::npos || moved.find(".rds sector") != std::string::npos);
	CHECK(said(".rds sector C:\\nowhere\\at all.sct") == "There is no C:\\nowhere\\at all.sct" && g_World.settings.empty());
	CHECK(said((".rds sector " + sector).c_str()) == from + sector && g_World.settings["SectorFile"] == sector);
	CHECK(said(".rds reload") == from + sector);
	CHECK(said(".rds sector auto") == moved && g_World.settings["SectorFile"].empty());
	CHECK(!g_World.plugin->OnCompileCommand(".rds sectors") && !g_World.plugin->OnCompileCommand(".rds range 20"));

	// Asked for twice at once, the second is not lost.
	g_World.messages.clear();
	CHECK(g_World.plugin->OnCompileCommand(".rds reload") && g_World.plugin->OnCompileCommand((".rds sector " + sector).c_str()));
	Wait(1500);
	CHECK(g_World.messages.size() == 1 && g_World.messages[0] == from + sector);
	CHECK(g_World.plugin->OnCompileCommand(".rds reload"));
	Draw();
}

// What GitHub answers, so that the tests need no internet and open no browser.
std::wstring g_Location;		// empty is a page that is not a redirection
bool g_Online = true;
std::string g_Requested, g_Opened;

HINTERNET WINAPI OpenRequest(HINTERNET connection, LPCWSTR verb, LPCWSTR path, LPCWSTR version, LPCWSTR referrer, LPCWSTR* types, DWORD flags)
{
	for (const std::wstring part : { std::wstring(verb), std::wstring(L" "), std::wstring(path) })
		for (const wchar_t character : part)
			g_Requested += static_cast<char>(character);
	g_Requested += (flags & WINHTTP_FLAG_SECURE) != 0 ? " secure;" : ";";
	return WinHttpOpenRequest(connection, verb, path, version, referrer, types, flags);
}
BOOL WINAPI SendTheRequest(HINTERNET, LPCWSTR, DWORD, LPVOID, DWORD, DWORD, DWORD_PTR) { return g_Online; }
BOOL WINAPI ReceiveTheResponse(HINTERNET, LPVOID) { return TRUE; }
BOOL WINAPI QueryTheHeaders(HINTERNET, DWORD, LPCWSTR, LPVOID buffer, LPDWORD size, LPDWORD)
{
	if (g_Location.empty() || *size < (g_Location.size() + 1) * sizeof(wchar_t))
		return FALSE;
	std::memcpy(buffer, g_Location.c_str(), (g_Location.size() + 1) * sizeof(wchar_t));
	return TRUE;
}
HINSTANCE WINAPI OpenPage(HWND, LPCSTR, LPCSTR page, LPCSTR, LPCSTR, INT)
{
	g_Opened += page;
	return reinterpret_cast<HINSTANCE>(33);
}

const std::wstring TAG = L"https://github.com/compunutter/ESRDS1600/releases/tag/v";
const char* const REQUEST = "HEAD /compunutter/ESRDS1600/releases/latest secure;";

// Three seconds of EuroScope, with time for the answer.
void RunTimer()
{
	for (int i = 0; i < 3; ++i)
	{
		g_World.plugin->OnTimer(i);
		Wait(150);
	}
}

// Starts that say nothing: with the look turned off, with the latest version, and without an answer.
void TestQuietStarts(HMODULE module)
{
	CHECK(Replace(module, "WinHttpOpenRequest", reinterpret_cast<void*>(&OpenRequest)) && Replace(module, "WinHttpSendRequest", reinterpret_cast<void*>(&SendTheRequest)));
	CHECK(Replace(module, "WinHttpReceiveResponse", reinterpret_cast<void*>(&ReceiveTheResponse)) && Replace(module, "WinHttpQueryHeaders", reinterpret_cast<void*>(&QueryTheHeaders)));
	CHECK(Replace(module, "ShellExecuteA", reinterpret_cast<void*>(&OpenPage)));
	const std::string have = ESRDS1600::VERSION;
	struct Start { const char* setting; std::wstring location; const char* requested; };
	for (const Start& start : { Start{ "off", TAG + L"99.0.0", "" }, Start{ "", TAG + std::wstring(have.begin(), have.end()), REQUEST }, Start{ "", L"", REQUEST } })
	{
		g_World.settings["Updates"] = start.setting;
		g_Location = start.location;
		g_Requested.clear();
		reinterpret_cast<void (*)(EuroScopePlugIn::CPlugIn**)>(GetProcAddress(module, "EuroScopePlugInInit"))(&g_World.plugin);
		RunTimer();
		CHECK(g_Requested == start.requested && g_World.messages.empty() && g_Opened.empty());
		reinterpret_cast<void (*)()>(GetProcAddress(module, "EuroScopePlugInExit"))();
	}
	g_World.settings.clear();
}

// The look for a new version when there is one, and when it is asked for.
void TestUpdates(HMODULE module)
{
	using ESRDS1600::RELEASES;
	const std::string have = g_World.version;
	CHECK(have == ESRDS1600::VERSION);
	// The file has to say the same, or everyone is told of a new version that they have.
	char path[MAX_PATH] = "";
	GetModuleFileNameA(module, path, MAX_PATH);
	std::vector<char> data(GetFileVersionInfoSizeA(path, NULL));
	VS_FIXEDFILEINFO* file = NULL;
	UINT size = 0;
	CHECK(!data.empty() && GetFileVersionInfoA(path, 0, static_cast<DWORD>(data.size()), data.data()) && VerQueryValueA(data.data(), "\\", reinterpret_cast<void**>(&file), &size));
	if (file != NULL)
		CHECK(have == std::to_string(HIWORD(file->dwFileVersionMS)) + "." + std::to_string(LOWORD(file->dwFileVersionMS)) + "." + std::to_string(HIWORD(file->dwFileVersionLS)));

	// Everything that is said from now on, after a moment for the answer.
	const auto said = [](const char* command)
	{
		g_World.messages.clear();
		g_World.about.clear();
		g_Requested.clear();
		g_Opened.clear();
		if (command != nullptr)
			CHECK(g_World.plugin->OnCompileCommand(command));
		RunTimer();
		std::string all;
		for (const std::string& message : g_World.messages)
			all += message + "|";
		return all;
	};
	const std::map<std::string, std::string> settings = g_World.settings;

	// EuroScope has started, and there is a newer one. That is said once, and the browser stays closed.
	g_Location = TAG + L"99.0.0";
	CHECK(said(nullptr) == "ESRDS1600 99.0.0 is available. You have " + have + ". Type .rds update to open its page: " + RELEASES + "|");
	CHECK(g_Requested == REQUEST && g_Opened.empty() && g_World.about == "Updates");
	CHECK(said(nullptr).empty() && g_Requested.empty());

	// Asked for, there is always an answer. Twice at once is one request.
	CHECK(said(".rds update") == "ESRDS1600 99.0.0 is available. You have " + have + ". Its page opens in your browser: " + RELEASES + "|");
	CHECK(g_Requested == REQUEST && g_Opened == RELEASES);
	CHECK(g_World.plugin->OnCompileCommand(".rds update") && !said(".RDS UPDATE ").empty() && g_World.messages.size() == 1 && g_Opened == RELEASES);
	for (const std::wstring& version : { std::wstring(have.begin(), have.end()), std::wstring(L"0.0.1") })
	{
		g_Location = TAG + version;
		CHECK(said(".rds update") == "ESRDS1600 " + have + " is the latest version.|" && g_Opened.empty());
	}
	// No page, as while the repository is private, another page, and no internet.
	const std::string silent = "GitHub did not say which version is the latest. You have " + have + "|";
	g_Location.clear();
	CHECK(said(".rds update") == silent && g_Opened.empty());
	g_Location = L"https://github.com/login";
	CHECK(said(".rds update") == silent && g_Opened.empty());
	g_Location = TAG + L"99.0.0";
	g_Online = false;
	CHECK(said(".rds update") == silent && g_Opened.empty());
	g_Online = true;

	CHECK(g_World.settings == settings);
	CHECK(said(".rds update off") == "ESRDS1600 no longer looks for a new version. To do it by hand, type .rds update|" && g_World.settings["Updates"] == "off" && g_Requested.empty());
	CHECK(said(".rds update ON") == "ESRDS1600 looks for a new version when EuroScope starts.|" && g_World.settings["Updates"].empty() && g_Requested.empty());
	// The display gets every command first, and leaves these to the plugin.
	for (const char* command : { ".rds update", ".rds update on", ".rds update off" })
		CHECK(!g_Screen->OnCompileCommand(command));
	CHECK(!g_World.plugin->OnCompileCommand(".rds updates") && !g_World.plugin->OnCompileCommand(".rds update now"));
	g_World.settings = settings;
	g_World.messages.clear();
}

// The parts can be run at the same time, each with a folder of its own.
extern "C" __declspec(dllexport) int Run(int count, char** arguments)
{
	if (count < 4)
		return std::puts("run <ESRDS1600.dll> <sector file> <folder for pictures> [display|more|maps|airports|updates]"), 2;
	const std::string folder = arguments[3], part = count > 4 ? arguments[4] : "";

	// A profile that names the sector file, for the plugin to find.
	const std::string profile = folder + (part == "airports" ? "\\EGDY_RDS1600.prf" : "\\adapter_test.prf");
	std::ofstream(profile, std::ios::binary) << "Settings\tsector\t" << arguments[2] << "\r\n";
	SetEnvironmentVariableA("ESRDS1600_PROFILE", profile.c_str());

	const HDC screen = GetDC(NULL);
	BITMAPINFO info = {};
	info.bmiHeader = { sizeof info.bmiHeader, g_World.window.right, -g_World.window.bottom, 1, 32 };
	g_Context = CreateCompatibleDC(screen);
	SelectObject(g_Context, CreateDIBSection(g_Context, &info, DIB_RGB_COLORS, &g_Bits, NULL, 0));
	ReleaseDC(NULL, screen);

	Add("EXS4PB", "0402", 78, 9, 256, 210, 3600, -900, true);
	Add("BEE52F", "0411", 180, 14, 10, 250, 6500, -1400, true);
	Add("GBNVD", "7000", 300, 16, 140, 95, 1900, 0, false);
	Add("VIR26C", "4446", 311, 30, 75, 441, 31500, 1200, true);
	Add("PARKED", "0403", 0, 0.1, 0, 0, 100, 0, true);
	Add("FARAWAY", "2000", 20, 330, 0, 400, 30000, 0, true);
	Add("GLIDER", "", 330, 12, 90, 60, 3000, 0, false);
	g_World.aircraft[1].state = EuroScopePlugIn::FLIGHT_PLAN_STATE_TRANSFER_TO_ME_INITIATED;

	// A copy, as the map editor writes beside the plugin.
	const std::string copy = folder + "\\ESRDS1600.dll", mine = folder + "\\ESRDS1600_MyMaps.txt";
	DeleteFileA(mine.c_str());
	CHECK(CopyFileA(arguments[1], copy.c_str(), FALSE));
	// Files from when the plugin was called ESExeter: one alone, and one that is there with the new name too.
	const std::string oldFile = folder + "\\ESExeter_EGPC_MyMaps.txt", newFile = folder + "\\ESRDS1600_EGPC_MyMaps.txt";
	const std::string oldBoth = folder + "\\ESExeter_EGPD.txt", newBoth = folder + "\\ESRDS1600_EGPD.txt";
	DeleteFileA(newFile.c_str());
	std::ofstream(oldFile, std::ios::binary) << "moved";
	std::ofstream(oldBoth, std::ios::binary) << "old";
	std::ofstream(newBoth, std::ios::binary) << "new";
	const HMODULE module = LoadLibraryA(copy.c_str());
	CHECK(module != NULL);
	if (module == NULL)
		return std::printf("Error %lu\n", GetLastError()), 1;
	CHECK(Replace(module, "GetCursorPos", reinterpret_cast<void*>(&MousePosition)) && Replace(module, "WindowFromPoint", reinterpret_cast<void*>(&MouseWindow)));
	g_MouseWindow = CreateWindowExA(0, "STATIC", "", WS_POPUP, 0, 0, g_World.window.right, g_World.window.bottom, NULL, NULL, NULL, NULL);
	typedef void (*Init)(EuroScopePlugIn::CPlugIn**);
	const Init init = reinterpret_cast<Init>(GetProcAddress(module, "EuroScopePlugInInit"));
	CHECK(init != NULL && GetProcAddress(module, "EuroScopePlugInExit") != NULL);
	if (part.empty() || part == "updates")
		TestQuietStarts(module);
	init(&g_World.plugin);
	CHECK(g_World.plugin != nullptr);
	CHECK(Has(newFile, "moved") && GetFileAttributesA(oldFile.c_str()) == INVALID_FILE_ATTRIBUTES);
	CHECK(Has(newBoth, "new") && Has(oldBoth, "old"));
	for (const std::string& file : { oldFile, newFile, oldBoth, newBoth })
		DeleteFileA(file.c_str());
	const std::vector<bool> flags = { false, true, true, true };
	CHECK(g_World.displays.size() == 2 && g_World.displays["Exeter Radar"] == flags && g_World.displays["RDS1600 Radar"] == flags);
	CHECK(g_World.plugin->OnRadarScreenCreated("Something else", true, true, true, true) == NULL);

	const GeoPoint head = { 50.730280, -3.417222 };
	const auto finish = [&]
	{
		Unload(module);
		for (const std::string& file : { profile, mine, copy })
			DeleteFileA(file.c_str());
		std::printf("%d checks, %d failed\n", g_Checked, g_Failed);
		return g_Failed == 0 ? 0 : 1;
	};
	if (part == "airports")
	{
		TestAirports(folder, head);
		return finish();
	}

	// A new display comes up on Exeter at 40 miles, whatever EuroScope showed.
	g_Screen = g_World.plugin->OnRadarScreenCreated("Exeter Radar", false, true, true, true);
	CHECK(g_Screen != nullptr);
	g_Screen->OnAsrContentLoaded(false);
	const int toolbar = g_World.toolbar;
	const double scale = g_World.scale;
	g_World.toolbar = 0;
	Draw();
	Wait(500);
	CHECK(g_World.objects.empty() && g_World.scale == scale);
	g_World.toolbar = toolbar;
	Draw();
	Wait(1000);
	CHECK(std::fabs(Range() - 40.0) < 0.15);
	CHECK(Centred(head));
	g_World.plugin->OnNewMetarReceived("EGHH", "EGHH 241020Z 25012KT 9999 09/05 Q0999");
	g_World.plugin->OnNewMetarReceived("EGTE", "EGTE 241020Z 25012KT 9999 FEW020 09/05 Q1009");
	Draw();
	Save(folder + "\\adapter_new.bmp");

	// What can be clicked: the panel and the moving aircraft in reach, not the whole map.
	CHECK(Find(1, "panel") != nullptr && Find(2, "map") == nullptr);
	CHECK(Find(3, "EXS4PB") != nullptr && Find(4, "EXS4PB") != nullptr && Find(4, "EXS4PB")->moveable);
	CHECK(Find(3, "PARKED") == nullptr && Find(3, "FARAWAY") == nullptr && Find(3, "GLIDER") == nullptr);

	if (part.empty() || part == "display")
		TestDisplay(folder, head);
	if (part.empty() || part == "more")
	{
		TestChat();
		TestMore(folder, head);
	}
	if (part.empty() || part == "maps")
		TestEditor(module, folder, mine);

	// Nothing was said while the profile named a sector file that is there.
	CHECK(g_World.messages.empty());
	if (part.empty() || part == "updates")
		TestUpdates(module);
	if (part.empty() || part == "display")
		TestSector(profile, arguments[2]);
	// The map editor goes with the display that it is for, also with a name that is not finished.
	CHECK(g_Screen->OnCompileCommand(".rds edit") && Editor() != NULL);
	SetFocus(Part(NAME_FIELD));
	SetWindowTextA(Part(NAME_FIELD), "LAST");
	g_Screen->OnAsrContentToBeClosed();
	g_Screen = nullptr;
	CHECK(Editor() == NULL && Has(mine, "MAP:4:LAST:"));
	// And with the plugin.
	EuroScopePlugIn::CRadarScreen* const last = g_World.plugin->OnRadarScreenCreated("Exeter Radar", false, true, true, true);
	g_Screen = last;
	last->OnAsrContentLoaded(false);
	Draw();
	CHECK(last->OnCompileCommand(".rds edit") && Editor() != NULL);
	g_Screen = nullptr;

	return finish();
}
