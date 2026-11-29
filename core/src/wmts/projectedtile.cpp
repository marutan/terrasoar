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
#include "ts/wmts/projectedtile.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>
#include <map>
#include <memory>

#include <QRgb>

#include "ts/wmts/wmtscrs.h"

namespace ts
{

namespace
{

/** Returns pixel (@p x, @p y) of @p image, transparent outside it. */
QRgb pixelAt(const QImage& image, int32_t x, int32_t y, int32_t width,
             int32_t height)
{
  if (x < 0 || y < 0 || x >= width || y >= height) {
    return 0;
  }
  return reinterpret_cast<const QRgb*>(image.constScanLine(y))[x];
}

/**
 * Returns @p image's colour at (@p x, @p y) in pixel coordinates (pixel
 * centres at whole numbers), bilinear between the four pixels around it;
 * transparent outside. @p image is premultiplied ARGB32.
 */
QRgb sampleBilinear(const QImage& image, double x, double y, int32_t width,
                    int32_t height)
{
  if (!(x > -1.0) || !(y > -1.0) || !(x < width) || !(y < height)) {
    return 0;
  }
  const int32_t x0 = static_cast<int32_t>(std::floor(x));
  const int32_t y0 = static_cast<int32_t>(std::floor(y));
  const double fx = x - x0;
  const double fy = y - y0;
  const std::array<QRgb, 4> corners = {
      pixelAt(image, x0, y0, width, height),
      pixelAt(image, x0 + 1, y0, width, height),
      pixelAt(image, x0, y0 + 1, width, height),
      pixelAt(image, x0 + 1, y0 + 1, width, height)};
  const std::array<double, 4> weights = {(1 - fx) * (1 - fy), fx * (1 - fy),
                                         (1 - fx) * fy, fx * fy};
  std::array<double, 4> channels = {0.0, 0.0, 0.0, 0.0};
  for (std::size_t k = 0; k < 4; ++k) {
    channels[0] += weights.at(k) * qAlpha(corners.at(k));
    channels[1] += weights.at(k) * qRed(corners.at(k));
    channels[2] += weights.at(k) * qGreen(corners.at(k));
    channels[3] += weights.at(k) * qBlue(corners.at(k));
  }
  return qRgba(static_cast<int32_t>(std::lround(channels[1])),
               static_cast<int32_t>(std::lround(channels[2])),
               static_cast<int32_t>(std::lround(channels[3])),
               static_cast<int32_t>(std::lround(channels[0])));
}

} // namespace

std::optional<ProjectedTileGrid>
projectedTileGrid(const GeoRect& tileRect, const std::optional<GeoRect>& bounds,
                  const WmtsCrsTransform& transform)
{
  GeoRect clip = tileRect;
  if (bounds) {
    clip = GeoRect{std::max(clip.westDeg, bounds->westDeg),
                   std::max(clip.southDeg, bounds->southDeg),
                   std::min(clip.eastDeg, bounds->eastDeg),
                   std::min(clip.northDeg, bounds->northDeg)};
    if (!(clip.westDeg < clip.eastDeg) || !(clip.southDeg < clip.northDeg)) {
      return std::nullopt;
    }
  }
  ProjectedTileGrid grid;
  grid.clip = clip;
  const int32_t n = ProjectedTileGrid::cells;
  const std::size_t side = static_cast<std::size_t>(n) + 1;
  grid.points.reserve(side * side);
  for (int32_t j = 0; j <= n; ++j) {
    const double lat = clip.northDeg - clip.heightDeg() * j / n;
    for (int32_t i = 0; i <= n; ++i) {
      grid.points.emplace_back(clip.westDeg + clip.widthDeg() * i / n, lat);
    }
  }
  transform.forward(grid.points);
  bool any = false;
  GeoRect extent{std::numeric_limits<double>::max(),
                 std::numeric_limits<double>::max(),
                 std::numeric_limits<double>::lowest(),
                 std::numeric_limits<double>::lowest()};
  for (const std::pair<double, double>& point : grid.points) {
    if (std::isnan(point.first)) {
      continue;
    }
    any = true;
    extent.westDeg = std::min(extent.westDeg, point.first);
    extent.eastDeg = std::max(extent.eastDeg, point.first);
    extent.southDeg = std::min(extent.southDeg, point.second);
    extent.northDeg = std::max(extent.northDeg, point.second);
  }
  if (!any) {
    return std::nullopt;
  }
  grid.extent = extent;
  return grid;
}

QImage resampleProjectedTile(const QImage& image,
                             const ProjectedImagePlacement& placement,
                             const GeoRect& tileRect,
                             const ProjectedTileGrid& grid, int32_t sizePx)
{
  const GeoRect& clip = grid.clip;
  const int32_t n = ProjectedTileGrid::cells;
  const int32_t width = image.width();
  const int32_t height = image.height();
  QImage tile(sizePx, sizePx, QImage::Format_ARGB32_Premultiplied);
  tile.fill(Qt::transparent);
  const std::vector<std::pair<double, double>>& points = grid.points;
  for (int32_t v = 0; v < sizePx; ++v) {
    const double lat =
        tileRect.northDeg - (v + 0.5) * tileRect.heightDeg() / sizePx;
    if (lat > clip.northDeg || lat < clip.southDeg) {
      continue;
    }
    const double gy = (clip.northDeg - lat) / clip.heightDeg() * n;
    const int32_t j = std::min(static_cast<int32_t>(gy), n - 1);
    const double fy = gy - j;
    QRgb* line = reinterpret_cast<QRgb*>(tile.scanLine(v));
    for (int32_t u = 0; u < sizePx; ++u) {
      const double lon =
          tileRect.westDeg + (u + 0.5) * tileRect.widthDeg() / sizePx;
      if (lon < clip.westDeg || lon > clip.eastDeg) {
        continue;
      }
      const double gx = (lon - clip.westDeg) / clip.widthDeg() * n;
      const int32_t i = std::min(static_cast<int32_t>(gx), n - 1);
      const double fx = gx - i;
      const std::size_t corner =
          static_cast<std::size_t>(j) * (static_cast<std::size_t>(n) + 1) +
          static_cast<std::size_t>(i);
      const std::pair<double, double>& p00 = points[corner];
      const std::pair<double, double>& p10 = points[corner + 1];
      const std::pair<double, double>& p01 =
          points[corner + static_cast<std::size_t>(n + 1)];
      const std::pair<double, double>& p11 =
          points[corner + static_cast<std::size_t>(n + 2)];
      if (std::isnan(p00.first) || std::isnan(p10.first) ||
          std::isnan(p01.first) || std::isnan(p11.first)) {
        continue;
      }
      const double x = (1.0 - fy) * ((1.0 - fx) * p00.first + fx * p10.first) +
                       fy * ((1.0 - fx) * p01.first + fx * p11.first);
      const double y =
          (1.0 - fy) * ((1.0 - fx) * p00.second + fx * p10.second) +
          fy * ((1.0 - fx) * p01.second + fx * p11.second);
      line[u] = sampleBilinear(
          image, (x - placement.left) / placement.unitsPerPixelX - 0.5,
          (placement.top - y) / placement.unitsPerPixelY - 0.5, width, height);
    }
  }
  return tile;
}

const WmtsCrsTransform& threadCrsTransform(const QString& code)
{
  thread_local std::map<QString, std::unique_ptr<WmtsCrsTransform>> made;
  std::unique_ptr<WmtsCrsTransform>& transform = made[code];
  if (!transform) {
    transform = std::make_unique<WmtsCrsTransform>(code);
  }
  return *transform;
}

} // namespace ts
