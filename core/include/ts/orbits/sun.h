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
/**
 * @file
 * Where the Sun is: the point it is overhead and its direction from the
 * Earth's centre, for the day and night side of the globe.
 */
#ifndef TS_ORBITS_SUN_H
#define TS_ORBITS_SUN_H

#include "ts/maths/vec3.h"
#include "ts/orbits/orbitalelements.h"

namespace ts
{

/**
 * The Sun's place at one moment.
 *
 * @reentrant
 */
struct SunPosition {
  /** Its declination: the latitude it is overhead at, degrees. */
  double declinationDeg = 0.0;
  /** The longitude it is overhead at, degrees in [-180, 180). */
  double subsolarLonDeg = 0.0;
  /** The unit vector towards it from the Earth's centre (ECEF axes). */
  Vec3 directionEcef;
};

/**
 * Returns the Sun's place at @p utc, from the Astronomical Almanac's
 * low-precision formulae (the Sun's ecliptic longitude from its mean
 * longitude and anomaly, then right ascension and declination, turned to
 * the Earth's frame by Greenwich mean sidereal time). Good to about 0.01°
 * (about a kilometre on the ground) between 1950 and 2050; UTC stands in
 * for UT1 and TT (under 70 s, a few hundredths of a degree).
 */
SunPosition sunPosition(JulianDate utc);

/**
 * Returns the Sun's elevation above the horizon at the geodetic point
 * (@p latDeg, @p lonDeg) for the Sun at @p sun, degrees: the angle between
 * the horizon (the plane normal to the ellipsoid there) and the Sun's
 * direction (at the Sun's distance the Earth's centre and the point see it
 * the same way, to 0.003°).
 */
double sunElevationDeg(const SunPosition& sun, double latDeg, double lonDeg);

/**
 * The Sun's elevation at sunrise and sunset: its upper limb on the horizon,
 * with the usual allowance for refraction (34′) and its semidiameter (16′).
 */
constexpr double sunsetElevationDeg = -0.833;

/** The elevation at which nautical twilight ends: it is night. */
constexpr double nightElevationDeg = -12.0;

} // namespace ts

#endif // TS_ORBITS_SUN_H
