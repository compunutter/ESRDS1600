#pragma once

#include "Airports.hpp"
#include "Alerts.hpp"
#include "MapSet.hpp"
#include "Settings.hpp"
#include "Traffic.hpp"

#include <map>
#include <string>
#include <vector>

namespace ESRDS1600
{

enum class Page
{
	Main, Maps, Rnp, Danger, Top, InsetMap, Filters, Levels, Code, Labels, Channels, Cursor, Trails, Default, Engineering, Range, Rings, Target, Airport,
	// These show the keypad instead of the sixteen cells.
	EnterMap, EnterRange, EnterQnh, EnterUpper, EnterLower, EnterCode
};

enum class Pointer { Select, LineStart, LineEnd, Centre, Inset };
enum class MouseButton { Left, Middle, Right };

enum class Action
{
	None, Go, SetMap, SetRnp, ToggleArea, ToggleConversion, SetInset, SetInsetMap, SetInsetRange, ToggleUpper, ToggleLower,
	SetUpCode, SetCodeOut, ToggleCode,
	ToggleOverride, SetSide, ToggleSpeed, TogglePlan, ToggleLarge, ResetLabels, TogglePrimary, ToggleSsr, SetRange, StepRange,
	Point, DropLine, DropLines, CentreRadar, CentreTarget, SetSsrTrail, SetPrimaryTrail, SetVector, Restore, Acknowledge,
	SetRings, ShowSettings, EditMaps, ToggleInstrument, Order, Deselect, SetAirport
};

// What only EuroScope can do. The display asks for it and the radar screen carries it out.
enum class Order { Assume, Release, Handoff, Level, Heading, Speed, Squawk, FlightPlan };

struct Cell
{
	std::string text;			// '\n' starts a second line
	Action action = Action::None;
	double value = 0.0;
	bool lit = false;
};

// One line of the filter page.
struct FilterRow
{
	std::string cells[4];		// name, value, IN or OUT, ON or OFF
	bool level = false;
};

struct Request
{
	enum class Kind { None, Range, Centre, Settings, EditMaps, Order, Airport } kind = Kind::None;
	GeoPoint centre;
	Order order = Order::Assume;
	std::string callsign;
	std::string airport;
};

// One end of a range and bearing line: an aircraft, which it follows, or a place.
struct Anchor
{
	std::string callsign;
	GeoPoint position;
};

struct BearingLine
{
	Anchor from;
	Anchor to;
};

struct Prompt
{
	std::string text;
	std::string buttons[3];		// what the mouse buttons do now
};

struct Offset
{
	int x = 0;
	int y = 0;
};

// The panel of the display without its looks: what is set, which menu is up, what has been
// keyed in and what a click means. Knows nothing of EuroScope or of drawing.
class Console
{
public:
	Settings settings;

	// Where only the status is on the display, the menu is there when it is asked for.
	bool menuOpen = false;

	void SetMaps(const MapSet* maps) { m_Maps = maps; }
	// Those that the display can be for.
	void SetAirports(const std::vector<AirportName>& airports) { m_Airports = airports; }
	// What a new display has at the airport of the maps.
	Settings Usual() const;
	// As a new display for the airport of the maps, except for the looks.
	void StartAgain();
	// The runways in use for landing, as "08".
	void SetArrivals(const std::vector<std::string>& runways) { m_Arrivals = runways; }
	const std::vector<std::string>& Arrivals() const { return m_Arrivals; }
	// The time now, as "18:31", which a QNH that is entered gets.
	void SetClock(const std::string& time) { m_Clock = time; }
	// Everything there is to warn of. What has been acknowledged stays away until it ends.
	void SetAlerts(std::vector<Alert> alerts);
	const std::vector<Alert>& Alerts() const { return m_Alerts; }

	// The layers of the main map or of the inset, with the RNP fixes that were chosen.
	std::vector<std::size_t> Layers(bool inset) const;
	const VideoMap* MapOf(bool inset) const;

	// The menu.
	Page CurrentPage() const { return m_Page; }
	bool HasKeypad() const { return m_Page >= Page::EnterMap; }
	std::string Title() const;
	std::vector<Cell> Cells() const;		// always sixteen
	const std::string& Entry() const { return m_Entry; }
	void Press(std::size_t cell);
	const char* Keys() const;				// what is on the twelve keys; a space is an empty one
	void PressKey(char key);
	void Clear();
	void Accept();
	// "range 60", "map 3", "qnh 1013", "upper 195", "lower 0" or "cf2 7000", as if it had been keyed in.
	// "cf2 out" and the like set the rest of a code filter.
	bool Command(const std::string& word, const std::string& value);
	void PressFlag(int flag);
	std::vector<FilterRow> FilterPage() const;
	void PressFilter(int row, int column);
	bool FlagLit(int flag) const;

	// The map. The callsign is of the aircraft under the pointer, if there is one.
	Pointer Mode() const { return m_Pointer; }
	void Click(MouseButton button, const GeoPoint& place, const std::string& callsign);
	Prompt CurrentPrompt(const std::string& under, bool onMenu = false) const;

	// Selecting opens the menu for the aircraft. Following a selection made elsewhere does not.
	void Select(const std::string& callsign);
	void Follow(const std::string& callsign);
	const std::string& Selected() const { return m_Selected; }

	const std::vector<BearingLine>& Lines() const { return m_Lines; }
	const Anchor* Pending() const { return m_Pointer == Pointer::LineEnd ? &m_Start : nullptr; }

	// Label positions that were dragged, relative to the plot.
	std::map<std::string, Offset> offsets;

	// Lets go of aircraft that are no longer there.
	void Forget(const Traffic& traffic);

	// What has been asked for since the last call.
	std::vector<Request> TakeRequests();

private:
	bool ShowsRnp(const std::string& runway) const;
	void Go(Page page);
	void Do(const Cell& cell);
	bool HasAreas() const;
	Page AfterEntry() const { return m_Page == Page::EnterCode ? Page::Code : Page::Main; }
	void StepRange(int direction);
	void Restore();
	bool Obey(const std::string& word, const std::string& value);
	void Ask(Request::Kind kind, const std::string& callsign = std::string(), const GeoPoint& centre = GeoPoint());

	const MapSet* m_Maps = nullptr;
	std::vector<AirportName> m_Airports;
	std::vector<std::string> m_Arrivals;
	std::string m_Clock;
	std::vector<Alert> m_Alerts;
	std::vector<std::string> m_Acknowledged;
	Page m_Page = Page::Main;
	int m_Filter = 0;				// the code filter that is being set up
	Pointer m_Pointer = Pointer::Select;
	std::string m_Entry;
	std::string m_Error;
	std::string m_Selected;
	Anchor m_Start;
	std::vector<BearingLine> m_Lines;
	std::vector<Request> m_Requests;
};

} // namespace ESRDS1600
