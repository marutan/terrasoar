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
#include "ts/kml/kmloverlays.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include <QCoreApplication>
#include <QUrl>

#include "ts/kml/kmlfeatureprovider.h"
#include "ts/kml/kmlreader.h"
#include "ts/network/networkclient.h"
#include "ts/wmts/projectedtile.h"
#include "ts/wmts/wmtscrs.h"

namespace ts
{

namespace
{

constexpr int32_t tilePx = 256;
constexpr double degToRad = 3.14159265358979323846 / 180.0;

double cross(QPointF a, QPointF b)
{
  return a.x() * b.y() - a.y() * b.x();
}

/** @p lonDeg moved by whole turns to within 180° of @p nearDeg. */
double near(double lonDeg, double nearDeg)
{
  while (lonDeg - nearDeg > 180.0) {
    lonDeg -= 360.0;
  }
  while (lonDeg - nearDeg < -180.0) {
    lonDeg += 360.0;
  }
  return lonDeg;
}

/** The quad's corners, longitudes continuous from the first. */
std::array<QPointF, 4> quadCorners(const KmlLatLonBox& box)
{
  std::array<QPointF, 4> corners;
  for (std::size_t i = 0; i < 4; ++i) {
    const KmlCoordinate& c = box.quad.at(i);
    corners.at(i) = QPointF(
        i == 0 ? c.lonDeg : near(c.lonDeg, box.quad.front().lonDeg), c.latDeg);
  }
  return corners;
}

/** Inverse bilinear: (s, t) in the quad a b c d, t up from a–b. */
std::optional<QPointF> inQuad(const std::array<QPointF, 4>& q, QPointF p)
{
  const QPointF e = q[1] - q[0];
  const QPointF f = q[3] - q[0];
  const QPointF g = q[0] - q[1] + q[2] - q[3];
  const QPointF h = p - q[0];
  const double k2 = cross(g, f);
  const double k1 = cross(e, f) + cross(h, g);
  const double k0 = cross(h, e);
  // k2 t² + k1 t + k0 = 0, in the stable form: a nearly parallelogram quad
  // (k2 small beside k1, as in a CRS's metres) keeps its precision.
  std::array<double, 2> candidates{};
  int32_t count = 0;
  if (k2 == 0.0) {
    if (k1 == 0.0) {
      return std::nullopt;
    }
    candidates.at(0) = -k0 / k1;
    count = 1;
  } else {
    const double w = k1 * k1 - 4.0 * k0 * k2;
    if (w < 0.0) {
      return std::nullopt;
    }
    const double root = std::sqrt(w);
    const double half = -0.5 * (k1 + (k1 >= 0.0 ? root : -root));
    candidates.at(0) = half / k2;
    count = 1;
    if (half != 0.0) {
      candidates.at(1) = k0 / half;
      count = 2;
    }
  }
  for (int32_t i = 0; i < count; ++i) {
    const double t = candidates.at(static_cast<std::size_t>(i));
    if (t < 0.0 || t > 1.0) {
      continue;
    }
    const QPointF across = e + g * t;
    const double s = std::abs(across.x()) > std::abs(across.y())
                         ? (h.x() - f.x() * t) / across.x()
                         : (h.y() - f.y() * t) / across.y();
    if (s >= 0.0 && s <= 1.0) {
      return QPointF(s, t);
    }
  }
  return std::nullopt;
}

double placed(double value, KmlVec2::Units units, double extent)
{
  switch (units) {
  case KmlVec2::Units::Fraction:
    return value * extent;
  case KmlVec2::Units::Pixels:
    return value;
  case KmlVec2::Units::InsetPixels:
    break;
  }
  return extent - value;
}

/** A pixel of @p image (ARGB32) at fractions @p uv, bilinear. */
QRgb sample(const QImage& image, QPointF uv)
{
  const double x = std::clamp(uv.x() * image.width() - 0.5, 0.0,
                              static_cast<double>(image.width() - 1));
  const double y = std::clamp(uv.y() * image.height() - 0.5, 0.0,
                              static_cast<double>(image.height() - 1));
  const int32_t x0 = static_cast<int32_t>(x);
  const int32_t y0 = static_cast<int32_t>(y);
  const int32_t x1 = std::min(x0 + 1, image.width() - 1);
  const int32_t y1 = std::min(y0 + 1, image.height() - 1);
  const double fx = x - x0;
  const double fy = y - y0;
  const QRgb* r0 = reinterpret_cast<const QRgb*>(image.constScanLine(y0));
  const QRgb* r1 = reinterpret_cast<const QRgb*>(image.constScanLine(y1));
  const std::array<QRgb, 4> p{r0[x0], r0[x1], r1[x0], r1[x1]};
  const std::array<double, 4> w{(1 - fx) * (1 - fy), fx * (1 - fy),
                                (1 - fx) * fy, fx * fy};
  std::array<double, 4> sum{};
  for (std::size_t i = 0; i < 4; ++i) {
    sum[0] += w.at(i) * qRed(p.at(i));
    sum[1] += w.at(i) * qGreen(p.at(i));
    sum[2] += w.at(i) * qBlue(p.at(i));
    sum[3] += w.at(i) * qAlpha(p.at(i));
  }
  return qRgba(static_cast<int32_t>(std::lround(sum[0])),
               static_cast<int32_t>(std::lround(sum[1])),
               static_cast<int32_t>(std::lround(sum[2])),
               static_cast<int32_t>(std::lround(sum[3])));
}

/**
 * A picture's CRS for this thread: longitude and latitude to its plane
 * and back. A cylindrical CRS's x goes on past the antimeridian (a whole
 * world's width further), so pictures across it stay in one piece.
 */
class PicturePlane
{
public:
  explicit PicturePlane(const QString& crs)
      : m_transform(&threadCrsTransform(crs.trimmed().toUpper()))
  {
    if (!m_transform->isValid()) {
      return;
    }
    // A world's width: only a cylindrical CRS has one (others, such as a
    // national grid, can't place the equator 90° away).
    std::vector<std::pair<double, double>> quarter{{-90.0, 0.0}, {90.0, 0.0}};
    m_transform->forward(quarter);
    const double width = 2.0 * (quarter[1].first - quarter[0].first);
    m_worldX = std::isfinite(width) && width > 0.0 ? width : 0.0;
    m_valid = true;
  }

  bool isValid() const { return m_valid; }

  /**
   * Longitude, latitude (degrees) to the plane; false if PROJ can't place
   * any of them (those become NaN).
   */
  bool forward(std::vector<QPointF>& points) const
  {
    std::vector<std::pair<double, double>> pairs;
    std::vector<double> turns;
    pairs.reserve(points.size());
    turns.reserve(points.size());
    for (const QPointF& p : points) {
      const double turn = std::round(p.x() / 360.0);
      turns.push_back(turn);
      pairs.emplace_back(p.x() - turn * 360.0, p.y());
    }
    m_transform->forward(pairs);
    bool all = true;
    for (std::size_t i = 0; i < points.size(); ++i) {
      const double x = pairs[i].first + turns[i] * m_worldX;
      const double y = pairs[i].second;
      all = all && std::isfinite(x) && std::isfinite(y);
      points[i] = QPointF(x, y);
    }
    return all;
  }

  /** The plane back to longitude, latitude (degrees). */
  bool inverse(std::vector<QPointF>& points) const
  {
    std::vector<std::pair<double, double>> pairs;
    std::vector<double> turns;
    pairs.reserve(points.size());
    turns.reserve(points.size());
    for (const QPointF& p : points) {
      const double turn = m_worldX > 0.0 ? std::round(p.x() / m_worldX) : 0.0;
      turns.push_back(turn);
      pairs.emplace_back(p.x() - turn * m_worldX, p.y());
    }
    m_transform->inverse(pairs);
    bool all = true;
    for (std::size_t i = 0; i < points.size(); ++i) {
      const double lon = pairs[i].first + turns[i] * 360.0;
      const double lat = pairs[i].second;
      all = all && std::isfinite(lon) && std::isfinite(lat);
      points[i] = QPointF(lon, lat);
    }
    return all;
  }

private:
  const WmtsCrsTransform* m_transform;
  double m_worldX = 0.0;
  bool m_valid = false;
};

/** Where a picture lies: its box, and for a projected one its plane. */
struct PicturePlacement {
  KmlLatLonBox box;
  bool projected = false;
  /** The picture's corners in its plane (lower left, anticlockwise). */
  std::array<QPointF, 4> corners{};
  /** The middle of its corners' longitudes, degrees. */
  double centreLonDeg = 0.0;
  const PicturePlane* plane = nullptr;
};

QPointF geographicGroundPoint(const KmlLatLonBox& box, double u, double v);
std::optional<QPointF> geographicImagePoint(const KmlLatLonBox& box,
                                            double lonDeg, double latDeg);

/** The placement of a picture in @p crs; nothing if it can't be made. */
std::optional<PicturePlacement> placementOf(const KmlLatLonBox& box,
                                            const QString& crs)
{
  PicturePlacement placement;
  placement.box = box;
  if (kmlPictureIsGeographic(crs)) {
    return placement;
  }
  thread_local std::map<QString, std::unique_ptr<PicturePlane>> planes;
  std::unique_ptr<PicturePlane>& plane = planes[crs.trimmed().toUpper()];
  if (!plane) {
    plane = std::make_unique<PicturePlane>(crs);
  }
  if (!plane->isValid()) {
    return std::nullopt;
  }
  // The corners as KML places them; between them, linear in the plane.
  std::vector<QPointF> corners{geographicGroundPoint(box, 0.0, 1.0),
                               geographicGroundPoint(box, 1.0, 1.0),
                               geographicGroundPoint(box, 1.0, 0.0),
                               geographicGroundPoint(box, 0.0, 0.0)};
  double sum = 0.0;
  for (const QPointF& c : corners) {
    sum += c.x();
  }
  placement.centreLonDeg = sum / 4.0;
  if (!plane->forward(corners)) {
    return std::nullopt;
  }
  std::copy(corners.begin(), corners.end(), placement.corners.begin());
  placement.projected = true;
  placement.plane = plane.get();
  return placement;
}

/** (u, v) from the plane's (s, t) in the corners: v down from the top. */
std::optional<QPointF> imageOfPlanePoint(const PicturePlacement& placement,
                                         QPointF planePoint)
{
  const std::optional<QPointF> st = inQuad(placement.corners, planePoint);
  if (!st) {
    return std::nullopt;
  }
  return QPointF(st->x(), 1.0 - st->y());
}

/**
 * A projected picture's plane points over a rectangle: a grid of them,
 * bilinear between (PROJ per grid point, not per pixel).
 */
class PlaneGrid
{
public:
  static constexpr int32_t cells = 16;

  PlaneGrid(const GeoRect& rect, const PicturePlacement& placement)
  {
    constexpr std::size_t side = cells + 1;
    m_points.reserve(side * side);
    for (int32_t gj = 0; gj <= cells; ++gj) {
      for (int32_t gi = 0; gi <= cells; ++gi) {
        const double lon = rect.westDeg + static_cast<double>(gi) / cells *
                                              (rect.eastDeg - rect.westDeg);
        const double lat = rect.northDeg - static_cast<double>(gj) / cells *
                                               (rect.northDeg - rect.southDeg);
        m_points.emplace_back(near(lon, placement.centreLonDeg), lat);
      }
    }
    // Points PROJ can't place (past Mercator's poles, say) are NaN.
    placement.plane->forward(m_points);
    m_valid.reserve(m_points.size());
    for (const QPointF& p : m_points) {
      m_valid.push_back(std::isfinite(p.x()) && std::isfinite(p.y()));
    }
  }

  /**
   * Where the point at fractions @p at across and down the rectangle falls
   * in the picture; nothing outside it or where PROJ can't.
   */
  std::optional<QPointF> imagePoint(const PicturePlacement& placement,
                                    QPointF at) const
  {
    const double gx = at.x() * cells;
    const double gy = at.y() * cells;
    const int32_t x0 = std::min(static_cast<int32_t>(gx), cells - 1);
    const int32_t y0 = std::min(static_cast<int32_t>(gy), cells - 1);
    const double fx = gx - x0;
    const double fy = gy - y0;
    const std::size_t a = static_cast<std::size_t>(y0) * (cells + 1) +
                          static_cast<std::size_t>(x0);
    const std::size_t b = a + 1;
    const std::size_t c = a + cells + 1;
    const std::size_t d = c + 1;
    if (!(m_valid[a] && m_valid[b] && m_valid[c] && m_valid[d])) {
      return std::nullopt;
    }
    const QPointF p = m_points[a] * ((1 - fx) * (1 - fy)) +
                      m_points[b] * (fx * (1 - fy)) +
                      m_points[c] * ((1 - fx) * fy) + m_points[d] * (fx * fy);
    return imageOfPlanePoint(placement, p);
  }

private:
  std::vector<QPointF> m_points;
  std::vector<bool> m_valid;
};

/**
 * Draws @p source placed by @p placement into @p target, which covers
 * @p rect (longitude and latitude, north up). Returns whether any of it
 * fell there; false if @p cancelled.
 */
bool drawPicture(QImage& target, const GeoRect& rect, const QImage& source,
                 const PicturePlacement& placement,
                 const std::atomic<bool>* cancelled)
{
  const int32_t width = target.width();
  const int32_t height = target.height();
  const double lonStep = (rect.eastDeg - rect.westDeg) / width;
  const double latStep = (rect.northDeg - rect.southDeg) / height;
  const std::optional<PlaneGrid> grid =
      placement.projected ? std::optional<PlaneGrid>(PlaneGrid(rect, placement))
                          : std::nullopt;
  bool any = false;
  for (int32_t j = 0; j < height; ++j) {
    if (cancelled != nullptr && cancelled->load()) {
      return false;
    }
    const double lat = rect.northDeg - (j + 0.5) * latStep;
    QRgb* row = reinterpret_cast<QRgb*>(target.scanLine(j));
    for (int32_t i = 0; i < width; ++i) {
      const std::optional<QPointF> uv =
          grid ? grid->imagePoint(
                     placement, QPointF((i + 0.5) / width, (j + 0.5) / height))
               : geographicImagePoint(placement.box,
                                      rect.westDeg + (i + 0.5) * lonStep, lat);
      if (uv) {
        row[i] = sample(source, *uv);
        any = true;
      }
    }
  }
  return any;
}

} // namespace

// The file, then the feature in it, as kmlLayerSource().
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
QJsonObject kmlOverlaySource(const QString& path, const QString& featurePath)
{
  QJsonObject source;
  source.insert(QStringLiteral("kind"), QStringLiteral("kmloverlay"));
  source.insert(QStringLiteral("path"), path);
  source.insert(QStringLiteral("feature"), featurePath);
  return source;
}

bool kmlPictureIsGeographic(const QString& crs)
{
  const QString code = crs.trimmed();
  return code.isEmpty() ||
         code.compare(QLatin1String("EPSG:4326"), Qt::CaseInsensitive) == 0;
}

bool kmlPictureCrsIsUsable(const QString& crs)
{
  if (kmlPictureIsGeographic(crs)) {
    return true;
  }
  KmlLatLonBox box;
  box.north = 1.0;
  box.east = 1.0;
  return placementOf(box, crs).has_value();
}

std::optional<QPointF> kmlOverlayImagePoint(const KmlLatLonBox& box,
                                            double lonDeg, double latDeg,
                                            const QString& crs)
{
  if (kmlPictureIsGeographic(crs)) {
    return geographicImagePoint(box, lonDeg, latDeg);
  }
  const std::optional<PicturePlacement> placement = placementOf(box, crs);
  if (!placement) {
    return std::nullopt;
  }
  std::vector<QPointF> point{
      QPointF(near(lonDeg, placement->centreLonDeg), latDeg)};
  if (!placement->plane->forward(point)) {
    return std::nullopt;
  }
  return imageOfPlanePoint(*placement, point.front());
}

QPointF kmlOverlayGroundPoint(const KmlLatLonBox& box, double u, double v,
                              const QString& crs)
{
  if (!kmlPictureIsGeographic(crs)) {
    const std::optional<PicturePlacement> placement = placementOf(box, crs);
    if (placement) {
      // Bilinear between the corners in the plane, t up from the lower
      // edge, then back to the ground.
      const std::array<QPointF, 4>& q = placement->corners;
      const double t = 1.0 - v;
      std::vector<QPointF> point{q[0] * ((1.0 - u) * (1.0 - t)) +
                                 q[1] * (u * (1.0 - t)) + q[2] * (u * t) +
                                 q[3] * ((1.0 - u) * t)};
      if (placement->plane->inverse(point)) {
        return QPointF(near(point.front().x(), placement->centreLonDeg),
                       point.front().y());
      }
    }
  }
  return geographicGroundPoint(box, u, v);
}

namespace
{

std::optional<QPointF> geographicImagePoint(const KmlLatLonBox& box,
                                            double lonDeg, double latDeg)
{
  if (box.quad.size() == 4) {
    const std::array<QPointF, 4> q = quadCorners(box);
    const double centre = (q[0].x() + q[1].x() + q[2].x() + q[3].x()) / 4.0;
    const std::optional<QPointF> st =
        inQuad(q, QPointF(near(lonDeg, centre), latDeg));
    if (!st) {
      return std::nullopt;
    }
    return QPointF(st->x(), 1.0 - st->y());
  }
  double east = box.east;
  if (east <= box.west) {
    east += 360.0;
  }
  const double width = east - box.west;
  const double height = box.north - box.south;
  if (width <= 0.0 || height <= 0.0) {
    return std::nullopt;
  }
  const double cx = (box.west + east) / 2.0;
  const double cy = (box.north + box.south) / 2.0;
  const double dx = near(lonDeg, cx) - cx;
  const double dy = latDeg - cy;
  // Turn the place back by the picture's (anticlockwise) rotation.
  const double a = box.rotationDeg * degToRad;
  const double x = dx * std::cos(a) + dy * std::sin(a);
  const double y = -dx * std::sin(a) + dy * std::cos(a);
  const double u = x / width + 0.5;
  const double v = 0.5 - y / height;
  if (u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0) {
    return std::nullopt;
  }
  return QPointF(u, v);
}

// Across, then down, as kmlOverlayImagePoint() gives them.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
QPointF geographicGroundPoint(const KmlLatLonBox& box, double u, double v)
{
  if (box.quad.size() == 4) {
    // Bilinear between the corners, t up from the lower edge.
    const std::array<QPointF, 4> q = quadCorners(box);
    const double s = u;
    const double t = 1.0 - v;
    return q[0] * ((1.0 - s) * (1.0 - t)) + q[1] * (s * (1.0 - t)) +
           q[2] * (s * t) + q[3] * ((1.0 - s) * t);
  }
  double east = box.east;
  if (east <= box.west) {
    east += 360.0;
  }
  const double cx = (box.west + east) / 2.0;
  const double cy = (box.north + box.south) / 2.0;
  const double x = (u - 0.5) * (east - box.west);
  const double y = (0.5 - v) * (box.north - box.south);
  // Turned by the picture's (anticlockwise) rotation.
  const double a = box.rotationDeg * degToRad;
  return QPointF(cx + x * std::cos(a) - y * std::sin(a),
                 cy + x * std::sin(a) + y * std::cos(a));
}

} // namespace

QImage kmlTintedPicture(const QImage& image, const QColor& tint)
{
  QImage tinted = image.convertToFormat(QImage::Format_ARGB32);
  if (tint == QColor(255, 255, 255)) {
    return tinted;
  }
  for (int32_t y = 0; y < tinted.height(); ++y) {
    QRgb* row = reinterpret_cast<QRgb*>(tinted.scanLine(y));
    for (int32_t x = 0; x < tinted.width(); ++x) {
      const QRgb p = row[x];
      row[x] =
          qRgba(qRed(p) * tint.red() / 255, qGreen(p) * tint.green() / 255,
                qBlue(p) * tint.blue() / 255, qAlpha(p) * tint.alpha() / 255);
    }
  }
  return tinted;
}

QImage kmlOverlayLocalOriginal(const KmlDocument& document,
                               const KmlFeature& overlay)
{
  const QString where = resolveKmlHref(document, overlay.iconHref);
  if (where.isEmpty() || where.startsWith(QLatin1String("http://")) ||
      where.startsWith(QLatin1String("https://"))) {
    return QImage();
  }
  return QImage::fromData(readKmlLocalFile(where));
}

QImage kmlOverlayLocalPicture(const KmlDocument& document,
                              const KmlFeature& overlay)
{
  const QImage image = kmlOverlayLocalOriginal(document, overlay);
  return image.isNull() ? QImage() : kmlTintedPicture(image, overlay.color);
}

std::optional<std::pair<QImage, KmlLatLonBox>>
kmlBakedPicture(const QImage& picture, const KmlLatLonBox& box,
                const QString& crs)
{
  const std::optional<PicturePlacement> placement = placementOf(box, crs);
  if (picture.isNull() || !placement) {
    return std::nullopt;
  }
  const GeoRect rect = kmlOverlayBounds(box, crs);
  const double widthDeg = rect.eastDeg - rect.westDeg;
  const double heightDeg = rect.northDeg - rect.southDeg;
  if (!(widthDeg > 0.0) || !(heightDeg > 0.0)) {
    return std::nullopt;
  }
  // As detailed as the picture where it is most detailed: the ground one
  // of its pixels covers, across and down, at its middle.
  const QPointF middle = kmlOverlayGroundPoint(box, 0.5, 0.5, crs);
  const QPointF across =
      kmlOverlayGroundPoint(box, 0.5 + 1.0 / picture.width(), 0.5, crs) -
      middle;
  const QPointF down =
      kmlOverlayGroundPoint(box, 0.5, 0.5 + 1.0 / picture.height(), crs) -
      middle;
  double degPerPixel = std::min(std::hypot(across.x(), across.y()),
                                std::hypot(down.x(), down.y()));
  constexpr double largestPx = 8192.0;
  degPerPixel = std::max(
      {degPerPixel, widthDeg / largestPx, heightDeg / largestPx, 1e-9});
  const int32_t width = std::clamp(
      static_cast<int32_t>(std::ceil(widthDeg / degPerPixel)), 1, 8192);
  const int32_t height = std::clamp(
      static_cast<int32_t>(std::ceil(heightDeg / degPerPixel)), 1, 8192);
  QImage baked(width, height, QImage::Format_ARGB32);
  baked.fill(Qt::transparent);
  drawPicture(baked, rect, picture.convertToFormat(QImage::Format_ARGB32),
              *placement, nullptr);
  KmlLatLonBox bakedBox;
  bakedBox.north = rect.northDeg;
  bakedBox.south = rect.southDeg;
  bakedBox.west = near(rect.westDeg, 0.0);
  bakedBox.east = bakedBox.west + widthDeg;
  if (bakedBox.east > 180.0) {
    bakedBox.east -= 360.0;
  }
  return std::make_pair(baked, bakedBox);
}

GeoRect kmlOverlayBounds(const KmlLatLonBox& box, const QString& crs)
{
  std::vector<QPointF> corners;
  if (!kmlPictureIsGeographic(crs) && placementOf(box, crs)) {
    // Its edges, which may bow between the corners.
    constexpr int32_t steps = 16;
    for (int32_t k = 0; k <= steps; ++k) {
      const double f = static_cast<double>(k) / steps;
      for (const QPointF& uv : {QPointF(f, 0.0), QPointF(f, 1.0),
                                QPointF(0.0, f), QPointF(1.0, f)}) {
        corners.push_back(kmlOverlayGroundPoint(box, uv.x(), uv.y(), crs));
      }
    }
  } else if (box.quad.size() == 4) {
    const std::array<QPointF, 4> q = quadCorners(box);
    corners.assign(q.begin(), q.end());
  } else {
    double east = box.east;
    if (east <= box.west) {
      east += 360.0;
    }
    const double cx = (box.west + east) / 2.0;
    const double cy = (box.north + box.south) / 2.0;
    const double a = box.rotationDeg * degToRad;
    for (const QPointF& c :
         {QPointF(box.west, box.south), QPointF(east, box.south),
          QPointF(east, box.north), QPointF(box.west, box.north)}) {
      const double dx = c.x() - cx;
      const double dy = c.y() - cy;
      corners.emplace_back(cx + dx * std::cos(a) - dy * std::sin(a),
                           cy + dx * std::sin(a) + dy * std::cos(a));
    }
  }
  GeoRect rect;
  rect.westDeg = 1e9;
  rect.eastDeg = -1e9;
  rect.southDeg = 90.0;
  rect.northDeg = -90.0;
  for (const QPointF& c : corners) {
    rect.westDeg = std::min(rect.westDeg, c.x());
    rect.eastDeg = std::max(rect.eastDeg, c.x());
    rect.southDeg = std::min(rect.southDeg, c.y());
    rect.northDeg = std::max(rect.northDeg, c.y());
  }
  rect.southDeg = std::max(rect.southDeg, -90.0);
  rect.northDeg = std::min(rect.northDeg, 90.0);
  return rect;
}

KmlGroundOverlayProvider::KmlGroundOverlayProvider(
    std::shared_ptr<const KmlDocument> document, const QString& featurePath,
    std::shared_ptr<NetworkClient> network)
    : m_document(std::move(document)), m_featurePath(featurePath),
      m_network(std::move(network))
{
  const KmlFeature* feature =
      m_document ? kmlContainer(*m_document, featurePath) : nullptr;
  if (feature != nullptr && feature->kind == KmlFeature::Kind::GroundOverlay &&
      feature->latLonBox) {
    m_overlay = feature;
    m_box = *feature->latLonBox;
    m_crs = kmlPictureCrsIsUsable(feature->pictureCrs) ? feature->pictureCrs
                                                       : QString();
    m_bounds = kmlOverlayBounds(m_box, m_crs);
    if (feature->bakedPicture && !kmlPictureIsGeographic(m_crs)) {
      // Drawn instead if the original can't be read: its box too.
      const GeoRect baked = kmlOverlayBounds(feature->bakedPicture->box);
      m_bounds.westDeg = std::min(m_bounds.westDeg, baked.westDeg);
      m_bounds.eastDeg = std::max(m_bounds.eastDeg, baked.eastDeg);
      m_bounds.southDeg = std::min(m_bounds.southDeg, baked.southDeg);
      m_bounds.northDeg = std::max(m_bounds.northDeg, baked.northDeg);
    }
  }
}

QString KmlGroundOverlayProvider::id() const
{
  return QStringLiteral("kmloverlay:%1|%2")
      .arg(m_document ? m_document->path : QString(), m_featurePath);
}

QString KmlGroundOverlayProvider::name() const
{
  return m_overlay != nullptr ? m_overlay->name : QString();
}

int32_t KmlGroundOverlayProvider::tileSizePx() const
{
  return tilePx;
}

int32_t KmlGroundOverlayProvider::maximumLevel() const
{
  const std::lock_guard<std::mutex> lock(m_mutex);
  if (m_image.isNull()) {
    return TileKey::maximumLevel;
  }
  // Level 0's tiles are 180° across; each level halves them.
  const double degPerPixel =
      std::max(m_bounds.eastDeg - m_bounds.westDeg, 1e-9) /
      std::max(m_image.width(), 1);
  const double level = std::log2(180.0 / (degPerPixel * tilePx));
  return std::clamp(static_cast<int32_t>(std::ceil(level)) + 1, 0,
                    TileKey::maximumLevel);
}

bool KmlGroundOverlayProvider::picture(const std::atomic<bool>& cancelled)
{
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    if (m_read) {
      return true;
    }
  }
  const QString where = resolveKmlHref(*m_document, m_overlay->iconHref);
  QImage image;
  const bool web = where.startsWith(QLatin1String("http://")) ||
                   where.startsWith(QLatin1String("https://"));
  if (web) {
    if (!m_network) {
      return false;
    }
    const HttpResponse response =
        m_network->fetch(HttpRequest{QUrl(where), {}}, cancelled);
    if (!response.isSuccess()) {
      return false; // asked again later
    }
    image = QImage::fromData(response.body);
  } else {
    image = QImage::fromData(readKmlLocalFile(where));
  }
  KmlLatLonBox box = m_box;
  QString crs = m_crs;
  if (image.isNull() && m_overlay->bakedPicture &&
      !kmlPictureIsGeographic(m_crs)) {
    // The original is gone (or its CRS unknown here): the copy other
    // programs draw, in longitude and latitude.
    const QString baked =
        resolveKmlHref(*m_document, m_overlay->bakedPicture->href);
    if (!baked.startsWith(QLatin1String("http://")) &&
        !baked.startsWith(QLatin1String("https://"))) {
      image = QImage::fromData(readKmlLocalFile(baked));
      box = m_overlay->bakedPicture->box;
      crs.clear();
    }
  }
  // Tinted once: KML multiplies the picture by the colour.
  image = kmlTintedPicture(image, m_overlay->color);
  const std::lock_guard<std::mutex> lock(m_mutex);
  m_image = image;
  m_box = box;
  m_crs = crs;
  m_read = true;
  return true;
}

ImageLoadResult
KmlGroundOverlayProvider::loadTileImage(TileKey key,
                                        const std::atomic<bool>& cancelled)
{
  ImageLoadResult result;
  if (m_overlay == nullptr) {
    return result;
  }
  const GeoRect tile = key.bounds();
  constexpr std::array<double, 3> shifts{-360.0, 0.0, 360.0};
  const bool meets =
      tile.southDeg < m_bounds.northDeg && tile.northDeg > m_bounds.southDeg &&
      std::any_of(shifts.begin(), shifts.end(), [&](double shift) {
        return tile.westDeg + shift < m_bounds.eastDeg &&
               tile.eastDeg + shift > m_bounds.westDeg;
      });
  if (!meets) {
    return result;
  }
  if (!picture(cancelled)) {
    result.outcome = cancelled.load() ? ImageLoadResult::Outcome::Cancelled
                                      : ImageLoadResult::Outcome::Failed;
    return result;
  }
  QImage source;
  KmlLatLonBox box;
  QString crs;
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    source = m_image;
    box = m_box;
    crs = m_crs;
  }
  if (source.isNull()) {
    return result;
  }
  const std::optional<PicturePlacement> placement = placementOf(box, crs);
  if (!placement) {
    return result;
  }
  QImage image(tilePx, tilePx, QImage::Format_ARGB32);
  image.fill(Qt::transparent);
  const bool any = drawPicture(image, tile, source, *placement, &cancelled);
  if (cancelled.load()) {
    result.outcome = ImageLoadResult::Outcome::Cancelled;
    return result;
  }
  if (!any) {
    return result;
  }
  result.outcome = ImageLoadResult::Outcome::Image;
  result.image = image.convertToFormat(QImage::Format_RGBA8888);
  return result;
}

QImage KmlGroundOverlayProvider::loadImage(TileKey key,
                                           const std::atomic<bool>& cancelled)
{
  return loadTileImage(key, cancelled).image;
}

KmlScreenRect kmlScreenRect(const KmlScreenPlacement& placement,
                            QSizeF imageSize, QSizeF viewSize)
{
  // The size: −1 the picture's own; 0 keeping its aspect (both 0: own).
  const double aspect =
      imageSize.height() > 0.0 ? imageSize.width() / imageSize.height() : 1.0;
  const double sizeX = placement.size.x;
  const double sizeY = placement.size.y;
  double w = sizeX > 0.0
                 ? placed(sizeX, placement.size.xUnits, viewSize.width())
                 : imageSize.width();
  double h = sizeY > 0.0
                 ? placed(sizeY, placement.size.yUnits, viewSize.height())
                 : imageSize.height();
  if (sizeX == 0.0 && sizeY > 0.0) {
    w = h * aspect;
  } else if (sizeY == 0.0 && sizeX > 0.0) {
    h = aspect > 0.0 ? w / aspect : w;
  }
  // From the bottom left, y up.
  const double ox =
      placed(placement.overlayXY.x, placement.overlayXY.xUnits, w);
  const double oy =
      placed(placement.overlayXY.y, placement.overlayXY.yUnits, h);
  const double sx =
      placed(placement.screenXY.x, placement.screenXY.xUnits, viewSize.width());
  const double sy = placed(placement.screenXY.y, placement.screenXY.yUnits,
                           viewSize.height());
  const double rx = placed(placement.rotationXY.x, placement.rotationXY.xUnits,
                           viewSize.width());
  const double ry = placed(placement.rotationXY.y, placement.rotationXY.yUnits,
                           viewSize.height());
  KmlScreenRect placedRect;
  placedRect.rect = QRectF(sx - ox, viewSize.height() - (sy - oy) - h, w, h);
  placedRect.pivot = QPointF(rx, viewSize.height() - ry);
  placedRect.rotationDeg = -placement.rotationDeg;
  return placedRect;
}

} // namespace ts
