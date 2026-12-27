#include "Metar.hpp"

#include "TextLines.hpp"

#include <algorithm>

namespace ESRDS1600
{
namespace
{

bool AreDigits(std::string_view text)
{
	return !text.empty() && std::all_of(text.begin(), text.end(), [](char c) { return c >= '0' && c <= '9'; });
}

// Knots from "05", "112" or "P99", or -1.
int SpeedOf(std::string_view text)
{
	if (!text.empty() && text.front() == 'P')
		text.remove_prefix(1);
	return (text.size() == 2 || text.size() == 3) && AreDigits(text) ? ToInt(text) : -1;
}

// "25012KT", "25012G25KT", "VRB03KT". False for "/////KT", which stations send without a reading.
bool ReadWind(std::string_view word, Wind& wind)
{
	word.remove_suffix(2);
	const std::string_view direction = word.substr(0, 3);
	const std::size_t gust = word.find('G');
	if (word.size() < 5 || (direction != "VRB" && !(AreDigits(direction) && ToInt(direction) <= 360)))
		return false;
	const int speed = SpeedOf(word.substr(3, gust == std::string_view::npos ? gust : gust - 3));
	const int most = gust == std::string_view::npos ? 0 : SpeedOf(word.substr(gust + 1));
	if (speed < 0 || most < 0)
		return false;
	wind.known = true;
	wind.direction = direction == "VRB" || speed == 0 ? 0 : ToInt(direction);
	wind.speed = speed;
	wind.gust = most;
	return true;
}

// What follows is a forecast or a remark.
bool EndsReport(std::string_view word)
{
	return word == "TEMPO" || word == "BECMG" || word == "NOSIG" || word == "RMK";
}

// "0600", "P2000" or "M0050" at the start of the text, which is taken off it.
bool TakeRange(std::string_view& text, int& metres, char& limit)
{
	limit = 0;
	if (!text.empty() && (text.front() == 'P' || text.front() == 'M'))
	{
		limit = text.front();
		text.remove_prefix(1);
	}
	if (text.size() < 4 || !AreDigits(text.substr(0, 4)))
		return false;
	metres = ToInt(text.substr(0, 4));
	text.remove_prefix(4);
	return true;
}

// "R26/0600", "R26/P2000N", "R08L/0450V1000U", of which the lower one counts. False for the state
// of a runway, as "R26/190195", and for "R26/////".
bool ReadRvr(std::string_view word, Rvr& rvr)
{
	const std::size_t slash = word.find('/');
	if (word.front() != 'R' || (slash != 3 && slash != 4) || !AreDigits(word.substr(1, 2))
		|| (slash == 4 && word[3] != 'L' && word[3] != 'C' && word[3] != 'R'))
		return false;
	rvr.runway = std::string(word.substr(1, slash - 1));
	std::string_view rest = word.substr(slash + 1);
	if (!TakeRange(rest, rvr.metres, rvr.limit))
		return false;
	int most = 0;
	char limit = 0;
	if (!rest.empty() && rest.front() == 'V')
	{
		rest.remove_prefix(1);
		if (!TakeRange(rest, most, limit))
			return false;
	}
	if (!rest.empty() && rest.front() == '/')
		rest.remove_prefix(1);
	if (rest.empty())
		return true;
	rvr.trend = rest.front();
	return rest.size() == 1 && (rvr.trend == 'U' || rvr.trend == 'D' || rvr.trend == 'N');
}

// "-RA", "+TSRAGR", "BCFG". False for what is only in the vicinity, and for what is over, as "RERA".
bool IsPresentWeather(std::string_view word)
{
	static const std::string_view CODES = "MI PR BC DR BL SH TS FZ DZ RA SN SG PL GR GS UP BR FG FU VA DU SA HZ PO SQ FC SS DS IC ";
	if (word.front() == '+' || word.front() == '-')
		word.remove_prefix(1);
	if (word.empty() || word.size() % 2 != 0)
		return false;
	for (; !word.empty(); word.remove_prefix(2))
	{
		const std::size_t at = CODES.find(word.substr(0, 2));
		if (at == std::string_view::npos || at % 3 != 0)
			return false;
	}
	return true;
}

// "09" or "M02".
bool IsTemperature(std::string_view text)
{
	if (!text.empty() && text.front() == 'M')
		text.remove_prefix(1);
	return text.size() == 2 && AreDigits(text);
}

} // namespace

int QnhOfMetar(const std::string& metar)
{
	for (std::size_t at = metar.find('Q'); at != std::string::npos; at = metar.find('Q', at + 1))
	{
		if (at > 0 && metar[at - 1] != ' ')
			continue;
		int qnh = 0, digits = 0;
		for (std::size_t i = at + 1; i < metar.size() && metar[i] >= '0' && metar[i] <= '9'; ++i, ++digits)
			qnh = qnh * 10 + (metar[i] - '0');
		if (digits == 4 && qnh >= 850 && qnh <= 1100)
			return qnh;
	}
	return 0;
}

std::string TimeOfMetar(const std::string& metar)
{
	const std::string time = WindOfMetar(metar).time;
	return time.empty() ? time : time.substr(0, 2) + ":" + time.substr(2, 2);
}

Wind WindOfMetar(const std::string& metar)
{
	Wind wind;
	std::vector<std::string_view> words;
	Split(metar, ' ', words);
	for (std::size_t i = 0; i < words.size(); ++i)
	{
		const std::string_view word = words[i];
		if (EndsReport(word))
			break;
		if (word.size() == 7 && word.back() == 'Z' && AreDigits(word.substr(0, 6)))
			wind.time = std::string(word.substr(2));
		if (word.size() < 3 || word.substr(word.size() - 2) != "KT")
			continue;
		const std::string_view next = i + 1 < words.size() ? words[i + 1] : std::string_view();
		if (ReadWind(word, wind) && next.size() == 7 && next[3] == 'V' && AreDigits(next.substr(0, 3)) && AreDigits(next.substr(4)))
		{
			// North is 360 here, so that 0 can mean that there is none.
			const auto degrees = [](std::string_view text) { return ToInt(text) == 0 ? 360 : ToInt(text); };
			wind.from = degrees(next.substr(0, 3));
			wind.to = degrees(next.substr(4));
		}
		break;
	}
	return wind;
}

Weather WeatherOfMetar(const std::string& metar)
{
	Weather weather;
	weather.qnh = QnhOfMetar(metar);
	bool missing = false;		// a station without an observer cannot tell the present weather
	std::vector<std::string_view> words;
	Split(metar, ' ', words);
	for (std::string_view word : words)
	{
		while (!word.empty() && (word.back() == '=' || word.back() == '\r' || word.back() == '\n'))
			word.remove_suffix(1);
		if (EndsReport(word))
			break;
		if (word.empty())
			continue;
		const std::size_t slash = word.find('/');
		Rvr rvr;
		if (word.size() == 7 && word.back() == 'Z' && AreDigits(word.substr(0, 6)))
		{
			weather.day = ToInt(word.substr(0, 2));
			weather.time = std::string(word.substr(2));
		}
		else if (word == "CAVOK")
			weather.visibility = 9999;
		// The first is the one that prevails, and a later one that of the worst direction.
		else if (weather.visibility < 0 && AreDigits(word.substr(0, 4)) && (word.size() == 4 || (word.size() == 7 && word.substr(4) == "NDV")))
			weather.visibility = ToInt(word.substr(0, 4));
		else if (ReadRvr(word, rvr))
			weather.rvrs.push_back(rvr);
		else if (word == "//")
			missing = true;
		else if (IsPresentWeather(word))
			weather.present += (weather.present.empty() ? "" : " ") + std::string(word);
		else if (slash != std::string_view::npos && IsTemperature(word.substr(0, slash)))
		{
			weather.temperature = std::string(word.substr(0, slash));
			if (IsTemperature(word.substr(slash + 1)))
				weather.dewpoint = std::string(word.substr(slash + 1));
		}
	}
	if (weather.present.empty() && !missing && weather.visibility >= 0)
		weather.present = "NSW";
	return weather;
}

} // namespace ESRDS1600
