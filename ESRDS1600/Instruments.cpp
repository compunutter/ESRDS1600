#include "Instruments.hpp"

#include "Geo.hpp"
#include "Label.hpp"
#include "TextLines.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace ESRDS1600
{
namespace
{

// "H08", as the real one writes it.
std::string Part(double knots, char positive, char negative)
{
	char text[16];
	std::snprintf(text, sizeof text, "%c%02ld", knots < 0.0 ? negative : positive, std::lround(std::fabs(knots)));
	return text;
}

// The real one shows whole tens of degrees too.
int Tens(double degrees)
{
	const int tens = static_cast<int>(std::lround(WholeTurn(degrees) / 10.0)) * 10 % 360;
	return tens == 0 ? 360 : tens;
}

std::string ThreeDigits(int degrees)
{
	char text[16];
	std::snprintf(text, sizeof text, "%03d", degrees);
	return text;
}

// Degrees from "09" or "M02".
int Celsius(const std::string& text)
{
	return text.front() == 'M' ? -ToInt(text.substr(1)) : ToInt(text);
}

// Of the saturated air, by the formula of Magnus. Only the ratio of two of them is used.
double VapourPressure(double celsius)
{
	return std::exp(17.62 * celsius / (243.12 + celsius));
}

const int MOST_RVR = 2000, LEAST_RVR = 50;		// metres, which the display at Exeter can show
const char* const NO_READING = "/////";

RvrReadings::Point PointOf(const Weather& weather, const std::string& runway)
{
	RvrReadings::Point point;
	const auto rvr = std::find_if(weather.rvrs.begin(), weather.rvrs.end(), [&](const Rvr& one) { return one.runway == runway; });
	if (rvr == weather.rvrs.end())
	{
		// None is reported in good visibility. The RVR is then no less than that.
		const bool good = weather.visibility >= MOST_RVR;
		point.limit = good ? "ABV" : "";
		point.value = good ? std::to_string(MOST_RVR) : NO_READING;
		return point;
	}
	point.limit = rvr->limit == 'P' || rvr->metres > MOST_RVR ? "ABV" : rvr->limit == 'M' || rvr->metres < LEAST_RVR ? "BLW" : "";
	point.value = std::to_string(std::clamp(rvr->metres, LEAST_RVR, MOST_RVR));
	if (point.limit.empty())
		point.trend = rvr->trend == 'U' ? "+" : rvr->trend == 'D' ? "-" : rvr->trend == 'N' ? "=" : "";
	return point;
}

} // namespace

WindReadings ReadingsOf(const Wind& wind, const MapSet& maps, const std::vector<std::string>& arrivals)
{
	WindReadings readings;
	readings.title = maps.airfieldName;
	readings.note = wind.time.empty() ? "NO METAR" : wind.time;

	double heading = 0.0;		// true
	for (const Runway& runway : maps.runways)
		for (int end = 0; end < 2; ++end)
		{
			const bool landing = !arrivals.empty() && runway.ident[end] == arrivals.front();
			if (readings.landing || (readings.runway >= 0.0 && !landing))
				continue;
			heading = Bearing(runway.threshold[end], runway.threshold[1 - end]);
			readings.runway = WholeTurn(heading + maps.variation);
			readings.landing = landing;
			if (landing)
				readings.title = runway.ident[end];
		}
	if (!wind.known)
		return readings;

	readings.direction = wind.speed == 0 ? "" : wind.direction == 0 ? "VRB" : ThreeDigits(Tens(wind.direction + maps.variation));
	readings.speed = wind.speed == 0 ? "CALM" : std::to_string(wind.speed);
	readings.fields[1][0] = readings.direction;
	readings.fields[1][1] = readings.speed;
	if (wind.from != 0)
	{
		readings.from = Tens(wind.from + maps.variation);
		readings.to = Tens(wind.to + maps.variation);
		readings.fields[0][0] = ThreeDigits(readings.from);
		readings.fields[2][0] = ThreeDigits(readings.to);
	}
	if (wind.gust != 0)
		readings.fields[2][1] = std::to_string(wind.gust);
	if (wind.direction != 0)
	{
		readings.arrow = Tens(wind.direction + maps.variation);
		if (readings.landing)
		{
			const double angle = (wind.direction - heading) * RADIAN;
			readings.fields[3][0] = Part(wind.speed * std::cos(angle), 'H', 'T');
			readings.fields[3][1] = Part(wind.speed * std::sin(angle), 'R', 'L');
		}
	}
	return readings;
}

PressureReadings ReadingsOf(const Weather& weather, const MapSet& maps)
{
	const auto hectopascals = [](int pressure)
	{
		char text[16];
		std::snprintf(text, sizeof text, "%04d", pressure);
		return std::string(text);
	};
	PressureReadings readings;
	readings.note = weather.time.empty() ? "NO METAR" : weather.time;
	readings.fields[0][0] = weather.temperature;
	readings.fields[1][0] = weather.dewpoint;
	if (!weather.temperature.empty() && !weather.dewpoint.empty())
		readings.fields[2][0] = std::to_string(std::lround(100.0
			* std::min(1.0, VapourPressure(Celsius(weather.dewpoint)) / VapourPressure(Celsius(weather.temperature)))));
	if (weather.qnh > 0)
	{
		readings.fields[0][1] = hectopascals(weather.qnh);
		if (maps.qfe >= 0)
			readings.fields[1][1] = hectopascals(weather.qnh - maps.qfe);
		readings.fields[2][1] = std::to_string(TransitionLevel(weather.qnh, maps.transitionAltitude, maps.transitionLayer));
	}
	return readings;
}

RvrReadings ReadingsOf(const Weather& weather, const MapSet& maps, const std::vector<std::string>& arrivals, const SYSTEMTIME& now)
{
	RvrReadings readings;
	std::string ends[2];
	for (const Runway& runway : maps.runways)
		for (int end = 0; end < 2; ++end)
			if (ends[0].empty() && !arrivals.empty() && runway.ident[end] == arrivals.front())
			{
				ends[0] = runway.ident[end];
				ends[1] = runway.ident[1 - end];
			}
	readings.runway = ends[0].empty() ? "--" : ends[0];
	// The end of a runway is where the other one touches down. A METAR has nothing for the middle.
	readings.points[0] = PointOf(weather, ends[0]);
	readings.points[1] = PointOf(weather, std::string());
	readings.points[2] = PointOf(weather, ends[1]);
	readings.present = weather.present.empty() ? NO_READING : weather.present;
	if (weather.time.empty())
	{
		readings.stamp = "NO METAR";
		return readings;
	}
	const int months = now.wYear * 12 + now.wMonth - 1 + (weather.day > now.wDay + 15 ? -1 : weather.day < now.wDay - 15 ? 1 : 0);
	char text[40];
	std::snprintf(text, sizeof text, "%s:%s:00 %02d-%02d-%04d", weather.time.substr(0, 2).c_str(), weather.time.substr(2, 2).c_str(),
		weather.day, months % 12 + 1, months / 12);
	readings.stamp = text;
	return readings;
}

RECT PlaceOf(Instrument instrument, const RECT& screen, const Settings& settings)
{
	const InstrumentSettings& own = INSTRUMENTS[static_cast<int>(instrument)];
	const LONG width = screen.right - screen.left, height = screen.bottom - screen.top;
	const LONG usual = std::max<LONG>(240, std::min(width, height) * 3 / 10) * settings.windSize / 100;
	const LONG high = std::max<LONG>(1, std::min({ usual, height, width * 3 / 4 })), wide = high * 4 / 3;
	const LONG left = screen.left + std::lround((width - wide) * settings.*own.x), top = screen.top + std::lround((height - high) * settings.*own.y);
	return { left, top, left + wide, top + high };
}

void MoveInstrument(Instrument instrument, const RECT& screen, POINT corner, Settings& settings)
{
	const InstrumentSettings& own = INSTRUMENTS[static_cast<int>(instrument)];
	const RECT now = PlaceOf(instrument, screen, settings);
	const auto share = [](LONG from, LONG room) { return room <= 0 ? 0.0 : std::clamp(static_cast<double>(from) / room, 0.0, 1.0); };
	settings.*own.x = share(corner.x - screen.left, (screen.right - screen.left) - (now.right - now.left));
	settings.*own.y = share(corner.y - screen.top, (screen.bottom - screen.top) - (now.bottom - now.top));
}

} // namespace ESRDS1600
