#include "MapSet.hpp"

#include "Geo.hpp"
#include "TextLines.hpp"

#include <algorithm>

namespace ESExeter
{
namespace
{

// Nothing further than this from the airfield can matter to it.
const double REACH_NM = 150.0;

// Long coastlines are cut up, so that the parts off the screen can be passed over.
const std::size_t LONGEST_LINE = 200;

// In a map, it stands for the layers of all runways.
const char* const RNP_LAYERS = "rnp";

bool SamePlace(const GeoPoint& left, const GeoPoint& right)
{
	return std::fabs(left.lat - right.lat) < 1e-7 && std::fabs(left.lon - right.lon) < 1e-7;
}

LineStyle StyleOf(std::string_view name)
{
	return name == "DASH" ? LineStyle::Dash : name == "DOT" ? LineStyle::Dot : LineStyle::Solid;
}

// A * at the beginning or the end of the pattern stands for anything.
bool Fits(std::string_view pattern, std::string_view name)
{
	const bool before = !pattern.empty() && pattern.front() == '*';
	pattern.remove_prefix(before ? 1 : 0);
	const bool after = !pattern.empty() && pattern.back() == '*';
	pattern.remove_suffix(after ? 1 : 0);
	if (name.size() < pattern.size())
		return false;
	if (before && after)
		return name.find(pattern) != std::string_view::npos;
	return (before ? name.substr(name.size() - pattern.size()) : after ? name.substr(0, pattern.size()) : name) == pattern;
}

class Builder
{
public:
	Builder(MapSet& maps, const SectorData* sector) : m_Maps(maps), m_Sector(sector) {}

	void Read(const std::string& definitions);

private:
	void Header(const std::vector<std::string_view>& fields, const std::string& line);
	void Content(const std::vector<std::string_view>& fields, const std::string& line);
	void AddGroups(const std::string& section, const std::string& group, const MapLine& pen);
	void AddLines(const LineGroup& segments, const MapLine& pen);
	void AddLine(MapLine line);
	void AddPath(const std::vector<std::string_view>& fields, const std::string& line);
	void AddArea(const std::vector<std::string_view>& fields, const std::string& line);
	void AddTexts(const std::vector<std::string_view>& fields, const std::string& line);
	void AddMap(const std::vector<std::string_view>& fields);
	void AddCentreline(const std::string& airport, double length, Color color);
	bool Locate(const std::string& name, GeoPoint& position);
	Color Named(std::string_view name, const std::string& line);
	void Complain(const std::string& text) { m_Maps.problems.push_back(text); }

	MapSet& m_Maps;
	const SectorData* m_Sector;
};

Color Builder::Named(std::string_view name, const std::string& line)
{
	const auto found = m_Maps.colors.find(std::string(name));
	if (found != m_Maps.colors.end())
		return found->second;
	Complain("No colour " + std::string(name) + " for " + line);
	return 0xFFFFFF;
}

bool Builder::Locate(const std::string& name, GeoPoint& position)
{
	// One message about the missing sector file is enough.
	if (m_Sector == nullptr)
		return false;
	const auto found = m_Sector->points.find(name);
	if (found == m_Sector->points.end())
	{
		Complain(name + " not in sector");
		return false;
	}
	position = found->second;
	return true;
}

void Builder::AddLine(MapLine line)
{
	if (line.points.size() < 2)
		return;
	line.southWest = line.northEast = line.points.front();
	for (const GeoPoint& point : line.points)
	{
		line.southWest.lat = std::min(line.southWest.lat, point.lat);
		line.southWest.lon = std::min(line.southWest.lon, point.lon);
		line.northEast.lat = std::max(line.northEast.lat, point.lat);
		line.northEast.lon = std::max(line.northEast.lon, point.lon);
	}
	const GeoPoint nearest = { std::clamp(m_Maps.airfield.lat, line.southWest.lat, line.northEast.lat),
		std::clamp(m_Maps.airfield.lon, line.southWest.lon, line.northEast.lon) };
	if (DistanceNm(m_Maps.airfield, nearest) < REACH_NM)
		m_Maps.layers.back().lines.push_back(std::move(line));
}

void Builder::AddLines(const LineGroup& segments, const MapLine& pen)
{
	MapLine line = pen;
	for (const Segment& segment : segments)
	{
		if (SamePlace(segment.from, segment.to))
			continue;
		if (line.points.empty() || line.points.size() >= LONGEST_LINE || !SamePlace(line.points.back(), segment.from))
		{
			AddLine(std::move(line));
			line = pen;
			line.points.push_back(segment.from);
		}
		line.points.push_back(segment.to);
	}
	AddLine(std::move(line));
}

void Builder::AddGroups(const std::string& section, const std::string& group, const MapLine& pen)
{
	if (m_Sector == nullptr)
		return;
	const std::string key = section + ":" + group;
	if (group.empty() || group.back() != '*')
	{
		const auto found = m_Sector->lines.find(key);
		if (found == m_Sector->lines.end())
			Complain(group + " not in sector");
		else
			AddLines(found->second, pen);
		return;
	}
	const std::string start = key.substr(0, key.size() - 1);
	auto found = m_Sector->lines.lower_bound(start);
	if (found == m_Sector->lines.end() || found->first.compare(0, start.size(), start) != 0)
		Complain(group + " not in sector");
	for (; found != m_Sector->lines.end() && found->first.compare(0, start.size(), start) == 0; ++found)
		AddLines(found->second, pen);
}

void Builder::AddPath(const std::vector<std::string_view>& fields, const std::string& line)
{
	MapLine path;
	path.color = Named(fields[1], line);
	path.style = StyleOf(fields[2]);
	path.width = std::max(1, ToInt(fields[3], 1));
	std::vector<std::string_view> place;
	for (std::size_t i = 4; i < fields.size(); ++i)
	{
		Split(fields[i], ',', place);
		if (place.size() != 2)
			return Complain("Not understood: " + line);
		path.points.push_back({ ToDouble(place[0]), ToDouble(place[1]) });
	}
	AddLine(std::move(path));
}

// The lines of the group have to go round it, one after the other.
void Builder::AddArea(const std::vector<std::string_view>& fields, const std::string& line)
{
	MapArea area;
	area.name = std::string(fields[4]);
	area.color = Named(fields[3], line);
	area.number = m_Maps.areas.size();
	m_Maps.areas.push_back(area.name);
	if (m_Sector == nullptr)
		return;
	const auto found = m_Sector->lines.find(std::string(fields[1]) + ":" + std::string(fields[2]));
	if (found == m_Sector->lines.end())
		return Complain(std::string(fields[2]) + " not in sector");
	for (const Segment& segment : found->second)
	{
		if (area.corners.empty() || !SamePlace(area.corners.back(), segment.from))
			area.corners.push_back(segment.from);
		area.corners.push_back(segment.to);
	}
	m_Maps.layers.back().areas.push_back(std::move(area));
}

// From each threshold outwards, with a tick every mile, longer on the even ones.
void Builder::AddCentreline(const std::string& airport, double length, Color color)
{
	if (m_Sector == nullptr)
		return;
	const auto found = m_Sector->runways.find(airport);
	if (found == m_Sector->runways.end())
	{
		Complain("No runway for " + airport);
		return;
	}
	MapLine line;
	line.color = color;
	for (const Runway& runway : found->second)
	{
		for (int end = 0; end < 2; ++end)
		{
			const GeoPoint threshold = runway.threshold[end];
			const double outwards = Bearing(runway.threshold[1 - end], threshold);
			line.points = { threshold, Destination(threshold, outwards, length) };
			AddLine(line);
			for (int mile = 1; mile <= static_cast<int>(length + 1e-6); ++mile)
			{
				const GeoPoint at = Destination(threshold, outwards, mile);
				const double half = mile % 2 == 0 ? 0.30 : 0.16;
				line.points = { Destination(at, outwards - 90.0, half), Destination(at, outwards + 90.0, half) };
				AddLine(line);
			}
		}
	}
}

void Builder::AddTexts(const std::vector<std::string_view>& fields, const std::string& line)
{
	if (m_Sector == nullptr)
		return;
	MapMark mark;
	mark.color = Named(fields[3], line);
	const bool whole = fields[2] != "VRP";
	mark.symbol = whole ? Symbol::None : Symbol::Vrp;
	mark.style = fields[2] == "BOLD" ? TextStyle::Bold : TextStyle::Plain;
	bool found = false;
	for (const auto& group : m_Sector->freeText)
	{
		if (!Fits(fields[1], group.first))
			continue;
		found = true;
		for (const auto& text : group.second)
		{
			if (DistanceNm(m_Maps.airfield, text.second) >= REACH_NM)
				continue;
			mark.position = text.second;
			const std::size_t first = text.first.find_first_not_of("* ");
			mark.text = whole ? text.first : first != std::string::npos ? text.first.substr(first, 1) : std::string();
			m_Maps.layers.back().marks.push_back(mark);
		}
	}
	if (!found)
		Complain(std::string(fields[1]) + " not in sector");
}

void Builder::AddMap(const std::vector<std::string_view>& fields)
{
	VideoMap map;
	map.number = ToInt(fields[1]);
	map.name = std::string(fields[2]);
	std::vector<std::string_view> names;
	Split(fields[3], ',', names);
	for (std::string_view name : names)
	{
		const auto layer = std::find_if(m_Maps.layers.begin(), m_Maps.layers.end(),
			[&](const MapLayer& candidate) { return candidate.name == name; });
		if (layer != m_Maps.layers.end())
			map.layers.push_back(layer - m_Maps.layers.begin());
		else if (name == RNP_LAYERS && !m_Maps.approaches.empty())
		{
			for (std::size_t i = 0; i < m_Maps.layers.size(); ++i)
				if (!m_Maps.layers[i].runway.empty())
					map.approaches.push_back(i);
		}
		else
			Complain("Map " + map.name + " has no layer " + std::string(name));
	}
	m_Maps.maps.push_back(std::move(map));
}

void Builder::Header(const std::vector<std::string_view>& fields, const std::string& line)
{
	const std::string_view kind = fields[0];
	if (kind == "COLOUR" && fields.size() == 5)
	{
		const auto part = [&](std::size_t index) { return static_cast<Color>(std::clamp(ToInt(fields[index]), 0, 255)); };
		m_Maps.colors[std::string(fields[1])] = part(2) | part(3) << 8 | part(4) << 16;
	}
	else if (kind == "RADAR" && fields.size() == 4)
	{
		m_Maps.radar = { ToDouble(fields[1]), ToDouble(fields[2]) };
		m_Maps.radarRange = ToDouble(fields[3], m_Maps.radarRange);
		if (m_Maps.airfieldName.empty())
			m_Maps.airfield = m_Maps.radar;
	}
	else if (kind == "AIRFIELD" && fields.size() == 2)
	{
		m_Maps.airfieldName = std::string(fields[1]);
		Locate(m_Maps.airfieldName, m_Maps.airfield);
		if (m_Sector != nullptr)
		{
			const auto runways = m_Sector->runways.find(m_Maps.airfieldName);
			if (runways != m_Sector->runways.end())
				m_Maps.runways = runways->second;
		}
	}
	else if (kind == "QFE" && fields.size() == 2)
		m_Maps.qfe = ToInt(fields[1]);
	else if (kind == "MAP" && fields.size() == 4)
		AddMap(fields);
	else if (kind == "LAYER" && (fields.size() == 2 || fields.size() == 3))
	{
		m_Maps.layers.emplace_back();
		m_Maps.layers.back().name = std::string(fields[1]);
		if (fields.size() == 3)
		{
			const std::string runway(fields[2]);
			m_Maps.layers.back().runway = runway;
			if (std::find(m_Maps.approaches.begin(), m_Maps.approaches.end(), runway) == m_Maps.approaches.end())
				m_Maps.approaches.push_back(runway);
		}
	}
	else
		Content(fields, line);
}

void Builder::Content(const std::vector<std::string_view>& fields, const std::string& line)
{
	const std::string_view kind = fields[0];
	if (m_Maps.layers.empty())
	{
		Complain("Not in a layer: " + line);
		return;
	}
	std::vector<MapMark>& marks = m_Maps.layers.back().marks;
	if (kind == "LINES" && fields.size() == 6)
	{
		MapLine pen;
		pen.color = Named(fields[3], line);
		pen.style = StyleOf(fields[4]);
		pen.width = std::max(1, ToInt(fields[5], 1));
		AddGroups(std::string(fields[1]), std::string(fields[2]), pen);
	}
	else if (kind == "PATH" && fields.size() >= 6)
		AddPath(fields, line);
	else if (kind == "AREA" && fields.size() == 5)
		AddArea(fields, line);
	else if (kind == "FIX" && (fields.size() == 5 || fields.size() == 6))
	{
		MapMark mark;
		mark.text = std::string(fields[1]);
		mark.color = Named(fields[2], line);
		mark.symbol = fields[3] == "FILLED" ? Symbol::FilledFix : fields[3] == "NDB" ? Symbol::Ndb
			: fields[3] == "FIELD" ? Symbol::Field : Symbol::Fix;
		mark.style = fields[4] == "BOLD" ? TextStyle::Bold : fields[4] == "NONE" ? TextStyle::None : TextStyle::Plain;
		if (fields.size() == 6)
			mark.side = fields[5] == "ABOVE" ? TextSide::Above : fields[5] == "BELOW" ? TextSide::Below
				: fields[5] == "BELOWLEFT" ? TextSide::BelowLeft : TextSide::Right;
		if (Locate(mark.text, mark.position))
			marks.push_back(std::move(mark));
	}
	else if (kind == "MARK" && fields.size() == 6)
	{
		MapMark mark;
		mark.symbol = fields[1] == "STRIP" ? Symbol::Strip : fields[1] == "VRP" ? Symbol::Vrp
			: fields[1] == "MAST" ? Symbol::Mast : Symbol::Town;
		mark.position = { ToDouble(fields[2]), ToDouble(fields[3]) };
		mark.text = std::string(fields[4]);
		mark.color = Named(fields[5], line);
		marks.push_back(std::move(mark));
	}
	else if (kind == "TEXTS" && fields.size() == 4)
		AddTexts(fields, line);
	else if (kind == "CENTRELINE" && fields.size() == 4)
		AddCentreline(std::string(fields[1]), ToDouble(fields[2], 10.0), Named(fields[3], line));
	else
		Complain("Not understood: " + line);
}

void Builder::Read(const std::string& definitions)
{
	LineReader lines(definitions);
	std::string_view line;
	std::vector<std::string_view> fields;
	while (lines.Next(line))
	{
		while (!line.empty() && (line.back() == ' ' || line.back() == '\t'))
			line.remove_suffix(1);
		if (line.empty() || line[0] == ';')
			continue;
		Split(line, ':', fields);
		Header(fields, std::string(line));
	}
}

} // namespace

Color MapSet::ColorOf(const std::string& name) const
{
	const auto found = colors.find(name);
	return found == colors.end() ? 0xFFFFFF : found->second;
}

const VideoMap* MapSet::Find(int number) const
{
	for (const VideoMap& map : maps)
		if (map.number == number)
			return &map;
	return nullptr;
}

std::shared_ptr<const MapSet> BuildMapSet(const std::string& definitions, const SectorData* sector)
{
	std::shared_ptr<MapSet> maps = std::make_shared<MapSet>();
	if (sector != nullptr)
		maps->variation = sector->variation;
	Builder(*maps, sector).Read(definitions);
	return maps;
}

} // namespace ESExeter
