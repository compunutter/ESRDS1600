#include "Airports.hpp"

#include "Paths.hpp"
#include "TextLines.hpp"

#include <algorithm>

namespace ESRDS1600
{
namespace
{

const char* const START = "ESRDS1600_";
const char* const OLD_START = "ESExeter_";
const char* const BLANK = "{ICAO}";

bool IsLetter(char character)
{
	return (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z');
}

} // namespace

bool IsAirportCode(const std::string& text)
{
	return text.size() == 4 && std::all_of(text.begin(), text.end(), [](char letter) { return letter >= 'A' && letter <= 'Z'; });
}

std::string MapFileOf(const std::string& airport)
{
	return airport == FIRST_AIRPORT ? "ESRDS1600_Maps.txt" : START + airport + ".txt";
}

std::string ChangesFileOf(const std::string& airport)
{
	return airport == FIRST_AIRPORT ? "ESRDS1600_MyMaps.txt" : START + airport + "_MyMaps.txt";
}

std::string AirportOfFile(const std::string& file)
{
	const std::string name = Capitals(FileName(file)), start = Capitals(START), end = ".TXT";
	if (name.size() != start.size() + 4 + end.size() || name.compare(0, start.size(), start) != 0
		|| name.compare(name.size() - end.size(), end.size(), end) != 0)
		return std::string();
	const std::string airport = name.substr(start.size(), 4);
	// Four letters too, but the file of Exeter.
	return airport == "MAPS" ? FIRST_AIRPORT : IsAirportCode(airport) ? airport : std::string();
}

std::string NewNameOf(const std::string& file)
{
	const std::string name = Capitals(FileName(file)), start = Capitals(OLD_START);
	if (name.compare(0, start.size(), start) != 0)
		return std::string();
	const std::string rest = name.substr(start.size());
	if (rest == "MYMAPS.TXT")
		return ChangesFileOf(FIRST_AIRPORT);
	const std::string code = rest.substr(0, 4);
	if (IsAirportCode(code) && code != "MAPS" && rest.substr(4) == "_MYMAPS.TXT")
		return ChangesFileOf(code);
	const std::string airport = AirportOfFile(START + rest);
	return airport.empty() ? std::string() : MapFileOf(airport);
}

std::string NameIn(const std::string& definitions, const std::string& airport)
{
	LineReader lines(definitions);
	std::string_view line;
	while (lines.Next(line))
		if (line.substr(0, 5) == "NAME:")
			return Trim(std::string(line.substr(5)));
	return airport;
}

std::string FillIn(std::string blank, const std::string& airport)
{
	const std::size_t length = std::string(BLANK).size();
	for (std::size_t at = blank.find(BLANK); at != std::string::npos; at = blank.find(BLANK, at + airport.size()))
		blank.replace(at, length, airport);
	return blank;
}

std::string AirportOfProfile(const std::string& profile, const std::vector<AirportName>& airports)
{
	const std::string stem = Capitals(StemOf(profile));
	const auto has = [&](const std::string& word)
	{
		// As a word of its own, whatever is between the words.
		for (std::size_t at = stem.find(word); !word.empty() && at != std::string::npos; at = stem.find(word, at + 1))
			if ((at == 0 || !IsLetter(stem[at - 1])) && (at + word.size() == stem.size() || !IsLetter(stem[at + word.size()])))
				return true;
		return false;
	};
	for (const AirportName& airport : airports)
		if (has(airport.code))
			return airport.code;
	for (const AirportName& airport : airports)
		if (has(Capitals(airport.name)))
			return airport.code;
	return std::string();
}

} // namespace ESRDS1600
