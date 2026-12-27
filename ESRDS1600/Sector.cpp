#include "Sector.hpp"

#include "Paths.hpp"
#include "TextLines.hpp"

#include <cmath>

namespace ESRDS1600
{
namespace
{

enum class Section { None, Info, Point, FrequencyPoint, Runway, Lines };

struct Token
{
	std::string_view text;
	std::size_t offset;		// where it starts in its line
};

bool IsBlank(char character)
{
	return character == ' ' || character == '\t';
}

std::string_view TrimBoth(std::string_view text)
{
	while (!text.empty() && IsBlank(text.front()))
		text.remove_prefix(1);
	while (!text.empty() && IsBlank(text.back()))
		text.remove_suffix(1);
	return text;
}

void Tokenise(std::string_view line, std::vector<Token>& tokens)
{
	tokens.clear();
	std::size_t at = 0;
	while (at < line.size())
	{
		while (at < line.size() && IsBlank(line[at]))
			++at;
		const std::size_t begin = at;
		while (at < line.size() && !IsBlank(line[at]))
			++at;
		if (at > begin)
			tokens.push_back({ line.substr(begin, at - begin), begin });
	}
}

// Files use S999.00.00.000 E999.00.00.000 for "no point here", and zeros for the same.
bool IsReal(const GeoPoint& point)
{
	return std::fabs(point.lat) <= 90.0 && std::fabs(point.lon) <= 180.0 && (point.lat != 0.0 || point.lon != 0.0);
}

class SectorParser
{
public:
	explicit SectorParser(SectorData& data) : m_Data(data) {}

	void ParseSct(const std::string& text);
	void ParseEse(const std::string& text);

private:
	void Begin(std::string_view header);
	void PointLine(std::size_t first);
	void RunwayLine();
	void SegmentLine(std::string_view line, bool last);
	bool PointFrom(std::size_t at, GeoPoint& point, bool& pending) const;

	struct Deferred
	{
		std::string group;
		std::string_view line;
	};

	SectorData& m_Data;
	std::vector<Token> m_Tokens;
	std::vector<Deferred> m_Deferred;
	std::string m_Prefix;
	std::string m_Group;
	Section m_Section = Section::None;
	PointKind m_Kind = FixPoint;
	int m_InfoLine = 0;
};

void SectorParser::Begin(std::string_view header)
{
	const std::string name = Lower(Trim(std::string(header)));
	m_Section = Section::None;
	m_Prefix.clear();
	m_Group.clear();
	m_InfoLine = 0;
	if (name == "[info]")
		m_Section = Section::Info;
	else if (name == "[fixes]")
		m_Section = Section::Point;
	else if (name == "[airport]" || name == "[vor]" || name == "[ndb]")
		m_Section = Section::FrequencyPoint;
	else if (name == "[runway]")
		m_Section = Section::Runway;
	else if (name == "[geo]")
		m_Prefix = "GEO:";
	else if (name == "[artcc]" || name == "[artcc high]" || name == "[artcc low]")
		m_Prefix = "AIRSPACE:";
	else if (name == "[low airway]" || name == "[high airway]")
		m_Prefix = "AIRWAY:";
	else if (name == "[sid]")
		m_Prefix = "SID:";
	else if (name == "[star]")
		m_Prefix = "STAR:";
	if (!m_Prefix.empty())
		m_Section = Section::Lines;
	m_Kind = name == "[airport]" ? AirportPoint : name == "[vor]" ? VorPoint : name == "[ndb]" ? NdbPoint : FixPoint;
}

void SectorParser::PointLine(std::size_t first)
{
	GeoPoint point;
	if (m_Tokens.size() < first + 2 || !ParseCoordinate(m_Tokens[first].text, point.lat)
		|| !ParseCoordinate(m_Tokens[first + 1].text, point.lon) || !IsReal(point))
		return;
	if (m_Data.points.emplace(std::string(m_Tokens[0].text), point).second)
		m_Data.names[m_Kind].push_back(std::string(m_Tokens[0].text));
}

void SectorParser::RunwayLine()
{
	// 08 26 076 256 lat lon lat lon EGTE Exeter
	if (m_Tokens.size() < 9)
		return;
	Runway runway;
	for (int end = 0; end < 2; ++end)
	{
		runway.ident[end] = std::string(m_Tokens[end].text);
		if (!ParseCoordinate(m_Tokens[4 + end * 2].text, runway.threshold[end].lat)
			|| !ParseCoordinate(m_Tokens[5 + end * 2].text, runway.threshold[end].lon)
			|| !IsReal(runway.threshold[end]))
			return;
	}
	m_Data.runways[std::string(m_Tokens[8].text)].push_back(runway);
}

// A point is a latitude and a longitude, or the name of a navaid written twice.
bool SectorParser::PointFrom(std::size_t at, GeoPoint& point, bool& pending) const
{
	const std::string_view lat = m_Tokens[at].text;
	const std::string_view lon = m_Tokens[at + 1].text;
	if (ParseCoordinate(lat, point.lat) && ParseCoordinate(lon, point.lon))
		return true;
	if (lat != lon)
		return false;
	const auto found = m_Data.points.find(std::string(lat));
	pending = found == m_Data.points.end();
	if (!pending)
		point = found->second;
	return !pending;
}

// Columns are not reliable, so the two points are found from the end of the line, before an
// optional colour. Anything in front of them names a new group; nothing in front of them
// carries the last one on.
void SectorParser::SegmentLine(std::string_view line, bool last)
{
	bool pending = false;
	for (std::size_t trailing = 0; trailing < 2 && m_Tokens.size() >= 4 + trailing; ++trailing)
	{
		const std::size_t first = m_Tokens.size() - 4 - trailing;
		Segment segment;
		if (!PointFrom(first, segment.from, pending) || !PointFrom(first + 2, segment.to, pending))
			continue;
		if (first > 0)
			m_Group = std::string(TrimBoth(line.substr(0, m_Tokens[first].offset)));
		LineGroup& group = m_Data.lines[m_Prefix + m_Group];
		if (IsReal(segment.from) && IsReal(segment.to))
			group.push_back(segment);
		return;
	}
	// The navaid sections may come later in the file. Keep the line for a second pass.
	if (pending && !last)
		m_Deferred.push_back({ m_Prefix + m_Group, line });
}

void SectorParser::ParseSct(const std::string& text)
{
	LineReader lines(text);
	std::string_view line;
	while (lines.Next(line))
	{
		const bool heading = !line.empty() && line[0] == '[';
		if (heading)
		{
			Begin(line);
			continue;
		}
		if (m_Section == Section::None)
			continue;
		line = line.substr(0, line.find(';'));
		Tokenise(line, m_Tokens);
		if (m_Tokens.empty() || line[0] == '#')
			continue;
		switch (m_Section)
		{
		case Section::Info:
			// Name, callsign, airport, latitude, longitude, NM per degree of latitude, NM per
			// degree of longitude, magnetic variation, scale.
			if (m_InfoLine++ == 7)
				m_Data.variation = ToDouble(line, m_Data.variation);
			break;
		case Section::Point: PointLine(1); break;
		case Section::FrequencyPoint: PointLine(2); break;
		case Section::Runway: RunwayLine(); break;
		default: SegmentLine(line, false); break;
		}
	}

	for (const Deferred& deferred : m_Deferred)
	{
		const std::size_t colon = deferred.group.find(':');
		m_Prefix = deferred.group.substr(0, colon + 1);
		m_Group = deferred.group.substr(colon + 1);
		Tokenise(deferred.line, m_Tokens);
		SegmentLine(deferred.line, true);
	}
	m_Deferred.clear();
}

void SectorParser::ParseEse(const std::string& text)
{
	bool freeText = false;
	std::vector<std::string_view> fields;
	LineReader lines(text);
	std::string_view line;
	while (lines.Next(line))
	{
		if (line.empty() || line[0] == ';')
			continue;
		if (line[0] == '[')
		{
			freeText = Lower(Trim(std::string(line))) == "[freetext]";
			continue;
		}
		if (!freeText)
			continue;
		// latitude:longitude:group:text
		Split(line, ':', fields);
		GeoPoint point;
		if (fields.size() < 4 || !ParseCoordinate(TrimBoth(fields[0]), point.lat)
			|| !ParseCoordinate(TrimBoth(fields[1]), point.lon) || !IsReal(point))
			continue;
		m_Data.freeText[std::string(fields[2])].emplace_back(std::string(fields[3]), point);
	}
}

} // namespace

bool ParseCoordinate(std::string_view text, double& degrees)
{
	if (text.size() < 2)
		return false;
	double sign = 0.0;
	switch (text[0])
	{
	case 'N': case 'n': case 'E': case 'e': sign = 1.0; break;
	case 'S': case 's': case 'W': case 'w': sign = -1.0; break;
	default: return false;
	}

	// Degrees, minutes, seconds, and a decimal part of the seconds of any width. Some files
	// have a stray non ASCII dot, so any non digit separates.
	double part[4] = { 0.0, 0.0, 0.0, 0.0 };
	double decimals = 1.0;
	int index = 0;
	bool digit = false;
	for (std::size_t i = 1; i < text.size(); ++i)
	{
		const char character = text[i];
		if (character >= '0' && character <= '9')
		{
			part[index] = part[index] * 10.0 + (character - '0');
			if (index == 3)
				decimals *= 10.0;
			digit = true;
		}
		else if (character == '.' || (character & 0x80) != 0)
		{
			if (digit && ++index > 3)
				return false;
			digit = false;
		}
		else
			return false;
	}
	if (index == 0)
		return false;
	degrees = sign * (part[0] + part[1] / 60.0 + (part[2] + part[3] / decimals) / 3600.0);
	return true;
}

std::shared_ptr<const SectorData> LoadSector(const std::string& path)
{
	std::string text;
	if (!ReadWholeFile(path, text) || text.empty())
		return nullptr;

	std::shared_ptr<SectorData> data = std::make_shared<SectorData>();
	SectorParser parser(*data);
	parser.ParseSct(text);

	const std::size_t dot = path.find_last_of('.');
	if (dot != std::string::npos && ReadWholeFile(path.substr(0, dot) + ".ese", text))
		parser.ParseEse(text);
	return data;
}

namespace
{

// The sector file a profile names, whether it is there or not.
std::string SectorNamedBy(const std::string& profile)
{
	std::string text;
	if (profile.empty() || !ReadWholeFile(profile, text))
		return std::string();

	// Only this one line is looked at. The rest of a profile holds the user's login.
	LineReader lines(text);
	std::string_view line, section, key, value;
	while (lines.Next(line))
		if (SplitThree(line, '\t', section, key, value) && section == "Settings" && key == "sector")
			return ResolveReference(DirectoryOf(FullPath(profile)), std::string(value));
	return std::string();
}

} // namespace

SectorSource FindSector(const std::string& chosen, const std::string& profile, const std::vector<std::string>& packFolders)
{
	SectorSource source;
	const std::pair<SectorSource::From, std::string> named[] = {
		{ SectorSource::From::Choice, chosen }, { SectorSource::From::Profile, SectorNamedBy(profile) } };
	for (const auto& name : named)
	{
		if (name.second.empty())
			continue;
		source.path = FileExists(name.second) ? name.second : NewestSectorLike(name.second);
		source.from = name.first;
		if (!source.path.empty())
			return source;
		if (source.missing.empty())
			source.missing = name.second;
	}
	source.from = SectorSource::From::Pack;
	for (const std::string& folder : packFolders)
	{
		source.path = NewestSectorLike(folder + "\\UK_.sct");
		if (!source.path.empty())
			return source;
	}
	source.from = SectorSource::From::Nowhere;
	return source;
}

std::string Describe(const SectorSource& source, const std::string& profile)
{
	std::string text;
	if (!source.missing.empty())
		text = "There is no " + source.missing + ". ";
	else if (source.from == SectorSource::From::Pack || source.from == SectorSource::From::Nowhere)
		text = profile.empty() ? "The open profile is not known. " : "No sector file is named in " + profile + ". ";
	if (source.from == SectorSource::From::Nowhere)
		return text + "Type .rds sector to choose the sector file for the maps.";
	return text + "The maps are from " + source.path;
}

} // namespace ESRDS1600
