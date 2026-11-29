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
 * Quadtree tiles drawn from pictures in a projected coordinate system
 * (British National Grid, LAEA Europe, …): shared by WMTS tile matrix sets
 * and WMS GetMap requests in such a CRS.
 */
#ifndef TS_WMTS_PROJECTEDTILE_H
#define TS_WMTS_PROJECTEDTILE_H

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <QImage>
#include <QString>

#include "ts/tiling/tilekey.h"

namespace ts
{

class WmtsCrsTransform;

/**
 * The part of a quadtree tile inside a source's bounds, a grid of its
 * points in a CRS, and their extent there.
 *
 * @reentrant
 */
struct ProjectedTileGrid {
  /** Cells along each side of the grid (a cell bends too little to see). */
  static constexpr int32_t cells = 16;
  /** The part of the tile covered, degrees. */
  GeoRect clip;
  /**
   * (cells + 1)² points, row by row from the north-west: (easting,
   * northing) in the CRS's units; NaN where PROJ can't.
   */
  std::vector<std::pair<double, double>> points;
  /**
   * The points' extent in the CRS: westDeg and eastDeg hold the least and
   * greatest easting, southDeg and northDeg the northings (CRS units).
   */
  GeoRect extent;
};

/**
 * Returns the grid of tile rectangle @p tileRect clipped to @p bounds (if
 * any) through @p transform, or nothing if nothing is left or PROJ can't
 * place any of it.
 */
std::optional<ProjectedTileGrid>
projectedTileGrid(const GeoRect& tileRect, const std::optional<GeoRect>& bounds,
                  const WmtsCrsTransform& transform);

/** Where a picture in a projected CRS lies. */
struct ProjectedImagePlacement {
  /** Easting of its left edge. */
  double left = 0.0;
  /** Northing of its top edge. */
  double top = 0.0;
  /** CRS units per pixel across. */
  double unitsPerPixelX = 1.0;
  /** CRS units per pixel down. */
  double unitsPerPixelY = 1.0;
};

/**
 * Returns the (geographic) image of tile rectangle @p tileRect,
 * @p sizePx square, drawn from @p image (premultiplied ARGB32) placed by
 * @p placement: each pixel's place in the CRS from @p grid's points around
 * it (bilinear between them), then its colour from @p image (bilinear
 * between its pixels). Transparent outside @p grid's clip and the image.
 */
QImage resampleProjectedTile(const QImage& image,
                             const ProjectedImagePlacement& placement,
                             const GeoRect& tileRect,
                             const ProjectedTileGrid& grid, int32_t sizePx);

/**
 * Returns a transformation to @p code ("EPSG:n") for this thread, made the
 * first time and kept for the thread's life (check isValid()).
 *
 * @threadsafe
 */
const WmtsCrsTransform& threadCrsTransform(const QString& code);

} // namespace ts

#endif // TS_WMTS_PROJECTEDTILE_H
