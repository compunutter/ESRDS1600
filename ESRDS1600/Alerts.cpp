#include "Alerts.hpp"

#include <algorithm>
#include <cstdio>
#include <map>

namespace ESRDS1600
{
namespace
{

// Only 28 is known from the real display. The other numbers are made up.
const int EMERGENCY = 1, DUPLICATE_CODE = 12, NETWORK_FAILED = 28, DF_FAILED = 31, MAP_FAILED = 41;

int CodeOf(const std::string& squawk)
{
	int code = 0;
	for (char digit : squawk)
		code = digit >= '0' && digit <= '7' ? code * 10 + (digit - '0') : -1000000;
	return squawk.size() == 4 ? code : -1;
}

} // namespace

std::vector<Alert> FindAlerts(const Settings& settings, const Status& status, const MapSet* maps, const Traffic& traffic)
{
	std::vector<Alert> alerts;
	std::map<int, int> own;
	for (const Target& target : traffic)
	{
		if (!target.secondary)
			continue;
		const char* meaning = target.squawk == "7700" ? "EMERGENCY" : target.squawk == "7600" ? "RADIO FAIL"
			: target.squawk == "7500" ? "HIJACK" : nullptr;
		if (meaning != nullptr)
			alerts.push_back({ EMERGENCY, true, std::string("Warning - ") + meaning + " " + target.callsign });
		const int code = CodeOf(target.squawk);
		// Two aircraft with one of the codes that are given out here is a mistake.
		if (maps != nullptr && std::any_of(maps->codes.begin(), maps->codes.end(),
			[&](const std::pair<int, int>& range) { return code >= range.first && code <= range.second; }))
			++own[code];
	}
	for (const auto& code : own)
		if (code.second > 1)
		{
			char text[40];
			std::snprintf(text, sizeof text, "Caution - Duplicate Code %04d", code.first);
			alerts.push_back({ DUPLICATE_CODE, false, text });
		}
	if (!status.connected)
		alerts.push_back({ NETWORK_FAILED, false, "Caution - Network Failed" });
	if (settings.df && !status.dfConnected)
		alerts.push_back({ DF_FAILED, false, "Caution - DF Failed" });
	if (status.loading)
		alerts.push_back({ MAP_FAILED, false, "Caution - Loading Maps" });
	else if (!status.sectorFound)
		alerts.push_back({ MAP_FAILED, false, "Caution - No Sector File" });
	else if (maps != nullptr && !maps->problems.empty())
		alerts.push_back({ MAP_FAILED, false, "Caution - Map: " + maps->problems.front() });
	return alerts;
}

} // namespace ESRDS1600
