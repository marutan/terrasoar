// SPDX-License-Identifier: GPL-2.0-or-later
/*
  Terra Soar - A virtual globe

  Copyright (C) 2026 Peter Howkins

  This program is free software; you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation; either version 2 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program; if not, see <https://www.gnu.org/licenses/>.
 */
#include "ts/orbits/sun.h"

#include <algorithm>
#include <cmath>

#include "ts/maths/angles.h"
#include "ts/orbits/earthframes.h"

namespace ts
{

SunPosition sunPosition(JulianDate utc)
{
  // Days from J2000.0 (2000 January 1, 12h).
  const double n = (utc.day - 2451545.0) + utc.fraction;
  // Mean longitude and mean anomaly, degrees.
  const double meanLongitudeDeg = std::fmod(280.460 + 0.9856474 * n, 360.0);
  const double anomaly = degToRad(std::fmod(357.528 + 0.9856003 * n, 360.0));
  // Ecliptic longitude, and the obliquity of the ecliptic.
  const double lambda = degToRad(meanLongitudeDeg + 1.915 * std::sin(anomaly) +
                                 0.020 * std::sin(2.0 * anomaly));
  const double epsilon = degToRad(23.439 - 0.0000004 * n);
  const double rightAscension =
      std::atan2(std::cos(epsilon) * std::sin(lambda), std::cos(lambda));
  const double declination = std::asin(std::sin(epsilon) * std::sin(lambda));
  // Overhead where the Greenwich hour angle is the longitude's negative.
  double lon = rightAscension - greenwichSiderealRad(utc);
  lon = std::remainder(lon, 2.0 * pi);
  if (lon >= pi) {
    lon -= 2.0 * pi;
  }
  SunPosition sun;
  sun.declinationDeg = radToDeg(declination);
  sun.subsolarLonDeg = radToDeg(lon);
  sun.directionEcef =
      Vec3{std::cos(declination) * std::cos(lon),
           std::cos(declination) * std::sin(lon), std::sin(declination)};
  return sun;
}

double sunElevationDeg(const SunPosition& sun, double latDeg, double lonDeg)
{
  const double lat = degToRad(latDeg);
  const double lon = degToRad(lonDeg);
  const Vec3 up{std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon),
                std::sin(lat)};
  return radToDeg(std::asin(std::clamp(dot(up, sun.directionEcef), -1.0, 1.0)));
}

} // namespace ts
