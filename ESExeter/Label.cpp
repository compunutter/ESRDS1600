#include "Label.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ESExeter
{
namespace
{

const double FEET_PER_HPA = 27.3;
const int STEADY_FPM = 300;

std::string Format(const char* format, int value)
{
	char text[24];
	std::snprintf(text, sizeof text, format, value);
	return text;
}

int Hundreds(int feet)
{
	return static_cast<int>(std::lround(feet / 100.0));
}

} // namespace

int AltitudeFrom(int flightLevel, int qnh)
{
	return flightLevel + static_cast<int>(std::lround((qnh - 1013.25) * FEET_PER_HPA));
}

// The table in the Exeter vMATS.
int TransitionLevel(int qnh)
{
	if (qnh <= 0)
		return 0;
	return qnh >= 1050 ? 30 : qnh >= 1032 ? 35 : qnh >= 1014 ? 40 : qnh >= 995 ? 45 : qnh >= 977 ? 50 : qnh >= 959 ? 55 : 60;
}

std::string LevelText(int flightLevel, int qnh)
{
	if (qnh > 0)
	{
		const int altitude = Hundreds(AltitudeFrom(flightLevel, qnh));
		if (altitude <= TRANSITION_ALTITUDE / 100)
			return altitude < 0 ? Format("A-%02d", -altitude) : Format("A%02d", altitude);
	}
	const int level = Hundreds(flightLevel);
	return level < 0 ? Format("-%02d", -level) : Format("%03d", level);
}

bool IsEmergency(const Target& target)
{
	return target.squawk == "7500" || target.squawk == "7600" || target.squawk == "7700";
}

bool IsFiltered(const Target& target, const Settings& settings)
{
	if (settings.override || !target.modeC)
		return false;
	const int level = Hundreds(target.flightLevel);
	return (settings.upperOn && level > settings.upper) || (settings.lowerOn && level < settings.lower);
}

std::string CodeText(int code)
{
	std::string text = Format("%04d", code);
	std::replace_if(text.begin(), text.end(), [](char digit) { return digit > '7'; }, 'A');
	return text;
}

bool IsHidden(const Target& target, const Settings& settings)
{
	if (settings.override || target.mine || target.offered || target.ident || IsEmergency(target))
		return false;
	const auto fits = [&](const CodeFilter& filter)
	{
		const std::string code = CodeText(filter.code);
		return filter.code == ANY_CODE || (target.squawk.size() == code.size() && std::equal(code.begin(), code.end(), target.squawk.begin(),
			[](char wanted, char digit) { return wanted == 'A' || wanted == digit; }));
	};
	bool chosen = false, in = false;
	for (const CodeFilter& filter : settings.codes)
	{
		if (!filter.on)
			continue;
		if (filter.out && fits(filter))
			return true;
		chosen = chosen || !filter.out;
		in = in || (!filter.out && fits(filter));
	}
	return chosen && !in;
}

bool HidesCodes(const Settings& settings)
{
	bool chosen = false, all = false, out = false;
	for (const CodeFilter& filter : settings.codes)
	{
		out = out || (filter.on && filter.out);
		chosen = chosen || (filter.on && !filter.out);
		all = all || (filter.on && !filter.out && filter.code == ANY_CODE);
	}
	return out || (chosen && !all);
}

Label MakeLabel(const Target& target, const Settings& settings, int qnh, bool full)
{
	Label label;
	if (IsFiltered(target, settings) && !full && !IsEmergency(target) && !target.mine && !target.offered)
	{
		label.reduced = true;
		label.lines.push_back({ LabelLine::Kind::Name, Hundreds(target.flightLevel) > settings.upper ? "U" : "L" });
		return label;
	}

	const bool named = settings.conversion && !settings.unconverted && target.correlated && !target.callsign.empty();
	label.lines.push_back({ LabelLine::Kind::Name, named ? target.callsign : target.squawk });
	if (target.modeC)
		label.lines.push_back({ LabelLine::Kind::Level, LevelText(target.flightLevel, qnh),
			target.verticalSpeed >= STEADY_FPM ? Trend::Up : target.verticalSpeed <= -STEADY_FPM ? Trend::Down : Trend::Level });
	if (settings.speed || full)
		label.lines.push_back({ LabelLine::Kind::Speed, Format("G%d", target.groundSpeed) });
	// Without a flight plan the callsign is nowhere else to be seen.
	if (full && !named && !target.callsign.empty())
		label.lines.push_back({ LabelLine::Kind::Plan, target.callsign });
	if ((settings.plan || full) && target.correlated)
	{
		std::string plan = target.type;
		if (!target.destination.empty())
			plan += (plan.empty() ? "" : " ") + target.destination;
		if (target.clearedLevel > 0)
			plan += (plan.empty() ? "" : " ") + (target.clearedLevel <= TRANSITION_ALTITUDE
				? Format("A%02d", Hundreds(target.clearedLevel)) : Format("%03d", Hundreds(target.clearedLevel)));
		if (!plan.empty())
			label.lines.push_back({ LabelLine::Kind::Plan, plan });
	}
	return label;
}

} // namespace ESExeter
