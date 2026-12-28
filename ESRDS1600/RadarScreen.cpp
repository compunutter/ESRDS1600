#include "RadarScreen.hpp"

#include "Paths.hpp"
#include "Plugin.hpp"
#include "TextLines.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <iterator>

using namespace ESRDS1600;

namespace
{

// Kinds of screen objects. What was clicked is worked out from the place alone, so that it
// does not matter which one EuroScope takes when they overlap.
const int PANEL_OBJECT = 1, MAP_OBJECT = 2, PLOT_OBJECT = 3, LABEL_OBJECT = 4, WINDOW_OBJECT = 5, TITLE_OBJECT = 6,
	INSTRUMENT_OBJECT = 7;

const double REACH_PIXELS = 12.0;		// from the pointer to an aircraft
const ULONGLONG SHOWING_MS = 2500;		// EuroScope draws the display it shows about every second
const ULONGLONG DOUBLE_MS = 500;		// longest between a double click and letting go of the button
const char* const PREFIX = "Exeter";	// of the names in the .asr, whatever the airport
const char* const AIRPORT = "ExeterAirport";

} // namespace

CExeterScreen::CExeterScreen(CESRDS1600Plugin& plugin, const std::string& airport, bool exeter)
	: m_Plugin(plugin), m_Airport(airport), m_StoredAirport(exeter ? FIRST_AIRPORT : ""), m_Maps(plugin.Maps(airport))
{
	m_Console.SetMaps(m_Maps.get());
	m_Console.settings = m_Console.Usual();
	m_Console.SetAirports(plugin.Airports());
}

CExeterScreen::~CExeterScreen()
{
	m_Plugin.Forget(this);
}

// ---- the .asr -------------------------------------------------------------------------------

void CExeterScreen::OnAsrContentLoaded(bool)
{
	m_NewDisplay = true;
	const char* const airport = GetDataFromAsr(AIRPORT);
	if (airport != NULL && IsAirportCode(airport))
	{
		m_Airport = m_StoredAirport = airport;
		m_Maps = m_Plugin.Maps(m_Airport);
		m_Console.SetMaps(m_Maps.get());
		m_Console.settings = m_Console.Usual();
	}
	for (const std::string& name : Settings::Names())
	{
		const char* const value = GetDataFromAsr((PREFIX + name).c_str());
		if (value == NULL)
			continue;
		m_NewDisplay = false;
		m_Console.settings.Load(name, value);
	}
	if (!m_NewDisplay)
		m_Stored = m_Console.settings.Save();
}

// EuroScope 3.2 asks the user which changes to save without calling OnAsrContentToBeSaved before.
// It has to know of a change when that is made.
void CExeterScreen::StoreSettings(bool all)
{
	std::vector<std::pair<std::string, std::string>> values = m_Console.settings.Save();
	for (std::size_t i = 0; i < values.size(); ++i)
		if (all || i >= m_Stored.size() || values[i] != m_Stored[i])
			SaveDataToAsr((PREFIX + values[i].first).c_str(), ("Exeter Radar " + values[i].first).c_str(), values[i].second.c_str());
	m_Stored = std::move(values);
	// A display that says nothing of it was saved when there was only Exeter.
	if (all || m_Airport != m_StoredAirport)
		SaveDataToAsr(AIRPORT, "Exeter Radar airport", m_Airport.c_str());
	m_StoredAirport = m_Airport;
}

void CExeterScreen::OnAsrContentToBeSaved(void)
{
	StoreSettings(true);
}

void CExeterScreen::OnAsrContentToBeClosed(void)
{
	delete this;
}

// ---- drawing --------------------------------------------------------------------------------

Layout CExeterScreen::CurrentLayout()
{
	RECT area = GetRadarArea();
	const RECT toolbar = GetToolbarArea(), chat = GetChatArea();
	if (toolbar.bottom > area.top && toolbar.bottom < area.bottom / 2)
		area.top = toolbar.bottom;
	LONG bottom = area.bottom;
	if (chat.top > (area.top + area.bottom) / 2 && chat.top <= area.bottom)
	{
		bottom = chat.top;
		area.bottom = std::max(area.bottom, chat.bottom);
	}
	return MakeLayoutAbove(bottom, area, m_Console.settings, m_Console.menuOpen);
}

View CExeterScreen::CurrentView()
{
	const GeoPoint middle = m_Maps->radar;
	const GeoPoint places[3] = { middle, { middle.lat + 2.0, middle.lon }, { middle.lat, middle.lon + 3.0 } };
	Point screen[3];
	for (int i = 0; i < 3; ++i)
	{
		EuroScopePlugIn::CPosition position;
		position.m_Latitude = places[i].lat;
		position.m_Longitude = places[i].lon;
		const POINT point = ConvertCoordFromPositionToPixel(position);
		screen[i] = { static_cast<double>(point.x), static_cast<double>(point.y) };
	}
	return View(places, screen);
}

void CExeterScreen::TakeMaps()
{
	const std::shared_ptr<const MapSet> maps = m_Plugin.Maps(m_Airport);
	if (m_Maps == maps)
		return;
	m_Maps = maps;
	m_Console.SetMaps(m_Maps.get());
}

void CExeterScreen::SetAirport(const std::string& airport)
{
	if (airport == m_Airport)
		return;
	m_Airport = airport;
	TakeMaps();
	m_Console.StartAgain();
	m_NewDisplay = true;
	m_Zoomed = false;
	m_LastSelection.clear();
	RequestRefresh();
}

void CExeterScreen::ShowMap(int number)
{
	TakeMaps();
	if (m_Maps->Find(number) != nullptr)
		m_Console.settings.map = number;
	RequestRefresh();
}

void CExeterScreen::OnRefresh(HDC hDC, int Phase)
{
	if (Phase != EuroScopePlugIn::REFRESH_PHASE_BEFORE_TAGS)
		return;
	m_LastRefresh = GetTickCount64();
	TakeMaps();
	m_Console.SetArrivals(m_Plugin.Arrivals(m_Airport));
	const Layout layout = m_Layout;
	const View view = m_View;
	m_Layout = CurrentLayout();
	m_View = CurrentView();
	// The first time EuroScope draws, it has not made room for the view yet.
	m_Drawn = WidthOf(m_Layout.area) >= 100 && HeightOf(m_Layout.area) >= 100 && m_View.IsValid();
	if (!m_Drawn)
		return;

	// The wheel and the keys of EuroScope change the range as well.
	const double range = MeasureRange(m_View, m_Layout);
	if (!m_NewDisplay && std::fabs(range - m_Console.settings.range) > 0.1)
	{
		m_Console.settings.range = std::round(range * 10.0) / 10.0;
		FollowZoom(layout, view);
	}

	const Traffic& traffic = m_Plugin.CurrentTraffic(m_Airport);
	const Status status = m_Plugin.CurrentStatus(m_Airport);
	SYSTEMTIME time;
	GetSystemTime(&time);
	char clock[16];
	std::snprintf(clock, sizeof clock, "%02d:%02d", time.wHour, time.wMinute);
	m_Console.SetClock(clock);
	m_Console.SetAlerts(FindAlerts(m_Console.settings, status, m_Maps.get(), traffic));
	m_Console.Forget(traffic);
	// Aircraft move under a mouse that does not.
	m_Under = m_HasPointer ? AircraftAt(m_Pointer) : std::string();
	Frame frame;
	frame.maps = m_Maps.get();
	frame.console = &m_Console;
	frame.window = &m_Window;
	frame.traffic = &traffic;
	frame.status = status;
	frame.layout = m_Layout;
	frame.view = m_View;
	frame.time = time;
	frame.blink = frame.time.wSecond % 2 == 0;
	frame.hasPointer = m_HasPointer && !m_Layout.IsOnPanel(m_Pointer) && !IsCovered(m_Pointer);
	frame.pointer = m_Pointer;
	frame.under = m_Under;
	std::copy(m_Stack.begin(), m_Stack.end(), frame.stack);
	frame.onMenu = m_HasPointer && OnButtons(m_Pointer) && !IsCovered(m_Pointer);
	if (m_Console.settings.df)
		frame.transmitting = m_Plugin.Transmitting();
	m_Painter.Paint(hDC, frame);
	RegisterObjects();
}

// Only what can be clicked is registered. An object over the whole map would take the mouse
// away from EuroScope's own panning, so there is one only while a place has to be marked.
void CExeterScreen::RegisterObjects()
{
	std::vector<RECT> covers;		// what lies over the map and the panel
	if (m_Window.open)
	{
		const SettingsWindow::Place window = m_Window.PlaceOn(m_Layout.screen);
		const RECT below = { window.whole.left, window.title.bottom, window.whole.right, window.whole.bottom };
		AddScreenObject(TITLE_OBJECT, "settings title", window.title, true, "");
		AddScreenObject(WINDOW_OBJECT, "settings", below, false, "");
		covers.push_back(window.whole);
	}
	const auto isUnder = [&](const RECT& area)
	{
		RECT common;
		return std::any_of(covers.begin(), covers.end(), [&](const RECT& cover) { return IntersectRect(&common, &area, &cover) != 0; });
	};
	for (auto instrument = m_Stack.rbegin(); instrument != m_Stack.rend(); ++instrument)
	{
		const InstrumentSettings& own = INSTRUMENTS[static_cast<int>(*instrument)];
		if (!(m_Console.settings.*own.shown))
			continue;
		// It cannot be dragged while a part of it is under something. A click brings it to the top.
		const RECT place = PlaceOf(*instrument, m_Layout.screen, m_Console.settings);
		if (isUnder(place))
			RegisterAround(INSTRUMENT_OBJECT, own.name, place, covers);
		else
			AddScreenObject(INSTRUMENT_OBJECT, own.name, place, true, "");
		covers.push_back(place);
	}
	if (m_Console.Mode() != Pointer::Select)
	{
		RegisterAround(MAP_OBJECT, "map", m_Layout.area, covers);
		return;
	}
	for (const Hit& hit : m_Painter.Hits())
	{
		if (hit.inset || isUnder(hit.area))
			continue;		// inside the panel, which is an object already, or out of sight
		if (hit.part == Hit::Part::Plot)
			AddScreenObject(PLOT_OBJECT, hit.callsign.c_str(), hit.area, false, "");
		else if (hit.part == Hit::Part::Label)
			AddScreenObject(LABEL_OBJECT, hit.callsign.c_str(), hit.area, true, "");
	}
	for (const RECT& piece : m_Layout.Pieces())
		RegisterAround(PANEL_OBJECT, "panel", piece, covers);
}

// An area without the holes, each of which cuts what it touches into up to four pieces. What lies
// on top can then always be dragged, whichever of two objects EuroScope would take.
void CExeterScreen::RegisterAround(int type, const char* id, const RECT& area, const std::vector<RECT>& holes)
{
	std::vector<RECT> pieces = { area };
	for (const RECT& hole : holes)
	{
		std::vector<RECT> left;
		for (const RECT& piece : pieces)
		{
			RECT cut;
			if (!IntersectRect(&cut, &piece, &hole))
			{
				left.push_back(piece);
				continue;
			}
			for (const RECT& part : { RECT{ piece.left, piece.top, piece.right, cut.top }, RECT{ piece.left, cut.bottom, piece.right, piece.bottom },
				RECT{ piece.left, cut.top, cut.left, cut.bottom }, RECT{ cut.right, cut.top, piece.right, cut.bottom } })
				if (WidthOf(part) > 0 && HeightOf(part) > 0)
					left.push_back(part);
		}
		pieces = std::move(left);
	}
	for (const RECT& piece : pieces)
		AddScreenObject(type, id, piece, false, "");
}

// ---- several times a second -----------------------------------------------------------------

bool CExeterScreen::IsShowing() const
{
	return m_LastRefresh != 0 && GetTickCount64() - m_LastRefresh < SHOWING_MS;
}

void CExeterScreen::OnTick()
{
	if (!IsShowing() || !m_Drawn)
	{
		m_Cursor.Release();
		return;
	}
	// Where the radar is may be in the sector file, which takes a moment.
	if (m_NewDisplay && m_Maps->located)
	{
		m_NewDisplay = false;
		MoveView(m_Maps->radar, m_Console.settings.range);
	}
	if (m_Zoomed)
		MoveView(m_Centre, m_Console.settings.range);
	FollowSelection();
	FollowPointer();
	StoreSettings(false);
	// For the clock and for what blinks.
	if (GetTickCount64() - m_LastRefresh >= 900)
		RequestRefresh();
}

// EuroScope tells about the mouse only over screen objects, so it is looked up.
void CExeterScreen::FollowPointer()
{
	POINT point = {};
	bool inside = false;
	if (GetCursorPos(&point))
	{
		const HWND window = WindowFromPoint(point);
		RECT client = {};
		// The window of the radar view is the one that the display fits in, which the lists and
		// dialogs of EuroScope are too small for.
		if (window != NULL && GetWindowThreadProcessId(window, NULL) == GetCurrentThreadId() && GetClientRect(window, &client)
			&& ScreenToClient(window, &point) && client.right >= m_Layout.screen.right && client.bottom >= m_Layout.screen.bottom)
		{
			inside = PtInRect(&m_Layout.area, point) != 0;
			// As large beside the labels as in the photograph.
			if (m_Console.settings.cross)
				m_Cursor.Show(window, m_Layout.area, std::clamp(m_Layout.textHeight / 46, 19, 47), m_Maps->ColorOf("cursor"));
		}
	}
	if (!m_Console.settings.cross)
		m_Cursor.Release();
	if (inside == m_HasPointer && (!inside || (point.x == m_Pointer.x && point.y == m_Pointer.y)))
		return;
	m_HasPointer = inside;
	m_Pointer = point;
	RequestRefresh();
}

// An aircraft selected elsewhere in EuroScope is selected here as well.
void CExeterScreen::FollowSelection()
{
	const EuroScopePlugIn::CRadarTarget target = m_Plugin.RadarTargetSelectASEL();
	const std::string callsign = target.IsValid() && target.GetCallsign() != NULL ? target.GetCallsign() : "";
	if (callsign == m_LastSelection)
		return;
	m_LastSelection = callsign;
	if (FindTarget(m_Plugin.CurrentTraffic(m_Airport), callsign) != nullptr)
		m_Console.Follow(callsign);
}

// ---- the mouse ------------------------------------------------------------------------------

std::string CExeterScreen::AircraftAt(POINT point) const
{
	const bool inset = PtInRect(&m_Layout.inset, point) != 0;
	if (OnPanel(point) || IsCovered(point))
		return std::string();
	const View view = inset ? InsetView(m_Console.settings, *m_Maps, m_Layout.inset) : m_View;
	const std::string nearest = TargetAt(m_Plugin.CurrentTraffic(m_Airport), m_Console.settings, view, point, REACH_PIXELS);
	if (!nearest.empty())
		return nearest;
	const std::vector<Hit>& hits = m_Painter.Hits();
	for (auto hit = hits.rbegin(); hit != hits.rend(); ++hit)
		if (hit->inset == inset && PtInRect(&hit->area, point))
			return hit->callsign;
	return std::string();
}

bool CExeterScreen::OnPanel(POINT point) const
{
	return m_Layout.IsOnPanel(point) && (!PtInRect(&m_Layout.inset, point) || IsPage(m_Console.settings.insetPlace));
}

// The menu, the keypad, the flags and the filter page, and the box that opens the menu.
bool CExeterScreen::OnButtons(POINT point) const
{
	return PtInRect(&m_Layout.menu, point) || (m_Layout.box && PtInRect(&m_Layout.panel, point)) || (PtInRect(&m_Layout.inset, point) && OnPanel(point)) || std::any_of(std::begin(m_Layout.flags), std::end(m_Layout.flags),
		[&](const RECT& flag) { return PtInRect(&flag, point) != 0; });
}

bool CExeterScreen::IsInstrument(POINT point, Instrument& instrument) const
{
	const auto found = std::find_if(m_Stack.rbegin(), m_Stack.rend(), [&](Instrument one)
	{
		const RECT place = PlaceOf(one, m_Layout.screen, m_Console.settings);
		return m_Console.settings.*INSTRUMENTS[static_cast<int>(one)].shown && PtInRect(&place, point);
	});
	if (found == m_Stack.rend())
		return false;
	instrument = *found;
	return true;
}

// To the top of the others.
void CExeterScreen::Raise(Instrument instrument)
{
	const auto place = std::find(m_Stack.begin(), m_Stack.end(), instrument);
	std::rotate(place, place + 1, m_Stack.end());
}

// By something that lies over the map and the panel.
bool CExeterScreen::IsCovered(POINT point) const
{
	Instrument instrument;
	return m_Window.Covers(m_Layout.screen, point) || IsInstrument(point, instrument);
}

// Of a menu that the plugin opened.
void CExeterScreen::OnFunctionCall(int FunctionId, const char* sItemString, POINT Pt, RECT Area)
{
	m_Plugin.OnFunctionCall(FunctionId, sItemString, Pt, Area);
}

void CExeterScreen::OnClickScreenObject(int, const char*, POINT Pt, RECT, int Button)
{
	const bool counted = m_DoubleTime != 0 && GetTickCount64() - m_DoubleTime < DOUBLE_MS;
	m_DoubleTime = 0;
	m_ClickMessage = GetMessageTime();
	if (!counted)
		Press(Pt, Button);
}

// Of two quick presses on a button, Windows calls the second a double click. EuroScope may tell
// of it as that, as a click when the mouse button comes up, or as both. It counts once.
void CExeterScreen::OnDoubleClickScreenObject(int, const char*, POINT Pt, RECT, int Button)
{
	if ((!OnPanel(Pt) && !m_Window.Covers(m_Layout.screen, Pt)) || GetMessageTime() == m_ClickMessage)
		return;
	m_DoubleTime = GetTickCount64();
	m_DoubleMessage = GetMessageTime();
	Press(Pt, Button);
}

void CExeterScreen::OnButtonDownScreenObject(int, const char*, POINT, RECT, int)
{
	if (GetMessageTime() != m_DoubleMessage)
		m_DoubleTime = 0;
}

void CExeterScreen::Press(POINT point, int button)
{
	Instrument instrument;
	if (m_Window.Covers(m_Layout.screen, point))
		ClickWindow(point, button);
	else if (IsInstrument(point, instrument))
	{
		Raise(instrument);
		if (instrument == Instrument::Pressure && button == EuroScopePlugIn::BUTTON_RIGHT)
			m_Plugin.OpenQfeMenu(m_Airport, point);
	}
	else if (OnPanel(point))
		ClickPanel(point, button);
	else
		ClickMap(point, button);
	CarryOut(point);
	RequestRefresh();
}

void CExeterScreen::ClickWindow(POINT point, int button)
{
	if (button != EuroScopePlugIn::BUTTON_LEFT)
		return;
	const RECT map = m_Layout.map;
	const POINT middle = m_Layout.Centre();
	const GeoPoint centre = m_View.ToPlace({ static_cast<double>(middle.x), static_cast<double>(middle.y) });
	m_Window.Click(m_Layout.screen, point, m_Console.settings, m_Console.Usual());
	// Where the map has another size now, it still shows the same.
	const RECT now = CurrentLayout().map;
	if (!EqualRect(&map, &now))
		MoveView(centre, m_Console.settings.range);
}

void CExeterScreen::ClickPanel(POINT point, int button)
{
	if (button != EuroScopePlugIn::BUTTON_LEFT)
		return;
	for (int i = 0; i < FLAG_COUNT; ++i)
		if (PtInRect(&m_Layout.flags[i], point))
			return m_Console.PressFlag(i);
	if (m_Layout.box && PtInRect(&m_Layout.panel, point))
	{
		m_Console.menuOpen = !m_Console.menuOpen;
		return;
	}
	if (m_Console.settings.insetPlace == InsetPlace::Filters)
		for (int cell = 0; cell < FILTER_ROWS * FILTER_COLUMNS; ++cell)
		{
			const RECT area = m_Layout.FilterCell(cell / FILTER_COLUMNS, cell % FILTER_COLUMNS);
			if (PtInRect(&area, point))
				return m_Console.PressFilter(cell / FILTER_COLUMNS, cell % FILTER_COLUMNS);
		}
	if (!m_Console.HasKeypad())
	{
		for (int i = 0; i < CELL_COUNT; ++i)
			if (PtInRect(&m_Layout.cells[i], point))
			{
				m_Console.Press(i);
				return;
			}
		return;
	}
	for (int i = 0; i < KEY_COUNT; ++i)
		if (PtInRect(&m_Layout.keys[i], point))
			m_Console.PressKey(m_Console.Keys()[i]);
	if (PtInRect(&m_Layout.clear, point))
		m_Console.Clear();
	else if (PtInRect(&m_Layout.accept, point))
		m_Console.Accept();
}

void CExeterScreen::ClickMap(POINT point, int button)
{
	const std::string callsign = AircraftAt(point);

	// On the label of the aircraft that is selected already, the level and the speed open
	// EuroScope's own lists.
	if (button == EuroScopePlugIn::BUTTON_LEFT && m_Console.Mode() == Pointer::Select && !callsign.empty()
		&& callsign == m_Console.Selected())
		for (const Hit& hit : m_Painter.Hits())
		{
			if (hit.callsign != callsign || !PtInRect(&hit.area, point))
				continue;
			if (hit.part == Hit::Part::Level)
				return Popup(callsign, EuroScopePlugIn::TAG_ITEM_TYPE_ALTITUDE, EuroScopePlugIn::TAG_ITEM_FUNCTION_TEMP_ALTITUDE_POPUP, point);
			if (hit.part == Hit::Part::Speed)
				return Popup(callsign, EuroScopePlugIn::TAG_ITEM_TYPE_CALLSIGN, EuroScopePlugIn::TAG_ITEM_FUNCTION_ASSIGNED_SPEED_POPUP, point);
		}

	const bool inset = PtInRect(&m_Layout.inset, point) != 0;
	const View view = inset ? InsetView(m_Console.settings, *m_Maps, m_Layout.inset) : m_View;
	const GeoPoint place = view.ToPlace({ static_cast<double>(point.x), static_cast<double>(point.y) });
	m_Console.Click(button == EuroScopePlugIn::BUTTON_LEFT ? MouseButton::Left
		: button == EuroScopePlugIn::BUTTON_RIGHT ? MouseButton::Right : MouseButton::Middle, place, callsign);

	const std::string& selected = m_Console.Selected();
	if (!selected.empty() && selected == callsign)
	{
		m_Plugin.SetASELAircraft(m_Plugin.RadarTargetSelect(selected.c_str()));
		m_LastSelection = selected;
	}
}

void CExeterScreen::OnMoveScreenObject(int ObjectType, const char* sObjectId, POINT, RECT Area, bool)
{
	if (ObjectType == TITLE_OBJECT)
	{
		m_Window.MoveTo(m_Layout.screen, { Area.left, Area.top });
		RequestRefresh();
		return;
	}
	if (ObjectType == INSTRUMENT_OBJECT)
	{
		for (int i = 0; i < INSTRUMENT_COUNT; ++i)
			if (sObjectId != NULL && std::strcmp(sObjectId, INSTRUMENTS[i].name) == 0)
			{
				MoveInstrument(static_cast<Instrument>(i), m_Layout.screen, { Area.left, Area.top }, m_Console.settings);
				Raise(static_cast<Instrument>(i));
			}
		RequestRefresh();
		return;
	}
	if (ObjectType != LABEL_OBJECT || sObjectId == NULL)
		return;
	const Target* const target = FindTarget(m_Plugin.CurrentTraffic(m_Airport), sObjectId);
	if (target == nullptr)
		return;
	const Point plot = m_View.ToScreen(target->position);
	m_Console.offsets[sObjectId] = { static_cast<int>(std::lround(Area.left + LABEL_MARGIN - plot.x)),
		static_cast<int>(std::lround(Area.top - plot.y)) };
	RequestRefresh();
}

// ---- what the console asks for --------------------------------------------------------------

void CExeterScreen::CarryOut(POINT point)
{
	for (const Request& request : m_Console.TakeRequests())
	{
		const POINT middle = m_Layout.Centre();
		const GeoPoint now = m_View.ToPlace({ static_cast<double>(middle.x), static_cast<double>(middle.y) });
		switch (request.kind)
		{
		case Request::Kind::Range:
			MoveView(now, m_Console.settings.range);
			break;
		case Request::Kind::Centre:
		{
			const Target* const target = FindTarget(m_Plugin.CurrentTraffic(m_Airport), request.callsign);
			MoveView(target != nullptr ? target->position : request.centre, m_Console.settings.range);
			break;
		}
		case Request::Kind::Settings:
			m_Window.open = !m_Window.open;
			break;
		case Request::Kind::EditMaps:
			m_Plugin.EditMaps(*this);
			break;
		case Request::Kind::Order:
			GiveOrder(request, point);
			break;
		case Request::Kind::Airport:
			SetAirport(request.airport);
			break;
		case Request::Kind::None:
			break;
		}
	}
}

void CExeterScreen::Popup(const std::string& callsign, int item, int function, POINT point)
{
	const RECT area = { point.x, point.y, point.x + 60, point.y + 16 };
	StartTagFunction(callsign.c_str(), NULL, item, callsign.c_str(), NULL, function, point, area);
}

void CExeterScreen::GiveOrder(const Request& request, POINT point)
{
	using namespace EuroScopePlugIn;
	CFlightPlan plan = m_Plugin.FlightPlanSelect(request.callsign.c_str());
	switch (request.order)
	{
	case Order::Assume:
		if (!plan.IsValid())
			break;
		if (plan.GetState() == FLIGHT_PLAN_STATE_TRANSFER_TO_ME_INITIATED)
			plan.AcceptHandoff();
		else
			plan.StartTracking();
		break;
	case Order::Release:
		if (plan.IsValid() && plan.GetTrackingControllerIsMe())
			plan.EndTracking();
		break;
	case Order::Handoff: Popup(request.callsign, TAG_ITEM_TYPE_CALLSIGN, TAG_ITEM_FUNCTION_HANDOFF_POPUP_MENU, point); break;
	case Order::Level: Popup(request.callsign, TAG_ITEM_TYPE_ALTITUDE, TAG_ITEM_FUNCTION_TEMP_ALTITUDE_POPUP, point); break;
	case Order::Heading: Popup(request.callsign, TAG_ITEM_TYPE_CALLSIGN, TAG_ITEM_FUNCTION_ASSIGNED_HEADING_POPUP, point); break;
	case Order::Speed: Popup(request.callsign, TAG_ITEM_TYPE_CALLSIGN, TAG_ITEM_FUNCTION_ASSIGNED_SPEED_POPUP, point); break;
	case Order::Squawk: Popup(request.callsign, TAG_ITEM_TYPE_CALLSIGN, TAG_ITEM_FUNCTION_SQUAWK_POPUP, point); break;
	case Order::FlightPlan: Popup(request.callsign, TAG_ITEM_TYPE_CALLSIGN, TAG_ITEM_FUNCTION_OPEN_FP_DIALOG, point); break;
	}
	m_Plugin.TrafficChanged();
}

// EuroScope is given the area that it shows now, scaled and moved. That leaves the shape of
// it alone, whatever part of the window EuroScope takes it to be.
void CExeterScreen::MoveView(const GeoPoint& centre, double range)
{
	m_Zoomed = false;
	m_Layout = CurrentLayout();
	m_View = CurrentView();
	if (!m_View.IsValid() || range <= 0.0)
		return;
	const POINT middle = m_Layout.Centre();
	const GeoPoint now = m_View.ToPlace({ static_cast<double>(middle.x), static_cast<double>(middle.y) });
	const double factor = range / MeasureRange(m_View, m_Layout);
	EuroScopePlugIn::CPosition corners[2];
	GetDisplayArea(&corners[0], &corners[1]);
	for (EuroScopePlugIn::CPosition& corner : corners)
	{
		corner.m_Latitude = centre.lat + (corner.m_Latitude - now.lat) * factor;
		corner.m_Longitude = centre.lon + (corner.m_Longitude - now.lon) * factor;
	}
	SetDisplayArea(corners[0], corners[1]);
	RequestRefresh();
}

// A zoom of EuroScope that leaves the middle of the screen where it is moves the middle of a map
// that is beside it, as at 16:10. What was there before is then put back at the next tick.
void CExeterScreen::FollowZoom(const Layout& layout, const View& view)
{
	const RECT& screen = m_Layout.screen;
	const Point middle = { (screen.left + screen.right) / 2.0, (screen.top + screen.bottom) / 2.0 };
	const POINT map = m_Layout.Centre();
	if (m_Zoomed || !view.IsValid() || !EqualRect(&layout.map, &m_Layout.map) || std::hypot(map.x - middle.x, map.y - middle.y) < 2.0)
		return;
	const Point now = m_View.ToScreen(view.ToPlace(middle));
	if (std::hypot(now.x - middle.x, now.y - middle.y) > 3.0)
		return;		// about another place, such as the mouse
	m_Centre = view.ToPlace({ static_cast<double>(map.x), static_cast<double>(map.y) });
	m_Zoomed = true;
}

bool CExeterScreen::OnCompileCommand(const char* sCommandLine)
{
	std::vector<std::string_view> words;
	const std::string line = sCommandLine == NULL ? "" : sCommandLine;
	Split(line, ' ', words);
	if (words.size() < 2 || words[0] != ".rds" || !IsShowing() || !m_Drawn)
		return false;
	const auto instrument = std::find_if(std::begin(INSTRUMENTS), std::end(INSTRUMENTS),
		[&](const InstrumentSettings& one) { return words[1] == one.name; });
	if (words.size() == 2 && words[1] == "settings")
		m_Window.open = !m_Window.open;
	else if (words.size() == 2 && words[1] == "edit")
		m_Plugin.EditMaps(*this);
	else if (words.size() == 3 && words[1] == "airport")
	{
		const std::string airport = Capitals(std::string(words[2]));
		if (m_Plugin.IsAirport(airport))
			SetAirport(airport);
		else
			m_Plugin.Tell("There is no airport " + airport + " with a runway in the sector file, and no " + MapFileOf(airport) + " beside the plugin.");
	}
	else if (words.size() == 2 && instrument != std::end(INSTRUMENTS))
		m_Console.settings.*instrument->shown = !(m_Console.settings.*instrument->shown);
	else if (words.size() < 3 || (words.size() > 3 && words[1].substr(0, 2) != "cf"))
		return false;
	else
		// Several at once for a code filter, as in ".rds cf2 7000 out on".
		for (std::size_t i = 2; i < words.size(); ++i)
			if (!m_Console.Command(std::string(words[1]), std::string(words[i])))
				return false;
	CarryOut(m_Pointer);
	RequestRefresh();
	return true;
}
