#pragma once

#include <string>
#include <vector>

namespace ESRDS1600
{

struct Wind
{
	bool known = false;
	int direction = 0;			// degrees true, 10 to 360; 0 is calm or variable
	int speed = 0;				// knots
	int gust = 0;				// 0 is none
	int from = 0, to = 0;		// how far the direction varies, clockwise; 0 is not
	std::string time;			// of the METAR, as "1920Z"
};

// The QNH in hPa, or 0 when the METAR has none.
int QnhOfMetar(const std::string& metar);

Wind WindOfMetar(const std::string& metar);

struct Rvr
{
	std::string runway;
	int metres = 0;
	char limit = 0;				// P is more than that, M less
	char trend = 0;				// U is up, D down, N neither; 0 is not said
};

// The rest of what the displays beside the radar show.
struct Weather
{
	int day = 0;				// of the month
	std::string time;			// of the METAR, as "1920Z"
	int visibility = -1;		// metres, 9999 is ten kilometres or more; -1 is not known
	std::vector<Rvr> rvrs;
	std::string present;		// as "-RA BR", or "NSW" for none; empty is not known
	std::string temperature;	// as in the METAR: "09", "M02"
	std::string dewpoint;
	int qnh = 0;				// 0 is not known
};

Weather WeatherOfMetar(const std::string& metar);

// When it was made, as "19:20", or empty.
std::string TimeOfMetar(const std::string& metar);

} // namespace ESRDS1600
