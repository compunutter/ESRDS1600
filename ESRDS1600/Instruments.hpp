#pragma once

#include "MapSet.hpp"
#include "Metar.hpp"
#include "Settings.hpp"

#include <windows.h>

#include <string>
#include <vector>

namespace ESRDS1600
{

// What the wind display shows. Directions are magnetic, and -1 where there is none.
struct WindReadings
{
	std::string title;			// the runway, or the airfield when none is in use
	std::string note;			// the time of the METAR
	std::string fields[4][2];	// lowest, mean, highest, and the parts along and across the runway
	std::string direction, speed;
	double arrow = -1.0;
	int from = -1, to = -1;		// clockwise, tens of degrees
	double runway = -1.0;		// heading of the runway
	bool landing = false;		// it is known from which end
};

// The runways are those in use for arrivals. The first of them counts.
WindReadings ReadingsOf(const Wind& wind, const MapSet& maps, const std::vector<std::string>& arrivals);

// What the display for temperature and pressure shows, all of it in the whole degrees and
// hectopascals of the METAR.
struct PressureReadings
{
	std::string note;			// the time of the METAR
	std::string fields[3][2];	// temperature and QNH, dewpoint and QFE, humidity and transition level
};

PressureReadings ReadingsOf(const Weather& weather, const MapSet& maps);

struct RvrReadings
{
	struct Point
	{
		std::string limit;		// ABV or BLW
		std::string value;
		std::string trend;
	};

	std::string runway;
	Point points[3];			// touchdown, middle, end
	std::string present;		// the weather
	std::string stamp;			// date and time of the METAR
};

// The time is UTC, and tells which month the METAR is of.
RvrReadings ReadingsOf(const Weather& weather, const MapSet& maps, const std::vector<std::string>& arrivals, const SYSTEMTIME& now);

// Where an instrument is, always wholly on the screen. It keeps its place there as a share of the
// room, so that it stays in its corner when the screen changes.
RECT PlaceOf(Instrument instrument, const RECT& screen, const Settings& settings);
void MoveInstrument(Instrument instrument, const RECT& screen, POINT corner, Settings& settings);

} // namespace ESRDS1600
