#pragma once

#include <string>
#include <utility>
#include <vector>

namespace ESRDS1600
{

enum class LabelSide { NorthEast, SouthEast, SouthWest, NorthWest };
enum class InsetPlace { FirstFinal, SecondFinal, Airfield, Point, Filters, ModeS, Nothing };		// two of them are pages in place of a map
enum class PanelPlace { Left, Right, Box };		// or only the status, in the lower right corner
enum class RnpFixes { Automatic, First, Second, Both, Off };		// automatic is the runway in use

// To choose from. The number is what is saved, so new ones go at the end.
const char* const FONTS[] = { "Arial", "Tahoma", "Verdana", "Segoe UI", "Trebuchet MS", "Consolas" };
const int FONT_CHOICES = sizeof FONTS / sizeof FONTS[0];
const int SMALLEST_PANEL_TEXT = 70, LARGEST_PANEL_TEXT = 140;		// percent
const int SMALLEST_TEXT = 50, LARGEST_TEXT = 200;
const int SMALLEST_INSTRUMENT = 60, LARGEST_INSTRUMENT = 200;

// Which codes are shown. Written as one number of four digits, with 8 for A, which is any digit.
struct CodeFilter
{
	int code = 0;
	bool out = false;				// OUT hides those that fit. IN hides all others, unless they fit another IN
	bool on = false;
};

const int CODE_FILTERS = 10;
const int ANY_CODE = 8888;

// What the controller has set on one display. Saved in the .asr.
struct Settings
{
	Settings();

	int map = 4;
	RnpFixes rnp = RnpFixes::Automatic;
	double range = 40.0;			// nm from the centre to the nearest edge
	int rings = 10;					// nm; 0 is off
	int ssrTrail = 0;				// seconds; 0 is off
	int primaryTrail = 25;
	int vector = 0;					// minutes; 0 is off

	bool df = false;				// the five flags
	bool ssr = true;
	bool conversion = true;			// CCS: callsigns in place of codes
	bool unconverted = false;		// U/C: codes all the same
	bool override = false;			// O'RIDE: the filters do not count

	bool primary = true;
	int upper = 195;				// flight levels
	int lower = 0;
	bool upperOn = true;			// each of the two can be left out
	bool lowerOn = true;
	CodeFilter codes[CODE_FILTERS] = { { ANY_CODE, false, true } };
	int dangerAreas = 7;			// those that are active, a bit for each AREA of the map file
	LabelSide side = LabelSide::SouthEast;
	bool speed = false;
	bool plan = false;
	bool largeLabels = false;

	int qnh = 0;					// set by hand; 0 is from the METAR
	std::string qnhTime;			// when that was, as "18:31"

	InsetPlace insetPlace = InsetPlace::SecondFinal;
	int insetMap = 0;				// 0 is the same as the main one
	double insetRange = 8.0;
	double insetLat = 0.0;
	double insetLon = 0.0;

	// The looks, which the settings window changes.
	int font = 0;
	int panelText = 100;			// percent
	int mapText = 100;
	int labelText = 100;
	bool smooth = false;			// the edges of the text
	bool cross = false;				// the cursor of the real display in place of the arrow
	bool clutter = false;			// stray echoes on the primary radar
	bool monitor = false;			// no wider than the 16:10 monitor in the photographs
	PanelPlace panel = PanelPlace::Left;
	bool compass = true;			// round the edge of the map

	bool wind = false;				// the wind display
	double windX = 1.0;				// its place, as a share of the room for it
	double windY = 0.0;
	bool pressure = false;			// temperature and pressure
	double pressureX = 1.0;
	double pressureY = 0.5;
	bool rvr = false;
	double rvrX = 1.0;
	double rvrY = 1.0;
	int windSize = 100;				// percent, of all three

	std::vector<std::pair<std::string, std::string>> Save() const;
	void Load(const std::string& name, const std::string& value);

	static const std::vector<std::string>& Names();

	// The looks and the displays beside the radar, but not what goes with an airport.
	void TakeLooks(const Settings& other);
};

// The displays that stand beside the radar at Exeter.
enum class Instrument { Wind, Pressure, Rvr };

struct InstrumentSettings
{
	const char* name;				// as in the command that shows it
	bool Settings::*shown;
	double Settings::*x;
	double Settings::*y;
};

// Whether the inset has a page in place of a map.
inline bool IsPage(InsetPlace place) { return place == InsetPlace::Filters || place == InsetPlace::ModeS; }

const InstrumentSettings INSTRUMENTS[] = {
	{ "wind", &Settings::wind, &Settings::windX, &Settings::windY },
	{ "pressure", &Settings::pressure, &Settings::pressureX, &Settings::pressureY },
	{ "rvr", &Settings::rvr, &Settings::rvrX, &Settings::rvrY } };
const int INSTRUMENT_COUNT = sizeof INSTRUMENTS / sizeof INSTRUMENTS[0];

} // namespace ESRDS1600
