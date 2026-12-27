#include "Console.hpp"

#include "Label.hpp"
#include "Paths.hpp"
#include "TextLines.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>

namespace ESRDS1600
{
namespace
{

const std::size_t MOST_LINES = 8;
const double RANGES[] = { 5, 10, 15, 20, 30, 40, 50, 60, 80, 100, 120 };

std::string Number(double value)
{
	char text[32];
	std::snprintf(text, sizeof text, "%g", value);
	return text;
}

std::string Level(int level)
{
	char text[16];
	std::snprintf(text, sizeof text, "%03d", level);
	return text;
}

const char* const BAD_CODE = "A code has four digits from 0 to 7";

std::string FilterName(int filter)
{
	char text[16];
	std::snprintf(text, sizeof text, "CF%02d", filter + 1);
	return text;
}

Cell GoTo(const char* text, Page page)
{
	return { text, Action::Go, static_cast<double>(page), false };
}

// "STD 40 MILE PLUS" to two lines of about the same length.
std::string InTwoLines(const std::string& text)
{
	std::size_t best = std::string::npos;
	for (std::size_t space = text.find(' '); space != std::string::npos; space = text.find(' ', space + 1))
		if (best == std::string::npos || std::abs(static_cast<int>(space * 2) - static_cast<int>(text.size()))
			< std::abs(static_cast<int>(best * 2) - static_cast<int>(text.size())))
			best = space;
	std::string lines = text;
	if (best != std::string::npos && text.size() > 8)
		lines[best] = '\n';
	return lines;
}

} // namespace

std::string Console::Title() const
{
	switch (m_Page)
	{
	case Page::EnterMap: return "MAP";
	case Page::EnterRange: return "RANGE";
	case Page::EnterQnh: return "QNH";
	case Page::EnterUpper: return "UPPER";
	case Page::EnterLower: return "LOWER";
	case Page::EnterCode: return FilterName(m_Filter);
	default: return std::string();
	}
}

const VideoMap* Console::MapOf(bool inset) const
{
	return m_Maps == nullptr ? nullptr : m_Maps->Find(inset && settings.insetMap != 0 ? settings.insetMap : settings.map);
}

bool Console::ShowsRnp(const std::string& runway) const
{
	const std::vector<std::string>& all = m_Maps->approaches;
	switch (settings.rnp)
	{
	case RnpFixes::Automatic: return std::find(m_Arrivals.begin(), m_Arrivals.end(), runway) != m_Arrivals.end();
	case RnpFixes::First: return !all.empty() && runway == all[0];
	case RnpFixes::Second: return all.size() > 1 && runway == all[1];
	case RnpFixes::Both: return true;
	default: return false;
	}
}

std::vector<std::size_t> Console::Layers(bool inset) const
{
	const VideoMap* const map = MapOf(inset);
	if (map == nullptr)
		return {};
	std::vector<std::size_t> layers = map->layers;
	for (std::size_t index : map->approaches)
		if (ShowsRnp(m_Maps->layers[index].runway))
			layers.push_back(index);
	return layers;
}

// On one of the two maps.
bool Console::HasAreas() const
{
	for (bool inset : { false, true })
		for (std::size_t layer : Layers(inset))
			for (const MapArea& area : m_Maps->layers[layer].areas)
				if (MapOf(inset)->without.count(area.item) == 0)
					return true;
	return false;
}

void Console::SetAlerts(std::vector<Alert> alerts)
{
	const auto isIn = [](const std::vector<Alert>& all, const std::string& text)
	{
		return std::any_of(all.begin(), all.end(), [&](const Alert& alert) { return alert.text == text; });
	};
	m_Acknowledged.erase(std::remove_if(m_Acknowledged.begin(), m_Acknowledged.end(),
		[&](const std::string& text) { return !isIn(alerts, text); }), m_Acknowledged.end());
	alerts.erase(std::remove_if(alerts.begin(), alerts.end(), [&](const Alert& alert)
	{
		return std::find(m_Acknowledged.begin(), m_Acknowledged.end(), alert.text) != m_Acknowledged.end();
	}), alerts.end());
	m_Alerts = std::move(alerts);
}

std::vector<Cell> Console::Cells() const
{
	std::vector<Cell> cells(16);
	const auto choices = [&](std::size_t at, Action action, std::initializer_list<double> values, double now, const char* unit)
	{
		for (double value : values)
			cells[at++] = { value == 0.0 ? "OFF" : Number(value) + unit, action, value, std::fabs(value - now) < 0.05 };
	};
	const auto maps = [&](std::size_t at, std::size_t end, Action action, int now)
	{
		if (m_Maps == nullptr)
			return;
		for (const VideoMap& map : m_Maps->maps)
			if (at < end)
				cells[at++] = { InTwoLines(map.name), action, static_cast<double>(map.number), map.number == now };
	};

	switch (m_Page)
	{
	// These names are the real ones, and so are their places. The empty button is empty there too.
	case Page::Main:
		cells = {
			GoTo("MAPS", Page::Maps), GoTo("QNH\nENTRY", Page::EnterQnh), { "CODE\nCALLSIGN", Action::ToggleConversion },
			GoTo("PAGE\nSELECT", Page::Top),
			GoTo("FILTER\nSELECT", Page::Filters), GoTo("FILTER\nSETUP", Page::Levels), GoTo("LABELS", Page::Labels),
			GoTo("CHAN\nSELECT", Page::Channels),
			// Plus zooms in, so it is the one that makes the range smaller.
			{ "RANGE\n+", Action::StepRange, -1.0 }, { "RANGE\n-", Action::StepRange, 1.0 }, GoTo("CURSOR\nCONTROL", Page::Cursor),
			GoTo("TRAILS\nVECTORS", Page::Trails),
			m_Selected.empty() ? Cell() : GoTo("TARGET", Page::Target), GoTo("DEFAULT", Page::Default),
			{ "ALARM\nACK", Action::Acknowledge }, GoTo("ENG", Page::Engineering) };
		// Made up, so that nobody forgets why aircraft are missing.
		cells[4].lit = HidesCodes(settings) && !settings.override;
		return cells;

	case Page::Maps:
	{
		maps(0, 11, Action::SetMap, settings.map);
		cells[11] = { "EDIT\nMAPS", Action::EditMaps };
		if (HasAreas())
			cells[12] = GoTo("DANGER\nAREAS", Page::Danger);
		// Only while one of the two maps has them.
		const VideoMap* const shown[] = { MapOf(false), MapOf(true) };
		if (std::any_of(std::begin(shown), std::end(shown), [](const VideoMap* map) { return map != nullptr && !map->approaches.empty(); }))
			cells[13] = GoTo("RNP\nFIXES", Page::Rnp);
		cells[14] = GoTo("NUMBER", Page::EnterMap);
		break;
	}

	case Page::Rnp:
	{
		const auto choice = [&](std::size_t at, const std::string& text, RnpFixes value)
		{
			cells[at] = { text, Action::SetRnp, static_cast<double>(value), settings.rnp == value };
		};
		// With the runway that it follows, once EuroScope has one.
		std::string runways;
		for (const std::string& runway : m_Arrivals)
			runways += (runways.empty() ? "" : " ") + runway;
		choice(0, "AUTO\n" + (runways.empty() ? "--" : runways), RnpFixes::Automatic);
		if (m_Maps != nullptr)
			for (std::size_t i = 0; i < m_Maps->approaches.size() && i < 2; ++i)
				choice(1 + i, m_Maps->approaches[i], i == 0 ? RnpFixes::First : RnpFixes::Second);
		choice(3, "BOTH", RnpFixes::Both);
		choice(4, "OFF", RnpFixes::Off);
		cells[14] = GoTo("MAPS", Page::Maps);
		break;
	}

	case Page::Danger:
		if (m_Maps != nullptr)
			for (std::size_t i = 0; i < m_Maps->areas.size() && i < 14; ++i)
				cells[i] = { m_Maps->areas[i], Action::ToggleArea, static_cast<double>(i), (settings.dangerAreas >> i & 1) != 0 };
		cells[14] = GoTo("MAPS", Page::Maps);
		break;

	case Page::Range:
		for (std::size_t i = 0; i < std::size(RANGES); ++i)
			choices(i, Action::SetRange, { RANGES[i] }, settings.range, "");
		cells[14] = GoTo("OTHER", Page::EnterRange);
		break;

	case Page::Rings:
		choices(0, Action::SetRings, { 0, 1, 2, 5, 10, 20 }, settings.rings, "nm");
		break;

	case Page::Trails:
		cells[0] = { "SSR\nTRAILS" };
		choices(1, Action::SetSsrTrail, { 0, 25, 50 }, settings.ssrTrail, "s");
		cells[4] = { "PRIMARY\nTRAILS" };
		choices(5, Action::SetPrimaryTrail, { 0, 25, 50 }, settings.primaryTrail, "s");
		cells[8] = { "VECTORS" };
		choices(9, Action::SetVector, { 0, 60, 120 }, settings.vector * 60, "s");
		choices(13, Action::SetVector, { 180, 300 }, settings.vector * 60, "s");
		break;

	case Page::Labels:
	{
		const char* const sides[] = { "UPPER\nRIGHT", "LOWER\nRIGHT", "LOWER\nLEFT", "UPPER\nLEFT" };
		for (int i = 0; i < 4; ++i)
			cells[i] = { sides[i], Action::SetSide, static_cast<double>(i), static_cast<int>(settings.side) == i };
		cells[4] = { "SPEED", Action::ToggleSpeed, 0.0, settings.speed };
		cells[5] = { "F/PLAN", Action::TogglePlan, 0.0, settings.plan };
		cells[6] = { "LARGE", Action::ToggleLarge, 0.0, settings.largeLabels };
		cells[7] = { "RESET\nMOVED", Action::ResetLabels };
		break;
	}

	case Page::Levels:
		cells[0] = GoTo("UPPER", Page::EnterUpper);
		cells[0].text += "\n" + Level(settings.upper);
		cells[1] = GoTo("LOWER", Page::EnterLower);
		cells[1].text += "\n" + Level(settings.lower);
		for (int i = 0; i < CODE_FILTERS; ++i)
			cells[4 + i] = { FilterName(i) + "\n" + CodeText(settings.codes[i].code), Action::SetUpCode, static_cast<double>(i) };
		cells[14] = GoTo("FILTER\nSELECT", Page::Filters);
		break;

	case Page::Code:
	{
		const CodeFilter& filter = settings.codes[m_Filter];
		cells[0] = { FilterName(m_Filter) };
		cells[1] = GoTo("CODE", Page::EnterCode);
		cells[1].text += "\n" + CodeText(filter.code);
		cells[2] = { "IN", Action::SetCodeOut, 0.0, !filter.out };
		cells[3] = { "OUT", Action::SetCodeOut, 1.0, filter.out };
		cells[4] = { "ON", Action::ToggleCode, static_cast<double>(m_Filter), filter.on };
		cells[14] = GoTo("FILTER\nSETUP", Page::Levels);
		break;
	}

	case Page::Filters:
		cells[0] = { "UPPER\n" + Level(settings.upper), Action::ToggleUpper, 0.0, settings.upperOn };
		cells[1] = { "LOWER\n" + Level(settings.lower), Action::ToggleLower, 0.0, settings.lowerOn };
		cells[2] = { "O'RIDE", Action::ToggleOverride, 0.0, settings.override };
		for (int i = 0; i < CODE_FILTERS; ++i)
			cells[4 + i] = { FilterName(i) + "\n" + CodeText(settings.codes[i].code), Action::ToggleCode, static_cast<double>(i), settings.codes[i].on };
		cells[14] = GoTo("FILTER\nSETUP", Page::Levels);
		break;

	case Page::Channels:
		cells[0] = { "PRIMARY\nCH 1", Action::TogglePrimary, 0.0, settings.primary };
		cells[1] = { "SSR\nCH 1", Action::ToggleSsr, 0.0, settings.ssr };
		break;

	case Page::Cursor:
		cells[0] = { "NEW\nLINE", Action::Point, static_cast<double>(Pointer::LineStart),
			m_Pointer == Pointer::LineStart || m_Pointer == Pointer::LineEnd };
		if (!m_Lines.empty())
		{
			cells[1] = { "CLEAR\nLAST", Action::DropLine };
			cells[2] = { "CLEAR\nALL", Action::DropLines };
		}
		cells[4] = { "CENTRE\nRADAR", Action::CentreRadar };
		cells[5] = { "CENTRE\nPOINT", Action::Point, static_cast<double>(Pointer::Centre), m_Pointer == Pointer::Centre };
		if (!m_Selected.empty())
			cells[6] = { "CENTRE\nTARGET", Action::CentreTarget };
		break;

	case Page::Default:
		cells[0] = { "RESTORE", Action::Restore };
		break;

	case Page::Airport:
		for (std::size_t i = 0; i < m_Airports.size() && i < 14; ++i)
			cells[i] = { m_Airports[i].code + "\n" + Capitals(m_Airports[i].name).substr(0, 10), Action::SetAirport, static_cast<double>(i),
				m_Maps != nullptr && m_Airports[i].code == m_Maps->airfieldName };
		cells[14] = GoTo("ENG", Page::Engineering);
		break;

	case Page::Engineering:
		cells[0] = GoTo("RANGE", Page::Range);
		cells[1] = GoTo("RINGS", Page::Rings);
		cells[2] = { "DISPLAY\nSETTINGS", Action::ShowSettings };
		cells[3] = { "WIND", Action::ToggleInstrument, static_cast<double>(Instrument::Wind), settings.wind };
		cells[4] = { "PRESSURE", Action::ToggleInstrument, static_cast<double>(Instrument::Pressure), settings.pressure };
		cells[5] = { "RVR", Action::ToggleInstrument, static_cast<double>(Instrument::Rvr), settings.rvr };
		cells[6] = GoTo("AIRPORT", Page::Airport);
		if (m_Maps != nullptr)
			cells[6].text += "\n" + m_Maps->airfieldName;
		break;

	case Page::Top:
		if (m_Maps != nullptr && !m_Maps->runways.empty())
			for (int end = 0; end < 2; ++end)
				cells[end] = { m_Maps->runways.front().ident[end] + "\nFINAL", Action::SetInset, static_cast<double>(end),
					static_cast<int>(settings.insetPlace) == end };
		cells[2] = { "AIRFIELD", Action::SetInset, static_cast<double>(InsetPlace::Airfield), settings.insetPlace == InsetPlace::Airfield };
		cells[3] = { "POINT", Action::Point, static_cast<double>(Pointer::Inset),
			m_Pointer == Pointer::Inset || settings.insetPlace == InsetPlace::Point };
		choices(4, Action::SetInsetRange, { 3, 5, 8, 12, 20 }, settings.insetRange, "nm");
		cells[12] = { "FILTERS", Action::SetInset, static_cast<double>(InsetPlace::Filters), settings.insetPlace == InsetPlace::Filters };
		cells[13] = { "MODE S", Action::SetInset, static_cast<double>(InsetPlace::ModeS), settings.insetPlace == InsetPlace::ModeS };
		// Only on a display where nothing need be there.
		if (settings.panel == PanelPlace::Box || settings.insetPlace == InsetPlace::Nothing)
			cells[11] = { "OFF", Action::SetInset, static_cast<double>(InsetPlace::Nothing), settings.insetPlace == InsetPlace::Nothing };
		cells[14] = GoTo("MAP", Page::InsetMap);
		break;

	case Page::InsetMap:
		cells[0] = { "AS MAIN", Action::SetInsetMap, 0.0, settings.insetMap == 0 };
		maps(1, 14, Action::SetInsetMap, settings.insetMap);
		cells[14] = GoTo("PAGE\nSELECT", Page::Top);
		break;

	case Page::Target:
	{
		const std::pair<const char*, Order> orders[] = { { "ASSUME", Order::Assume }, { "HANDOFF", Order::Handoff },
			{ "RELEASE", Order::Release }, { "F/PLAN", Order::FlightPlan }, { "LEVEL", Order::Level },
			{ "HEADING", Order::Heading }, { "SPEED", Order::Speed }, { "SQUAWK", Order::Squawk } };
		for (std::size_t i = 0; i < 8; ++i)
			cells[i] = { orders[i].first, Action::Order, static_cast<double>(orders[i].second) };
		cells[8] = { "CENTRE", Action::CentreTarget };
		cells[12] = { m_Selected };
		cells[14] = { "DESELECT", Action::Deselect };
		break;
	}

	default:
		return cells;
	}
	cells[15] = GoTo("MAIN", Page::Main);
	return cells;
}

void Console::Go(Page page)
{
	m_Page = page;
	m_Entry.clear();
	m_Error.clear();
	m_Pointer = Pointer::Select;
	menuOpen = menuOpen || HasKeypad();
}

void Console::Ask(Request::Kind kind, const std::string& callsign, const GeoPoint& centre)
{
	Request request;
	request.kind = kind;
	request.callsign = callsign;
	request.centre = centre;
	m_Requests.push_back(request);
}

void Console::Press(std::size_t cell)
{
	const std::vector<Cell> cells = Cells();
	if (!HasKeypad() && cell < cells.size())
		Do(cells[cell]);
}

void Console::Do(const Cell& cell)
{
	const int whole = static_cast<int>(cell.value);
	switch (cell.action)
	{
	case Action::None: break;
	case Action::Go: Go(static_cast<Page>(whole)); break;
	case Action::SetMap: settings.map = whole; break;
	case Action::SetRnp: settings.rnp = static_cast<RnpFixes>(whole); break;
	case Action::ToggleArea: settings.dangerAreas ^= 1 << whole; break;
	case Action::ToggleConversion: settings.conversion = !settings.conversion; break;
	case Action::SetRange: settings.range = cell.value; Ask(Request::Kind::Range); break;
	case Action::StepRange: StepRange(whole); break;
	case Action::SetRings: settings.rings = whole; break;
	case Action::SetSsrTrail: settings.ssrTrail = whole; break;
	case Action::SetPrimaryTrail: settings.primaryTrail = whole; break;
	case Action::SetVector: settings.vector = whole / 60; break;
	case Action::SetSide: settings.side = static_cast<LabelSide>(whole); break;
	case Action::ToggleSpeed: settings.speed = !settings.speed; break;
	case Action::TogglePlan: settings.plan = !settings.plan; break;
	case Action::ToggleLarge: settings.largeLabels = !settings.largeLabels; break;
	case Action::ResetLabels: offsets.clear(); break;
	case Action::TogglePrimary: settings.primary = !settings.primary; break;
	case Action::ToggleSsr: settings.ssr = !settings.ssr; break;
	case Action::ToggleUpper: settings.upperOn = !settings.upperOn; break;
	case Action::ToggleLower: settings.lowerOn = !settings.lowerOn; break;
	case Action::ToggleOverride: settings.override = !settings.override; break;
	case Action::SetUpCode:
		m_Filter = whole;
		Go(Page::Code);
		break;
	case Action::SetCodeOut: settings.codes[m_Filter].out = whole != 0; break;
	case Action::ToggleCode: settings.codes[whole].on = !settings.codes[whole].on; break;
	case Action::Point:
		// A second press puts it away again.
		m_Pointer = m_Pointer == Pointer::Select ? static_cast<Pointer>(whole) : Pointer::Select;
		break;
	case Action::CentreRadar:
		if (m_Maps != nullptr)
			Ask(Request::Kind::Centre, std::string(), m_Maps->radar);
		break;
	case Action::CentreTarget: Ask(Request::Kind::Centre, m_Selected); break;
	case Action::DropLine:
		if (!m_Lines.empty())
			m_Lines.pop_back();
		break;
	case Action::DropLines: m_Lines.clear(); break;
	case Action::SetInset: settings.insetPlace = static_cast<InsetPlace>(whole); break;
	case Action::SetInsetMap: settings.insetMap = whole; break;
	case Action::SetInsetRange: settings.insetRange = cell.value; break;
	case Action::Restore: Restore(); break;
	case Action::Acknowledge:
		for (const Alert& alert : m_Alerts)
			m_Acknowledged.push_back(alert.text);
		m_Alerts.clear();
		break;
	case Action::ShowSettings: Ask(Request::Kind::Settings); break;
	case Action::EditMaps: Ask(Request::Kind::EditMaps); break;
	case Action::ToggleInstrument:
	{
		bool& shown = settings.*INSTRUMENTS[whole].shown;
		shown = !shown;
		break;
	}
	case Action::Order:
		Ask(Request::Kind::Order, m_Selected);
		m_Requests.back().order = static_cast<Order>(whole);
		break;
	case Action::Deselect: Select(std::string()); break;
	case Action::SetAirport:
		Ask(Request::Kind::Airport);
		m_Requests.back().airport = m_Airports[whole].code;
		break;
	}
}

// To the next one of the list, from wherever the wheel has left it.
void Console::StepRange(int direction)
{
	double next = settings.range;
	for (double range : RANGES)
		if (direction > 0 ? range > settings.range + 0.05 && next == settings.range : range < settings.range - 0.05)
			next = range;
	if (next == settings.range)
		return;
	settings.range = next;
	Ask(Request::Kind::Range);
}

Settings Console::Usual() const
{
	Settings usual;
	if (m_Maps != nullptr)
		for (const auto& setting : m_Maps->usual)
			usual.Load(setting.first, setting.second);
	return usual;
}

void Console::StartAgain()
{
	const Settings before = settings;
	settings = Usual();
	settings.TakeLooks(before);
	offsets.clear();
	m_Lines.clear();
	m_Selected.clear();
	m_Acknowledged.clear();
	Go(Page::Main);
	menuOpen = false;
}

// All that the menu sets, but not what is true of today, nor the looks of the display.
void Console::Restore()
{
	const Settings before = settings;
	settings = Usual();
	settings.TakeLooks(before);
	settings.panel = before.panel;
	settings.compass = before.compass;
	settings.qnh = before.qnh;
	settings.qnhTime = before.qnhTime;
	settings.dangerAreas = before.dangerAreas;
	offsets.clear();
	Go(Page::Main);
	if (m_Maps != nullptr)
		Ask(Request::Kind::Centre, std::string(), m_Maps->radar);
}

const char* Console::Keys() const
{
	return m_Page == Page::EnterCode ? "7  4561230 A" : "7894561230 .";
}

void Console::PressKey(char key)
{
	if (!HasKeypad() || m_Entry.size() >= (m_Page == Page::EnterCode ? 4u : 5u))
		return;
	if (m_Page == Page::EnterCode)
	{
		if (key == 'A' || (key >= '0' && key <= '7'))
		{
			m_Error.clear();
			m_Entry += key;
		}
		return;
	}
	if (key == '.' && (m_Page != Page::EnterRange || m_Entry.find('.') != std::string::npos))
		return;
	if (key != '.' && (key < '0' || key > '9'))
		return;
	m_Error.clear();
	m_Entry += key;
}

// The first press empties the entry. With nothing in it, it leaves the keypad.
void Console::Clear()
{
	m_Error.clear();
	if (m_Entry.empty())
		Go(AfterEntry());
	else
		m_Entry.clear();
}

void Console::Accept()
{
	if (!HasKeypad())
		return;
	if (m_Entry.empty())
	{
		// An empty QNH goes back to the METAR.
		if (m_Page == Page::EnterQnh)
			settings.qnh = 0;
		Go(AfterEntry());
		return;
	}
	const double value = ToDouble(m_Entry, -1.0);
	const int whole = static_cast<int>(value);
	switch (m_Page)
	{
	case Page::EnterMap:
		if (m_Maps == nullptr || m_Maps->Find(whole) == nullptr)
			m_Error = "No map " + m_Entry;
		else
			settings.map = whole;
		break;
	case Page::EnterRange:
		if (value < 1.0 || value > 250.0)
			m_Error = "Range is 1 to 250";
		else
		{
			settings.range = value;
			Ask(Request::Kind::Range);
		}
		break;
	case Page::EnterQnh:
		if (whole < 940 || whole > 1060)
			m_Error = "QNH is 940 to 1060";
		else
		{
			settings.qnh = whole;
			settings.qnhTime = m_Clock;
		}
		break;
	case Page::EnterUpper:
		if (whole > 999 || whole <= settings.lower)
			m_Error = "Must be above " + Level(settings.lower);
		else
			settings.upper = whole;
		break;
	case Page::EnterLower:
		if (whole >= settings.upper)
			m_Error = "Must be below " + Level(settings.upper);
		else
			settings.lower = whole;
		break;
	case Page::EnterCode:
		if (m_Entry.size() != 4)
			m_Error = BAD_CODE;
		else
		{
			std::replace(m_Entry.begin(), m_Entry.end(), 'A', '8');
			settings.codes[m_Filter].code = static_cast<int>(ToDouble(m_Entry, 0.0));
		}
		break;
	default: break;
	}
	if (m_Error.empty())
		Go(AfterEntry());
	else
		m_Entry.clear();
}

bool Console::Command(const std::string& word, const std::string& value)
{
	const bool open = menuOpen;
	const bool known = Obey(word, value);
	// What was refused is still on the keypad, with the reason in the prompt.
	menuOpen = open || HasKeypad();
	return known;
}

bool Console::Obey(const std::string& word, const std::string& value)
{
	for (int i = 0; i < CODE_FILTERS; ++i)
	{
		if (word != "cf" + std::to_string(i + 1))
			continue;
		CodeFilter& filter = settings.codes[i];
		if (value == "in" || value == "out")
			filter.out = value == "out";
		else if (value == "on" || value == "off")
			filter.on = value == "on";
		else
		{
			m_Filter = i;
			Go(Page::EnterCode);
			for (char key : value)
				PressKey(key == 'a' ? 'A' : key);
			// A key that is not there does nothing, but one too many or a wrong one in a command is a mistake.
			if (value.size() == 4 && m_Entry.size() == 4)
				Accept();
			else
			{
				m_Entry.clear();
				m_Error = BAD_CODE;
			}
		}
		return true;
	}
	const std::pair<const char*, Page> words[] = { { "map", Page::EnterMap }, { "range", Page::EnterRange },
		{ "qnh", Page::EnterQnh }, { "upper", Page::EnterUpper }, { "lower", Page::EnterLower } };
	for (const auto& candidate : words)
	{
		if (word != candidate.first)
			continue;
		Go(candidate.second);
		for (char key : value)
			PressKey(key);
		Accept();
		return true;
	}
	return false;
}

void Console::PressFlag(int flag)
{
	bool* const flags[] = { &settings.df, &settings.ssr, &settings.conversion, &settings.unconverted, &settings.override };
	if (flag >= 0 && flag < 5)
		*flags[flag] = !*flags[flag];
}

bool Console::FlagLit(int flag) const
{
	const bool flags[] = { settings.df, settings.ssr, settings.conversion, settings.unconverted, settings.override };
	return flag >= 0 && flag < 5 && flags[flag];
}

// The names that the picture has here, "B4 ETC" and "R77 ETC", are of airspace at another airport.
// Those of Exeter are not known, so its volume filters are all as unused ones are there.
std::vector<FilterRow> Console::FilterPage() const
{
	std::vector<FilterRow> rows;
	const auto state = [](bool on) { return std::string(on ? "ON" : "OFF"); };
	rows.push_back({ { "UFL", Level(settings.upper), "", state(settings.upperOn) }, true });
	rows.push_back({ { "LFL", Level(settings.lower), "", state(settings.lowerOn) }, true });
	for (int i = 0; i < CODE_FILTERS; ++i)
	{
		const CodeFilter& filter = settings.codes[i];
		rows.push_back({ { FilterName(i), CodeText(filter.code), filter.out ? "OUT" : "IN", state(filter.on) } });
	}
	for (int i = 1; i <= 8; ++i)
		rows.push_back({ { "VF0" + std::to_string(i), "--------", "", "---" } });
	return rows;
}

// The last two columns change at once, the others open the keypad.
void Console::PressFilter(int row, int column)
{
	const int filter = row - 2;
	if (row == 0 || row == 1)
	{
		if (column < 2)
			Go(row == 0 ? Page::EnterUpper : Page::EnterLower);
		else if (column == 3)
			Do({ "", row == 0 ? Action::ToggleUpper : Action::ToggleLower });
	}
	else if (filter >= 0 && filter < CODE_FILTERS)
	{
		CodeFilter& chosen = settings.codes[filter];
		if (column == 3)
			chosen.on = !chosen.on;
		else if (column == 2)
			chosen.out = !chosen.out;
		else
		{
			m_Filter = filter;
			Go(Page::EnterCode);
		}
	}
}

void Console::Select(const std::string& callsign)
{
	const bool changed = callsign != m_Selected;
	m_Selected = callsign;
	if (!changed || HasKeypad())
		return;
	if (!callsign.empty())
		Go(Page::Target);
	else if (m_Page == Page::Target)
		Go(Page::Main);
}

void Console::Follow(const std::string& callsign)
{
	m_Selected = callsign;
	if (callsign.empty() && m_Page == Page::Target)
		Go(Page::Main);
}

void Console::Click(MouseButton button, const GeoPoint& place, const std::string& callsign)
{
	if (m_Pointer == Pointer::Select)
	{
		if (callsign.empty())
			return;
		if (button == MouseButton::Left)
			Select(callsign);
		else if (button == MouseButton::Right)
		{
			Select(callsign);
			Ask(Request::Kind::Order, callsign);
			m_Requests.back().order = Order::Handoff;
		}
		return;
	}

	if (button != MouseButton::Left)
	{
		m_Pointer = Pointer::Select;
		return;
	}
	const Anchor here = { callsign, place };
	switch (m_Pointer)
	{
	case Pointer::LineStart:
		m_Start = here;
		m_Pointer = Pointer::LineEnd;
		break;
	case Pointer::LineEnd:
		if (m_Lines.size() >= MOST_LINES)
			m_Lines.erase(m_Lines.begin());
		m_Lines.push_back({ m_Start, here });
		m_Pointer = Pointer::Select;
		break;
	case Pointer::Centre:
		Ask(Request::Kind::Centre, std::string(), place);
		m_Pointer = Pointer::Select;
		break;
	case Pointer::Inset:
		settings.insetPlace = InsetPlace::Point;
		settings.insetLat = place.lat;
		settings.insetLon = place.lon;
		m_Pointer = Pointer::Select;
		break;
	default: break;
	}
}

Prompt Console::CurrentPrompt(const std::string& under, bool onMenu) const
{
	Prompt prompt = { onMenu ? "Select function" : "Select target", { "Select", "-", under.empty() || onMenu ? "-" : "Handoff" } };
	switch (m_Pointer)
	{
	case Pointer::LineStart: prompt = { "Mark start of line", { "Mark", "-", "Cancel" } }; break;
	case Pointer::LineEnd: prompt = { "Mark end of line", { "Mark", "-", "Cancel" } }; break;
	case Pointer::Centre: prompt = { "Mark new centre", { "Mark", "-", "Cancel" } }; break;
	case Pointer::Inset: prompt = { "Mark centre of inset", { "Mark", "-", "Cancel" } }; break;
	default: break;
	}
	if (!HasKeypad())
		return prompt;
	switch (m_Page)
	{
	case Page::EnterMap: prompt.text = "Enter map number"; break;
	case Page::EnterRange: prompt.text = "Enter range in nm"; break;
	case Page::EnterQnh: prompt.text = "Enter QNH, or accept none for METAR"; break;
	case Page::EnterUpper: prompt.text = "Enter upper flight level"; break;
	case Page::EnterCode: prompt.text = "Enter code, A is any digit"; break;
	default: prompt.text = "Enter lower flight level"; break;
	}
	if (!m_Error.empty())
		prompt.text = m_Error;
	return prompt;
}

void Console::Forget(const Traffic& traffic)
{
	const auto gone = [&](const std::string& callsign) { return !callsign.empty() && FindTarget(traffic, callsign) == nullptr; };
	if (gone(m_Selected))
		Select(std::string());
	if (m_Pointer == Pointer::LineEnd && gone(m_Start.callsign))
		m_Pointer = Pointer::Select;
	m_Lines.erase(std::remove_if(m_Lines.begin(), m_Lines.end(),
		[&](const BearingLine& line) { return gone(line.from.callsign) || gone(line.to.callsign); }), m_Lines.end());
	for (auto offset = offsets.begin(); offset != offsets.end();)
		offset = gone(offset->first) ? offsets.erase(offset) : std::next(offset);
}

std::vector<Request> Console::TakeRequests()
{
	std::vector<Request> requests;
	requests.swap(m_Requests);
	return requests;
}

} // namespace ESRDS1600
