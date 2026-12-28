#include "MapEdit.hpp"

#include "Paths.hpp"

#include <algorithm>
#include <cstring>
#include <functional>
#include <unordered_map>

namespace ESRDS1600
{
namespace
{

const char* const MISSING = "WITH:";		// before a line that gave nothing, in place of the keys that it has none of

bool StartsWith(const std::string& text, const char* start)
{
	return text.compare(0, std::char_traits<char>::length(start), start) == 0;
}

bool EndsWith(const std::string& text, const std::string& end)
{
	return text.size() >= end.size() && text.compare(text.size() - end.size(), end.size(), end) == 0;
}

// The colours and styles of what the map file does not have, after those of what it has.
std::string LookOf(const std::string& key)
{
	if (StartsWith(key, "AIRSPACE:"))
	{
		// EGD012 is a danger area, and EGPF is Glasgow.
		const std::string name = key.substr(9);
		const bool danger = name.size() > 3 && StartsWith(name, "EG") && std::strchr("DRP", name[2]) != nullptr && name[3] >= '0' && name[3] <= '9';
		return danger ? ":danger:SOLID:1" : EndsWith(name, "ATZ") ? ":zone:SOLID:1" : ":airway:SOLID:1";
	}
	return StartsWith(key, "SID:") ? ":smaa:DOT:1" : StartsWith(key, "STAR:") ? ":cta:DASH:1" : StartsWith(key, "GEO:") ? ":coast:SOLID:1" : ":airway:SOLID:1";
}

bool ByLabel(const MapChoice& left, const MapChoice& right)
{
	return left.label < right.label;
}

void EachItem(const MapChoice& choice, const std::function<void(const MapChoice&)>& visit)
{
	if (!choice.key.empty())
		visit(choice);
	for (const MapChoice& child : choice.children)
		EachItem(child, visit);
}

void AddKeys(const MapSet& maps, const std::string& layer, MapKeys& keys)
{
	for (const MapLayer& candidate : maps.layers)
		if (!candidate.name.empty() && (candidate.name == layer || (layer == RNP_LAYERS && !candidate.runway.empty())))
			for (std::size_t item : candidate.items)
				keys.insert(maps.items[item].key);
}

// The keys of all that the layers of a plan have.
MapKeys KeysOfLayers(const MapSet& maps, const MapPlan& plan)
{
	MapKeys keys;
	for (const std::string& layer : plan.layers)
		AddKeys(maps, layer, keys);
	return keys;
}

// The keys of what one line of the plan gave.
std::vector<std::string> KeysOfLine(const MapSet& maps, std::size_t map, std::size_t line)
{
	std::vector<std::string> keys;
	for (std::size_t item : maps.maps[map].with[line])
		keys.push_back(maps.items[item].key);
	if (keys.empty())
		keys.push_back(MISSING + maps.plans[map].with[line]);
	return keys;
}

// Before the first of the layers that come after it in the original, or at the end.
void AddLayer(MapPlan& plan, const MapPlan* original, const std::string& layer)
{
	if (std::find(plan.layers.begin(), plan.layers.end(), layer) != plan.layers.end())
		return;
	auto place = plan.layers.end();
	if (original != nullptr)
	{
		const auto from = std::find(original->layers.begin(), original->layers.end(), layer);
		if (from != original->layers.end())
			place = std::find_first_of(plan.layers.begin(), plan.layers.end(), from, original->layers.end());
	}
	plan.layers.insert(place, layer);
}

} // namespace

std::vector<MapChoice> ListChoices(const MapSet& maps, const SectorData* sector)
{
	std::unordered_map<std::string, const MapItem*> known;
	for (const MapItem& item : maps.items)
		known.emplace(item.key, &item);
	// Looks as in the map file, where that has it.
	const auto item = [&](const std::string& label, const std::string& key, const std::string& line)
	{
		const auto found = known.find(key);
		return MapChoice{ label, key, found != known.end() && !found->second->line.empty() ? found->second->line : line };
	};

	std::vector<MapChoice> all;
	MapChoice layers = { maps.title + " layers" };
	const auto addLayer = [&](const std::string& title, const std::string& name)
	{
		MapChoice group = { title, "", "", name };
		MapKeys seen;
		for (const MapLayer& layer : maps.layers)
			if (!layer.name.empty() && (layer.name == name || (name == RNP_LAYERS && !layer.runway.empty())))
				for (std::size_t index : layer.items)
					if (seen.insert(maps.items[index].key).second)
						group.children.push_back({ maps.items[index].label, maps.items[index].key, maps.items[index].line });
		layers.children.push_back(std::move(group));
	};
	for (const MapLayer& layer : maps.layers)
		if (!layer.name.empty())
			addLayer(layer.title, layer.name);
	if (!maps.approaches.empty())
		addLayer("RNP fixes of the runway in use", RNP_LAYERS);
	all.push_back(std::move(layers));
	if (sector == nullptr)
		return all;

	const auto finish = [&](MapChoice& group)
	{
		std::stable_sort(group.children.begin(), group.children.end(), ByLabel);
		if (!group.children.empty())
			all.push_back(std::move(group));
	};
	const auto addPoints = [&](const char* title, PointKind kind, const char* look)
	{
		MapChoice group = { title };
		for (const std::string& name : sector->names[kind])
		{
			const GeoPoint& place = sector->points.at(name);
			if (IsInReach(maps.airfield, place, place))
				group.children.push_back(item(name, "FIX:" + name, "FIX:" + name + look));
		}
		finish(group);
	};
	addPoints("Airports", AirportPoint, ":zone:FIELD:PLAIN");
	MapChoice centrelines = { "Runway centrelines" };
	for (const auto& airport : sector->runways)
	{
		const GeoPoint& place = airport.second.front().threshold[0];
		if (IsInReach(maps.airfield, place, place))
			centrelines.children.push_back(item(airport.first, "CENTRELINE:" + airport.first, "CENTRELINE:" + airport.first + ":10:centreline"));
	}
	finish(centrelines);
	addPoints("VORs", VorPoint, ":fix:OPEN:BOLD");
	addPoints("NDBs", NdbPoint, ":approach:NDB:PLAIN");
	addPoints("Fixes", FixPoint, ":fix_minor:OPEN:PLAIN");

	const std::pair<const char*, const char*> sections[] = { { "Airspace (ARTCC)", "AIRSPACE:" }, { "Airways", "AIRWAY:" },
		{ "SIDs", "SID:" }, { "STARs", "STAR:" }, { "Geography (Geo)", "GEO:" } };
	for (const auto& section : sections)
	{
		MapChoice group = { section.first };
		const std::string start = section.second;
		for (auto lines = sector->lines.lower_bound(start); lines != sector->lines.end() && StartsWith(lines->first, section.second); ++lines)
		{
			const bool near = std::any_of(lines->second.begin(), lines->second.end(), [&](const Segment& segment)
			{
				return IsInReach(maps.airfield, { std::min(segment.from.lat, segment.to.lat), std::min(segment.from.lon, segment.to.lon) },
					{ std::max(segment.from.lat, segment.to.lat), std::max(segment.from.lon, segment.to.lon) });
			});
			if (near)
				group.children.push_back(item(lines->first.substr(start.size()), lines->first, "LINES:" + lines->first + LookOf(lines->first)));
		}
		finish(group);
	}

	MapChoice texts = { "Free text" };
	for (const auto& group : sector->freeText)
	{
		const std::string look = EndsWith(group.first, "VRPs") ? ":VRP:place" : ":PLAIN:base";
		MapChoice one = { group.first, "", "TEXTS:" + group.first + look };
		MapKeys seen;
		for (const auto& text : group.second)
		{
			const std::string key = TextKey(group.first, text.first, text.second);
			if (IsInReach(maps.airfield, text.second, text.second) && seen.insert(key).second)
				one.children.push_back(item(WithPlace(maps, text.first, text.second), key, key + look));
		}
		std::stable_sort(one.children.begin(), one.children.end(), ByLabel);
		if (!one.children.empty())
			texts.children.push_back(std::move(one));
	}
	finish(texts);
	return all;
}

MapChoice ListMissing(const MapSet& maps, std::size_t map)
{
	MapChoice group = { "Not found, or too far away" };
	for (std::size_t line = 0; line < maps.plans[map].with.size(); ++line)
		if (maps.maps[map].with[line].empty())
			group.children.push_back({ maps.plans[map].with[line], KeysOfLine(maps, map, line).front(), maps.plans[map].with[line] });
	return group;
}

std::vector<MapChoice> FindChoices(const std::vector<MapChoice>& choices, const std::string& words)
{
	const std::string wanted = Lower(Trim(words));
	std::vector<MapChoice> found;
	for (const MapChoice& choice : choices)
	{
		// The titles at the top are not looked at, or "a" would find everything there is.
		const bool top = choice.key.empty() && choice.layer.empty() && choice.line.empty();
		if (wanted.empty() || (!top && Lower(choice.label).find(wanted) != std::string::npos))
		{
			found.push_back(choice);
			continue;
		}
		// Only a part of the group, which its layer or its line would show all of.
		MapChoice part = { choice.label };
		part.children = FindChoices(choice.children, wanted);
		if (!part.children.empty())
			found.push_back(std::move(part));
	}
	return found;
}

MapKeys KeysOn(const MapSet& maps, std::size_t map)
{
	MapKeys keys = KeysOfLayers(maps, maps.plans[map]);
	for (std::size_t line = 0; line < maps.plans[map].with.size(); ++line)
		for (const std::string& key : KeysOfLine(maps, map, line))
			keys.insert(key);
	for (const std::string& key : maps.plans[map].without)
		keys.erase(key);
	return keys;
}

Ticked StateOf(const MapChoice& choice, const MapKeys& shown, const MapPlan& plan)
{
	std::size_t items = 0, on = 0;
	EachItem(choice, [&](const MapChoice& item)
	{
		++items;
		on += shown.count(item.key);
	});
	// Nothing is known to be in a layer while there is no sector file.
	if (items == 0)
		return std::find(plan.layers.begin(), plan.layers.end(), choice.layer) != plan.layers.end() ? Ticked::Yes : Ticked::No;
	return on == 0 ? Ticked::No : on == items ? Ticked::Yes : Ticked::Partly;
}

MapPlan Change(const MapSet& maps, std::size_t map, const MapPlan* original, const MapChoice& choice, bool on)
{
	const MapPlan& before = maps.plans[map];
	MapPlan plan = before;
	// Layers may be under what was ticked, as they are with all of the first group.
	const std::function<void(const MapChoice&)> layers = [&](const MapChoice& group)
	{
		if (!group.layer.empty() && on)
			AddLayer(plan, original, group.layer);
		else if (!group.layer.empty())
			plan.layers.erase(std::remove(plan.layers.begin(), plan.layers.end(), group.layer), plan.layers.end());
		for (const MapChoice& child : group.children)
			layers(child);
	};
	layers(choice);

	MapKeys chosen;
	EachItem(choice, [&](const MapChoice& item) { chosen.insert(item.key); });
	const MapKeys inLayers = KeysOfLayers(maps, plan);
	const auto isIn = [](const MapKeys& keys) { return [&keys](const std::string& key) { return keys.count(key) != 0; }; };

	// A line goes when all it shows is taken off, or has come with a layer.
	MapKeys covered = inLayers;
	plan.with.clear();
	for (std::size_t line = 0; line < before.with.size(); ++line)
	{
		const std::vector<std::string> keys = KeysOfLine(maps, map, line);
		if (std::all_of(keys.begin(), keys.end(), isIn(chosen)) && (!on || std::all_of(keys.begin(), keys.end(), isIn(inLayers))))
			continue;
		plan.with.push_back(before.with[line]);
		covered.insert(keys.begin(), keys.end());
	}

	MapKeys without(before.without.begin(), before.without.end());
	if (on)
	{
		const std::function<void(const MapChoice&)> add = [&](const MapChoice& one)
		{
			if (!one.key.empty() && covered.insert(one.key).second && !one.line.empty())
				plan.with.push_back(one.line);
			if (one.key.empty() && !one.line.empty() && !one.children.empty())
			{
				MapKeys inside;
				EachItem(one, [&](const MapChoice& item) { inside.insert(item.key); });
				if (std::any_of(inside.begin(), inside.end(), [&](const std::string& key) { return covered.count(key) == 0; }))
				{
					// One line for the whole group, in place of those for parts of it.
					for (std::size_t line = 0; line < before.with.size(); ++line)
					{
						const std::vector<std::string> keys = KeysOfLine(maps, map, line);
						if (std::all_of(keys.begin(), keys.end(), isIn(inside)))
							plan.with.erase(std::remove(plan.with.begin(), plan.with.end(), before.with[line]), plan.with.end());
					}
					plan.with.push_back(one.line);
					covered.insert(inside.begin(), inside.end());
				}
			}
			for (const MapChoice& child : one.children)
				add(child);
		};
		add(choice);
		for (const std::string& key : chosen)
			without.erase(key);
	}
	else
		for (const std::string& key : chosen)
			if (covered.count(key) != 0)
				without.insert(key);

	// What nothing shows any more need not be left out. What is not in this sector file may be in the next.
	MapKeys known;
	for (const MapItem& item : maps.items)
		known.insert(item.key);
	plan.without.clear();
	for (const std::string& key : without)
		if (covered.count(key) != 0 || known.count(key) == 0)
			plan.without.push_back(key);
	std::sort(plan.without.begin(), plan.without.end());
	return plan;
}

const MapPlan* FindPlan(const std::vector<MapPlan>& plans, int number)
{
	const auto found = std::find_if(plans.begin(), plans.end(), [&](const MapPlan& plan) { return plan.number == number; });
	return found == plans.end() ? nullptr : &*found;
}

std::string WriteChanges(const std::vector<MapPlan>& plans, const std::vector<MapPlan>& originals, int qfe)
{
	std::string text;
	if (qfe >= 0)
		text += "QFE:" + std::to_string(qfe) + "\r\n";
	for (const MapPlan& original : originals)
		if (FindPlan(plans, original.number) == nullptr)
			text += "NOMAP:" + std::to_string(original.number) + "\r\n";
	for (const MapPlan& plan : plans)
	{
		const MapPlan* const original = FindPlan(originals, plan.number);
		if (original != nullptr && *original == plan)
			continue;
		text += "\r\nMAP:" + std::to_string(plan.number) + ":" + plan.name + ":";
		for (std::size_t i = 0; i < plan.layers.size(); ++i)
			text += (i == 0 ? "" : ",") + plan.layers[i];
		text += "\r\n";
		for (const std::string& line : plan.with)
			text += "WITH:" + line + "\r\n";
		for (const std::string& key : plan.without)
			text += "WITHOUT:" + key + "\r\n";
	}
	if (text.empty())
		return text;
	return "; What was changed in ESRDS1600: maps with its map editor, and the QFE by a right click on the pressure\r\n"
		"; display. Without this file all of it is as it came.\r\n"
		"; What the lines mean is in ESRDS1600_Maps.txt. The colour, line and text style of a WITH line can be\r\n"
		"; changed by hand, and .rds reload reads them. The plugin keeps such lines, but no others.\r\n" + text;
}

} // namespace ESRDS1600
