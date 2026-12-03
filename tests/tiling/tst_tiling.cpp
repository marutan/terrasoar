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

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

#include <QColor>
#include <QElapsedTimer>
#include <QStringList>
#include <QtTest>

#include "concurrency.h"
#include "ts/camera/camera.h"
#include "ts/camera/cameracontroller.h"
#include "ts/elevation/heightgrid.h"
#include "ts/geo/geodetic.h"
#include "ts/maths/angles.h"
#include "ts/projection/projection.h"
#include "ts/providers/testproviders.h"
#include "ts/tiling/lrucache.h"
#include "ts/tiling/motionhold.h"
#include "ts/tiling/tilekey.h"
#include "ts/tiling/tileloader.h"
#include "ts/tiling/tilemesh.h"
#include "ts/tiling/tileselector.h"

namespace
{

constexpr double widthPx = 800.0;
constexpr double heightPx = 600.0;

ts::Camera makeCamera(const ts::CameraPose& pose)
{
  ts::Camera camera;
  camera.setViewportSize(widthPx, heightPx);
  camera.setPose(pose);
  return camera;
}

ts::Vec3 offsetOf(const ts::TileVertex& v)
{
  return ts::Vec3{static_cast<double>(v.offsetM[0]),
                  static_cast<double>(v.offsetM[1]),
                  static_cast<double>(v.offsetM[2])};
}

bool everythingRenderable(ts::TileKey /*key*/)
{
  return true;
}

QString joined(const std::vector<ts::TileKey>& keys)
{
  QStringList list;
  for (const ts::TileKey& key : keys) {
    list << key.toString();
  }
  return list.join(QLatin1Char(' '));
}

std::set<std::string> keyStrings(const std::vector<ts::TileKey>& keys)
{
  std::set<std::string> result;
  for (const ts::TileKey& key : keys) {
    result.insert(key.toString().toStdString());
  }
  return result;
}

/**
 * Checks that every pixel (on a grid) showing the globe is covered by
 * exactly one selected tile. Returns the number of failures.
 */
int32_t coverageFailures(const ts::Camera& camera,
                         const std::vector<ts::TileKey>& tiles)
{
  int32_t failures = 0;
  for (int32_t row = 0; row < 30; ++row) {
    for (int32_t column = 0; column < 40; ++column) {
      const std::optional<ts::Geodetic> hit = camera.pickGeodetic(
          (column + 0.5) * widthPx / 40.0, (row + 0.5) * heightPx / 30.0);
      if (!hit) {
        continue;
      }
      const double lat = hit->latDeg;
      const double lon = hit->lonDeg;
      const int32_t covering = static_cast<int32_t>(std::count_if(
          tiles.begin(), tiles.end(), [lat, lon](ts::TileKey key) {
            return key.bounds().contains(lat, lon);
          }));
      // Points exactly on a shared edge belong to two tiles.
      if (covering < 1 || covering > 4) {
        ++failures;
      }
    }
  }
  return failures;
}

/** A camera on the flat map of @p projection (by identifier). */
ts::Camera makeMapCamera(const char* projection, const ts::CameraPose& pose)
{
  ts::Camera camera;
  camera.setViewportSize(widthPx, heightPx);
  camera.setMapProjection(ts::projectionById(QLatin1String(projection)));
  camera.setMorph(1.0);
  camera.setPose(pose);
  return camera;
}

bool overlaps(const std::vector<ts::TileKey>& tiles)
{
  for (const ts::TileKey& a : tiles) {
    for (const ts::TileKey& b : tiles) {
      if (a != b && a.contains(b)) {
        return true;
      }
    }
  }
  return false;
}

/** A provider that counts its loads and can be slowed down. */
class CountingProvider : public ts::ImageryProvider
{
public:
  QString id() const override { return QStringLiteral("test:counting"); }
  QString name() const override { return QStringLiteral("counting"); }
  int32_t maximumLevel() const override { return ts::TileKey::maximumLevel; }
  int32_t tileSizePx() const override { return 16; }
  QImage loadImage(ts::TileKey key, const std::atomic<bool>& cancelled) override
  {
    ++loads;
    {
      const std::lock_guard<std::mutex> lock(mutex);
      started.push_back(key);
    }
    for (int32_t i = 0; i < delayLoops && !cancelled.load(); ++i) {
      std::this_thread::sleep_for(std::chrono::microseconds(100));
    }
    QImage image(16, 16, QImage::Format_RGBA8888);
    image.fill(QColor(key.level * 10, key.x % 256, key.y % 256));
    return image;
  }

  /** The tiles loaded so far, in the order they were started. */
  std::vector<ts::TileKey> startedKeys()
  {
    const std::lock_guard<std::mutex> lock(mutex);
    return started;
  }

  /** How many loads began, and how long each takes unless cancelled. */
  std::atomic<int32_t> loads{0};
  int32_t delayLoops = 0;
  /** The keys started, in order (under mutex; see startedKeys()). */
  std::mutex mutex;
  std::vector<ts::TileKey> started;
};

/** Fails every tile deeper than level 2, as a server with errors there. */
class FailingDeepProvider : public CountingProvider
{
public:
  ts::ImageLoadResult loadTileImage(ts::TileKey key,
                                    const std::atomic<bool>& cancelled) override
  {
    if (key.level > 2) {
      ts::ImageLoadResult failed;
      failed.outcome = ts::ImageLoadResult::Outcome::Failed;
      return failed;
    }
    return CountingProvider::loadTileImage(key, cancelled);
  }
};

} // namespace

/** Unit tests for ts/tiling: keys, meshes, selection, cache and loader. */
class TestTiling : public QObject
{
  Q_OBJECT

private slots:
  // --- Keys -----------------------------------------------------------------

  void rootsAndSizes()
  {
    const std::array<ts::TileKey, 2> roots = ts::TileKey::roots();
    QCOMPARE(roots[0].bounds().westDeg, -180.0);
    QCOMPARE(roots[0].bounds().eastDeg, 0.0);
    QCOMPARE(roots[1].bounds().eastDeg, 180.0);
    QCOMPARE(roots[0].bounds().northDeg, 90.0);
    QCOMPARE(roots[0].bounds().southDeg, -90.0);
    QCOMPARE(ts::TileKey::columns(3), std::int64_t{16});
    QCOMPARE(ts::TileKey::rows(3), std::int64_t{8});
    QCOMPARE(ts::TileKey::sizeDeg(3), 22.5);
    QVERIFY((ts::TileKey{24, (1 << 25) - 1, (1 << 24) - 1}.isValid()));
    QVERIFY(!(ts::TileKey{3, 16, 0}.isValid()));
    QVERIFY(!(ts::TileKey{3, 0, 8}.isValid()));
    QVERIFY(!(ts::TileKey{25, 0, 0}.isValid()));
  }

  void containingRoundTrip_data()
  {
    QTest::addColumn<double>("latDeg");
    QTest::addColumn<double>("lonDeg");
    QTest::newRow("Greenwich") << 51.4769 << -0.0005;
    QTest::newRow("Sydney") << -33.8568 << 151.2153;
    QTest::newRow("antimeridian west") << 10.0 << -180.0;
    QTest::newRow("antimeridian east") << 10.0 << 180.0;
    QTest::newRow("beyond 180") << 10.0 << 190.0;
    QTest::newRow("north pole") << 90.0 << 45.0;
    QTest::newRow("south pole") << -90.0 << -45.0;
    QTest::newRow("equator, prime meridian") << 0.0 << 0.0;
  }

  void containingRoundTrip()
  {
    // The tile containing a point contains it, at every level, and its
    // parent is the tile containing it one level up.
    QFETCH(double, latDeg);
    QFETCH(double, lonDeg);
    double lon = ts::normaliseLonDeg(lonDeg);
    if (lonDeg >= 180.0 && lon == -180.0) {
      lon = 180.0;
    }
    for (int32_t level = 0; level <= ts::TileKey::maximumLevel; ++level) {
      const ts::TileKey key =
          ts::TileKey::containing(level, ts::Geodetic{latDeg, lonDeg, 0.0});
      QVERIFY(key.isValid());
      QVERIFY2(key.bounds().contains(latDeg, lon), qPrintable(key.toString()));
      if (level > 0) {
        QCOMPARE(key.parent(),
                 ts::TileKey::containing(level - 1,
                                         ts::Geodetic{latDeg, lonDeg, 0.0}));
      }
    }
  }

  void parentsAndChildren()
  {
    const ts::TileKey key{5, 37, 11};
    for (int32_t i = 0; i < 4; ++i) {
      const ts::TileKey child = key.child(i);
      QCOMPARE(child.parent(), key);
      QVERIFY(key.contains(child));
      QVERIFY(!child.contains(key));
      const ts::GeoRect outer = key.bounds();
      const ts::GeoRect inner = child.bounds();
      QVERIFY(inner.westDeg >= outer.westDeg && inner.eastDeg <= outer.eastDeg);
      QVERIFY(inner.southDeg >= outer.southDeg &&
              inner.northDeg <= outer.northDeg);
    }
    // Child 0 is north-west, 3 south-east.
    QCOMPARE(key.child(0).bounds().northDeg, key.bounds().northDeg);
    QCOMPARE(key.child(0).bounds().westDeg, key.bounds().westDeg);
    QCOMPARE(key.child(3).bounds().southDeg, key.bounds().southDeg);
    QCOMPARE(key.child(3).bounds().eastDeg, key.bounds().eastDeg);
    QCOMPARE(ts::TileKey::roots()[1].parent(), ts::TileKey::roots()[1]);
    QVERIFY(key.contains(key));
    QVERIFY(!key.contains(ts::TileKey{5, 38, 11}));
  }

  void polesAndUniqueness()
  {
    QVERIFY((ts::TileKey{4, 3, 0}.touchesPole()));
    QVERIFY((ts::TileKey{4, 3, 15}.touchesPole()));
    QVERIFY(!(ts::TileKey{4, 3, 7}.touchesPole()));
    std::unordered_set<std::uint64_t> packed;
    for (int32_t level = 0; level < 5; ++level) {
      for (int32_t y = 0; y < ts::TileKey::rows(level); ++y) {
        for (int32_t x = 0; x < ts::TileKey::columns(level); ++x) {
          QVERIFY(packed.insert(ts::TileKey{level, x, y}.packed()).second);
        }
      }
    }
    QCOMPARE((ts::TileKey{12, 345, 67}.toString()),
             QStringLiteral("12/345/67"));
  }

  // --- Meshes
  // -----------------------------------------------------------------

  void meshTerrain()
  {
    // A ramp rising eastwards, with a strip below sea level in the west.
    const ts::TileKey key{6, 70, 20};
    ts::HeightTile heights;
    heights.key = key;
    heights.samples = 5;
    for (int32_t row = 0; row < 5; ++row) {
      for (int32_t column = 0; column < 5; ++column) {
        heights.heightsM.push_back(static_cast<float>(-50.0 + 100.0 * column));
        heights.seaLevelM.push_back(20.0F);
      }
    }
    const int32_t n = 4;
    const ts::TileMesh flat = ts::buildTileMesh(key, n);
    const ts::TileMesh raised = ts::buildTileMesh(key, n, &heights);
    QCOMPARE(raised.vertices.size(), flat.vertices.size());
    const std::size_t grid =
        (static_cast<std::size_t>(n) + 1) * (static_cast<std::size_t>(n) + 1);
    for (std::size_t i = 0; i < flat.vertices.size(); ++i) {
      // The same place on the ellipsoid either way: the shader raises it.
      QCOMPARE(raised.vertices[i].offsetM, flat.vertices[i].offsetM);
      QCOMPARE(flat.vertices[i].terrain, (std::array<float, 3>{}));
    }
    // Grid vertex (column 3, row 2): its height, the sea level, no drop.
    const ts::TileVertex& vertex = raised.vertices[2 * (n + 1) + 3];
    QCOMPARE(vertex.terrain[0], 250.0F);
    QCOMPARE(vertex.terrain[1], 20.0F);
    QCOMPARE(vertex.terrain[2], 0.0F);
    // Rising eastwards: a positive slope east, none north.
    QVERIFY(vertex.slope[0] > 0.0F);
    QCOMPARE(vertex.slope[1], 0.0F);
    // Below sea level (column 0) the sea floor is flat: the slope there is
    // that of the drawn surface, from 0 up to the next column.
    QCOMPARE(raised.vertices[0].terrain[0], -50.0F);
    // Skirts hang as far as the drawn heights vary (0 to 330 m) plus 1 m.
    for (std::size_t i = grid; i < raised.vertices.size(); ++i) {
      QCOMPARE(raised.vertices[i].terrain[2], 331.0F);
    }

    // Each edge's lowest and highest drawn terrain (for the neighbours'
    // skirts): north and south run along the ramp (0 to 330 m), west is
    // under the sea (0), east at the top (330 m).
    QCOMPARE(raised.edgeLowM, (std::array<float, 4>{0.0F, 330.0F, 0.0F, 0.0F}));
    QCOMPARE(raised.edgeHighM,
             (std::array<float, 4>{330.0F, 330.0F, 330.0F, 0.0F}));
    // Without heights, on the ellipsoid: below any sea level.
    QCOMPARE(flat.edgeLowM[0], ts::TileMesh::flatEdgeLowM);
    QCOMPARE(flat.edgeHighM[0], 0.0F);
  }

  void selectionKeepsMountainsAboveTheHorizon()
  {
    // Low over the surface, looking far: with a margin for terrain, tiles
    // just past the ellipsoid's horizon stay, mountains on them could show.
    const ts::Camera camera =
        makeCamera(ts::CameraPose{0.0, 0.0, 3.0e4, 90.0, 85.0});
    ts::TileSelectionSettings settings;
    const ts::TileSelection plain =
        ts::TileSelector(settings).select(camera, everythingRenderable);
    settings.terrainHeightM = 9000.0;
    const ts::TileSelection raised =
        ts::TileSelector(settings).select(camera, everythingRenderable);
    QVERIFY(raised.visited > plain.visited);
    QVERIFY(!overlaps(raised.render));
  }

  void meshGeometry_data()
  {
    QTest::addColumn<int32_t>("level");
    QTest::addColumn<int32_t>("x");
    QTest::addColumn<int32_t>("y");
    QTest::newRow("root") << 0 << 1 << 0;
    QTest::newRow("north pole") << 3 << 5 << 0;
    QTest::newRow("antimeridian") << 4 << 31 << 6;
    QTest::newRow("deep") << 18 << 262140 << 50000;
  }

  void meshGeometry()
  {
    QFETCH(int32_t, level);
    QFETCH(int32_t, x);
    QFETCH(int32_t, y);
    const ts::TileKey key{level, x, y};
    const int32_t n = 8;
    const ts::TileMesh mesh = ts::buildTileMesh(key, n);
    QCOMPARE(static_cast<int32_t>(mesh.vertices.size()),
             (n + 1) * (n + 1) + 4 * n);
    const ts::GeoRect rect = key.bounds();
    // Grid vertices lie on the ellipsoid (to float precision of the
    // offset) at their latitude and longitude.
    double worstM = 0.0;
    for (int32_t row = 0; row <= n; ++row) {
      for (int32_t column = 0; column <= n; ++column) {
        const ts::TileVertex& v = mesh.vertices.at(
            static_cast<std::size_t>(row) * static_cast<std::size_t>(n + 1) +
            static_cast<std::size_t>(column));
        const ts::Vec3 p = mesh.centreEcef + offsetOf(v);
        const ts::Vec3 expected = ts::geodeticToEcef(
            ts::Geodetic{rect.northDeg - rect.heightDeg() * row / n,
                         rect.westDeg + rect.widthDeg() * column / n, 0.0});
        worstM = std::max(worstM, ts::distance(p, expected));
        QCOMPARE(v.uv[0], static_cast<float>(column) / n);
        QCOMPARE(v.uv[1], static_cast<float>(row) / n);
        // Float offsets round by about 1e-7 of the tile size.
        QVERIFY(ts::length(p - mesh.centreEcef) <=
                mesh.radiusM * (1.0 + 1e-6) + 1e-3);
      }
    }
    // Float offsets: relative precision about 1e-7 of the tile size.
    QVERIFY2(worstM < 1e-6 * mesh.radiusM + 1e-3,
             qPrintable(QString::number(worstM)));
    // Skirt vertices are below the surface by the skirt depth.
    const double depthM = ts::tileSkirtDepthM(level, n);
    const int32_t gridVertices = (n + 1) * (n + 1);
    for (std::size_t i = static_cast<std::size_t>(gridVertices);
         i < mesh.vertices.size(); ++i) {
      const ts::TileVertex& v = mesh.vertices[i];
      const ts::Vec3 p = mesh.centreEcef + offsetOf(v);
      QVERIFY(std::abs(ts::ecefToGeodetic(p).heightM + depthM) <
              1e-6 * mesh.radiusM + 1e-2);
    }
  }

  void surfaceSagBoundsTheMesh()
  {
    // A mesh's flat triangles lie below the ellipsoid by at most
    // tileSurfaceSagM() (the ray-cast globe's depth allows for that), and
    // the bound is not much looser than the real gap.
    const int32_t n = ts::TileMesh::defaultSegments;
    const std::vector<std::uint16_t> indices = ts::tileMeshIndices(n);
    const std::size_t gridIndices = std::size_t{6} *
                                    static_cast<std::size_t>(n) *
                                    static_cast<std::size_t>(n);
    QVERIFY(indices.size() >= gridIndices);
    for (const ts::TileKey key :
         {ts::TileKey::containing(1, ts::Geodetic{10.0, 10.0, 0.0}),
          ts::TileKey::containing(2, ts::Geodetic{50.0, -1.0, 0.0}),
          ts::TileKey::containing(4, ts::Geodetic{-70.0, 120.0, 0.0}),
          ts::TileKey::containing(7, ts::Geodetic{51.5, -0.5, 0.0})}) {
      const ts::TileMesh mesh = ts::buildTileMesh(key, n);
      const double boundM = ts::tileSurfaceSagM(key.level, n);
      double deepestM = 0.0;
      // The grid's triangles only (the skirt hangs below on purpose).
      for (std::size_t i = 0; i + 2 < gridIndices; i += 3) {
        std::array<ts::Vec3, 3> corners;
        for (std::size_t k = 0; k < 3; ++k) {
          corners.at(k) =
              mesh.centreEcef + offsetOf(mesh.vertices.at(indices.at(i + k)));
        }
        const std::array<ts::Vec3, 4> inside = {
            (corners[0] + corners[1] + corners[2]) * (1.0 / 3.0),
            (corners[0] + corners[1]) * 0.5, (corners[1] + corners[2]) * 0.5,
            (corners[2] + corners[0]) * 0.5};
        for (const ts::Vec3& p : inside) {
          deepestM = std::max(deepestM, -ts::ecefToGeodetic(p).heightM);
        }
      }
      QVERIFY2(deepestM <= boundM * 1.0001 + 1e-3,
               qPrintable(QStringLiteral("%1: %2 m below, bound %3 m")
                              .arg(key.toString())
                              .arg(deepestM)
                              .arg(boundM)));
      QVERIFY2(deepestM >= 0.3 * boundM,
               qPrintable(QStringLiteral("%1: bound %2 m for %3 m")
                              .arg(key.toString())
                              .arg(boundM)
                              .arg(deepestM)));
    }
    // A quarter as much at each finer level.
    QVERIFY(std::abs(ts::tileSurfaceSagM(6, n) / ts::tileSurfaceSagM(5, n) -
                     0.25) < 0.001);
  }

  void meshIndicesFaceOutwards()
  {
    // Every grid triangle's normal points away from the globe's centre.
    const ts::TileKey key{3, 6, 2};
    const int32_t n = 8;
    const ts::TileMesh mesh = ts::buildTileMesh(key, n);
    const std::vector<std::uint16_t> indices = ts::tileMeshIndices(n);
    QCOMPARE(static_cast<int32_t>(indices.size()), 6 * n * n + 24 * n);
    const int32_t gridTriangleCount = 2 * n * n;
    const std::size_t gridTriangles =
        static_cast<std::size_t>(gridTriangleCount);
    for (std::size_t t = 0; t < indices.size() / 3; ++t) {
      std::array<ts::Vec3, 3> p;
      for (std::size_t k = 0; k < 3; ++k) {
        const std::uint16_t index = indices[3 * t + k];
        QVERIFY(index < mesh.vertices.size());
        const ts::TileVertex& v = mesh.vertices[index];
        p.at(k) = mesh.centreEcef + offsetOf(v);
      }
      const ts::Vec3 normal = ts::cross(p[1] - p[0], p[2] - p[0]);
      if (t < gridTriangles) {
        QVERIFY(ts::dot(normal, p[0]) > 0.0);
      } else {
        // Skirt triangles face away from the tile's middle.
        const ts::Vec3 middle = (p[0] + p[1] + p[2]) / 3.0;
        QVERIFY(ts::dot(normal, middle - mesh.centreEcef) > 0.0);
      }
    }
  }

  // --- Selection
  // --------------------------------------------------------------

  void selectionCoversViewWithoutOverlap_data()
  {
    QTest::addColumn<double>("latDeg");
    QTest::addColumn<double>("lonDeg");
    QTest::addColumn<double>("rangeM");
    QTest::addColumn<double>("tiltDeg");
    QTest::newRow("whole globe") << 20.0 << 10.0 << 2.0e7 << 0.0;
    QTest::newRow("Europe tilted") << 48.0 << 10.0 << 2.0e6 << 50.0;
    QTest::newRow("north pole") << 89.0 << 0.0 << 5.0e6 << 0.0;
    QTest::newRow("antimeridian") << -15.0 << 180.0 << 3.0e6 << 30.0;
    QTest::newRow("city") << 51.5 << -0.1 << 5.0e3 << 60.0;
  }

  void selectionCoversViewWithoutOverlap()
  {
    QFETCH(double, latDeg);
    QFETCH(double, lonDeg);
    QFETCH(double, rangeM);
    QFETCH(double, tiltDeg);
    const ts::Camera camera =
        makeCamera(ts::CameraPose{latDeg, lonDeg, rangeM, 30.0, tiltDeg});
    const ts::TileSelector selector;
    const ts::TileSelection selection =
        selector.select(camera, everythingRenderable);
    qInfo("%d tiles drawn, %d visited",
          static_cast<int32_t>(selection.render.size()), selection.visited);
    QVERIFY(!selection.render.empty());
    QVERIFY(selection.load.empty());
    QVERIFY(!overlaps(selection.render));
    QCOMPARE(coverageFailures(camera, selection.render), 0);
    // Detail is where it is needed: no drawn tile has a texel bigger than
    // the limit on screen, unless it is at the deepest level.
    for (const ts::TileKey& key : selection.render) {
      QVERIFY(selector.screenSpaceErrorPx(camera, key) <=
                  selector.settings().maximumScreenSpaceErrorPx ||
              key.level == selector.settings().maximumLevel);
    }
  }

  void selectionKeepsDetailWhileTurning()
  {
    // Tilted towards the horizon and turning a degree a frame, a tile at
    // the error limit went back to its own coarser image for a frame now
    // and then (its detailed images undrawn, evicted and fetched again).
    // Told what was split last time, the selector keeps it split until its
    // error is below keepRefinedFraction of the limit; without, the same
    // turn drops tiles still close to the limit.
    const ts::TileSelector selector;
    const double limit = selector.settings().maximumScreenSpaceErrorPx;
    const double keep = selector.settings().keepRefinedFraction;
    const std::function<int32_t(bool)> earlyDrops = [&](bool remember) {
      ts::TileSelectionMemory memory;
      std::unordered_set<ts::TileKey, ts::TileKeyHash> drawnBefore;
      int32_t drops = 0;
      for (int32_t degree = 0; degree < 360; ++degree) {
        const ts::Camera camera = makeCamera(ts::CameraPose{
            45.0, 10.0, 2.0e4, static_cast<double>(degree), 80.0});
        memory.startFrame(camera);
        const ts::TileSelection selection =
            remember ? selector.select(camera, everythingRenderable,
                                       memory.callback())
                     : selector.select(camera, everythingRenderable);
        memory.remember(selection.render);
        std::unordered_set<ts::TileKey, ts::TileKeyHash> drawn;
        for (const ts::TileKey& key : selection.render) {
          drawn.insert(key);
          // Drawn now, its children drawn last frame: dropped detail.
          bool childrenBefore = false;
          for (int32_t i = 0; i < 4; ++i) {
            childrenBefore =
                childrenBefore || drawnBefore.count(key.child(i)) != 0;
          }
          if (childrenBefore &&
              selector.screenSpaceErrorPx(camera, key) > keep * limit * 1.01) {
            ++drops;
          }
        }
        drawnBefore = drawn;
      }
      return drops;
    };
    const int32_t forgetting = earlyDrops(false);
    const int32_t remembering = earlyDrops(true);
    qInfo("tiles dropping detail near the limit: %d without memory, %d with",
          forgetting, remembering);
    QVERIFY(forgetting > 5);
    QCOMPARE(remembering, 0);
  }

  void selectionKeepsDetailMovingAway()
  {
    // Moving back, tilted, a tile split last frame went back to its own
    // image once below keepRefinedFraction of the limit; with that image
    // evicted (or never fetched while the camera moved fast) a stand-in
    // several levels coarser showed until it arrived. Told the image isn't
    // here, the selector keeps the tile split down to keepUnreadyFraction
    // and lists it to be loaded; once here, it goes back as before.
    const ts::TileSelector selector;
    const double limit = selector.settings().maximumScreenSpaceErrorPx;
    const double unready = selector.settings().keepUnreadyFraction;
    struct Result {
      int32_t drops = 0;
      int32_t merging = 0;
      int32_t mergingOverLimit = 0;
    };
    const std::function<Result(bool)> moveBack = [&](bool ready) {
      ts::TileSelectionMemory memory;
      std::unordered_set<ts::TileKey, ts::TileKeyHash> drawnBefore;
      Result result;
      const std::function<bool(const ts::TileKey&)> mergeReady =
          [ready](ts::TileKey) { return ready; };
      for (int32_t frame = 0; frame < 100; ++frame) {
        const ts::Camera camera = makeCamera(ts::CameraPose{
            45.0, 10.0, 5.0e3 * std::pow(1.01, frame), 0.0, 45.0});
        memory.startFrame(camera);
        const ts::TileSelection selection = selector.select(
            camera, everythingRenderable, memory.callback(), mergeReady);
        memory.remember(selection.render);
        result.merging += static_cast<int32_t>(selection.merging.size());
        std::unordered_set<ts::TileKey, ts::TileKeyHash> drawn;
        for (const ts::TileKey& key : selection.render) {
          drawn.insert(key);
          bool childrenBefore = false;
          for (int32_t i = 0; i < 4; ++i) {
            childrenBefore =
                childrenBefore || drawnBefore.count(key.child(i)) != 0;
          }
          if (childrenBefore && selector.screenSpaceErrorPx(camera, key) >
                                    unready * limit * 1.01) {
            ++result.drops;
          }
        }
        for (const ts::TileKey& key : selection.merging) {
          if (selector.screenSpaceErrorPx(camera, key) > limit) {
            ++result.mergingOverLimit;
          }
        }
        drawnBefore = drawn;
      }
      return result;
    };
    const Result whenReady = moveBack(true);
    const Result whenNot = moveBack(false);
    qInfo("moving back, tiles going back to their own image early: %d with "
          "images here, %d without (%d kept split to load them)",
          whenReady.drops, whenNot.drops, whenNot.merging);
    QVERIFY(whenReady.drops > 5);
    QCOMPARE(whenReady.merging, 0);
    QCOMPARE(whenNot.drops, 0);
    QVERIFY(whenNot.merging > 0);
    QCOMPARE(whenNot.mergingOverLimit, 0);
  }

  void selectionMemoryForgetsJumps()
  {
    // The memory holds the drawn tiles' ancestors; turning a little keeps
    // it, a jump (another place, projection or window size) forgets it.
    const ts::TileKey drawn = ts::TileKey{6, 20, 10};
    ts::TileSelectionMemory memory;
    const ts::CameraPose pose{45.0, 10.0, 2.0e4, 0.0, 80.0};
    memory.startFrame(makeCamera(pose));
    memory.remember({drawn});
    QVERIFY(memory.wasRefined(drawn.parent()));
    QVERIFY(memory.wasRefined(drawn.parent().parent().parent()));
    QVERIFY(!memory.wasRefined(drawn));
    QVERIFY(memory.callback()(drawn.parent()));
    ts::CameraPose turned = pose;
    turned.headingDeg = 1.0;
    memory.startFrame(makeCamera(turned));
    QVERIFY(memory.wasRefined(drawn.parent()));
    ts::CameraPose elsewhere = pose;
    elsewhere.targetLonDeg = 40.0;
    memory.startFrame(makeCamera(elsewhere));
    QVERIFY(!memory.wasRefined(drawn.parent()));
    memory.remember({drawn});
    ts::Camera map = makeCamera(elsewhere);
    map.setMapProjection(ts::projectionById(QStringLiteral("robinson")));
    memory.startFrame(map);
    QVERIFY(!memory.wasRefined(drawn.parent()));
    memory.remember({drawn});
    map.setViewportSize(320, 200);
    memory.startFrame(map);
    QVERIFY(!memory.wasRefined(drawn.parent()));
  }

  void expectedTileSets()
  {
    // Fixed cameras select these tile sets (regression).
    const ts::TileSelector selector;
    const ts::TileSelection globe =
        selector.select(makeCamera(ts::CameraPose{20.0, 10.0, 2.0e7, 0.0, 0.0}),
                        everythingRenderable);
    // Level 2 in the middle, level 1 towards the limb, where tiles are
    // farther away and seen edge-on.
    const std::set<std::string> expectedGlobe = {
        "1/0/0", "1/0/1", "1/1/1", "1/3/0", "1/3/1", "2/2/0",
        "2/3/0", "2/2/1", "2/3/1", "2/4/0", "2/5/0", "2/4/1",
        "2/5/1", "2/4/2", "2/5/2", "2/4/3", "2/5/3"};
    qInfo("whole globe: %s", qPrintable(joined(globe.render)));
    QCOMPARE(keyStrings(globe.render), expectedGlobe);

    // Straight down at 1000 km over (0, 0): the four tiles meeting there,
    // at one level, and nothing behind the horizon.
    const ts::TileSelection close =
        selector.select(makeCamera(ts::CameraPose{0.0, 0.0, 1.0e6, 0.0, 0.0}),
                        everythingRenderable);
    for (const ts::TileKey& key : close.render) {
      const ts::GeoRect r = key.bounds();
      QVERIFY2(r.eastDeg > -40.0 && r.westDeg < 40.0 && r.northDeg > -40.0 &&
                   r.southDeg < 40.0,
               qPrintable(key.toString()));
    }
    const std::set<std::string> nearOrigin = {"6/63/31", "6/64/31", "6/63/32",
                                              "6/64/32"};
    for (const std::string& key : nearOrigin) {
      QVERIFY2(keyStrings(close.render).count(key) == 1, key.c_str());
    }
  }

  void culling()
  {
    const ts::Camera camera =
        makeCamera(ts::CameraPose{0.0, 0.0, 1.0e6, 0.0, 0.0});
    // The antipode is behind the horizon; a tile on the visible side but
    // off screen is outside the frustum.
    const ts::TileKey antipode =
        ts::TileKey::containing(4, ts::Geodetic{0.0, 180.0, 0.0});
    QVERIFY(ts::TileSelector::isBehindHorizon(camera, antipode));
    QVERIFY(!ts::TileSelector::isVisible(camera, antipode));
    const ts::TileKey side =
        ts::TileKey::containing(6, ts::Geodetic{0.0, 25.0, 0.0});
    QVERIFY(!ts::TileSelector::isBehindHorizon(camera, side));
    QVERIFY(!ts::TileSelector::isInFrustum(camera, side));
    const ts::TileKey below =
        ts::TileKey::containing(6, ts::Geodetic{0.0, 0.0, 0.0});
    QVERIFY(ts::TileSelector::isVisible(camera, below));
  }

  // --- Selection on the flat map
  // ----------------------------------------------

  void mapSelectionCoversViewWithoutOverlap_data()
  {
    QTest::addColumn<QString>("projection");
    QTest::addColumn<double>("latDeg");
    QTest::addColumn<double>("lonDeg");
    QTest::addColumn<double>("rangeM");
    const QString mercator = QStringLiteral("mercator");
    const QString miller = QStringLiteral("miller");
    QTest::newRow("Mercator world") << mercator << 0.0 << 0.0 << 5.0e7;
    QTest::newRow("Miller world") << miller << 0.0 << 0.0 << 5.0e7;
    QTest::newRow("Mercator Europe") << mercator << 48.0 << 10.0 << 2.0e6;
    QTest::newRow("Mercator antimeridian")
        << mercator << -15.0 << 180.0 << 3.0e6;
    QTest::newRow("Mercator top edge") << mercator << 84.0 << 30.0 << 1.0e6;
    QTest::newRow("Miller pole") << miller << 89.0 << -120.0 << 1.0e6;
    QTest::newRow("Web Mercator city")
        << QStringLiteral("web-mercator") << 51.5 << -0.1 << 5.0e3;
    // Maps that don't repeat: the whole domain, a region, the edge of the
    // domain, a city.
    const QString tm = QStringLiteral("transverse-mercator");
    QTest::newRow("Transverse Mercator whole") << tm << 0.0 << 0.0 << 5.0e7;
    QTest::newRow("Transverse Mercator Europe") << tm << 48.0 << 10.0 << 2.0e6;
    QTest::newRow("Transverse Mercator edge") << tm << -30.0 << 40.0 << 3.0e6;
    QTest::newRow("UTM city") << QStringLiteral("utm") << 51.5 << -0.1 << 5.0e3;
    QTest::newRow("Cassini pole")
        << QStringLiteral("cassini") << 88.0 << 10.0 << 2.0e6;
  }

  void mapSelectionCoversViewWithoutOverlap()
  {
    // On the flat map every point in view is covered by one drawn tile, no
    // texel is larger than the limit, and nothing out of view is drawn.
    QFETCH(QString, projection);
    QFETCH(double, latDeg);
    QFETCH(double, lonDeg);
    QFETCH(double, rangeM);
    const ts::Camera camera =
        makeMapCamera(projection.toLatin1().constData(),
                      ts::CameraPose{latDeg, lonDeg, rangeM, 0.0, 0.0});
    const ts::TileSelector selector;
    const ts::TileSelection selection =
        selector.select(camera, everythingRenderable);
    qInfo("%d tiles drawn, %d visited",
          static_cast<int32_t>(selection.render.size()), selection.visited);
    QVERIFY(!selection.render.empty());
    QVERIFY(selection.load.empty());
    QVERIFY(!overlaps(selection.render));
    QCOMPARE(coverageFailures(camera, selection.render), 0);
    for (const ts::TileKey& key : selection.render) {
      QVERIFY(selector.screenSpaceErrorPx(camera, key) <=
                  selector.settings().maximumScreenSpaceErrorPx ||
              key.level == selector.settings().maximumLevel);
      QVERIFY(ts::TileSelector::isVisibleOnMap(camera, key));
      QVERIFY(ts::TileSelector::isVisible(camera, key));
    }
    // Far fewer tiles than the whole world at that level.
    QVERIFY(selection.render.size() < 400);
  }

  void tiltedMapSelection_data()
  {
    // Every projection, turned and tilted to the limit over a few places.
    QTest::addColumn<QString>("projection");
    QTest::addColumn<double>("latDeg");
    QTest::addColumn<double>("lonDeg");
    QTest::addColumn<double>("rangeM");
    QTest::addColumn<double>("headingDeg");
    QTest::addColumn<double>("tiltDeg");
    for (const ts::Projection* projection : ts::projections()) {
      const QByteArray id = projection->id().toLatin1();
      const QString name = projection->id();
      QTest::newRow(QByteArray(id + " region tilted").constData())
          << name << 30.0 << 20.0 << 2.0e6 << 30.0 << 60.0;
      QTest::newRow(QByteArray(id + " city at the limit").constData())
          << name << 45.0 << 5.0 << 2.0e4 << 200.0
          << ts::Camera::maximumMapTiltDeg;
      QTest::newRow(QByteArray(id + " turned only").constData())
          << name << -20.0 << 140.0 << 3.0e6 << 135.0 << 0.0;
    }
  }

  void tiltedMapSelection()
  {
    // On a turned and tilted map: every point in view is covered once,
    // every tile's error seen from its nearest point is within the limit,
    // detail falls off with distance, nothing beyond the far limit is
    // drawn or asked for, and the counts stay small.
    QFETCH(QString, projection);
    QFETCH(double, latDeg);
    QFETCH(double, lonDeg);
    QFETCH(double, rangeM);
    QFETCH(double, headingDeg);
    QFETCH(double, tiltDeg);
    const ts::Camera camera = makeMapCamera(
        projection.toLatin1().constData(),
        ts::CameraPose{latDeg, lonDeg, rangeM, headingDeg, tiltDeg});
    QVERIFY(camera.isMapTurnedOrTilted());
    const ts::TileSelector selector;
    const ts::TileSelection selection =
        selector.select(camera, everythingRenderable);
    qInfo("%d tiles drawn, %d visited",
          static_cast<int32_t>(selection.render.size()), selection.visited);
    QVERIFY(!selection.render.empty());
    QVERIFY(!overlaps(selection.render));
    QCOMPARE(coverageFailures(camera, selection.render), 0);
    const double limitPx = selector.settings().maximumScreenSpaceErrorPx;
    const ts::MapFrame frame = camera.mapFrame();
    for (const ts::TileKey& key : selection.render) {
      QVERIFY2(selector.screenSpaceErrorPx(camera, key) <= limitPx ||
                   key.level == selector.settings().maximumLevel,
               qPrintable(key.toString()));
      QVERIFY(ts::TileSelector::isVisible(camera, key));
    }
    // The same camera, the same tiles.
    QCOMPARE(keyStrings(selector.select(camera, everythingRenderable).render),
             keyStrings(selection.render));
    // Up the middle of a tilted view, away from the eye, the tiles never
    // get finer. (Turned only, the view is straight down: levels follow
    // the projection's stretching, not the distance.)
    int32_t previous = ts::TileKey::maximumLevel + 1;
    for (int32_t row = 59; row >= 0 && tiltDeg > 0.0; --row) {
      const std::optional<ts::Geodetic> hit =
          camera.pickGeodetic(0.5 * widthPx, (row + 0.5) * heightPx / 60.0);
      if (!hit) {
        continue;
      }
      const ts::Geodetic at = hit.value_or(ts::Geodetic{});
      for (const ts::TileKey& key : selection.render) {
        if (key.bounds().contains(at.latDeg, at.lonDeg)) {
          QVERIFY2(key.level <= previous, qPrintable(key.toString()));
          previous = key.level;
          break;
        }
      }
    }
    // Nothing beyond the far limit: no tile asked for whose nearest point
    // is past it, even with nothing loaded yet.
    const ts::TileSelection cold =
        selector.select(camera, [](ts::TileKey key) { return key.level <= 1; });
    for (const ts::TileLoadRequest& request : cold.load) {
      QVERIFY(request.distanceM <= camera.mapFarLimitM());
    }
    // Near before far among tiles of the same level.
    for (std::size_t i = 1; i < cold.load.size(); ++i) {
      const ts::TileLoadRequest& a = cold.load.at(i - 1);
      const ts::TileLoadRequest& b = cold.load.at(i);
      QVERIFY(a.errorPx >= b.errorPx);
    }
    std::map<int32_t, double> nearestByLevel;
    for (const ts::TileLoadRequest& request : cold.load) {
      nearestByLevel.try_emplace(request.key.level, request.distanceM);
      QVERIFY(request.distanceM >= nearestByLevel[request.key.level] - 1.0 ||
              request.errorPx > limitPx);
    }
    QVERIFY(frame.isTurnedOrTilted());
    // A fixed limit, recorded in docs/design/tiling.md.
    QVERIFY2(selection.render.size() < 600,
             qPrintable(QString::number(selection.render.size())));
  }

  void tiltedMapRequestsNearFirst()
  {
    // At the tilt limit over a city, with only the coarse levels loaded,
    // the first requests are for the tiles nearest the eye.
    const ts::Camera camera = makeMapCamera(
        "web-mercator",
        ts::CameraPose{51.5, -0.1, 5.0e3, 0.0, ts::Camera::maximumMapTiltDeg});
    const ts::TileSelector selector;
    const ts::TileSelection cold = selector.select(
        camera, [](ts::TileKey key) { return key.level <= 10; });
    QVERIFY(cold.load.size() > 4);
    double farthest = 0.0;
    for (const ts::TileLoadRequest& request : cold.load) {
      farthest = std::max(farthest, request.distanceM);
    }
    QVERIFY(cold.load.front().distanceM < 0.25 * farthest);
  }

  void fetchOrderFromViewCentre()
  {
    // Tiles are fetched from the middle of the view outwards: on the
    // globe and the map, looking straight down, turned and tilted.
    struct View {
      const char* name;
      ts::Camera camera;
      bool tilted;
    };
    const std::vector<View> views = {
        {"globe", makeCamera(ts::CameraPose{48.0, 10.0, 2.0e6, 0.0, 0.0}),
         false},
        {"globe, whole Earth",
         makeCamera(ts::CameraPose{-20.0, 140.0, 2.0e7, 0.0, 0.0}), false},
        {"globe, tilted",
         makeCamera(ts::CameraPose{51.5, -0.1, 2.0e4, 30.0, 60.0}), true},
        {"map",
         makeMapCamera("web-mercator",
                       ts::CameraPose{40.0, -100.0, 3.0e6, 0.0, 0.0}),
         false},
        {"map, across the date line",
         makeMapCamera("web-mercator",
                       ts::CameraPose{0.0, 179.5, 1.0e6, 0.0, 0.0}),
         false},
        {"map, turned and tilted",
         makeMapCamera("web-mercator",
                       ts::CameraPose{51.5, -0.1, 2.0e4, 30.0, 45.0}),
         true},
    };
    const ts::TileSelector selector;
    for (const View& view : views) {
      std::vector<ts::TileKey> keys =
          selector.select(view.camera, everythingRenderable).render;
      QVERIFY2(keys.size() > 8, view.name);
      ts::TileSelector::orderFromViewCentre(view.camera, keys);
      double previous = -1.0;
      for (const ts::TileKey& key : keys) {
        const double angle = ts::TileSelector::offCentreRad(view.camera, key);
        QVERIFY2(angle >= previous, view.name);
        previous = angle;
      }
      // The tile under the middle of the screen comes first (in a tilted
      // view, where tiles shrink towards the eye, among the first few).
      const ts::CameraPose pose = view.camera.pose();
      const std::vector<ts::TileKey>::const_iterator middle =
          std::find_if(keys.begin(), keys.end(), [&pose](ts::TileKey key) {
            return key.bounds().contains(pose.targetLatDeg, pose.targetLonDeg);
          });
      QVERIFY2(middle != keys.end(), view.name);
      const std::ptrdiff_t place = middle - keys.begin();
      QVERIFY2(place <= (view.tilted ? 3 : 0),
               qPrintable(QStringLiteral("%1: %2 of %3")
                              .arg(QLatin1String(view.name))
                              .arg(place)
                              .arg(keys.size())));
      // And the corners of the screen come last: the last tile is
      // farther out than nine in ten of them.
      std::vector<double> angles;
      angles.reserve(keys.size());
      for (const ts::TileKey& key : keys) {
        angles.push_back(ts::TileSelector::offCentreRad(view.camera, key));
      }
      QVERIFY2(angles.back() >= angles[angles.size() * 9 / 10], view.name);
      QVERIFY2(angles.front() < 0.25 * angles.back(), view.name);
      if (pose.targetLonDeg > 179.0) {
        // Across the date line: the tiles just east of it, at -180°, are
        // among the first, not last for their longitude.
        const std::vector<ts::TileKey>::const_iterator east =
            std::find_if(keys.begin(), keys.end(), [](ts::TileKey key) {
              return key.bounds().westDeg < -179.0;
            });
        QVERIFY(east != keys.end());
        QVERIFY2(east - keys.begin() <= 4,
                 qPrintable(QString::number(east - keys.begin())));
      }
    }
  }

  void motionHoldsDetailWhileFast()
  {
    // Fast for two frames: hold. Slow again: the hold ends settleS after
    // the last fast frame. A single jump doesn't hold.
    ts::MotionHold motion;
    ts::Camera camera = makeCamera(ts::CameraPose{0.0, 0.0, 1.0e6, 0.0, 0.0});
    const double screenM = 2.0 * 1.0e6 * camera.tanHalfFovY();
    double t = 0.0;
    double lonDeg = 0.0;
    // One screen height is about this many degrees of longitude here.
    const double screenDeg = screenM / 111320.0;
    const std::function<void(double, double)> frame = [&](double screensPerS,
                                                          double dtS) {
      t += dtS;
      lonDeg += screensPerS * screenDeg * dtS;
      camera.setPose(ts::CameraPose{0.0, lonDeg, 1.0e6, 0.0, 0.0});
      motion.update(camera, t);
    };
    frame(0.0, 0.016);
    QVERIFY(!motion.isHolding());
    // Slow panning never holds.
    for (int32_t i = 0; i < 20; ++i) {
      frame(0.5, 0.016);
      QVERIFY(!motion.isHolding());
    }
    QVERIFY(motion.screensPerS() > 0.4 && motion.screensPerS() < 0.6);
    // A jump: one fast frame.
    frame(50.0, 0.016);
    QVERIFY(!motion.isHolding());
    frame(0.0, 0.016);
    QVERIFY(!motion.isHolding());
    // Flying fast.
    frame(5.0, 0.016);
    frame(5.0, 0.016);
    QVERIFY(motion.isHolding());
    for (int32_t i = 0; i < 10; ++i) {
      frame(5.0, 0.016);
      QVERIFY(motion.isHolding());
    }
    // Stopped: still held for settleS (0.15 s), then not.
    frame(0.0, 0.1);
    QVERIFY(motion.isHolding());
    frame(0.0, 0.1);
    QVERIFY(!motion.isHolding());
    // Zooming fast counts too.
    double rangeM = 1.0e6;
    for (int32_t i = 0; i < 3; ++i) {
      t += 0.016;
      rangeM *= 0.8;
      camera.setPose(ts::CameraPose{0.0, lonDeg, rangeM, 0.0, 0.0});
      motion.update(camera, t);
    }
    QVERIFY(motion.isHolding());
  }

  void opaqueImages()
  {
    QVERIFY(!ts::isFullyOpaque(QImage()));
    QImage rgb(8, 8, QImage::Format_RGB32);
    rgb.fill(Qt::red);
    QVERIFY(ts::isFullyOpaque(rgb));
    QImage argb(8, 8, QImage::Format_ARGB32);
    argb.fill(QColor(0, 0, 255, 255));
    QVERIFY(ts::isFullyOpaque(argb));
    argb.setPixelColor(7, 7, QColor(0, 0, 255, 254));
    QVERIFY(!ts::isFullyOpaque(argb));
    QImage rgba(8, 8, QImage::Format_RGBA8888);
    rgba.fill(QColor(10, 20, 30, 255));
    QVERIFY(ts::isFullyOpaque(rgba));
    rgba.setPixelColor(0, 3, Qt::transparent);
    QVERIFY(!ts::isFullyOpaque(rgba));
    // A palette PNG with a transparent entry.
    QImage indexed(8, 8, QImage::Format_Indexed8);
    indexed.setColorTable({qRgba(255, 0, 0, 255), qRgba(0, 0, 0, 0)});
    indexed.fill(0);
    QVERIFY(ts::isFullyOpaque(indexed));
    indexed.setPixel(2, 2, 1);
    QVERIFY(!ts::isFullyOpaque(indexed));
  }

  void tiltedSelectionWithinBudget()
  {
    // Selections at the tilt limits, with terrain heights allowed for,
    // take little time and few tiles (docs/design/tiling.md records them):
    // the tilted city view on the globe and the flat map at its limit.
    ts::TileSelectionSettings settings;
    settings.terrainHeightM = 9000.0;
    const ts::TileSelector selector(settings);
    const ts::Camera globe =
        makeCamera(ts::CameraPose{51.5, -0.1, 3.0e3, 30.0, 80.0});
    const ts::Camera map = makeMapCamera(
        "web-mercator",
        ts::CameraPose{51.5, -0.1, 3.0e3, 30.0, ts::Camera::maximumMapTiltDeg});
    for (const ts::Camera* camera : {&globe, &map}) {
      QElapsedTimer timer;
      timer.start();
      ts::TileSelection selection;
      constexpr int32_t runs = 20;
      for (int32_t i = 0; i < runs; ++i) {
        selection = selector.select(*camera, everythingRenderable);
      }
      const double ms = static_cast<double>(timer.nsecsElapsed()) * 1e-6 / runs;
      qInfo("%s: %d tiles drawn, %d visited, %.2f ms",
            camera == &map ? "map" : "globe",
            static_cast<int32_t>(selection.render.size()), selection.visited,
            ms);
      QVERIFY(selection.render.size() < 800);
      QVERIFY(ms < 25.0); // generous for sanitizer builds
    }
  }

  void untiltedMapUnchanged()
  {
    // Straight down, north up, the map is not "turned or tilted" and its
    // selection uses the straight-down rectangle; a quarter turn back and
    // forth leaves it as it was.
    const ts::Camera straight =
        makeMapCamera("mercator", ts::CameraPose{48.0, 10.0, 2.0e6, 0.0, 0.0});
    QVERIFY(!straight.isMapTurnedOrTilted());
    QVERIFY(straight.mapFrame().footprint.empty());
    ts::Camera turned = straight;
    turned.setPose(ts::CameraPose{48.0, 10.0, 2.0e6, 90.0, 0.0});
    QVERIFY(turned.isMapTurnedOrTilted());
    turned.setPose(ts::CameraPose{48.0, 10.0, 2.0e6, 0.0, 0.0});
    const ts::TileSelector selector;
    QCOMPARE(
        keyStrings(selector.select(turned, everythingRenderable).render),
        keyStrings(selector.select(straight, everythingRenderable).render));
  }

  void mapCulling()
  {
    // 1000 km above (0°, 0°) on the Mercator map: the view is about
    // ±5° by ±3.7°.
    const ts::Camera camera =
        makeMapCamera("mercator", ts::CameraPose{0.0, 0.0, 1.0e6, 0.0, 0.0});
    const std::function<ts::TileKey(int32_t, double, double)> tileAt =
        [](int32_t level, double lat, double lon) {
          return ts::TileKey::containing(level, ts::Geodetic{lat, lon, 0.0});
        };
    QVERIFY(ts::TileSelector::isVisibleOnMap(camera, tileAt(6, 1.0, 1.0)));
    QVERIFY(!ts::TileSelector::isVisibleOnMap(camera, tileAt(6, 1.0, 25.0)));
    QVERIFY(!ts::TileSelector::isVisibleOnMap(camera, tileAt(6, 20.0, 1.0)));
    // There is no horizon on a map: the antipode is merely out of view.
    QVERIFY(!ts::TileSelector::isVisibleOnMap(camera, tileAt(4, 0.0, 180.0)));
    // The same answers from isVisible(), which follows the camera's view.
    QVERIFY(ts::TileSelector::isVisible(camera, tileAt(6, 1.0, 1.0)));
    QVERIFY(!ts::TileSelector::isVisible(camera, tileAt(6, 1.0, 25.0)));
    // isVisibleOnMap() answers for the map whatever the camera shows.
    ts::Camera globe = makeCamera(ts::CameraPose{0.0, 0.0, 1.0e6, 0.0, 0.0});
    QVERIFY(ts::TileSelector::isVisibleOnMap(globe, tileAt(6, 1.0, 1.0)));
    QVERIFY(!ts::TileSelector::isVisibleOnMap(globe, tileAt(6, 1.0, 25.0)));

    // Across the edge where the map wraps: centred on 179° E, tiles just
    // east of the antimeridian are in view, through the next copy.
    const ts::Camera pacific =
        makeMapCamera("mercator", ts::CameraPose{0.0, 179.0, 1.0e6, 0.0, 0.0});
    QVERIFY(ts::TileSelector::isVisibleOnMap(pacific, tileAt(6, 1.0, -179.0)));
    QVERIFY(ts::TileSelector::isVisibleOnMap(pacific, tileAt(6, 1.0, 178.0)));
    QVERIFY(!ts::TileSelector::isVisibleOnMap(pacific, tileAt(6, 1.0, -150.0)));

    // Beyond the projection's latitude limit nothing is drawn: Mercator
    // stops near 85°, Miller goes to the pole.
    const ts::TileKey polar = tileAt(6, 88.0, 0.0);
    QVERIFY(polar.bounds().southDeg > 85.1);
    const ts::CameraPose north{84.5, 0.0, 2.0e6, 0.0, 0.0};
    QVERIFY(!ts::TileSelector::isVisibleOnMap(makeMapCamera("mercator", north),
                                              polar));
    QVERIFY(ts::TileSelector::isVisibleOnMap(makeMapCamera("miller", north),
                                             polar));
  }

  void mapErrorFollowsTheProjection()
  {
    // On the map a texel's size depends on the latitude, not on how far
    // the tile is from the centre: Mercator stretches towards the poles.
    const ts::TileSelector selector;
    const ts::Camera camera =
        makeMapCamera("mercator", ts::CameraPose{0.0, 0.0, 2.0e7, 0.0, 0.0});
    const std::function<double(double, double)> errorAt = [&](double lat,
                                                              double lon) {
      return selector.screenSpaceErrorPx(
          camera, ts::TileKey::containing(5, ts::Geodetic{lat, lon, 0.0}));
    };
    QVERIFY(std::abs(errorAt(1.0, 1.0) / errorAt(1.0, 120.0) - 1.0) < 1e-9);
    QVERIFY(errorAt(61.0, 1.0) > 1.9 * errorAt(1.0, 1.0));
    QVERIFY(errorAt(80.0, 1.0) > 4.0 * errorAt(1.0, 1.0));
    // Half the range, twice the size.
    const ts::Camera closer =
        makeMapCamera("mercator", ts::CameraPose{0.0, 0.0, 1.0e7, 0.0, 0.0});
    const ts::TileKey key =
        ts::TileKey::containing(5, ts::Geodetic{1.0, 1.0, 0.0});
    QVERIFY(std::abs(selector.screenSpaceErrorPx(closer, key) /
                         selector.screenSpaceErrorPx(camera, key) -
                     2.0) < 1e-9);
    // A level 5 tile is 5.625° of 256 texels; at the equator a degree is
    // 111.3 km and a pixel of this view 2 × 2e7 × tan(22.5°) / 600 m.
    const double expected = 5.625 * 111319.49 / 256.0 /
                            (2.0 * 2.0e7 * std::tan(ts::pi / 8.0) / 600.0);
    QVERIFY(std::abs(errorAt(1.0, 1.0) / expected - 1.0) < 0.01);
  }

  void mapMinimumLevel()
  {
    // The map's geometry is never coarser than minimumMapLevel, even where
    // the data ends above it; the globe is unaffected.
    ts::TileSelectionSettings settings;
    settings.minimumMapLevel = 3;
    settings.maximumLevel = 1;
    const ts::TileSelector selector(settings);
    const ts::CameraPose pose{0.0, 0.0, 5.0e7, 0.0, 0.0};
    const ts::TileSelection map =
        selector.select(makeMapCamera("miller", pose), everythingRenderable);
    QCOMPARE(static_cast<int32_t>(map.render.size()), 128);
    for (const ts::TileKey& key : map.render) {
      QCOMPARE(key.level, 3);
    }
    const ts::TileSelection globe =
        selector.select(makeCamera(pose), everythingRenderable);
    for (const ts::TileKey& key : globe.render) {
      QVERIFY(key.level <= 1);
    }
    // Until the finer meshes exist the coarse ones are drawn and the
    // finer requested.
    const ts::TileSelection waiting =
        selector.select(makeMapCamera("miller", pose),
                        [](ts::TileKey key) { return key.level == 0; });
    QCOMPARE(static_cast<int32_t>(waiting.render.size()), 2);
    QCOMPARE(static_cast<int32_t>(waiting.load.size()), 8);
  }

  void mapGeometryError()
  {
    // A mesh is straight between its grid rows; Mercator is not. The
    // error grows towards the map's edge and with the size of the tile,
    // and such tiles are split on the finished map.
    const ts::TileSelector selector;
    const ts::CameraPose world{0.0, 0.0, 5.0e7, 0.0, 0.0};
    const ts::Camera mercator = makeMapCamera("mercator", world);
    const std::function<double(const ts::Camera&, int32_t, double)> errorAt =
        [&](const ts::Camera& camera, int32_t level, double lat) {
          return selector.mapGeometryErrorPx(
              camera,
              ts::TileKey::containing(level, ts::Geodetic{lat, 5.0, 0.0}));
        };
    QVERIFY(errorAt(mercator, 2, 10.0) < 0.1);
    QVERIFY(errorAt(mercator, 2, 80.0) > 10.0 * errorAt(mercator, 2, 10.0));
    QVERIFY(errorAt(mercator, 2, 80.0) > 0.5);
    QVERIFY(errorAt(mercator, 2, -80.0) > 0.5);
    QVERIFY(errorAt(mercator, 5, 80.0) < errorAt(mercator, 2, 80.0) / 30.0);
    // Miller curves far less.
    const ts::Camera miller = makeMapCamera("miller", world);
    QVERIFY(errorAt(miller, 2, 80.0) < 0.2 * errorAt(mercator, 2, 80.0));
    // Entirely beyond the map's edge there is nothing to be wrong.
    QCOMPARE(errorAt(mercator, 6, 88.0), 0.0);
    // The value itself: the middle of the top grid row of 2/x/0, between
    // its straight ends, in pixels of this view.
    const ts::Projection& projection = *mercator.mapProjection();
    const double top = projection.maximumLatDeg();
    const double below = top - 45.0 / 16.0;
    const double expectedM =
        std::abs(projection.forward(0.5 * (top + below), 0.0).yM -
                 0.5 * (projection.forward(top, 0.0).yM +
                        projection.forward(below, 0.0).yM));
    const double pixelM = 2.0 * mercator.mapFrame().halfHeightM / heightPx;
    QVERIFY(std::abs(errorAt(mercator, 2, 80.0) / (expectedM / pixelM) - 1.0) <
            1e-9);

    // The selection keeps every drawn tile within the limit: finer tiles
    // towards the top and bottom of the Mercator map than in the middle.
    ts::TileSelectionSettings settings;
    settings.maximumLevel = 1; // the data ends here; the geometry doesn't
    const ts::TileSelector coarse(settings);
    const ts::TileSelection selection =
        coarse.select(mercator, everythingRenderable);
    int32_t deepest = 0;
    for (const ts::TileKey& key : selection.render) {
      QVERIFY(coarse.mapGeometryErrorPx(mercator, key) <=
              settings.maximumMapGeometryErrorPx);
      deepest = std::max(deepest, key.level);
      if (std::abs(key.bounds().centreLatDeg()) < 40.0) {
        // The level 1 tiles reach the map's edge; their equatorial
        // halves need no more.
        QCOMPARE(key.level, 2);
      }
    }
    QVERIFY(deepest >= 3);
    QVERIFY(!overlaps(selection.render));
    // Not while the globe is still unrolling: the change takes a second,
    // and the extra tiles would cost more than they show.
    ts::Camera morphing = mercator;
    morphing.setMorph(0.9);
    for (const ts::TileKey& key :
         coarse.select(morphing, everythingRenderable).render) {
      QVERIFY(key.level <= 1);
    }
  }

  void stripIndices()
  {
    // One column of quads per mesh: each grid row from its west end to
    // its east end, facing the same way as the full grid.
    const int32_t n = 16;
    const std::vector<std::uint16_t> strip = ts::tileMeshStripIndices(n);
    QCOMPARE(static_cast<int32_t>(strip.size()), 6 * n);
    const ts::TileMesh mesh = ts::buildTileMesh(ts::TileKey{3, 9, 2}, n);
    for (std::size_t i = 0; i + 2 < strip.size(); i += 3) {
      std::array<ts::Vec3, 3> corners;
      for (std::size_t k = 0; k < 3; ++k) {
        const int32_t index = strip[i + k];
        QVERIFY(index < (n + 1) * (n + 1)); // no skirt
        const int32_t column = index % (n + 1);
        QVERIFY(column == 0 || column == n);
        corners.at(k) =
            mesh.centreEcef +
            offsetOf(mesh.vertices.at(static_cast<std::size_t>(index)));
      }
      // Counter-clockwise seen from outside, like tileMeshIndices().
      const ts::Vec3 normal =
          ts::cross(corners[1] - corners[0], corners[2] - corners[0]);
      QVERIFY(ts::dot(normal, corners[0]) > 0.0);
    }
    QCOMPARE(static_cast<int32_t>(ts::tileMeshStripIndices(1).size()), 12);
  }

  void morphSelectionShowsBothViews()
  {
    // Part of the way between globe and map a tile is kept if either
    // view shows it, and the far side of the globe is not culled: it
    // unrolls into view.
    ts::Camera camera = makeCamera(ts::CameraPose{0.0, 0.0, 2.0e7, 0.0, 0.0});
    const ts::TileKey antipode =
        ts::TileKey::containing(3, ts::Geodetic{10.0, 175.0, 0.0});
    QVERIFY(!ts::TileSelector::isVisible(camera, antipode));
    camera.setMorph(0.5);
    QVERIFY(ts::TileSelector::isVisible(camera, antipode));
    const ts::TileSelector selector;
    const ts::TileSelection selection =
        selector.select(camera, everythingRenderable);
    QVERIFY(!overlaps(selection.render));
    // The whole world is there.
    double areaDeg2 = 0.0;
    for (const ts::TileKey& key : selection.render) {
      areaDeg2 += key.bounds().widthDeg() * key.bounds().heightDeg();
    }
    QCOMPARE(areaDeg2, 360.0 * 180.0);
    // The error is that of the tile where it is drawn: it goes over
    // smoothly from the globe's to the map's.
    const ts::TileKey near =
        ts::TileKey::containing(4, ts::Geodetic{0.0, 1.0, 0.0});
    camera.setMorph(0.0);
    const double onGlobe = selector.screenSpaceErrorPx(camera, near);
    camera.setMorph(1.0);
    const double onMap = selector.screenSpaceErrorPx(camera, near);
    camera.setMorph(1e-6);
    QVERIFY(std::abs(selector.screenSpaceErrorPx(camera, near) / onGlobe -
                     1.0) < 0.01);
    camera.setMorph(1.0 - 1e-6);
    QVERIFY(std::abs(selector.screenSpaceErrorPx(camera, near) / onMap - 1.0) <
            0.05);
  }

  void morphSelectionStaysSmallZoomedIn()
  {
    // Zoomed in on a country, changing view moves little, and the tiles
    // picked on the way are not many more than at either end. (Picking
    // everything either view might show, at the finer of the two errors,
    // asked for thousands: more than the GPU keeps, so tiles were thrown
    // away and fetched again every frame and the detail flickered.)
    ts::CameraController controller;
    controller.setPose(ts::CameraPose{54.0, -3.0, 1.5e6, 0.0, 0.0});
    const ts::TileSelector selector;
    const std::size_t onGlobe =
        selector.select(controller.camera(), everythingRenderable)
            .render.size();
    controller.setViewMode(ts::ViewMode::Map, 1.0);
    std::size_t most = 0;
    int32_t deepest = 0;
    while (controller.advance(1.0 / 30.0)) {
      const ts::TileSelection selection =
          selector.select(controller.camera(), everythingRenderable);
      QVERIFY(!overlaps(selection.render));
      most = std::max(most, selection.render.size());
      for (const ts::TileKey& key : selection.render) {
        deepest = std::max(deepest, key.level);
      }
    }
    const std::size_t onMap =
        selector.select(controller.camera(), everythingRenderable)
            .render.size();
    // Coarse tiles of the far side are kept too (it unrolls into view), so
    // a few times as many; never near the ~380 that the GPU keeps.
    QVERIFY2(most <= 4 * std::max(onGlobe, onMap) && most <= 150,
             qPrintable(QStringLiteral("%1 tiles while changing, %2 and %3 "
                                       "at the ends")
                            .arg(most)
                            .arg(onGlobe)
                            .arg(onMap)));
    // And no finer than the view needs at either end.
    int32_t deepestAtEnds = 0;
    for (const ts::TileKey& key :
         selector.select(controller.camera(), everythingRenderable).render) {
      deepestAtEnds = std::max(deepestAtEnds, key.level);
    }
    QVERIFY(deepest <= deepestAtEnds + 1);
  }

  void geometryRefinementNearPoles()
  {
    // Mollweide isn't smooth at its poles: its geometry refines at most
    // two levels beyond its texels' needs, so a world view stays within a
    // few hundred tiles (Robinson's, with flat poles, a few dozen).
    // Mercator's has no limit: its poles keep their finer geometry.
    const ts::TileSelector selector;
    std::map<QString, int32_t> counts;
    for (const char* id : {"mollweide", "robinson"}) {
      ts::Camera camera = makeCamera(ts::CameraPose{0.0, 0.0, 5.0e7, 0.0, 0.0});
      camera.setMapProjection(ts::projectionById(QString::fromLatin1(id)));
      camera.setMorph(1.0);
      camera.setPose(ts::CameraPose{0.0, 0.0, 5.0e7, 0.0, 0.0});
      counts[QString::fromLatin1(id)] = static_cast<int32_t>(
          selector.select(camera, everythingRenderable).render.size());
    }
    qInfo("world view: Mollweide %d tiles, Robinson %d",
          counts[QStringLiteral("mollweide")],
          counts[QStringLiteral("robinson")]);
    // Without the limit it was over 400 tiles at 320 × 240 pixels, and
    // runs to thousands here.
    QVERIFY(counts[QStringLiteral("mollweide")] < 300);
    QCOMPARE(ts::projectionById(QStringLiteral("mollweide"))
                 ->geometryLevelsBeyondTexels(),
             2);
    QCOMPARE(ts::projectionById(QStringLiteral("mercator"))
                 ->geometryLevelsBeyondTexels(),
             -1);
  }

  void refinementWaitsForChildren()
  {
    // Only levels up to 3 are on the GPU: deeper tiles are requested,
    // coarsest first, and level 3 is drawn meanwhile, with no holes.
    const ts::Camera camera =
        makeCamera(ts::CameraPose{45.0, 7.0, 2.0e5, 0.0, 30.0});
    const ts::TileSelector selector;
    const ts::TileSelection selection =
        selector.select(camera, [](ts::TileKey key) { return key.level <= 3; });
    QVERIFY(!selection.render.empty());
    for (const ts::TileKey& key : selection.render) {
      QVERIFY(key.level <= 3);
    }
    QCOMPARE(coverageFailures(camera, selection.render), 0);
    QVERIFY(!selection.load.empty());
    for (const ts::TileLoadRequest& request : selection.load) {
      QCOMPARE(request.key.level, 4);
    }
    // Nothing loaded yet: the roots are requested.
    const ts::TileSelection empty =
        selector.select(camera, [](ts::TileKey /*key*/) { return false; });
    QVERIFY(empty.render.empty());
    QCOMPARE(static_cast<int32_t>(empty.load.size()), 2);
    QCOMPARE(empty.load[0].key.level, 0);
  }

  void errorShrinksWithDistance()
  {
    const ts::TileSelector selector;
    const ts::TileKey key =
        ts::TileKey::containing(8, ts::Geodetic{45.0, 7.0, 0.0});
    double previous = 1e300;
    for (const double rangeM : {1.0e4, 1.0e5, 1.0e6, 1.0e7}) {
      const double error = selector.screenSpaceErrorPx(
          makeCamera(ts::CameraPose{45.0, 7.0, rangeM, 0.0, 0.0}), key);
      QVERIFY(error < previous);
      previous = error;
    }
  }

  // --- Cache
  // ------------------------------------------------------------------

  void lruCache()
  {
    ts::LruCache<int32_t, std::string> cache(10);
    cache.insert(1, "one", 4);
    cache.insert(2, "two", 4);
    QCOMPARE(cache.size(), std::size_t{2});
    QVERIFY(cache.find(1).has_value()); // 1 is now most recent
    cache.insert(3, "three", 4);        // over budget: 2 goes
    QVERIFY(!cache.find(2).has_value());
    QCOMPARE(cache.find(1).value_or(std::string()), std::string("one"));
    QCOMPARE(cache.find(3).value_or(std::string()), std::string("three"));
    QCOMPARE(cache.totalCost(), std::size_t{8});
    cache.insert(1, "uno", 2); // replace changes the cost
    QCOMPARE(cache.totalCost(), std::size_t{6});
    cache.insert(9, "huge", 11); // bigger than the budget: not kept
    QVERIFY(!cache.find(9).has_value());
    cache.setMaximumCost(3);
    QCOMPARE(cache.size(), std::size_t{1});
    cache.remove(1);
    cache.clear();
    QCOMPARE(cache.size(), std::size_t{0});
    QVERIFY(cache.hits() > 0 && cache.misses() > 0);
  }

  void lruCacheShared()
  {
    // Thread-safe: many threads insert and look up in one cache.
    ts::LruCache<int32_t, int32_t> cache(500);
    const int32_t failures = ts::test::runConcurrently(
        ts::test::concurrentThreadCount, [&cache](int32_t thread) {
          for (int32_t i = 0; i < 2000; ++i) {
            const int32_t key = (thread * 7919 + i) % 1000;
            cache.insert(key, key * 2, 1);
            const std::optional<int32_t> value = cache.find((key + 13) % 1000);
            if (value && *value != ((key + 13) % 1000) * 2) {
              return false;
            }
          }
          return cache.totalCost() <= 500;
        });
    QCOMPARE(failures, 0);
  }

  // --- Loader
  // -----------------------------------------------------------------

  void loaderLoadsRequestedTiles()
  {
    const std::shared_ptr<CountingProvider> provider =
        std::make_shared<CountingProvider>();
    ts::TileLoader loader(provider);
    std::atomic<int32_t> ready{0};
    loader.setTilesReadyCallback([&ready]() { ++ready; });
    std::vector<ts::TileLoadRequest> requests;
    requests.reserve(8);
    for (int32_t x = 0; x < 8; ++x) {
      requests.push_back(ts::TileLoadRequest{ts::TileKey{2, x, 1}, 0.0});
    }
    loader.setRequests(requests);
    std::vector<ts::LoadedTile> loaded;
    QVERIFY(QTest::qWaitFor(
        [&]() {
          std::vector<ts::LoadedTile> more = loader.takeLoaded(3);
          loaded.insert(loaded.end(), more.begin(), more.end());
          return loaded.size() == requests.size();
        },
        10000));
    QCOMPARE(ready.load(), 8);
    for (const ts::LoadedTile& tile : loaded) {
      QVERIFY(!tile.image.isNull());
      QVERIFY(!tile.mesh.vertices.empty());
      QCOMPARE(tile.mesh.key, tile.key);
    }
    QCOMPARE(loader.outstanding(), 0);
    // Asking again comes from the cache, not the provider.
    loader.setRequests(requests);
    std::size_t again = 0;
    QVERIFY(QTest::qWaitFor(
        [&]() {
          again += loader.takeLoaded(8).size();
          return again == requests.size();
        },
        10000));
    QCOMPARE(provider->loads.load(), 8);
  }

  void loaderReportsFailures()
  {
    // A failed tile wakes the renderer like a loaded one, is known as
    // failed until it is asked for again, and is news until the next
    // requests (so a frame acts on it).
    const std::shared_ptr<FailingDeepProvider> provider =
        std::make_shared<FailingDeepProvider>();
    ts::TileLoader loader(provider);
    std::atomic<int32_t> ready{0};
    loader.setTilesReadyCallback([&ready]() { ++ready; });
    const ts::TileKey deep{5, 3, 4};
    const ts::TileKey shallow{2, 1, 1};
    loader.setRequests(
        {ts::TileLoadRequest{deep, 0.0}, ts::TileLoadRequest{shallow, 0.0}});
    QVERIFY(QTest::qWaitFor([&]() { return ready.load() == 2; }, 10000));
    QVERIFY(
        QTest::qWaitFor([&]() { return loader.failedCount() == 1; }, 10000));
    QVERIFY(loader.hasFailed(deep));
    QVERIFY(!loader.hasFailed(shallow));
    QVERIFY(loader.failedSinceRequests());
    QCOMPARE(loader.takeLoaded(4).size(), std::size_t{1});
    // Asked for again: still waiting to be retried, no longer news.
    loader.setRequests({ts::TileLoadRequest{deep, 0.0}});
    QVERIFY(!loader.failedSinceRequests());
    QVERIFY(loader.hasFailed(deep));
    QCOMPARE(loader.outstanding(), 0);
  }

  void loaderCancelsUnwantedTiles()
  {
    const std::shared_ptr<CountingProvider> provider =
        std::make_shared<CountingProvider>();
    provider->delayLoops = 200; // 20 ms per tile unless cancelled
    ts::TileLoaderSettings settings;
    settings.threads = 2;
    ts::TileLoader loader(provider, settings);
    std::vector<ts::TileLoadRequest> requests;
    requests.reserve(40);
    for (int32_t x = 0; x < 40; ++x) {
      requests.push_back(ts::TileLoadRequest{ts::TileKey{5, x, 3}, 0.0});
    }
    loader.setRequests(requests);
    QTest::qWait(30);
    // The camera moved on: none of those are wanted any more.
    loader.setRequests({});
    QVERIFY(QTest::qWaitFor(
        [&]() {
          loader.takeLoaded(100);
          return loader.outstanding() == 0;
        },
        10000));
    QVERIFY2(provider->loads.load() < 10,
             qPrintable(QString::number(provider->loads.load())));
  }

  void loaderFetchesInOrderAndDropsUnwanted()
  {
    // One worker: tiles are fetched in the order asked for. When the
    // camera moves on, the queued tiles it no longer wants are never
    // fetched; the new ones are, in their order.
    const std::shared_ptr<CountingProvider> provider =
        std::make_shared<CountingProvider>();
    provider->delayLoops = 200; // 20 ms per tile unless cancelled
    ts::TileLoaderSettings settings;
    settings.threads = 1;
    ts::TileLoader loader(provider, settings);
    std::vector<ts::TileLoadRequest> first;
    first.reserve(20);
    for (int32_t x = 0; x < 20; ++x) {
      first.push_back(ts::TileLoadRequest{ts::TileKey{5, x, 3}, 0.0});
    }
    loader.setRequests(first);
    QVERIFY(
        QTest::qWaitFor([&]() { return provider->loads.load() >= 2; }, 10000));
    // The new view: one tile of the old one's tail, then new ones.
    std::vector<ts::TileLoadRequest> second = {first.back()};
    for (int32_t x = 0; x < 6; ++x) {
      second.push_back(ts::TileLoadRequest{ts::TileKey{6, x, 9}, 0.0});
    }
    loader.setRequests(second);
    // Everything started before now was of the first view.
    const int32_t before = provider->loads.load();
    QVERIFY(QTest::qWaitFor(
        [&]() {
          loader.takeLoaded(100);
          return loader.outstanding() == 0;
        },
        10000));
    const std::vector<ts::TileKey> started = provider->startedKeys();
    QCOMPARE(static_cast<int32_t>(started.size()),
             before + static_cast<int32_t>(second.size()));
    for (int32_t i = 0; i < before; ++i) {
      QCOMPARE(started[static_cast<std::size_t>(i)],
               first[static_cast<std::size_t>(i)].key);
    }
    for (std::size_t i = 0; i < second.size(); ++i) {
      QCOMPARE(started[static_cast<std::size_t>(before) + i], second[i].key);
    }
  }

  void loaderStressWhileCameraMoves()
  {
    // Thread safety: thousands of requests, cancellations and loads while
    // the camera flies around (run under ThreadSanitizer in CI); then the
    // final view must load completely. No assertion depends on how fast
    // the workers are.
    const std::shared_ptr<ts::CheckerboardImageryProvider> provider =
        std::make_shared<ts::CheckerboardImageryProvider>(32);
    ts::TileLoaderSettings settings;
    settings.threads = 4;
    settings.cacheBytes = std::size_t{2} * 1024 * 1024;
    settings.meshSegments = 4;
    ts::TileLoader loader(provider, settings);
    std::atomic<int32_t> callbacks{0};
    loader.setTilesReadyCallback([&callbacks]() { ++callbacks; });
    const ts::TileSelector selector;
    std::unordered_set<ts::TileKey, ts::TileKeyHash> resident;
    std::unordered_set<ts::TileKey, ts::TileKeyHash> requested;
    int32_t taken = 0;
    bool unrequestedTile = false;
    ts::Camera camera;
    const std::function<void()> step = [&]() {
      for (const ts::LoadedTile& tile : loader.takeLoaded(16)) {
        unrequestedTile = unrequestedTile || requested.count(tile.key) == 0;
        resident.insert(tile.key);
        ++taken;
      }
    };
    for (int32_t frame = 0; frame < 400; ++frame) {
      const double t = frame / 400.0;
      camera = makeCamera(ts::CameraPose{
          60.0 * std::sin(6.0 * t), 360.0 * t - 180.0,
          2.0e7 * std::pow(1.0e-3, std::sin(3.14159 * t)), 0.0, 40.0 * t});
      step();
      const ts::TileSelection selection =
          selector.select(camera, [&resident](ts::TileKey key) {
            return resident.count(key) != 0;
          });
      for (const ts::TileLoadRequest& request : selection.load) {
        requested.insert(request.key);
      }
      loader.setRequests(selection.load);
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // Stay at the last camera until everything it wants is loaded.
    QVERIFY(QTest::qWaitFor(
        [&]() {
          step();
          const ts::TileSelection selection =
              selector.select(camera, [&resident](ts::TileKey key) {
                return resident.count(key) != 0;
              });
          for (const ts::TileLoadRequest& request : selection.load) {
            requested.insert(request.key);
          }
          loader.setRequests(selection.load);
          return selection.load.empty();
        },
        30000));
    QVERIFY(QTest::qWaitFor(
        [&]() { return callbacks.load() == loader.loadedCount(); }, 5000));
    qInfo("%d tiles taken, %d loaded, %d cancelled, %d callbacks", taken,
          loader.loadedCount(), loader.cancelledCount(), callbacks.load());
    QVERIFY(taken > 0);
    QVERIFY(!unrequestedTile);
    QVERIFY(loader.cache().totalCost() <= settings.cacheBytes);
  }

  void concurrentOwnSelectors()
  {
    // Reentrant: selectors on many threads give the single-threaded result.
    const ts::Camera camera =
        makeCamera(ts::CameraPose{48.0, 10.0, 2.0e6, 30.0, 50.0});
    const std::set<std::string> expected = keyStrings(
        ts::TileSelector().select(camera, everythingRenderable).render);
    const int32_t failures = ts::test::runConcurrently(
        ts::test::concurrentThreadCount, [&camera, &expected](int32_t) {
          const ts::TileSelector selector;
          return keyStrings(
                     selector.select(camera, everythingRenderable).render) ==
                 expected;
        });
    QCOMPARE(failures, 0);
  }

  // --- Benchmarks
  // ---------------------------------------------------------------

  void benchmarkSelection()
  {
    const ts::Camera camera =
        makeCamera(ts::CameraPose{48.0, 10.0, 2.0e4, 30.0, 70.0});
    const ts::TileSelector selector;
    QBENCHMARK
    {
      selector.select(camera, everythingRenderable);
    }
  }

  void benchmarkMapSelection()
  {
    const ts::Camera camera =
        makeMapCamera("mercator", ts::CameraPose{48.0, 10.0, 2.0e5, 0.0, 0.0});
    const ts::TileSelector selector;
    std::size_t count = 0;
    QBENCHMARK
    {
      count += selector.select(camera, everythingRenderable).render.size();
    }
    QVERIFY(count > 0);
  }

  void benchmarkMesh()
  {
    QBENCHMARK
    {
      ts::buildTileMesh(ts::TileKey{12, 2100, 700});
    }
  }
};

QTEST_GUILESS_MAIN(TestTiling)
#include "tst_tiling.moc"
