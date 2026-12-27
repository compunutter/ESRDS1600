#pragma once

#include "Sector.hpp"

#include <algorithm>
#include <cmath>

namespace ESRDS1600
{

const double PI = 3.14159265358979323846;
const double RADIAN = PI / 180.0;

// The curvature of the earth around Exeter rather than its mean radius. The readout in the wide
// photograph, 75.7 nm, needs that: the mean radius gives 75.5.
const double EARTH_RADIUS_NM = 3446.2;

// The same direction, from 0 up to 360.
inline double WholeTurn(double degrees)
{
	const double rest = std::fmod(degrees, 360.0);
	return rest < 0.0 ? rest + 360.0 : rest;
}

inline double DistanceNm(const GeoPoint& from, const GeoPoint& to)
{
	const double lat = std::sin((to.lat - from.lat) * RADIAN / 2.0);
	const double lon = std::sin((to.lon - from.lon) * RADIAN / 2.0);
	const double h = lat * lat + std::cos(from.lat * RADIAN) * std::cos(to.lat * RADIAN) * lon * lon;
	return 2.0 * EARTH_RADIUS_NM * std::asin(std::sqrt(std::min(1.0, h)));
}

// Degrees true.
inline double Bearing(const GeoPoint& from, const GeoPoint& to)
{
	const double lon = (to.lon - from.lon) * RADIAN;
	const double y = std::sin(lon) * std::cos(to.lat * RADIAN);
	const double x = std::cos(from.lat * RADIAN) * std::sin(to.lat * RADIAN)
		- std::sin(from.lat * RADIAN) * std::cos(to.lat * RADIAN) * std::cos(lon);
	return WholeTurn(std::atan2(y, x) / RADIAN);
}

inline GeoPoint Destination(const GeoPoint& from, double bearing, double nm)
{
	const double angle = nm / EARTH_RADIUS_NM;
	const double lat = from.lat * RADIAN;
	const double sinLat = std::sin(lat) * std::cos(angle) + std::cos(lat) * std::sin(angle) * std::cos(bearing * RADIAN);
	const double lon = std::atan2(std::sin(bearing * RADIAN) * std::sin(angle) * std::cos(lat),
		std::cos(angle) - std::sin(lat) * sinLat);
	return { std::asin(sinLat) / RADIAN, from.lon + lon / RADIAN };
}

} // namespace ESRDS1600
