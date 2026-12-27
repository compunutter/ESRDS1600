#pragma once

#include "Geo.hpp"

namespace ESRDS1600
{

struct Point
{
	double x = 0.0;
	double y = 0.0;
};

// Where places are on the screen. EuroScope's own projection is a straight scaling of latitude
// and longitude, so six numbers hold all of it, and the picture stays exactly on top of
// whatever EuroScope or another plugin draws.
class View
{
public:
	View() = default;

	// From where EuroScope says three places are. They should be far apart, because it rounds
	// to whole pixels, and not in one line.
	View(const GeoPoint (&place)[3], const Point (&screen)[3])
	{
		const double lat1 = place[1].lat - place[0].lat, lon1 = place[1].lon - place[0].lon;
		const double lat2 = place[2].lat - place[0].lat, lon2 = place[2].lon - place[0].lon;
		const double determinant = lon1 * lat2 - lon2 * lat1;
		if (std::fabs(determinant) < 1e-12)
			return;
		const auto solve = [&](double at0, double at1, double at2, double& origin, double& perLon, double& perLat)
		{
			perLon = ((at1 - at0) * lat2 - (at2 - at0) * lat1) / determinant;
			perLat = ((at2 - at0) * lon1 - (at1 - at0) * lon2) / determinant;
			origin = at0 - perLon * place[0].lon - perLat * place[0].lat;
		};
		solve(screen[0].x, screen[1].x, screen[2].x, m_X, m_XPerLon, m_XPerLat);
		solve(screen[0].y, screen[1].y, screen[2].y, m_Y, m_YPerLon, m_YPerLat);
	}

	// North up and true to scale around its centre, for the inset.
	View(const GeoPoint& centre, const Point& middle, double pixelsPerNm)
	{
		m_YPerLat = -60.0 * pixelsPerNm;
		m_XPerLon = 60.0 * pixelsPerNm * std::cos(centre.lat * RADIAN);
		m_X = middle.x - m_XPerLon * centre.lon;
		m_Y = middle.y - m_YPerLat * centre.lat;
	}

	bool IsValid() const { return std::fabs(m_XPerLon * m_YPerLat - m_XPerLat * m_YPerLon) > 1e-9; }

	Point ToScreen(const GeoPoint& place) const
	{
		return { m_X + m_XPerLon * place.lon + m_XPerLat * place.lat, m_Y + m_YPerLon * place.lon + m_YPerLat * place.lat };
	}

	GeoPoint ToPlace(const Point& screen) const
	{
		const double determinant = m_XPerLon * m_YPerLat - m_XPerLat * m_YPerLon;
		const double x = screen.x - m_X, y = screen.y - m_Y;
		return { (y * m_XPerLon - x * m_YPerLon) / determinant, (x * m_YPerLat - y * m_XPerLat) / determinant };
	}

	bool operator==(const View& other) const
	{
		return m_X == other.m_X && m_Y == other.m_Y && m_XPerLon == other.m_XPerLon && m_XPerLat == other.m_XPerLat
			&& m_YPerLon == other.m_YPerLon && m_YPerLat == other.m_YPerLat;
	}

private:
	double m_X = 0.0, m_XPerLon = 0.0, m_XPerLat = 0.0;
	double m_Y = 0.0, m_YPerLon = 0.0, m_YPerLat = 0.0;
};

} // namespace ESRDS1600
