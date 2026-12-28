#include "MapSet.hpp"

#include "Airports.hpp"
#include "Geo.hpp"
#include "Settings.hpp"
#include "TextLines.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <unordered_map>

namespace ESRDS1600
{
namespace
{

// Long coastlines are cut up, so that the parts off the screen can be passed over.
const std::size_t LONGEST_LINE = 200;

// A large circle is made of pieces of this many nm, which are too short to look like straight lines.
const double LONGEST_CHORD = 0.5;

// How far a free text may have moved from one sector file to the next.
const double MOVED_NM = 3.0;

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

bool PlaceIn(std::string_view text, GeoPoint& place)
{
	std::vector<std::string_view> parts;
	Split(text, ',', parts);
	if (parts.size() != 2)
		return false;
	place = { ToDouble(parts[0]), ToDouble(parts[1]) };
	return true;
}

int Percent(std::string_view text)
{
	return std::clamp(ToInt(text, 100), 0, 100);
}

// Lines in any order and direction, put together to shapes. What is left open is closed by a straight line.
std::vector<std::vector<GeoPoint>> RingsOf(const LineGroup& segments)
{
	std::vector<std::vector<GeoPoint>> rings;
	std::vector<bool> used(segments.size());
	for (std::size_t first = 0; first < segments.size(); ++first)
	{
		if (used[first])
			continue;
		used[first] = true;
		std::vector<GeoPoint> ring = { segments[first].from, segments[first].to };
		// At the one end as far as there are any, and then at the other.
		int ends = 0;
		for (bool found = true; ends < 2 && !SamePlace(ring.front(), ring.back());)
		{
			if (!found)
				std::reverse(ring.begin(), ring.end());
			found = false;
			// Most of them come one after the other.
			for (std::size_t next = first + 1; next < segments.size() && !found; ++next)
			{
				if (used[next])
					continue;
				if (SamePlace(segments[next].from, ring.back()))
					ring.push_back(segments[next].to);
				else if (SamePlace(segments[next].to, ring.back()))
					ring.push_back(segments[next].from);
				else
					continue;
				found = used[next] = true;
			}
			ends += found ? 0 : 1;
		}
		if (ring.size() > 2)
			rings.push_back(std::move(ring));
	}
	return rings;
}

// All the same way round.
void Align(std::vector<std::vector<GeoPoint>>& rings)
{
	for (std::vector<GeoPoint>& ring : rings)
	{
		double area = 0.0;
		for (std::size_t i = 0; i < ring.size(); ++i)
		{
			const GeoPoint &here = ring[i], &next = ring[(i + 1) % ring.size()];
			area += (here.lon - ring[0].lon) * (next.lat - ring[0].lat) - (next.lon - ring[0].lon) * (here.lat - ring[0].lat);
		}
		if (area < 0.0)
			std::reverse(ring.begin(), ring.end());
	}
}

// Clockwise from one true bearing to another.
std::vector<GeoPoint> Arc(const GeoPoint& centre, double radius, double from, double to)
{
	const double turn = to > from ? to - from : to - from + 360.0;
	const int steps = std::max({ 2, static_cast<int>(std::lround(turn / 5.0)), static_cast<int>(std::ceil(turn * RADIAN * radius / LONGEST_CHORD)) });
	std::vector<GeoPoint> points;
	for (int step = 0; step <= steps; ++step)
		points.push_back(Destination(centre, from + turn * step / steps, radius));
	return points;
}

class Builder
{
public:
	Builder(MapSet& maps, const SectorData* sector) : m_Maps(maps), m_Sector(sector) {}

	void Read(const std::string& definitions);
	void AddMap(const MapPlan& plan);

private:
	void StartLayer(const std::string& name);
	std::size_t Item(const std::string& key, const std::string& label, const std::string& line);
	void Claim(std::size_t from, const std::string& key, const std::string& label, const std::string& line);

	void Header(const std::vector<std::string_view>& fields, const std::string& line);
	void Content(const std::vector<std::string_view>& fields, const std::string& line);
	void AddGroups(const std::string& section, const std::string& group, const MapLine& pen, const std::string& look);
	void AddLines(const LineGroup& segments, const MapLine& pen);
	void AddLine(MapLine line);
	void AddPath(const std::vector<std::string_view>& fields, const std::string& line);
	void AddArea(const std::vector<std::string_view>& fields, const std::string& line);
	void AddTexts(const std::vector<std::string_view>& fields, const std::string& line);
	void AddText(const std::vector<std::string_view>& fields, const std::string& line);
	void PutText(const std::string& group, const std::string& text, const GeoPoint& place, const std::string& style, const std::string& color,
		const std::string& line);
	void AddCentreline(const std::string& airport, double length, Color color, int longer);
	void AddRunways(const std::string& airport, Color color);
	void AddCircle(const std::vector<std::string_view>& fields, const std::string& line);
	void AddFill(const std::vector<std::string_view>& fields, const std::string& line);
	void AddShape(const std::vector<std::string_view>& fields, const std::string& line);
	void Put(MapFill fill, const std::string& key, const std::string& label, const std::string& line);
	void ReadSite(const std::vector<std::string_view>& fields, const std::string& line);
	bool Locate(const std::string& name, GeoPoint& position);
	Color Named(std::string_view name, const std::string& line);
	void Complain(const std::string& text) { if (!m_Quiet) m_Maps.problems.push_back(text); }

	MapSet& m_Maps;
	const SectorData* m_Sector;
	std::unordered_map<std::string, std::size_t> m_Items;	// by key
	std::set<std::size_t> m_InLayer;		// the items of the layer that is being read
	std::vector<std::size_t> m_Given;		// the items of the line that is being read
	bool m_Quiet = false;			// it does not matter if they are not there
};

void Builder::StartLayer(const std::string& name)
{
	m_Maps.layers.emplace_back();
	m_Maps.layers.back().name = m_Maps.layers.back().title = name;
	m_InLayer.clear();
}

// For something that has just been put in the layer.
std::size_t Builder::Item(const std::string& key, const std::string& label, const std::string& line)
{
	const auto added = m_Items.emplace(key, m_Maps.items.size());
	const std::size_t item = added.first->second;
	if (added.second)
		m_Maps.items.push_back({ key, label, line });
	else if (m_Maps.items[item].line.empty())
		m_Maps.items[item].line = line;
	if (m_InLayer.insert(item).second)
		m_Maps.layers.back().items.push_back(item);
	if (std::find(m_Given.begin(), m_Given.end(), item) == m_Given.end())
		m_Given.push_back(item);
	return item;
}

// The lines of the layer from a certain one on are one item. There may be none, when all are far away.
void Builder::Claim(std::size_t from, const std::string& key, const std::string& label, const std::string& line)
{
	std::vector<MapLine>& lines = m_Maps.layers.back().lines;
	if (from == lines.size())
		return;
	const std::size_t item = Item(key, label, line);
	for (; from < lines.size(); ++from)
		lines[from].item = item;
}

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
	if (IsInReach(m_Maps.airfield, line.southWest, line.northEast))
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

void Builder::AddGroups(const std::string& section, const std::string& group, const MapLine& pen, const std::string& look)
{
	if (m_Sector == nullptr)
		return;
	const auto add = [&](const std::string& key, const LineGroup& segments)
	{
		const std::size_t from = m_Maps.layers.back().lines.size();
		AddLines(segments, pen);
		Claim(from, key, key.substr(section.size() + 1), "LINES:" + key + look);
	};
	const std::string key = section + ":" + group;
	if (group.empty() || (group.front() != '*' && group.back() != '*'))
	{
		const auto found = m_Sector->lines.find(key);
		if (found == m_Sector->lines.end())
			Complain(group + " not in sector");
		else
			add(key, found->second);
		return;
	}
	bool any = false;
	const std::string start = section + ":";
	for (auto found = m_Sector->lines.lower_bound(start); found != m_Sector->lines.end() && found->first.compare(0, start.size(), start) == 0; ++found)
		if (Fits(group, std::string_view(found->first).substr(start.size())))
		{
			any = true;
			add(found->first, found->second);
		}
	if (!any)
		Complain(group + " not in sector");
}

void Builder::AddPath(const std::vector<std::string_view>& fields, const std::string& line)
{
	MapLine path;
	path.color = Named(fields[1], line);
	path.style = StyleOf(fields[2]);
	path.width = std::max(1, ToInt(fields[3], 1));
	// A name has no comma, and may be left out.
	const bool named = fields[4].find(',') == std::string_view::npos;
	const std::string name(fields[4]);
	for (std::size_t i = named ? 5 : 4; i < fields.size(); ++i)
	{
		path.points.emplace_back();
		if (!PlaceIn(fields[i], path.points.back()))
			return Complain("Not understood: " + line);
	}
	const std::size_t from = m_Maps.layers.back().lines.size();
	AddLine(std::move(path));
	Claim(from, "PATH:" + name, named ? name : "Line from " + name, line);
}

// The lines of the group have to go round it, one after the other.
void Builder::AddArea(const std::vector<std::string_view>& fields, const std::string& line)
{
	MapArea area;
	area.name = std::string(fields[4]);
	area.color = Named(fields[3], line);
	if (fields.size() == 6)
		area.percent = Percent(fields[5]);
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
	// The same item as the outline, which has the line for it.
	area.item = Item(std::string(fields[1]) + ":" + std::string(fields[2]), std::string(fields[2]), std::string());
	m_Maps.layers.back().areas.push_back(std::move(area));
}

void Builder::Put(MapFill fill, const std::string& key, const std::string& label, const std::string& line)
{
	const auto isNear = [&](const std::vector<GeoPoint>& ring)
	{
		GeoPoint southWest = ring.front(), northEast = ring.front();
		for (const GeoPoint& corner : ring)
		{
			southWest = { std::min(southWest.lat, corner.lat), std::min(southWest.lon, corner.lon) };
			northEast = { std::max(northEast.lat, corner.lat), std::max(northEast.lon, corner.lon) };
		}
		return IsInReach(m_Maps.airfield, southWest, northEast);
	};
	if (std::none_of(fill.rings.begin(), fill.rings.end(), isNear))
		return;
	Align(fill.rings);
	fill.item = Item(key, label, line);
	m_Maps.layers.back().fills.push_back(std::move(fill));
}

// A group of the sector file, or several that are filled as one.
void Builder::AddFill(const std::vector<std::string_view>& fields, const std::string& line)
{
	MapFill fill;
	fill.color = Named(fields[3], line);
	fill.percent = Percent(fields[4]);
	if (m_Sector == nullptr)
		return;
	std::vector<std::string_view> groups;
	Split(fields[2], '|', groups);
	std::string label;
	for (std::string_view group : groups)
	{
		label += (label.empty() ? "" : ", ") + std::string(group);
		const auto found = m_Sector->lines.find(std::string(fields[1]) + ":" + std::string(group));
		if (found == m_Sector->lines.end())
		{
			Complain(std::string(group) + " not in sector");
			continue;
		}
		for (std::vector<GeoPoint>& ring : RingsOf(found->second))
			fill.rings.push_back(std::move(ring));
	}
	Put(std::move(fill), "FILL:" + std::string(fields[1]) + ":" + std::string(fields[2]), label + " (filled)", line);
}

// One that is written out: a disc with its middle and radius, or a shape with its corners.
void Builder::AddShape(const std::vector<std::string_view>& fields, const std::string& line)
{
	MapFill fill;
	fill.color = Named(fields[1], line);
	fill.percent = Percent(fields[2]);
	const std::string name(fields[3]);
	std::vector<GeoPoint> places(fields.size() - (fields[0] == "DISC" ? 5 : 4));
	for (std::size_t i = 0; i < places.size(); ++i)
		if (!PlaceIn(fields[4 + i], places[i]))
			return Complain("Not understood: " + line);
	fill.rings.push_back(fields[0] == "DISC" ? Arc(places[0], ToDouble(fields[5]), 0.0, 360.0) : places);
	Put(std::move(fill), std::string(fields[0]) + ":" + name, name + " (filled)", line);
}

// The whole of it, or from one true bearing clockwise to another.
void Builder::AddCircle(const std::vector<std::string_view>& fields, const std::string& line)
{
	MapLine circle;
	circle.color = Named(fields[1], line);
	circle.style = StyleOf(fields[2]);
	circle.width = std::max(1, ToInt(fields[3], 1));
	const std::string name(fields[4]);
	GeoPoint centre;
	if (!PlaceIn(fields[5], centre))
		return Complain("Not understood: " + line);
	const bool whole = fields.size() == 7;
	circle.points = Arc(centre, ToDouble(fields[6]), whole ? 0.0 : ToDouble(fields[7]), whole ? 360.0 : ToDouble(fields[8]));
	const std::size_t from = m_Maps.layers.back().lines.size();
	AddLine(std::move(circle));
	Claim(from, "CIRCLE:" + name, name, line);
}

void Builder::AddRunways(const std::string& airport, Color color)
{
	if (m_Sector == nullptr)
		return;
	const auto found = m_Sector->runways.find(airport);
	if (found == m_Sector->runways.end())
		return Complain("No runway for " + airport);
	for (const Runway& runway : found->second)
	{
		MapLine line;
		line.color = color;
		line.points = { runway.threshold[0], runway.threshold[1] };
		AddLine(std::move(line));
	}
}

// From each threshold outwards, with a tick every mile and a longer one every few.
void Builder::AddCentreline(const std::string& airport, double length, Color color, int longer)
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
				const double half = mile % longer == 0 ? 0.30 : 0.16;
				line.points = { Destination(at, outwards - 90.0, half), Destination(at, outwards + 90.0, half) };
				AddLine(line);
			}
		}
	}
}

void Builder::PutText(const std::string& group, const std::string& text, const GeoPoint& place, const std::string& style,
	const std::string& color, const std::string& line)
{
	MapMark mark;
	mark.color = Named(color, line);
	const bool whole = style != "VRP";
	mark.symbol = whole ? Symbol::None : Symbol::Vrp;
	mark.style = style == "BOLD" ? TextStyle::Bold : TextStyle::Plain;
	mark.position = place;
	const std::size_t first = text.find_first_not_of("* ");
	mark.text = whole ? text : first != std::string::npos ? text.substr(first, 1) : std::string();
	const std::string key = TextKey(group, text, place);
	mark.item = Item(key, WithPlace(m_Maps, text, place), key + ":" + style + ":" + color);
	m_Maps.layers.back().marks.push_back(std::move(mark));
}

// One text. It is the nearest of its kind to where it was when the line was written.
void Builder::AddText(const std::vector<std::string_view>& fields, const std::string& line)
{
	if (m_Sector == nullptr)
		return;
	const std::string group(fields[1]), wanted(fields[2]);
	const GeoPoint place = { ToDouble(fields[3]), ToDouble(fields[4]) };
	const std::pair<std::string, GeoPoint>* nearest = nullptr;
	const auto found = m_Sector->freeText.find(group);
	if (found != m_Sector->freeText.end())
		for (const auto& text : found->second)
			if (text.first == wanted && DistanceNm(place, text.second) < (nearest == nullptr ? MOVED_NM : DistanceNm(place, nearest->second)))
				nearest = &text;
	if (nearest == nullptr)
		return Complain(wanted + " not in sector");
	PutText(group, wanted, nearest->second, std::string(fields[5]), std::string(fields[6]), line);
}

void Builder::AddTexts(const std::vector<std::string_view>& fields, const std::string& line)
{
	if (m_Sector == nullptr)
		return;
	bool found = false;
	for (const auto& group : m_Sector->freeText)
	{
		if (!Fits(fields[1], group.first))
			continue;
		found = true;
		for (const auto& text : group.second)
			if (IsInReach(m_Maps.airfield, text.second, text.second))
				PutText(group.first, text.first, text.second, std::string(fields[2]), std::string(fields[3]), line);
	}
	if (!found)
		Complain(std::string(fields[1]) + " not in sector");
}

void Builder::AddMap(const MapPlan& plan)
{
	VideoMap map;
	map.number = plan.number;
	map.name = plan.name;
	for (const std::string& name : plan.layers)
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
			Complain("Map " + map.name + " has no layer " + name);
	}
	if (!plan.with.empty())
	{
		StartLayer(std::string());
		map.layers.push_back(m_Maps.layers.size() - 1);
		std::vector<std::string_view> fields;
		for (const std::string& line : plan.with)
		{
			m_Given.clear();
			Split(line, ':', fields);
			if (fields[0] == "AREA")
				Complain("Only in a layer: " + line);
			else
				Content(fields, line);
			map.with.push_back(m_Given);
		}
	}
	for (const std::string& key : plan.without)
	{
		const auto item = m_Items.find(key);
		if (item != m_Items.end())
			map.without.insert(item->second);
	}
	m_Maps.maps.push_back(std::move(map));
	m_Maps.plans.push_back(plan);
}

void Builder::Header(const std::vector<std::string_view>& fields, const std::string& line)
{
	const std::string_view kind = fields[0];
	if (kind == "COLOUR" && fields.size() == 5)
	{
		const auto part = [&](std::size_t index) { return static_cast<Color>(std::clamp(ToInt(fields[index]), 0, 255)); };
		m_Maps.colors[std::string(fields[1])] = part(2) | part(3) << 8 | part(4) << 16;
	}
	else if (kind == "RADAR" && (fields.size() == 3 || fields.size() == 4))
	{
		// Its place, or that of something in the sector file.
		m_Maps.located = fields.size() == 4 || Locate(std::string(fields[1]), m_Maps.radar);
		if (fields.size() == 4)
			m_Maps.radar = { ToDouble(fields[1]), ToDouble(fields[2]) };
		m_Maps.radarRange = ToDouble(fields.back(), m_Maps.radarRange);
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
	else if ((kind == "QFE" || kind == "NAME" || kind == "RUNWAY" || kind == "TRANSITION" || kind == "CODES" || kind == "CHANNEL" || kind == "RINGS"
		|| kind == "SET") && fields.size() > 1)
		ReadSite(fields, line);
	else if ((kind == "MAP" && fields.size() == 4) || ((kind == "WITH" || kind == "WITHOUT" || kind == "NOMAP") && fields.size() > 1))
		return;		// for ReadPlans
	else if (kind == "LAYER" && (fields.size() == 2 || fields.size() == 3))
	{
		StartLayer(std::string(fields[1]));
		if (fields.size() == 3)
		{
			const std::string runway(fields[2]);
			m_Maps.layers.back().runway = runway;
			if (std::find(m_Maps.approaches.begin(), m_Maps.approaches.end(), runway) == m_Maps.approaches.end())
				m_Maps.approaches.push_back(runway);
		}
	}
	else if (kind == "IFANY" && fields.size() > 1)
	{
		m_Quiet = true;
		Content(std::vector<std::string_view>(fields.begin() + 1, fields.end()), line.substr(6));
		m_Quiet = false;
	}
	else
		Content(fields, line);
}

// What the display has to know of the airport, besides its maps.
void Builder::ReadSite(const std::vector<std::string_view>& fields, const std::string& line)
{
	const std::string_view kind = fields[0];
	if (kind == "QFE" && fields.size() == 2 && QfeOf(fields[1]) >= 0)
		m_Maps.qfe = QfeOf(fields[1]);
	else if (kind == "NAME" && fields.size() == 2)
		m_Maps.title = std::string(fields[1]);
	else if (kind == "RUNWAY" && fields.size() == 2)
	{
		// The main one comes first.
		const auto main = std::find_if(m_Maps.runways.begin(), m_Maps.runways.end(),
			[&](const Runway& runway) { return runway.ident[0] == fields[1] || runway.ident[1] == fields[1]; });
		if (main != m_Maps.runways.end())
			std::rotate(m_Maps.runways.begin(), main, main + 1);
		else if (m_Sector != nullptr)
			Complain("No runway " + std::string(fields[1]));
	}
	else if (kind == "TRANSITION" && fields.size() == 3)
	{
		m_Maps.transitionAltitude = ToInt(fields[1], m_Maps.transitionAltitude);
		m_Maps.transitionLayer = ToInt(fields[2], m_Maps.transitionLayer);
	}
	else if (kind == "CODES" && fields.size() == 3)
		m_Maps.codes.push_back({ ToInt(fields[1]), ToInt(fields[2]) });
	else if (kind == "CHANNEL" && fields.size() == 3 && (fields[1] == "PRIMARY" || fields[1] == "SSR"))
		(fields[1] == "SSR" ? m_Maps.ssrChannel : m_Maps.primaryChannel) = std::string(fields[2]);
	else if (kind == "RINGS" && fields.size() == 3)
	{
		m_Maps.ringStyle = fields[1] == "DASH" ? LineStyle::ShortDash : LineStyle::Dot;
		m_Maps.ringNumbers = fields[2] == "NUMBERED";
	}
	else if (kind == "SET" && fields.size() == 3)
	{
		const std::string name(fields[1]);
		const std::vector<std::string>& names = Settings::Names();
		if (std::find(names.begin(), names.end(), name) == names.end())
			return Complain("No setting " + name);
		m_Maps.usual.push_back({ name, std::string(fields[2]) });
	}
	else
		Complain("Not understood: " + line);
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
	if (kind == "TITLE" && fields.size() == 2)
		m_Maps.layers.back().title = std::string(fields[1]);
	else if (kind == "LINES" && fields.size() == 6)
	{
		MapLine pen;
		pen.color = Named(fields[3], line);
		pen.style = StyleOf(fields[4]);
		pen.width = std::max(1, ToInt(fields[5], 1));
		AddGroups(std::string(fields[1]), std::string(fields[2]), pen,
			":" + std::string(fields[3]) + ":" + std::string(fields[4]) + ":" + std::string(fields[5]));
	}
	else if (kind == "PATH" && fields.size() >= 6)
		AddPath(fields, line);
	else if (kind == "AREA" && (fields.size() == 5 || fields.size() == 6))
		AddArea(fields, line);
	else if (kind == "FILL" && fields.size() == 5)
		AddFill(fields, line);
	else if ((kind == "DISC" && fields.size() == 6) || (kind == "SHAPE" && fields.size() >= 7))
		AddShape(fields, line);
	else if (kind == "CIRCLE" && (fields.size() == 7 || fields.size() == 9))
		AddCircle(fields, line);
	else if (kind == "RUNWAYS" && fields.size() == 3)
	{
		const std::string airport(fields[1]);
		const std::size_t from = m_Maps.layers.back().lines.size();
		AddRunways(airport, Named(fields[2], line));
		Claim(from, "RUNWAYS:" + airport, airport + " runways", line);
	}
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
		if (!Locate(mark.text, mark.position))
			return;
		mark.item = Item("FIX:" + mark.text, mark.text, line);
		marks.push_back(std::move(mark));
	}
	else if (kind == "MARK" && fields.size() == 6)
	{
		MapMark mark;
		const bool only = fields[1] == "TEXT" || fields[1] == "LARGE";
		mark.symbol = only ? Symbol::None : fields[1] == "STRIP" ? Symbol::Strip : fields[1] == "VRP" ? Symbol::Vrp
			: fields[1] == "MAST" ? Symbol::Mast : Symbol::Town;
		if (fields[1] == "LARGE")
			mark.style = TextStyle::Large;
		mark.position = { ToDouble(fields[2]), ToDouble(fields[3]) };
		mark.text = std::string(fields[4]);
		mark.color = Named(fields[5], line);
		const char* const what = only ? "text" : mark.symbol == Symbol::Strip ? "strip" : mark.symbol == Symbol::Vrp ? "VRP" : mark.symbol == Symbol::Mast ? "mast" : "town";
		mark.item = Item(line.substr(0, line.rfind(':')), WithPlace(m_Maps, (mark.text.empty() ? "" : mark.text + " ") + what, mark.position), line);
		marks.push_back(std::move(mark));
	}
	else if (kind == "TEXTS" && fields.size() == 4)
		AddTexts(fields, line);
	else if (kind == "TEXT" && fields.size() == 7)
		AddText(fields, line);
	else if (kind == "CENTRELINE" && (fields.size() == 4 || fields.size() == 5))
	{
		const std::string airport(fields[1]);
		const std::size_t from = m_Maps.layers.back().lines.size();
		AddCentreline(airport, ToDouble(fields[2], 10.0), Named(fields[3], line), fields.size() == 5 ? std::max(1, ToInt(fields[4], 2)) : 2);
		Claim(from, "CENTRELINE:" + airport, airport + " centreline", line);
	}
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

Color MapSet::ColorOf(const std::string& name, const std::string& otherwise) const
{
	return ColorOf(colors.count(name) != 0 ? name : otherwise);
}

const VideoMap* MapSet::Find(int number) const
{
	for (const VideoMap& map : maps)
		if (map.number == number)
			return &map;
	return nullptr;
}

bool IsInReach(const GeoPoint& airfield, const GeoPoint& southWest, const GeoPoint& northEast)
{
	const GeoPoint nearest = { std::clamp(airfield.lat, southWest.lat, northEast.lat), std::clamp(airfield.lon, southWest.lon, northEast.lon) };
	return DistanceNm(airfield, nearest) < MAP_REACH_NM;
}

std::string TextKey(const std::string& group, const std::string& text, const GeoPoint& place)
{
	char at[48];
	std::snprintf(at, sizeof at, ":%.3f:%.3f", place.lat, place.lon);
	return "TEXT:" + group + ":" + text + at;
}

std::string WithPlace(const MapSet& maps, const std::string& text, const GeoPoint& place)
{
	const int bearing = static_cast<int>(std::lround(WholeTurn(Bearing(maps.radar, place) + maps.variation)));
	char at[48];
	std::snprintf(at, sizeof at, "   %.1fnm %03d", DistanceNm(maps.radar, place), bearing == 0 ? 360 : bearing);
	return text + at;
}

int QfeOf(std::string_view text)
{
	const auto isBlank = [](char letter) { return letter == ' ' || letter == '\t'; };
	while (!text.empty() && isBlank(text.front()))
		text.remove_prefix(1);
	while (!text.empty() && isBlank(text.back()))
		text.remove_suffix(1);
	if (text.empty() || text.size() > 3 || !std::all_of(text.begin(), text.end(), [](char letter) { return letter >= '0' && letter <= '9'; }))
		return -1;
	const int qfe = ToInt(text);
	return qfe <= LARGEST_QFE ? qfe : -1;
}

int ReadQfe(const std::string& definitions)
{
	int qfe = -1;
	LineReader lines(definitions);
	std::string_view line;
	while (lines.Next(line))
		if (line.substr(0, 4) == "QFE:" && QfeOf(line.substr(4)) >= 0)
			qfe = QfeOf(line.substr(4));
	return qfe;
}

std::vector<MapPlan> ReadPlans(const std::string& definitions)
{
	std::vector<MapPlan> plans;
	int number = 0;
	const auto find = [&](int wanted)
	{
		return std::find_if(plans.begin(), plans.end(), [&](const MapPlan& plan) { return plan.number == wanted; });
	};
	LineReader lines(definitions);
	std::string_view line;
	std::vector<std::string_view> fields, names;
	while (lines.Next(line))
	{
		while (!line.empty() && (line.back() == ' ' || line.back() == '\t'))
			line.remove_suffix(1);
		Split(line, ':', fields);
		if (fields[0] == "MAP" && fields.size() == 4)
		{
			MapPlan plan;
			plan.number = number = ToInt(fields[1]);
			plan.name = std::string(fields[2]);
			Split(fields[3], ',', names);
			for (std::string_view name : names)
				if (!name.empty())
					plan.layers.push_back(std::string(name));
			const auto before = find(number);
			if (before != plans.end())
				*before = std::move(plan);
			else
				plans.push_back(std::move(plan));
		}
		else if (fields[0] == "NOMAP" && fields.size() == 2 && find(ToInt(fields[1])) != plans.end())
			plans.erase(find(ToInt(fields[1])));
		else if (fields.size() > 1 && find(number) != plans.end())
		{
			if (fields[0] == "WITH")
				find(number)->with.push_back(std::string(line.substr(5)));
			else if (fields[0] == "WITHOUT")
				find(number)->without.push_back(std::string(line.substr(8)));
		}
	}
	return plans;
}

std::shared_ptr<const MapSet> BuildMapSet(const std::string& definitions, const std::vector<MapPlan>& plans, const SectorData* sector)
{
	static std::atomic<int> s_Serial;
	std::shared_ptr<MapSet> maps = std::make_shared<MapSet>();
	maps->serial = ++s_Serial;
	if (sector != nullptr)
		maps->variation = sector->variation;
	Builder builder(*maps, sector);
	builder.Read(definitions);
	if (maps->airfieldName == FIRST_AIRPORT)
	{
		// A copy of the map file from before there were other airports does not say these.
		if (maps->title.empty())
			maps->title = "Exeter";
		if (maps->codes.empty())
			maps->codes.push_back({ 401, 450 });
		if (maps->ssrChannel.empty())
			maps->ssrChannel = "Burrington3A";
	}
	if (maps->title.empty())
		maps->title = maps->airfieldName;
	if (maps->ssrChannel.empty())
		maps->ssrChannel = "Mode 3A";
	for (const MapPlan& plan : plans)
		builder.AddMap(plan);
	return maps;
}

std::shared_ptr<const MapSet> BuildMapSet(const std::string& definitions, const SectorData* sector)
{
	return BuildMapSet(definitions, ReadPlans(definitions), sector);
}

} // namespace ESRDS1600
