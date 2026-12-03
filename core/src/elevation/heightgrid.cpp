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

#include "ts/elevation/heightgrid.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace ts
{

namespace
{

/** First version of the encoding; the first byte of every tile. */
constexpr char formatVersion = 1;

/** The height grid's integer code of @p heightM (see quantizedHeightM()). */
std::int32_t heightCode(double heightM)
{
  if (heightM >= -100.0) {
    return static_cast<std::int32_t>(std::lround(heightM / 2.0));
  }
  return -50 + static_cast<std::int32_t>(std::lround((heightM + 100.0) / 10.0));
}

double codeHeightM(std::int32_t code)
{
  return code >= -50 ? 2.0 * code : -100.0 + 10.0 * (code + 50);
}

/** Index of sample (@p row, @p column) in a @p samples-wide grid. */
/** How far outside a tile a sample may be rounded and still be on it. */
constexpr double edgeSlackDeg = 1e-9;

std::size_t indexOf(int32_t row, int32_t column, int32_t samples)
{
  return static_cast<std::size_t>(row) * static_cast<std::size_t>(samples) +
         static_cast<std::size_t>(column);
}

/** The prediction of value (@p row, @p column) from its decoded neighbours. */
// Row then column, as everywhere in a height grid.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
std::int32_t predicted(const std::vector<std::int32_t>& codes, int32_t samples,
                       int32_t row, int32_t column)
{
  const std::size_t n = static_cast<std::size_t>(samples);
  const std::size_t r = static_cast<std::size_t>(row);
  const std::size_t c = static_cast<std::size_t>(column);
  if (row == 0 && column == 0) {
    return 0;
  }
  if (row == 0) {
    return codes[c - 1];
  }
  if (column == 0) {
    return codes[(r - 1) * n];
  }
  return codes[r * n + c - 1] + codes[(r - 1) * n + c] -
         codes[(r - 1) * n + c - 1];
}

} // namespace

double quantizedHeightM(double heightM)
{
  return codeHeightM(heightCode(heightM));
}

QByteArray encodeHeightGrid(const std::vector<float>& heightsM, int32_t samples)
{
  const std::size_t count =
      static_cast<std::size_t>(samples) * static_cast<std::size_t>(samples);
  if (samples < 2 || heightsM.size() != count) {
    return QByteArray();
  }
  std::vector<std::int32_t> codes(count);
  for (std::size_t i = 0; i < count; ++i) {
    codes[i] = heightCode(static_cast<double>(heightsM[i]));
  }
  QByteArray residuals;
  residuals.reserve(static_cast<int32_t>(count * 2));
  for (int32_t row = 0; row < samples; ++row) {
    for (int32_t column = 0; column < samples; ++column) {
      const std::int32_t value = codes[indexOf(row, column, samples)];
      const std::int32_t residual =
          value - predicted(codes, samples, row, column);
      // Zig-zag: small magnitudes of either sign become small numbers.
      std::uint32_t zigzag = (static_cast<std::uint32_t>(residual) << 1U) ^
                             (residual < 0 ? 0xffffffffU : 0U);
      while (zigzag >= 0x80U) {
        residuals.append(static_cast<char>((zigzag & 0x7fU) | 0x80U));
        zigzag >>= 7U;
      }
      residuals.append(static_cast<char>(zigzag));
    }
  }
  QByteArray data(1, formatVersion);
  data.append(qCompress(residuals, 9));
  return data;
}

std::optional<std::vector<float>> decodeHeightGrid(const QByteArray& data,
                                                   int32_t samples)
{
  if (samples < 2 || data.size() < 2 || data.at(0) != formatVersion) {
    return std::nullopt;
  }
  const QByteArray residuals = qUncompress(data.mid(1));
  const std::size_t count =
      static_cast<std::size_t>(samples) * static_cast<std::size_t>(samples);
  std::vector<std::int32_t> codes(count);
  std::size_t position = 0;
  const std::size_t size = static_cast<std::size_t>(residuals.size());
  for (int32_t row = 0; row < samples; ++row) {
    for (int32_t column = 0; column < samples; ++column) {
      std::uint32_t zigzag = 0;
      for (uint32_t shift = 0;; shift += 7U) {
        if (position >= size || shift > 28U) {
          return std::nullopt;
        }
        const unsigned char byte = static_cast<unsigned char>(
            residuals.at(static_cast<int32_t>(position++)));
        zigzag |= static_cast<std::uint32_t>(byte & 0x7fU) << shift;
        if ((byte & 0x80U) == 0) {
          break;
        }
      }
      const std::int32_t residual = static_cast<std::int32_t>(zigzag >> 1U) ^
                                    -static_cast<std::int32_t>(zigzag & 1U);
      codes[indexOf(row, column, samples)] =
          predicted(codes, samples, row, column) + residual;
    }
  }
  if (position != size) {
    return std::nullopt;
  }
  std::vector<float> heights(count);
  for (std::size_t i = 0; i < count; ++i) {
    heights[i] = static_cast<float>(codeHeightM(codes[i]));
  }
  return heights;
}

namespace
{

/** Value (@p row, @p column) of an @p n-wide grid. */
// Row then column, as everywhere in a height grid.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
double gridValue(const std::vector<float>& values, int32_t n, int32_t row,
                 int32_t column)
{
  return static_cast<double>(values[indexOf(row, column, n)]);
}

/** Bilinear interpolation of @p values (samples² of @p tile's grid). */
std::optional<double> sampleGrid(const HeightTile& tile,
                                 const std::vector<float>& values,
                                 double latDeg, double lonDeg)
{
  const GeoRect bounds = tile.key.bounds();
  const int32_t n = tile.samples;
  if (n < 2 ||
      values.size() !=
          static_cast<std::size_t>(n) * static_cast<std::size_t>(n) ||
      latDeg < bounds.southDeg || latDeg > bounds.northDeg ||
      lonDeg < bounds.westDeg || lonDeg > bounds.eastDeg) {
    return std::nullopt;
  }
  // Grid coordinates: row 0 north, column 0 west.
  const double y = (bounds.northDeg - latDeg) / bounds.heightDeg() * (n - 1);
  const double x = (lonDeg - bounds.westDeg) / bounds.widthDeg() * (n - 1);
  const int32_t row = std::clamp(static_cast<int32_t>(std::floor(y)), 0, n - 2);
  const int32_t column =
      std::clamp(static_cast<int32_t>(std::floor(x)), 0, n - 2);
  const double fy = y - row;
  const double fx = x - column;
  const double north = gridValue(values, n, row, column) * (1.0 - fx) +
                       gridValue(values, n, row, column + 1) * fx;
  const double south = gridValue(values, n, row + 1, column) * (1.0 - fx) +
                       gridValue(values, n, row + 1, column + 1) * fx;
  return north * (1.0 - fy) + south * fy;
}

/** A height and the sea level there, metres above the ellipsoid. */
struct HeightAndSea {
  double heightM = 0.0;
  double seaM = 0.0;
  /** From an incomplete tile (HeightTile::incomplete). */
  bool incomplete = false;
};

/**
 * The height and sea level at @p point in @p tile, if it holds the point
 * (one on its edge, rounded a hair outside, is on it).
 */
std::optional<HeightAndSea> sampleOnTile(const HeightTile& tile,
                                         const GeoPoint& point)
{
  const GeoRect bounds = tile.key.bounds();
  const double lat = std::clamp(point.latDeg, bounds.southDeg, bounds.northDeg);
  const double lon = std::clamp(point.lonDeg, bounds.westDeg, bounds.eastDeg);
  if (std::abs(lat - point.latDeg) > edgeSlackDeg ||
      std::abs(lon - point.lonDeg) > edgeSlackDeg) {
    return std::nullopt;
  }
  const std::optional<double> height =
      sampleGrid(tile, tile.heightsM, lat, lon);
  if (!height) {
    return std::nullopt;
  }
  const double sea =
      tile.seaLevelM.empty()
          ? 0.0
          : sampleGrid(tile, tile.seaLevelM, lat, lon).value_or(0.0);
  return HeightAndSea{*height, sea, tile.incomplete};
}

/** The sample at @p point from the first of @p sources that holds it. */
std::optional<HeightAndSea>
firstSample(const std::vector<const HeightTile*>& sources,
            const GeoPoint& point)
{
  for (const HeightTile* source : sources) {
    if (source == nullptr) {
      continue;
    }
    const std::optional<HeightAndSea> value = sampleOnTile(*source, point);
    if (value) {
      return value;
    }
  }
  return std::nullopt;
}

} // namespace

std::optional<double> sampleHeightM(const HeightTile& tile, double latDeg,
                                    double lonDeg)
{
  return sampleGrid(tile, tile.heightsM, latDeg, lonDeg);
}

std::optional<double> sampleSeaLevelM(const HeightTile& tile, double latDeg,
                                      double lonDeg)
{
  const GeoRect bounds = tile.key.bounds();
  if (tile.seaLevelM.empty()) {
    const bool inside = latDeg >= bounds.southDeg &&
                        latDeg <= bounds.northDeg && lonDeg >= bounds.westDeg &&
                        lonDeg <= bounds.eastDeg;
    return inside ? std::optional<double>(0.0) : std::nullopt;
  }
  return sampleGrid(tile, tile.seaLevelM, latDeg, lonDeg);
}

std::optional<HeightTile>
composeHeightTile(TileKey key, int32_t samples,
                  const std::vector<const HeightTile*>& sources)
{
  HeightTile tile;
  tile.key = key;
  tile.samples = samples;
  const std::size_t count =
      static_cast<std::size_t>(samples) * static_cast<std::size_t>(samples);
  tile.heightsM.resize(count);
  const bool sea =
      std::any_of(sources.begin(), sources.end(), [](const HeightTile* t) {
        return t != nullptr && !t->seaLevelM.empty();
      });
  if (sea) {
    tile.seaLevelM.resize(count);
  }
  for (int32_t row = 0; row < samples; ++row) {
    for (int32_t column = 0; column < samples; ++column) {
      const std::optional<HeightAndSea> value =
          firstSample(sources, heightSamplePoint(key, samples, row, column));
      if (!value) {
        return std::nullopt;
      }
      const HeightAndSea sample = *value;
      const std::size_t i = indexOf(row, column, samples);
      tile.heightsM[i] = static_cast<float>(sample.heightM);
      if (sea) {
        tile.seaLevelM[i] = static_cast<float>(sample.seaM);
      }
      tile.incomplete = tile.incomplete || sample.incomplete;
    }
  }
  return tile;
}

// Size, then row and column, as everywhere in a height grid.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
GeoPoint heightSamplePoint(TileKey key, int32_t samples, int32_t row,
                           int32_t column)
{
  const GeoRect bounds = key.bounds();
  const double step = 1.0 / static_cast<double>(samples - 1);
  return GeoPoint{bounds.northDeg - bounds.heightDeg() * row * step,
                  bounds.westDeg + bounds.widthDeg() * column * step};
}

HeightTile resampleHeightTile(const HeightTile& ancestor, TileKey key,
                              int32_t samples)
{
  HeightTile tile;
  tile.key = key;
  tile.samples = samples;
  tile.heightsM.resize(static_cast<std::size_t>(samples) *
                       static_cast<std::size_t>(samples));
  for (int32_t row = 0; row < samples; ++row) {
    for (int32_t column = 0; column < samples; ++column) {
      const GeoPoint point = heightSamplePoint(key, samples, row, column);
      tile.heightsM[indexOf(row, column, samples)] = static_cast<float>(
          sampleHeightM(ancestor, point.latDeg, point.lonDeg).value_or(0.0));
    }
  }
  return tile;
}

} // namespace ts
