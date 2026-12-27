#pragma once

#include "MapSet.hpp"
#include "Metar.hpp"
#include "Settings.hpp"
#include "Traffic.hpp"

#include <string>
#include <vector>

namespace ESRDS1600
{

struct Alert
{
	int number = 0;
	bool warning = false;		// red, otherwise a yellow caution
	std::string text;
};

// What the display is told about the world around it.
struct Status
{
	bool connected = false;
	std::string position;		// my position ID
	int metarQnh = 0;			// 0 is not known
	std::string metarTime;		// of the METAR it is from, as "18:20"
	bool loading = false;		// the sector file is being read
	bool sectorFound = false;
	bool dfConnected = false;
	Wind wind;					// both from the METAR
	Weather weather;
};

inline int QnhInUse(const Settings& settings, const Status& status)
{
	return settings.qnh > 0 ? settings.qnh : status.metarQnh;
}

inline const std::string& QnhTime(const Settings& settings, const Status& status)
{
	return settings.qnh > 0 ? settings.qnhTime : status.metarTime;
}

// The message box. Warnings come first.
std::vector<Alert> FindAlerts(const Settings& settings, const Status& status, const MapSet* maps, const Traffic& traffic);

} // namespace ESRDS1600
