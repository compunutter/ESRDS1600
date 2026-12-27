#pragma once

#include <string>
#include <vector>

namespace ESRDS1600
{

// Each airport has a map file with all that is particular to it, and one for what the user changes in
// the map editor. Those that came with the plugin have the first inside the DLL as well.
struct AirportName
{
	std::string code;		// ICAO, in capitals
	std::string name;		// as "Yeovilton"
};

// The plugin was made for Exeter alone at first, so that is what a display without an airport is for.
const char* const FIRST_AIRPORT = "EGTE";

// Whether it could be one.
bool IsAirportCode(const std::string& text);

// The names of the two files. Those of Exeter are as they were when there was no other airport.
std::string MapFileOf(const std::string& airport);
std::string ChangesFileOf(const std::string& airport);

// The plugin was called ESExeter at first. The name now of one of its files from then, or nothing when
// it is not one.
std::string NewNameOf(const std::string& file);

// The airport that a map file is for by its name, or nothing.
std::string AirportOfFile(const std::string& file);

// What the NAME line of a map file says, or the code.
std::string NameIn(const std::string& definitions, const std::string& airport);

// The map file of an airport that has none, from the one for all of those.
std::string FillIn(std::string blank, const std::string& airport);

// The airport that is in the name of a profile by its code or its name, as in EGDY_RDS1600.prf or
// Exeter_RDS1600.prf, or nothing.
std::string AirportOfProfile(const std::string& profile, const std::vector<AirportName>& airports);

} // namespace ESRDS1600
