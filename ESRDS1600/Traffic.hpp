#pragma once

#include "Sector.hpp"

#include <string>
#include <vector>

namespace ESRDS1600
{

// A copy of what EuroScope knows about one aircraft.
struct Target
{
	std::string callsign;
	std::string squawk;
	GeoPoint position;
	std::vector<GeoPoint> history;	// newest first, without the present position
	int flightLevel = 0;			// feet on 1013, which is what mode C sends
	int verticalSpeed = 0;			// feet per minute
	int groundSpeed = 0;
	double track = 0.0;				// degrees true
	bool primary = false;
	bool secondary = false;
	bool modeC = false;
	bool ident = false;

	// From the flight plan, when EuroScope has correlated one.
	bool correlated = false;
	bool mine = false;
	bool offered = false;			// a handoff to me is waiting
	std::string type, destination;
	int clearedLevel = 0;			// feet; 0 is none
};

typedef std::vector<Target> Traffic;

inline const Target* FindTarget(const Traffic& traffic, const std::string& callsign)
{
	if (callsign.empty())
		return nullptr;
	for (const Target& target : traffic)
		if (target.callsign == callsign)
			return &target;
	return nullptr;
}

} // namespace ESRDS1600
