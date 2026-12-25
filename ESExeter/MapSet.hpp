#pragma once

#include "Sector.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ESExeter
{

typedef unsigned long Color;	// as COLORREF

enum class LineStyle { Solid, Dash, Dot };
enum class Symbol { None, Fix, FilledFix, Ndb, Field, Town, Strip, Vrp, Mast };		// without one, the text is in its place
enum class TextStyle { None, Plain, Bold };
enum class TextSide { Right, Above, Below, BelowLeft };		// of the symbol

struct MapLine
{
	Color color = 0;
	LineStyle style = LineStyle::Solid;
	int width = 1;
	std::vector<GeoPoint> points;
	GeoPoint southWest, northEast;
};

struct MapMark
{
	Symbol symbol = Symbol::Fix;
	Color color = 0;
	GeoPoint position;
	std::string text;
	TextStyle style = TextStyle::Plain;
	TextSide side = TextSide::Right;
};

// Filled while it is active.
struct MapArea
{
	std::string name;
	Color color = 0;
	std::vector<GeoPoint> corners;
	std::size_t number = 0;			// its place in MapSet::areas
};

struct MapLayer
{
	std::string name;
	std::string runway;				// whose approach it shows, or empty
	std::vector<MapLine> lines;
	std::vector<MapMark> marks;
	std::vector<MapArea> areas;
};

struct VideoMap
{
	int number = 0;
	std::string name;
	std::vector<std::size_t> layers;
	std::vector<std::size_t> approaches;		// layers of which only those asked for are shown
};

// Everything on the display that does not move, made from the map file and the sector file.
struct MapSet
{
	std::map<std::string, Color> colors;
	std::vector<MapLayer> layers;
	std::vector<VideoMap> maps;
	std::vector<Runway> runways;
	std::vector<std::string> approaches;		// the runways that have a layer
	std::vector<std::string> areas;				// names of the areas that can be active
	std::string airfieldName;
	GeoPoint airfield;
	int qfe = 0;						// hPa less than the QNH; 0 is not known
	GeoPoint radar;
	double radarRange = 60.0;
	double variation = 1.0;				// degrees, west positive
	std::vector<std::string> problems;	// names that were not found, and lines that make no sense

	Color ColorOf(const std::string& name) const;
	const VideoMap* Find(int number) const;
};

// Without a sector file only the marks that carry their own position are there.
std::shared_ptr<const MapSet> BuildMapSet(const std::string& definitions, const SectorData* sector);

} // namespace ESExeter
