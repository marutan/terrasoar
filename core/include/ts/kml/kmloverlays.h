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
 * KML's pictures: GroundOverlays as imagery layers, and where a
 * ScreenOverlay goes on the screen.
 */
#ifndef TS_KML_KMLOVERLAYS_H
#define TS_KML_KMLOVERLAYS_H

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <utility>

#include <QColor>
#include <QImage>
#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QString>

#include "ts/kml/kmldocument.h"
#include "ts/providers/tileprovider.h"
#include "ts/tiling/tilekey.h"

namespace ts
{

class NetworkClient;

/**
 * Returns the layer source of the GroundOverlay at @p featurePath (child
 * indices from the root, as kmlContainer()) in the KML file at @p path:
 * `{"kind": "kmloverlay", "path": …, "feature": …}`.
 */
QJsonObject kmlOverlaySource(const QString& path, const QString& featurePath);

/**
 * Returns true if a picture in @p crs (KmlFeature::pictureCrs) is in
 * longitude and latitude, as KML's own pictures are: empty or EPSG:4326.
 */
bool kmlPictureIsGeographic(const QString& crs);

/**
 * Returns true if PROJ knows @p crs ("EPSG:3857", say) well enough to
 * draw a picture in it (geographic ones too).
 */
bool kmlPictureCrsIsUsable(const QString& crs);

/**
 * Returns where the place at @p lonDeg, @p latDeg falls in a GroundOverlay's
 * picture placed by @p box: x from the left edge and y from the top, as
 * fractions; nothing outside it. A rotated box turns the picture
 * anticlockwise about its centre; a gx:LatLonQuad (four corners
 * anticlockwise from the lower left) stretches it between them. Longitudes
 * may be on either side of the antimeridian.
 *
 * A picture in a projected @p crs (KmlFeature::pictureCrs) has the same
 * corners, but between them it is linear in that CRS: a Web Mercator
 * picture's rows are evenly spaced in northing, not in latitude.
 */
std::optional<QPointF> kmlOverlayImagePoint(const KmlLatLonBox& box,
                                            double lonDeg, double latDeg,
                                            const QString& crs = QString());

/**
 * Returns the place (x longitude, y latitude, degrees) of the point at
 * fractions @p u from the left and @p v from the top of a GroundOverlay's
 * picture placed by @p box (in @p crs): the inverse of
 * kmlOverlayImagePoint(). Longitudes run on continuously from the west
 * edge (or the quad's first corner), past 180° if the picture crosses the
 * antimeridian.
 */
QPointF kmlOverlayGroundPoint(const KmlLatLonBox& box, double u, double v,
                              const QString& crs = QString());

/**
 * Returns a copy of @p picture (ARGB32), placed by @p box in @p crs,
 * resampled into longitude and latitude, and the box it fills (north up,
 * no rotation): what other programs draw for a projected picture. About
 * as detailed as the picture, at most 8192 pixels a side; transparent
 * outside it. Nothing if it can't be placed.
 */
std::optional<std::pair<QImage, KmlLatLonBox>>
kmlBakedPicture(const QImage& picture, const KmlLatLonBox& box,
                const QString& crs);

/**
 * Returns @p image (as ARGB32) multiplied by @p tint, as KML colours a
 * picture.
 */
QImage kmlTintedPicture(const QImage& image, const QColor& tint);

/**
 * Returns @p overlay's picture tinted by its colour, read from @p document's
 * KMZ or next to its file; null for a picture on the web or one that can't
 * be read.
 */
QImage kmlOverlayLocalPicture(const KmlDocument& document,
                              const KmlFeature& overlay);

/**
 * Returns the latitude/longitude rectangle @p box covers (rotated too),
 * with a picture in @p crs (its edges may bow between the corners).
 */
GeoRect kmlOverlayBounds(const KmlLatLonBox& box,
                         const QString& crs = QString());

/**
 * Returns @p overlay's picture, untinted, read from @p document's KMZ or
 * next to its file; null for a picture on the web or one that can't be
 * read.
 */
QImage kmlOverlayLocalOriginal(const KmlDocument& document,
                               const KmlFeature& overlay);

/**
 * A GroundOverlay's picture (layer source kmlOverlaySource()) warped into
 * each tile, tinted by its colour, draped on the ground. The picture is
 * read once: from the KMZ or next to the file, or fetched from the web.
 * @threadsafe
 */
class KmlGroundOverlayProvider : public ImageryProvider
{
public:
  /**
   * The GroundOverlay at @p featurePath in @p document; web pictures
   * through @p network (none: local only). See isValid().
   */
  KmlGroundOverlayProvider(std::shared_ptr<const KmlDocument> document,
                           const QString& featurePath,
                           std::shared_ptr<NetworkClient> network);

  /** Returns false if the feature isn't a GroundOverlay with a box. */
  bool isValid() const { return m_overlay != nullptr; }

  /** Returns the overlay (null if not valid). */
  const KmlFeature* overlay() const { return m_overlay; }

  /** Returns the rectangle it covers. */
  GeoRect bounds() const { return m_bounds; }

  /** See TileProvider::id(). */
  QString id() const override;
  /** See TileProvider::name(). */
  QString name() const override;
  /**
   * See TileProvider::maximumLevel(): where a tile's pixels are about the
   * picture's (until it is read: the deepest).
   */
  int32_t maximumLevel() const override;
  /** See ImageryProvider::tileSizePx(). */
  int32_t tileSizePx() const override;
  /** See ImageryProvider::loadTileImage(). */
  ImageLoadResult loadTileImage(TileKey key,
                                const std::atomic<bool>& cancelled) override;
  /** See ImageryProvider::loadImage(). */
  QImage loadImage(TileKey key, const std::atomic<bool>& cancelled) override;

private:
  bool picture(const std::atomic<bool>& cancelled);

  std::shared_ptr<const KmlDocument> m_document;
  QString m_featurePath;
  std::shared_ptr<NetworkClient> m_network;
  const KmlFeature* m_overlay = nullptr;
  GeoRect m_bounds;
  mutable std::mutex m_mutex;
  QImage m_image;
  /** Where the picture read goes: the original's, or the baked copy's. */
  KmlLatLonBox m_box;
  QString m_crs;
  bool m_read = false;
};

/** Where a ScreenOverlay goes on a view. */
struct KmlScreenRect {
  /** The picture's rectangle before turning, pixels from the top left. */
  QRectF rect;
  /** The point it turns about, pixels from the top left. */
  QPointF pivot;
  /** Degrees clockwise (Qt's sense). */
  double rotationDeg = 0.0;
};

/**
 * Returns where a ScreenOverlay with @p placement and a picture of
 * @p imageSize goes on a view of @p viewSize (KML measures from the
 * bottom left; insetPixels from the top right).
 */
KmlScreenRect kmlScreenRect(const KmlScreenPlacement& placement,
                            QSizeF imageSize, QSizeF viewSize);

} // namespace ts

#endif // TS_KML_KMLOVERLAYS_H
