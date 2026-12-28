#pragma once

#include "Sector.hpp"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ESRDS1600
{

typedef unsigned long Color;	// as COLORREF

// Nothing further than this from the airfield can matter to it.
const double MAP_REACH_NM = 150.0;

// In a map, it stands for the layers of all runways.
const char* const RNP_LAYERS = "rnp";

// Something that a map can show or leave out by itself, such as a fix or the whole of a CTA.
struct MapItem
{
	std::string key;				// as "FIX:EXMOR"
	std::string label;				// for the user
	std::string line;				// of the map file, that shows this and nothing else
};

enum class LineStyle { Solid, Dash, Dot, ShortDash };		// the last is that of the range rings
enum class Symbol { None, Fix, FilledFix, Ndb, Field, Town, Strip, Vrp, Mast };		// without one, the text is in its place
enum class TextStyle { None, Plain, Bold, Large };
enum class TextSide { Right, Above, Below, BelowLeft };		// of the symbol

struct MapLine
{
	Color color = 0;
	LineStyle style = LineStyle::Solid;
	int width = 1;
	std::vector<GeoPoint> points;
	GeoPoint southWest, northEast;
	std::size_t item = 0;			// its place in MapSet::items
};

struct MapMark
{
	Symbol symbol = Symbol::Fix;
	Color color = 0;
	GeoPoint position;
	std::string text;
	TextStyle style = TextStyle::Plain;
	TextSide side = TextSide::Right;
	std::size_t item = 0;
};

// Filled while it is active.
struct MapArea
{
	std::string name;
	Color color = 0;
	int percent = 100;				// how much it hides of what is under it
	std::vector<GeoPoint> corners;
	std::size_t number = 0;			// its place in MapSet::areas
	std::size_t item = 0;
};

// Filled at all times.
struct MapFill
{
	Color color = 0;
	int percent = 100;
	std::vector<std::vector<GeoPoint>> rings;	// all go round the same way, so that where two overlap is filled once
	std::size_t item = 0;
};

struct MapLayer
{
	std::string name;				// empty for what only one map has
	std::string title;				// for the user
	std::string runway;				// whose approach it shows, or empty
	std::vector<MapLine> lines;
	std::vector<MapMark> marks;
	std::vector<MapArea> areas;
	std::vector<MapFill> fills;
	std::vector<std::size_t> items;	// that are in it, each of them once
};

// What the map file says of one map. The map editor changes these.
struct MapPlan
{
	int number = 0;
	std::string name;
	std::vector<std::string> layers;
	std::vector<std::string> with;		// lines of the map file for this map alone
	std::vector<std::string> without;	// keys of what it leaves out, whatever has it

	bool operator==(const MapPlan& other) const
	{
		return number == other.number && name == other.name && layers == other.layers && with == other.with && without == other.without;
	}
	bool operator!=(const MapPlan& other) const { return !(*this == other); }
};

struct VideoMap
{
	int number = 0;
	std::string name;
	std::vector<std::size_t> layers;
	std::vector<std::size_t> approaches;		// layers of which only those asked for are shown
	std::vector<std::vector<std::size_t>> with;	// the items that each line of its plan gave
	std::set<std::size_t> without;				// items
};

// Everything on the display that does not move, and what else is particular to an airport, made from
// its map file and the sector file. What the map file does not say is as at Exeter.
struct MapSet
{
	std::map<std::string, Color> colors;
	std::vector<MapItem> items;
	std::vector<MapLayer> layers;
	std::vector<VideoMap> maps;
	std::vector<MapPlan> plans;			// what the maps were made from, one for each
	int serial = 0;						// no two have the same
	std::vector<Runway> runways;
	std::vector<std::string> approaches;		// the runways that have a layer
	std::vector<std::string> areas;				// names of the areas that can be active
	std::string airfieldName;			// its ICAO code
	std::string title;					// its name for the user, as "Exeter"
	GeoPoint airfield;
	int qfe = -1;						// hPa less than the QNH; -1 is not known
	GeoPoint radar;
	double radarRange = 60.0;
	bool located = false;				// the place of the radar is known
	int transitionAltitude = 3000;		// feet
	int transitionLayer = 1000;			// feet that there are at least between it and the transition level
	std::vector<std::pair<int, int>> codes;		// the first and the last of each range that is given out here
	std::string primaryChannel = "Radar 1";
	std::string ssrChannel;
	LineStyle ringStyle = LineStyle::Dot;
	bool ringNumbers = false;
	std::vector<std::pair<std::string, std::string>> usual;		// settings that a new display has
	double variation = 1.0;				// degrees, west positive
	std::vector<std::string> problems;	// names that were not found, and lines that make no sense

	Color ColorOf(const std::string& name) const;
	// For something that not every airport has a colour of its own for.
	Color ColorOf(const std::string& name, const std::string& otherwise) const;
	const VideoMap* Find(int number) const;
};

// How much less than the QNH the QFE is, as a number from 0 to the largest. Anything else is -1.
const int LARGEST_QFE = 200;		// hPa, as at more than 5000 ft
int QfeOf(std::string_view text);
// As the text of a map file says. When it says so twice, the last counts.
int ReadQfe(const std::string& definitions);

// The maps in the text of a map file. One that is there twice is as the last says.
std::vector<MapPlan> ReadPlans(const std::string& definitions);

// Without a sector file only the marks that carry their own position are there. The maps are those
// of the plans, or of the definitions themselves.
std::shared_ptr<const MapSet> BuildMapSet(const std::string& definitions, const std::vector<MapPlan>& plans, const SectorData* sector);
std::shared_ptr<const MapSet> BuildMapSet(const std::string& definitions, const SectorData* sector);

// Whether any of what is between two corners is near enough to the airfield.
bool IsInReach(const GeoPoint& airfield, const GeoPoint& southWest, const GeoPoint& northEast);

// The key of a free text. The same text is often in a group more than once, so it has the place.
std::string TextKey(const std::string& group, const std::string& text, const GeoPoint& place);

// A text with its distance and bearing from the radar, as the display shows them for the cursor.
std::string WithPlace(const MapSet& maps, const std::string& text, const GeoPoint& place);

} // namespace ESRDS1600
