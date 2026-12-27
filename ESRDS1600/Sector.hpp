#pragma once

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ESRDS1600
{

struct GeoPoint
{
	double lat = 0.0;
	double lon = 0.0;
};

struct Segment
{
	GeoPoint from;
	GeoPoint to;
};

typedef std::vector<Segment> LineGroup;

struct Runway
{
	std::string ident[2];
	GeoPoint threshold[2];
};

enum PointKind { AirportPoint, VorPoint, NdbPoint, FixPoint, POINT_KINDS };

// The parts of a sector file that the video maps are made from.
struct SectorData
{
	// Degrees, west positive, which is how sector files write it.
	double variation = 1.0;

	// Airports, VORs, NDBs and fixes. The first of a name counts.
	std::unordered_map<std::string, GeoPoint> points;
	std::vector<std::string> names[POINT_KINDS];

	std::unordered_map<std::string, std::vector<Runway>> runways;	// by airport

	// By "section:group". The section is GEO, AIRWAY, SID, STAR, or AIRSPACE for all three
	// ARTCC sections, because areas move between those from one cycle to the next.
	std::map<std::string, LineGroup> lines;

	// The .ese free text, by group.
	std::map<std::string, std::vector<std::pair<std::string, GeoPoint>>> freeText;
};

// Parses the .sct and, when there is one, the .ese beside it. Null when it cannot be read.
std::shared_ptr<const SectorData> LoadSector(const std::string& path);

struct SectorSource
{
	enum class From { Nowhere, Choice, Profile, Pack };
	From from = From::Nowhere;
	std::string path;
	std::string missing;	// what the user or the profile names, when that is not there
};

// Which sector file to use: the one the user chose, else the one the profile names, else the
// newest one of the UK controller pack in the first of the folders that has any. EuroScope does
// not tell which one it has open, and a profile may name none or one that has been moved. Where
// an updater has replaced a file by that of a later cycle, the newest is used.
SectorSource FindSector(const std::string& chosen, const std::string& profile, const std::vector<std::string>& packFolders);

// What to tell the user about that.
std::string Describe(const SectorSource& source, const std::string& profile);

// "N051.08.53.000" to degrees.
bool ParseCoordinate(std::string_view text, double& degrees);

} // namespace ESRDS1600
