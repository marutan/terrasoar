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
#include "ts/kml/kmledit.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#include <QPointF>
#include <QStringList>

#include "ts/geo/geodetic.h"
#include "ts/kml/kmlfeatureprovider.h"
#include "ts/kml/kmloverlays.h"
#include "ts/maths/angles.h"

namespace ts
{

namespace
{

/** A list of coordinates of a geometry, to change. */
struct Ring {
  std::vector<KmlCoordinate>* coordinates = nullptr;
  /** A ring: its last point repeats its first. */
  bool closed = false;
  /** Points can't be added or taken away (a point, a track). */
  bool fixed = false;
};

void collectRings(KmlGeometry& geometry, std::vector<Ring>& rings)
{
  switch (geometry.kind) {
  case KmlGeometry::Kind::Point:
  case KmlGeometry::Kind::Track:
    rings.push_back(Ring{&geometry.coordinates, false, true});
    break;
  case KmlGeometry::Kind::LineString:
    rings.push_back(Ring{&geometry.coordinates, false, false});
    break;
  case KmlGeometry::Kind::LinearRing:
    rings.push_back(Ring{&geometry.coordinates, true, false});
    break;
  case KmlGeometry::Kind::Polygon:
    rings.push_back(Ring{&geometry.coordinates, true, false});
    for (std::vector<KmlCoordinate>& hole : geometry.inner) {
      rings.push_back(Ring{&hole, true, false});
    }
    break;
  case KmlGeometry::Kind::MultiGeometry:
    for (KmlGeometry& child : geometry.children) {
      collectRings(child, rings);
    }
    break;
  }
}

std::vector<Ring> ringsOf(KmlFeature& placemark)
{
  std::vector<Ring> rings;
  if (placemark.geometry) {
    collectRings(*placemark.geometry, rings);
  }
  return rings;
}

/** How many vertices a ring has, its repeated closing point not counted. */
int32_t distinct(Ring ring)
{
  const std::vector<KmlCoordinate>& c = *ring.coordinates;
  const int32_t n = static_cast<int32_t>(c.size());
  return ring.closed && n >= 2 && c.front() == c.back() ? n - 1 : n;
}

/** The ring @p ring of @p placemark; null if none. */
std::optional<Ring> ringAt(KmlFeature& placemark, int32_t ring)
{
  std::vector<Ring> rings = ringsOf(placemark);
  if (ring < 0 || static_cast<std::size_t>(ring) >= rings.size()) {
    return std::nullopt;
  }
  return rings[static_cast<std::size_t>(ring)];
}

std::vector<int32_t> pathRows(const QString& path)
{
  std::vector<int32_t> rows;
  if (path.isEmpty()) {
    return rows;
  }
  for (const QString& part : path.split(QLatin1Char('.'))) {
    bool ok = false;
    const int32_t row = part.toInt(&ok);
    rows.push_back(ok ? row : -1);
  }
  return rows;
}

bool isContainer(const KmlFeature& feature)
{
  return feature.kind == KmlFeature::Kind::Document ||
         feature.kind == KmlFeature::Kind::Folder;
}

/**
 * A ground overlay's corners: its quad, or its box's (SW, SE, NE, NW of the
 * picture), turned by its rotation where it is drawn.
 */
std::vector<KmlCoordinate> overlayCorners(const KmlFeature& overlay)
{
  const KmlLatLonBox box = overlay.latLonBox.value_or(KmlLatLonBox{});
  if (box.quad.size() == 4) {
    return box.quad;
  }
  std::vector<KmlCoordinate> corners;
  // The picture's corners (across, down), as kmlOverlayGroundPoint()
  // places them.
  for (const QPointF& uv : {QPointF(0.0, 1.0), QPointF(1.0, 1.0),
                            QPointF(1.0, 0.0), QPointF(0.0, 0.0)}) {
    const QPointF at = kmlOverlayGroundPoint(box, uv.x(), uv.y());
    corners.push_back(KmlCoordinate{normaliseLonDeg(at.x()),
                                    std::clamp(at.y(), -90.0, 90.0), 0.0});
  }
  return corners;
}

/**
 * A LatLonBox as its centre, size and rotation: the picture's frame. Its
 * rotation turns it about the centre in degrees of longitude and latitude,
 * as it is drawn (kmlOverlayGroundPoint()).
 */
struct BoxFrame {
  double centreLon = 0.0;
  double centreLat = 0.0;
  double width = 0.0;
  double height = 0.0;
  double rotationRad = 0.0;
};

BoxFrame boxFrameOf(const KmlLatLonBox& box)
{
  double east = box.east;
  if (east <= box.west) {
    east += 360.0;
  }
  BoxFrame frame;
  frame.centreLon = (box.west + east) / 2.0;
  frame.centreLat = (box.south + box.north) / 2.0;
  frame.width = east - box.west;
  frame.height = box.north - box.south;
  frame.rotationRad = degToRad(box.rotationDeg);
  return frame;
}

/** A place in @p frame's turned axes from its centre (x across, y up). */
// Longitude, then latitude, as everywhere in the program.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
QPointF boxLocal(const BoxFrame& frame, double lonDeg, double latDeg)
{
  double dx = lonDeg - frame.centreLon;
  while (dx > 180.0) {
    dx -= 360.0;
  }
  while (dx < -180.0) {
    dx += 360.0;
  }
  const double dy = latDeg - frame.centreLat;
  const double c = std::cos(frame.rotationRad);
  const double s = std::sin(frame.rotationRad);
  return QPointF(dx * c + dy * s, -dx * s + dy * c);
}

/**
 * Sets @p box to a picture whose (turned) frame spans @p low to @p high
 * in @p frame's axes, its rotation kept: the edges given stay where they
 * are on the ground.
 */
void setBoxSpan(KmlLatLonBox& box, const BoxFrame& frame, QPointF low,
                QPointF high)
{
  const QPointF middle = (low + high) / 2.0;
  const double c = std::cos(frame.rotationRad);
  const double s = std::sin(frame.rotationRad);
  const double lon = frame.centreLon + middle.x() * c - middle.y() * s;
  const double lat = frame.centreLat + middle.x() * s + middle.y() * c;
  const double width = std::abs(high.x() - low.x());
  const double height = std::abs(high.y() - low.y());
  box.west = normaliseLonDeg(lon - width / 2.0);
  box.east = normaliseLonDeg(lon + width / 2.0);
  box.south = std::clamp(lat - height / 2.0, -90.0, 90.0);
  box.north = std::clamp(lat + height / 2.0, -90.0, 90.0);
}

constexpr int32_t overlayCentre = kmlOverlayCentreHandle;
constexpr int32_t overlayFirstSide = kmlOverlayFirstSideHandle;

/** The longitude @p lonDeg the shorter way round from @p fromDeg. */
// A longitude, then the one it should be near.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
double lonNear(double lonDeg, double fromDeg)
{
  double l = lonDeg;
  while (l - fromDeg > 180.0) {
    l -= 360.0;
  }
  while (l - fromDeg < -180.0) {
    l += 360.0;
  }
  return l;
}

/**
 * The middle of side @p side (0 south: corners 0–1, 1 east: 1–2, 2 north:
 * 2–3, 3 west: 3–0) of a ground overlay (lon x, lat y).
 */
QPointF overlaySideMiddle(const std::vector<KmlCoordinate>& corners,
                          int32_t side)
{
  const KmlCoordinate& a = corners[static_cast<std::size_t>(side)];
  const KmlCoordinate& b = corners[static_cast<std::size_t>((side + 1) % 4)];
  return QPointF((a.lonDeg + lonNear(b.lonDeg, a.lonDeg)) / 2.0,
                 (a.latDeg + b.latDeg) / 2.0);
}

/** A ground overlay's centre: between its corners (lon x, lat y). */
QPointF overlayCentreOf(const KmlFeature& overlay)
{
  const std::vector<KmlCoordinate> corners = overlayCorners(overlay);
  double lon = 0.0;
  double lat = 0.0;
  for (const KmlCoordinate& c : corners) {
    // Longitudes continuous from the first corner (across 180°).
    double l = c.lonDeg;
    while (l - corners.front().lonDeg > 180.0) {
      l -= 360.0;
    }
    while (l - corners.front().lonDeg < -180.0) {
      l += 360.0;
    }
    lon += l;
    lat += c.latDeg;
  }
  const double n = static_cast<double>(corners.size());
  return QPointF(lon / n, lat / n);
}

/** Returns @p angleRad brought into (-π, π]. */
double wrapAngleRad(double angleRad)
{
  double a = std::remainder(angleRad, 2.0 * pi);
  if (a <= -pi) {
    a += 2.0 * pi;
  }
  return a;
}

/**
 * Turns a ground overlay's @p box about its @p centre (lon x, lat y) so
 * that corner @p index points towards @p lonDeg, @p latDeg, its size and
 * shape kept. A box's rotation
 * changes (it turns in degrees of longitude and latitude, as it is drawn);
 * a quad's corners turn in local metres (longitudes scaled by the cosine
 * of the centre's latitude), so it keeps its shape on the ground.
 */
// Longitude, then latitude, as everywhere in the program.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool rotateOverlayTowards(KmlLatLonBox& box, QPointF centre, int32_t index,
                          double lonDeg, double latDeg)
{
  if (box.quad.size() == 4) {
    const double scale = std::cos(degToRad(centre.y()));
    if (!(scale > 1e-9)) {
      return false;
    }
    const std::function<QPointF(double, double)> local =
        [&centre, scale](double lon, double lat) {
          return QPointF((lonNear(lon, centre.x()) - centre.x()) * scale,
                         lat - centre.y());
        };
    const KmlCoordinate& corner = box.quad[static_cast<std::size_t>(index)];
    const QPointF from = local(corner.lonDeg, corner.latDeg);
    const QPointF to = local(lonDeg, latDeg);
    if (std::hypot(from.x(), from.y()) < 1e-12 ||
        std::hypot(to.x(), to.y()) < 1e-12) {
      return false;
    }
    const double turn =
        std::atan2(to.y(), to.x()) - std::atan2(from.y(), from.x());
    const double c = std::cos(turn);
    const double s = std::sin(turn);
    for (KmlCoordinate& q : box.quad) {
      const QPointF p = local(q.lonDeg, q.latDeg);
      q.lonDeg = normaliseLonDeg(centre.x() + (p.x() * c - p.y() * s) / scale);
      q.latDeg = std::clamp(centre.y() + p.x() * s + p.y() * c, -90.0, 90.0);
    }
    return true;
  }
  // A box: the angle from the centre to the pointer, less the corner's
  // own angle in the unturned picture, is its rotation.
  const BoxFrame frame = boxFrameOf(box);
  const double dx = lonNear(lonDeg, frame.centreLon) - frame.centreLon;
  const double dy = latDeg - frame.centreLat;
  if (std::hypot(dx, dy) < 1e-12) {
    return false;
  }
  const bool east = index == 1 || index == 2;
  const bool north = index == 2 || index == 3;
  const double cornerRad = std::atan2(north ? frame.height : -frame.height,
                                      east ? frame.width : -frame.width);
  const double rotation =
      radToDeg(wrapAngleRad(std::atan2(dy, dx) - cornerRad));
  box.rotationDeg = rotation; // KML's -180 to 180
  return true;
}

/**
 * Moves side @p side (0 south … 3 west) of a box across itself, along the
 * picture's turned axes; the opposite side stays, or with @p fromCentre
 * mirrors it so the centre stays.
 */
// Longitude, then latitude, as everywhere in the program.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void moveBoxSide(KmlLatLonBox& box, int32_t side, double lonDeg, double latDeg,
                 bool fromCentre)
{
  const BoxFrame frame = boxFrameOf(box);
  const QPointF p = boxLocal(frame, lonDeg, latDeg);
  const double w = frame.width / 2.0;
  const double h = frame.height / 2.0;
  QPointF low(-w, -h);
  QPointF high(w, h);
  const bool across = side == 0 || side == 2; // south or north: y
  if (fromCentre) {
    // The opposite side mirrors it: the centre stays.
    if (across) {
      low.setY(-p.y());
      high.setY(p.y());
    } else {
      low.setX(-p.x());
      high.setX(p.x());
    }
  } else if (side == 0) {
    low.setY(p.y());
  } else if (side == 1) {
    high.setX(p.x());
  } else if (side == 2) {
    high.setY(p.y());
  } else {
    low.setX(p.x());
  }
  setBoxSpan(box, frame, low, high);
}

/**
 * Moves side @p side of a quad across itself: its two corners together,
 * by the pointer's offset from its middle along the side's normal (in
 * local metres: longitudes shrink by cos(latitude)); with @p fromCentre
 * the opposite side moves the other way, so the centre (the corners' mean)
 * stays. Returns false for a side of no length.
 */
// Longitude, then latitude, as everywhere in the program.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool moveQuadSide(std::vector<KmlCoordinate>& quad, int32_t side, double lonDeg,
                  double latDeg, bool fromCentre)
{
  const KmlCoordinate& a = quad[static_cast<std::size_t>(side)];
  const KmlCoordinate& b = quad[static_cast<std::size_t>((side + 1) % 4)];
  const QPointF middle = overlaySideMiddle(quad, side);
  const double scale = std::cos(degToRad(middle.y()));
  const double dx = (lonNear(b.lonDeg, a.lonDeg) - a.lonDeg) * scale;
  const double dy = b.latDeg - a.latDeg;
  const double length = std::hypot(dx, dy);
  if (!(length > 0.0) || !(scale > 1e-9)) {
    return false;
  }
  const double nx = -dy / length;
  const double ny = dx / length;
  const double px = (lonNear(lonDeg, middle.x()) - middle.x()) * scale;
  const double py = latDeg - middle.y();
  const double across = px * nx + py * ny;
  const double dLon = across * nx / scale;
  const double dLat = across * ny;
  const std::function<void(int32_t, double)> shift = [&](int32_t i,
                                                         double sign) {
    KmlCoordinate& corner = quad[static_cast<std::size_t>(i % 4)];
    corner.lonDeg += sign * dLon;
    corner.latDeg = std::clamp(corner.latDeg + sign * dLat, -90.0, 90.0);
  };
  shift(side, 1.0);
  shift(side + 1, 1.0);
  if (fromCentre) {
    shift(side + 2, -1.0);
    shift(side + 3, -1.0);
  }
  return true;
}

/**
 * Moves corner @p index (0–3) of a ground overlay to @p lonDeg, @p latDeg:
 * a quad's freely, a box's two sides along its turned axes; the opposite
 * corner stays, or with @p fromCentre moves the other way so the centre
 * stays.
 */
// Longitude, then latitude, as everywhere in the program.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void moveCorner(KmlLatLonBox& box, int32_t index, double lonDeg, double latDeg,
                bool fromCentre)
{
  if (box.quad.size() == 4) {
    KmlCoordinate& corner = box.quad[static_cast<std::size_t>(index)];
    if (fromCentre) {
      const double dLon = lonNear(lonDeg, corner.lonDeg) - corner.lonDeg;
      const double dLat = latDeg - corner.latDeg;
      KmlCoordinate& opposite =
          box.quad[static_cast<std::size_t>((index + 2) % 4)];
      opposite.lonDeg -= dLon;
      opposite.latDeg = std::clamp(opposite.latDeg - dLat, -90.0, 90.0);
    }
    corner.lonDeg = lonDeg;
    corner.latDeg = latDeg;
    return;
  }
  // A box stays a box.
  const BoxFrame frame = boxFrameOf(box);
  const QPointF p = boxLocal(frame, lonDeg, latDeg);
  const double w = frame.width / 2.0;
  const double h = frame.height / 2.0;
  const bool east = index == 1 || index == 2;
  const bool north = index == 2 || index == 3;
  // From the centre, the opposite corner mirrors the pointer.
  const QPointF opposite =
      fromCentre ? -p : QPointF(east ? -w : w, north ? -h : h);
  setBoxSpan(box, frame, opposite, p);
}

// Longitude, then latitude, as everywhere in the program.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool moveOverlayCorner(KmlFeature& overlay, int32_t index, double lonDeg,
                       double latDeg, KmlHandleDrag drag)
{
  if (!overlay.latLonBox || index < 0 || index >= overlayFirstSide + 4) {
    return false;
  }
  KmlLatLonBox& box = *overlay.latLonBox;
  const bool fromCentre = drag == KmlHandleDrag::FromCentre;
  if (index >= overlayFirstSide) {
    const int32_t side = index - overlayFirstSide;
    if (box.quad.size() == 4) {
      return moveQuadSide(box.quad, side, lonDeg, latDeg, fromCentre);
    }
    moveBoxSide(box, side, lonDeg, latDeg, fromCentre);
    return true;
  }
  if (index == overlayCentre) {
    // The whole overlay, the shorter way round.
    const QPointF centre = overlayCentreOf(overlay);
    kmlTranslate(overlay, lonNear(lonDeg, centre.x()) - centre.x(),
                 latDeg - centre.y());
    return true;
  }
  if (drag == KmlHandleDrag::Rotate) {
    return rotateOverlayTowards(box, overlayCentreOf(overlay), index, lonDeg,
                                latDeg);
  }
  moveCorner(box, index, lonDeg, latDeg, fromCentre);
  return true;
}

int32_t countUsers(const KmlFeature& feature, const QString& url)
{
  int32_t count = feature.styleUrl == url ? 1 : 0;
  for (const KmlStyleMap& map : feature.styleMaps) {
    count += map.normalUrl == url || map.highlightUrl == url ? 1 : 0;
  }
  for (const KmlFeature& child : feature.children) {
    count += countUsers(child, url);
  }
  return count;
}

} // namespace

KmlFeature* kmlFeatureAt(KmlDocument& document, const QString& path)
{
  KmlFeature* feature = &document.root;
  for (const int32_t row : pathRows(path)) {
    if (row < 0 || static_cast<std::size_t>(row) >= feature->children.size()) {
      return nullptr;
    }
    feature = &feature->children[static_cast<std::size_t>(row)];
  }
  return feature;
}

namespace
{

bool findPath(const KmlFeature& at, const KmlFeature* feature,
              const QString& path, QString* found)
{
  if (&at == feature) {
    *found = path;
    return true;
  }
  for (std::size_t i = 0; i < at.children.size(); ++i) {
    if (findPath(at.children[i], feature,
                 kmlChildPath(path, static_cast<int32_t>(i)), found)) {
      return true;
    }
  }
  return false;
}

} // namespace

std::optional<QString> kmlPathOf(const KmlDocument& document,
                                 const KmlFeature* feature)
{
  QString path;
  if (findPath(document.root, feature, QString(), &path)) {
    return path;
  }
  return std::nullopt;
}

KmlFeature kmlWithoutSource(KmlFeature feature)
{
  feature.source.reset();
  for (KmlFeature& child : feature.children) {
    child = kmlWithoutSource(std::move(child));
  }
  return feature;
}

const KmlFeature* kmlFeatureAt(const KmlDocument& document, const QString& path)
{
  const KmlFeature* feature = &document.root;
  for (const int32_t row : pathRows(path)) {
    if (row < 0 || static_cast<std::size_t>(row) >= feature->children.size()) {
      return nullptr;
    }
    feature = &feature->children[static_cast<std::size_t>(row)];
  }
  return feature;
}

QString kmlChildPath(const QString& parentPath, int32_t row)
{
  return parentPath.isEmpty()
             ? QString::number(row)
             : parentPath + QLatin1Char('.') + QString::number(row);
}

QString kmlParentPath(const QString& path)
{
  const int32_t dot = static_cast<int32_t>(path.lastIndexOf(QLatin1Char('.')));
  return dot < 0 ? QString() : path.left(dot);
}

int32_t kmlRowOf(const QString& path)
{
  if (path.isEmpty()) {
    return -1;
  }
  bool ok = false;
  const int32_t row = path.section(QLatin1Char('.'), -1).toInt(&ok);
  return ok ? row : -1;
}

QString kmlInsertFeature(KmlDocument& document, const QString& parentPath,
                         KmlFeature feature, int32_t row)
{
  KmlFeature* parent = kmlFeatureAt(document, parentPath);
  if (parent == nullptr || !isContainer(*parent)) {
    return QString();
  }
  const int32_t size = static_cast<int32_t>(parent->children.size());
  const int32_t at = row < 0 || row > size ? size : row;
  parent->children.insert(parent->children.begin() + at, std::move(feature));
  return kmlChildPath(parentPath, at);
}

std::optional<KmlFeature> kmlTakeFeature(KmlDocument& document,
                                         const QString& path)
{
  KmlFeature* parent = kmlFeatureAt(document, kmlParentPath(path));
  const int32_t row = kmlRowOf(path);
  if (parent == nullptr || row < 0 ||
      static_cast<std::size_t>(row) >= parent->children.size()) {
    return std::nullopt;
  }
  KmlFeature taken = std::move(parent->children[static_cast<std::size_t>(row)]);
  parent->children.erase(parent->children.begin() + row);
  return taken;
}

QString kmlMoveFeature(KmlDocument& document, const QString& path,
                       const QString& parentPath, int32_t row)
{
  // Not into itself or anything inside it.
  if (path.isEmpty() || parentPath == path ||
      parentPath.startsWith(path + QLatin1Char('.'))) {
    return QString();
  }
  KmlFeature* parent = kmlFeatureAt(document, parentPath);
  if (parent == nullptr || !isContainer(*parent) ||
      kmlFeatureAt(document, path) == nullptr) {
    return QString();
  }
  // The parent's path once the feature is out (an earlier sibling of one
  // of its containers moves up a row).
  const std::vector<int32_t> moved = pathRows(path);
  std::vector<int32_t> target = pathRows(parentPath);
  if (target.size() >= moved.size() &&
      std::equal(moved.begin(), moved.end() - 1, target.begin()) &&
      target[moved.size() - 1] > moved.back()) {
    --target[moved.size() - 1];
  }
  QStringList parts;
  for (const int32_t r : target) {
    parts << QString::number(r);
  }
  std::optional<KmlFeature> feature = kmlTakeFeature(document, path);
  if (!feature) {
    return QString();
  }
  return kmlInsertFeature(document, parts.join(QLatin1Char('.')),
                          std::move(*feature), row);
}

std::vector<KmlHandle> kmlHandles(const KmlFeature& placemark)
{
  std::vector<KmlHandle> handles;
  if (placemark.kind == KmlFeature::Kind::GroundOverlay &&
      placemark.latLonBox) {
    const std::vector<KmlCoordinate> corners = overlayCorners(placemark);
    for (std::size_t i = 0; i < corners.size(); ++i) {
      handles.push_back(KmlHandle{0, static_cast<int32_t>(i), false, false,
                                  false, corners[i].lonDeg, corners[i].latDeg});
    }
    const QPointF centre = overlayCentreOf(placemark);
    handles.push_back(KmlHandle{0, overlayCentre, false, true, false,
                                centre.x(), centre.y()});
    for (int32_t side = 0; side < 4; ++side) {
      const QPointF middle = overlaySideMiddle(corners, side);
      handles.push_back(KmlHandle{0, overlayFirstSide + side, false, false,
                                  true, middle.x(), middle.y()});
    }
    return handles;
  }
  KmlFeature copy = placemark;
  const std::vector<Ring> rings = ringsOf(copy);
  for (std::size_t r = 0; r < rings.size(); ++r) {
    const Ring& ring = rings[r];
    const std::vector<KmlCoordinate>& c = *ring.coordinates;
    const int32_t n = distinct(ring);
    const int32_t index = static_cast<int32_t>(r);
    for (int32_t i = 0; i < n; ++i) {
      const KmlCoordinate& at = c[static_cast<std::size_t>(i)];
      handles.push_back(
          KmlHandle{index, i, false, false, false, at.lonDeg, at.latDeg});
    }
    if (ring.fixed) {
      continue;
    }
    // Middles of the edges, the closing one of a ring too.
    const int32_t edges = ring.closed ? n : n - 1;
    for (int32_t i = 0; i < edges; ++i) {
      const KmlCoordinate& a = c[static_cast<std::size_t>(i)];
      const KmlCoordinate& b = c[static_cast<std::size_t>((i + 1) % n)];
      handles.push_back(KmlHandle{index, i + 1, true, false, false,
                                  (a.lonDeg + b.lonDeg) / 2.0,
                                  (a.latDeg + b.latDeg) / 2.0});
    }
  }
  return handles;
}

bool kmlMoveVertex(KmlFeature& placemark, int32_t ring, int32_t index,
                   double lonDeg, double latDeg, KmlHandleDrag drag)
{
  if (placemark.kind == KmlFeature::Kind::GroundOverlay) {
    return ring == 0 &&
           moveOverlayCorner(placemark, index, lonDeg, latDeg, drag);
  }
  const std::optional<Ring> found = ringAt(placemark, ring);
  if (!found || index < 0 || index >= distinct(*found)) {
    return false;
  }
  std::vector<KmlCoordinate>& c = *found->coordinates;
  const bool closing = found->closed && c.size() >= 2 && c.front() == c.back();
  c[static_cast<std::size_t>(index)].lonDeg = lonDeg;
  c[static_cast<std::size_t>(index)].latDeg = latDeg;
  if (closing && index == 0) {
    c.back() = c.front();
  }
  return true;
}

// The ring, then the vertex in it (as KmlHandle).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool kmlInsertVertex(KmlFeature& placemark, int32_t ring, int32_t index,
                     double lonDeg, double latDeg)
{
  const std::optional<Ring> found = ringAt(placemark, ring);
  if (!found || found->fixed || index < 0 ||
      index > static_cast<int32_t>(found->coordinates->size())) {
    return false;
  }
  std::vector<KmlCoordinate>& c = *found->coordinates;
  const std::size_t at = static_cast<std::size_t>(index);
  const double before = at > 0 ? c[at - 1].altM : 0.0;
  const double after = at < c.size() ? c[at].altM : before;
  c.insert(c.begin() + index,
           KmlCoordinate{lonDeg, latDeg, (before + after) / 2.0});
  return true;
}

// The ring, then the vertex in it (as KmlHandle).
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool kmlDeleteVertex(KmlFeature& placemark, int32_t ring, int32_t index)
{
  const std::optional<Ring> found = ringAt(placemark, ring);
  if (!found || found->fixed || index < 0 || index >= distinct(*found)) {
    return false;
  }
  const int32_t least = found->closed ? 3 : 2;
  if (distinct(*found) <= least) {
    return false;
  }
  std::vector<KmlCoordinate>& c = *found->coordinates;
  const bool closing = found->closed && c.front() == c.back();
  c.erase(c.begin() + index);
  if (closing && index == 0) {
    c.back() = c.front();
  }
  return true;
}

// Longitude, then latitude, as everywhere in the program.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void kmlTranslate(KmlFeature& placemark, double dLonDeg, double dLatDeg)
{
  for (const Ring& ring : ringsOf(placemark)) {
    for (KmlCoordinate& c : *ring.coordinates) {
      c.lonDeg += dLonDeg;
      c.latDeg = std::clamp(c.latDeg + dLatDeg, -90.0, 90.0);
    }
  }
  if (placemark.latLonBox) {
    KmlLatLonBox& box = *placemark.latLonBox;
    box.west += dLonDeg;
    box.east += dLonDeg;
    box.south = std::clamp(box.south + dLatDeg, -90.0, 90.0);
    box.north = std::clamp(box.north + dLatDeg, -90.0, 90.0);
    for (KmlCoordinate& c : box.quad) {
      c.lonDeg += dLonDeg;
      c.latDeg = std::clamp(c.latDeg + dLatDeg, -90.0, 90.0);
    }
  }
}

int32_t kmlStyleUsers(const KmlDocument& document, const QString& id)
{
  return countUsers(document.root, QLatin1Char('#') + id);
}

// The key drawing knows it by, then its file.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
KmlEditDocument::KmlEditDocument(KmlDocument document, QString key,
                                 QString filePath)
    : m_document(std::move(document)), m_key(std::move(key)),
      m_filePath(std::move(filePath))
{
  m_document.path = m_key;
  publish();
}

void KmlEditDocument::setSaved(const QString& filePath)
{
  m_filePath = filePath;
  m_savedRevision = m_revision;
}

bool KmlEditDocument::edit(const QString& description,
                           const std::function<bool(KmlDocument&)>& change,
                           int64_t group)
{
  Step before{description, m_document, m_revision, group};
  if (!change(m_document)) {
    m_document = std::move(before.document);
    return false;
  }
  m_undo.push_back(std::move(before));
  if (m_undo.size() > mostUndo) {
    m_undo.erase(m_undo.begin());
  }
  m_redo.clear();
  m_revision = m_nextRevision++;
  publish();
  return true;
}

void KmlEditDocument::adjust(const std::function<void(KmlDocument&)>& change)
{
  change(m_document);
  // Kept by undo steps too, so it isn't lost by undoing an edit.
  for (Step& step : m_undo) {
    change(step.document);
  }
  for (Step& step : m_redo) {
    change(step.document);
  }
  m_revision = m_nextRevision++;
  publish();
}

QString KmlEditDocument::undoText() const
{
  return m_undo.empty() ? QString() : m_undo.back().description;
}

QString KmlEditDocument::redoText() const
{
  return m_redo.empty() ? QString() : m_redo.back().description;
}

bool KmlEditDocument::undo()
{
  if (m_undo.empty()) {
    return false;
  }
  Step step = std::move(m_undo.back());
  m_undo.pop_back();
  m_redo.push_back(Step{step.description, m_document, m_revision, step.group});
  m_document = std::move(step.document);
  m_revision = step.revision;
  publish();
  return true;
}

bool KmlEditDocument::redo()
{
  if (m_redo.empty()) {
    return false;
  }
  Step step = std::move(m_redo.back());
  m_redo.pop_back();
  m_undo.push_back(Step{step.description, m_document, m_revision, step.group});
  m_document = std::move(step.document);
  m_revision = step.revision;
  publish();
  return true;
}

void KmlEditDocument::publish()
{
  m_shared = makeSharedKmlDocument(m_document);
  registerKmlDocument(m_key, m_shared);
}

} // namespace ts
