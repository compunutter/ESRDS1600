#include "Settings.hpp"

#include "TextLines.hpp"

#include <algorithm>
#include <cstdio>

namespace ESRDS1600
{
namespace
{

// Calls the visitor with the name of each setting and the setting itself, so that saving and
// loading cannot get out of step.
template <typename SettingsType, typename Visitor>
void Visit(SettingsType& settings, Visitor&& visitor)
{
	visitor("Map", settings.map, 1, 99);
	visitor("Rnp", settings.rnp, RnpFixes::Automatic, RnpFixes::Off);
	visitor("Range", settings.range, 1.0, 250.0);
	visitor("Rings", settings.rings, 0, 50);
	visitor("SsrTrail", settings.ssrTrail, 0, 120);
	visitor("PrimaryTrail", settings.primaryTrail, 0, 120);
	visitor("Vector", settings.vector, 0, 10);
	visitor("DF", settings.df, false, true);
	visitor("SSR", settings.ssr, false, true);
	visitor("CCS", settings.conversion, false, true);
	visitor("UC", settings.unconverted, false, true);
	visitor("Override", settings.override, false, true);
	visitor("Primary", settings.primary, false, true);
	visitor("Upper", settings.upper, 0, 999);
	visitor("Lower", settings.lower, 0, 999);
	visitor("LabelSide", settings.side, LabelSide::NorthEast, LabelSide::NorthWest);
	visitor("Speed", settings.speed, false, true);
	visitor("Plan", settings.plan, false, true);
	visitor("LargeLabels", settings.largeLabels, false, true);
	visitor("Inset", settings.insetPlace, InsetPlace::FirstFinal, InsetPlace::Nothing);
	visitor("InsetMap", settings.insetMap, 0, 99);
	visitor("InsetRange", settings.insetRange, 1.0, 100.0);
	visitor("InsetLat", settings.insetLat, -90.0, 90.0);
	visitor("InsetLon", settings.insetLon, -180.0, 180.0);
	visitor("Font", settings.font, 0, FONT_CHOICES - 1);
	visitor("PanelText", settings.panelText, SMALLEST_PANEL_TEXT, LARGEST_PANEL_TEXT);
	visitor("MapText", settings.mapText, SMALLEST_TEXT, LARGEST_TEXT);
	visitor("LabelText", settings.labelText, SMALLEST_TEXT, LARGEST_TEXT);
	visitor("Smooth", settings.smooth, false, true);
	visitor("Cross", settings.cross, false, true);
	visitor("Clutter", settings.clutter, false, true);
	visitor("Monitor", settings.monitor, false, true);
	visitor("Wind", settings.wind, false, true);
	visitor("WindSize", settings.windSize, SMALLEST_INSTRUMENT, LARGEST_INSTRUMENT);
	visitor("WindX", settings.windX, 0.0, 1.0);
	visitor("WindY", settings.windY, 0.0, 1.0);
	visitor("UpperOn", settings.upperOn, false, true);
	visitor("LowerOn", settings.lowerOn, false, true);
	visitor("DangerAreas", settings.dangerAreas, 0, 65535);
	visitor("Pressure", settings.pressure, false, true);
	visitor("PressureX", settings.pressureX, 0.0, 1.0);
	visitor("PressureY", settings.pressureY, 0.0, 1.0);
	visitor("Rvr", settings.rvr, false, true);
	visitor("RvrX", settings.rvrX, 0.0, 1.0);
	visitor("RvrY", settings.rvrY, 0.0, 1.0);
	visitor("Panel", settings.panel, PanelPlace::Left, PanelPlace::Box);
	visitor("Compass", settings.compass, false, true);
	for (int i = 0; i < CODE_FILTERS; ++i)
	{
		char name[16];
		const int number = std::snprintf(name, sizeof name, "Code%02d", i + 1);
		visitor(name, settings.codes[i].code, 0, ANY_CODE);
		std::snprintf(name + number, sizeof name - number, "Out");
		visitor(name, settings.codes[i].out, false, true);
		std::snprintf(name + number, sizeof name - number, "On");
		visitor(name, settings.codes[i].on, false, true);
	}
}

std::string Text(double value)
{
	char text[40];
	std::snprintf(text, sizeof text, "%.6g", value);
	return text;
}

} // namespace

// Written out here because this compiler emits the implied one twice, and then cannot link it.
Settings::Settings() = default;

// The QNH is not saved: it would be wrong the next day.
std::vector<std::pair<std::string, std::string>> Settings::Save() const
{
	std::vector<std::pair<std::string, std::string>> values;
	Visit(*this, [&](const char* name, const auto& value, auto, auto)
	{
		values.emplace_back(name, Text(static_cast<double>(value)));
	});
	return values;
}

void Settings::Load(const std::string& name, const std::string& text)
{
	Visit(*this, [&](const char* candidate, auto& value, auto lowest, auto highest)
	{
		if (name != candidate)
			return;
		const double number = std::clamp(ToDouble(text, static_cast<double>(value)),
			static_cast<double>(lowest), static_cast<double>(highest));
		value = static_cast<std::decay_t<decltype(value)>>(number);
	});
}

void Settings::TakeLooks(const Settings& other)
{
	font = other.font;
	panelText = other.panelText;
	mapText = other.mapText;
	labelText = other.labelText;
	smooth = other.smooth;
	cross = other.cross;
	clutter = other.clutter;
	monitor = other.monitor;
	windSize = other.windSize;
	for (const InstrumentSettings& instrument : INSTRUMENTS)
	{
		this->*instrument.shown = other.*instrument.shown;
		this->*instrument.x = other.*instrument.x;
		this->*instrument.y = other.*instrument.y;
	}
}

const std::vector<std::string>& Settings::Names()
{
	static const std::vector<std::string> names = []
	{
		std::vector<std::string> list;
		for (const auto& value : Settings().Save())
			list.push_back(value.first);
		return list;
	}();
	return names;
}

} // namespace ESRDS1600
