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
 * A WMS layer as a tile source: what to request and how.
 */
#ifndef TS_WMS_WMSSOURCE_H
#define TS_WMS_WMSSOURCE_H

#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QUrl>

#include "ts/providers/tileprovider.h"
#include "ts/tiling/tilekey.h"
#include "ts/wmts/projectedtile.h"

namespace ts
{

struct WmsCapabilities;
struct WmsLayer;

/**
 * Everything needed to request tiles of one or more WMS layers: one
 * GetMap per quadtree tile. Stored in layer definitions as the source
 * object `{"kind": "wms", …}` (toJson()), so a project needs no
 * capabilities request to draw.
 *
 * @reentrant
 */
struct WmsSource {
  /** Where GetMap requests go (from the capabilities). */
  QUrl url;
  /** "1.1.1" or "1.3.0". */
  QString version = QStringLiteral("1.3.0");
  /** The layers, bottom first, as for LAYERS. */
  QStringList layers;
  /** A style per layer (empty for the default), as for STYLES. */
  QStringList styles;
  /** Image MIME type, as for FORMAT. */
  QString format = QStringLiteral("image/png");
  /** True to ask for a transparent background (overlays). */
  bool transparent = true;
  /**
   * The CRS to request in (see chooseCrs()): geographic (EPSG:4326,
   * CRS:84) when offered, else Web Mercator (EPSG:3857 and its older
   * codes), reprojected when drawn; else another EPSG system PROJ knows
   * (such as the British National Grid, EPSG:27700), reprojected into
   * geographic tiles as they are loaded (wmsProjectedRequest()).
   */
  QString crs = QStringLiteral("EPSG:4326");
  /** Image size per tile, pixels. */
  int32_t tileSizePx = 256;
  /** Deepest quadtree level to request. */
  int32_t maximumLevel = 18;
  /** Where the layers have data; tiles outside aren't requested. */
  std::optional<GeoRect> bounds;
  /** Name for the user (the layer's title). */
  QString title;
  /** Who to credit, shown while the layer is on screen. */
  QString attribution;
  /**
   * Dimension values (name in lower case, value) sent with GetMap: "time"
   * as TIME, "elevation" as ELEVATION, others as DIM_<NAME>. Empty for the
   * server's defaults.
   */
  std::vector<std::pair<QString, QString>> dimensions;
  /**
   * Where GetFeatureInfo requests go; empty if the layers can't be
   * queried. Not part of id(): it changes no tile.
   */
  QUrl featureInfoUrl;
  /** The format asked for in GetFeatureInfo (see chooseInfoFormat()). */
  QString infoFormat;

  /**
   * Returns a string identifying the tiles: two sources with the same id
   * request the same images.
   */
  QString id() const;

  /** Returns how the images map to tiles (from the CRS). */
  TileImageProjection imageProjection() const;

  /** Returns the source object for a layer definition. */
  QJsonObject toJson() const;

  /**
   * Reads a source object. Returns nothing and sets @p errorString
   * (translated) if something needed is missing or makes no sense.
   */
  static std::optional<WmsSource> fromJson(const QJsonObject& json,
                                           QString* errorString);
};

/** Returns true for CRS:84 and EPSG:4326 (any case). */
bool isGeographicCrs(const QString& crs);

/**
 * Returns true for Web Mercator: EPSG:3857 and the codes servers used
 * before it existed (EPSG:900913, EPSG:3785, EPSG:102100, EPSG:102113).
 */
bool isWebMercatorCrs(const QString& crs);

/**
 * Returns true for an EPSG code PROJ knows as a 2D CRS that is neither
 * geographic WGS 84 nor Web Mercator (the British National Grid,
 * EPSG:27700, …): its images are reprojected into geographic tiles.
 */
bool isReprojectedWmsCrs(const QString& crs);

/**
 * Returns the CRS to request a layer offered in @p offered in, for WMS
 * @p version: geographic if possible (CRS:84 first in 1.3.0, whose
 * EPSG:4326 has latitude first), else Web Mercator, else the first other
 * EPSG system PROJ knows (isReprojectedWmsCrs()); empty if none. The
 * code is returned in its usual upper-case spelling, whatever the server
 * wrote.
 */
QString chooseCrs(const QStringList& offered, const QString& version);

/**
 * Returns the image format to ask for among @p offered: PNG for
 * overlays (it can be transparent), JPEG for an @p opaque layer (smaller),
 * falling back to the other and then to GIF; empty if none of them.
 */
QString chooseFormat(const QStringList& offered, bool opaque);

/** Returns true if images of @p format can be transparent (PNG, GIF). */
bool isTransparentFormat(const QString& format);

/**
 * Returns the BBOX parameter for @p rect requested in @p crs with WMS
 * @p version, in the axis order the version and CRS require:
 *
 * - 1.3.0 with EPSG:4326: minLat,minLon,maxLat,maxLon (the EPSG order).
 * - 1.3.0 with CRS:84, and 1.1.1 with EPSG:4326: minLon,minLat,maxLon,maxLat.
 * - Web Mercator, either version: minX,minY,maxX,maxY in metres, @p rect
 *   clipped to the Mercator limit first.
 *
 * Numbers are written in the shortest form that reads back exactly.
 * Empty if @p crs is neither geographic nor Web Mercator (another CRS's
 * BBOX comes from wmsProjectedRequest(): in 1.3.0 in the CRS's own axis
 * order, northing first for some; in 1.1.1 easting first).
 */
QString bboxParameter(const QString& version, const QString& crs,
                      const GeoRect& rect);

/**
 * Returns @p rect clipped to the latitudes Web Mercator covers
 * (±85.051 129°), or nothing if nothing is left.
 */
std::optional<GeoRect> webMercatorCoverage(const GeoRect& rect);

/**
 * A GetMap request in a reprojected CRS (isReprojectedWmsCrs()) for one
 * quadtree tile: the tile's points in the CRS, and the image asked for
 * around them, with square pixels and a margin of two.
 */
struct WmsProjectedRequest {
  /** The tile (clipped to the source's bounds) in the CRS. */
  ProjectedTileGrid grid;
  /** Where the image lies in the CRS. */
  ProjectedImagePlacement placement;
  /** The BBOX: least and greatest easting and northing, as in grid.extent. */
  GeoRect extent;
  /** WIDTH. */
  int32_t widthPx = 0;
  /** HEIGHT. */
  int32_t heightPx = 0;
};

/**
 * Returns the request for tile @p key of @p source in a reprojected CRS;
 * nothing for another CRS, or where the tile is outside the source's
 * bounds or PROJ can't place it.
 */
std::optional<WmsProjectedRequest> wmsProjectedRequest(const WmsSource& source,
                                                       TileKey key);

/**
 * Returns the GetMap URL for tile @p key of @p source, or an empty URL
 * if the source has nothing there (outside its bounds or, for Web
 * Mercator, beyond the poles' limit). Query items already in the
 * source's URL (such as MapServer's map=) are kept, except WMS
 * parameters, which are replaced.
 */
QUrl getMapUrl(const WmsSource& source, TileKey key);

/**
 * Returns the GetMap parameter for dimension @p name: TIME, ELEVATION, or
 * DIM_ and the name in upper case (WMS 1.3.0 C.3.2).
 */
QString wmsDimensionParameter(const QString& name);

/**
 * Returns the GetFeatureInfo format to ask for of those @p offered:
 * GeoJSON first (names and values as they are), then GML and the other
 * XML forms, then HTML, then plain text; empty if none is known.
 */
QString chooseInfoFormat(const QStringList& offered);

/**
 * Returns the GetFeatureInfo request for the point at @p lonDeg,
 * @p latDeg of @p source, as if it were clicked in the GetMap image of
 * quadtree tile @p key (the tile at the view's scale containing it, so
 * the server judges scale-dependent layers right): the tile's BBOX and
 * size, the point's pixel (I and J in 1.3.0, X and Y in 1.1.1),
 * QUERY_LAYERS, INFO_FORMAT, FEATURE_COUNT and the source's dimensions.
 * An empty URL if the source can't be queried or the point is outside
 * the tile or the source's area.
 */
// Longitude then latitude, as everywhere in WMS requests.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
QUrl getFeatureInfoUrl(const WmsSource& source, TileKey key, double lonDeg,
                       double latDeg, int32_t featureCount = 10);

/**
 * Returns the GetCapabilities URL for the service at @p serviceUrl (any
 * query items besides WMS parameters kept), asking for @p version; the
 * server answers in that version or the nearest it has.
 */
QUrl capabilitiesUrl(const QUrl& serviceUrl,
                     const QString& version = QStringLiteral("1.3.0"));

/**
 * Returns a source drawing @p layerNames (bottom first) of
 * @p capabilities with @p styles (empty: defaults) in @p format (empty:
 * chooseFormat()). Returns nothing and sets @p errorString (translated)
 * if a layer doesn't exist, can't be drawn in a usable CRS, or can't be
 * drawn in tiles (fixed size, no subsets), or if there are more layers
 * than the server allows in one request.
 */
std::optional<WmsSource> wmsSourceFor(const WmsCapabilities& capabilities,
                                      const QStringList& layerNames,
                                      const QStringList& styles,
                                      const QString& format,
                                      QString* errorString);

} // namespace ts

#endif // TS_WMS_WMSSOURCE_H
