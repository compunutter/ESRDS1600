#include "Alerts.hpp"

#include <map>

namespace ESExeter
{
namespace
{

// The codes that Exeter gives out. Two aircraft with one of these is a mistake.
const int FIRST_CODE = 401;
const int LAST_CODE = 450;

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
		if (code >= FIRST_CODE && code <= LAST_CODE)
			++own[code];
	}
	for (const auto& code : own)
		if (code.second > 1)
			alerts.push_back({ DUPLICATE_CODE, false, "Caution - Duplicate Code 0" + std::to_string(code.first) });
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

} // namespace ESExeter
