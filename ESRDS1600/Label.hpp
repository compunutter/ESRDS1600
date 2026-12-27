#pragma once

#include "Settings.hpp"
#include "Traffic.hpp"

#include <string>
#include <vector>

namespace ESRDS1600
{

const int TRANSITION_ALTITUDE = 3000;	// feet, at Exeter and most other places outside controlled airspace
const int TRANSITION_LAYER = 1000;		// feet, at Exeter

enum class Trend { None, Level, Up, Down };

struct LabelLine
{
	enum class Kind { Name, Level, Speed, Plan } kind = Kind::Name;
	std::string text;
	Trend trend = Trend::None;		// drawn after the text
};

struct Label
{
	bool reduced = false;			// only the letter that says why
	std::vector<LabelLine> lines;
};

// Feet above sea level from feet on 1013.
int AltitudeFrom(int flightLevel, int qnh);

// Flight level in hundreds of feet; 0 without a QNH. The lowest one ending in 0 or 5 that is above the
// transition altitude by at least the layer.
int TransitionLevel(int qnh, int altitude = TRANSITION_ALTITUDE, int layer = TRANSITION_LAYER);

// "A30" up to the transition altitude, "044" above it. All flight levels without a QNH.
std::string LevelText(int flightLevel, int qnh, int transitionAltitude = TRANSITION_ALTITUDE);

// One of the three codes for trouble.
bool IsEmergency(const Target& target);

// Outside the level filter, so that only its symbol and a letter show.
bool IsFiltered(const Target& target, const Settings& settings);

// "7000", or "AA00" where any digit fits.
std::string CodeText(int code);

// Kept off the display by the code filters. What the primary radar sees of it still shows. Never one
// in trouble, identing, tracked by me or on its way to me.
bool IsHidden(const Target& target, const Settings& settings);

// Whether the code filters could hide anything.
bool HidesCodes(const Settings& settings);

// What stands beside a plot. The full label is that of an aircraft under the pointer or
// selected.
Label MakeLabel(const Target& target, const Settings& settings, int qnh, bool full, int transitionAltitude = TRANSITION_ALTITUDE);

} // namespace ESRDS1600
