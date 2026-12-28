#pragma once

#include "MapSet.hpp"

#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

namespace ESRDS1600
{

// Something to tick in the map editor: an item, or a group of them.
struct MapChoice
{
	std::string label;
	std::string key;				// of an item; empty for a group
	std::string line;				// of the map file, that shows it. A group may have one for all that is in it
	std::string layer;				// the layer that a group is
	std::vector<MapChoice> children;
};

enum class Ticked { No, Partly, Yes };

typedef std::unordered_set<std::string> MapKeys;

// The layers of the map file, and then all that the sector file has near the airfield.
std::vector<MapChoice> ListChoices(const MapSet& maps, const SectorData* sector);

// What is in the plan of a map and was not found.
MapChoice ListMissing(const MapSet& maps, std::size_t map);

// Those with the words in them. A group that has them is there with all that is in it.
std::vector<MapChoice> FindChoices(const std::vector<MapChoice>& choices, const std::string& words);

// The keys of all that a map shows. The RNP fixes count, whichever runway is in use.
MapKeys KeysOn(const MapSet& maps, std::size_t map);
Ticked StateOf(const MapChoice& choice, const MapKeys& shown, const MapPlan& plan);

// The plan of a map with something put on it or taken off. Layers go back to where the original has them.
MapPlan Change(const MapSet& maps, std::size_t map, const MapPlan* original, const MapChoice& choice, bool on);

const MapPlan* FindPlan(const std::vector<MapPlan>& plans, int number);

// For the file of the user: only what is not as in the original. Empty when all of it is. The QFE is the
// user's own, or -1.
std::string WriteChanges(const std::vector<MapPlan>& plans, const std::vector<MapPlan>& originals, int qfe = -1);

} // namespace ESRDS1600
