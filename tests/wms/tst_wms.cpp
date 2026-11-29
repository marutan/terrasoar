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
#include <optional>
#include <thread>
#include <vector>

#include <QFile>
#include <QJsonArray>
#include <QNetworkProxy>
#include <QTemporaryDir>
#include <QUrlQuery>
#include <QtTest>

#include "concurrency.h"
#include "mockhttpserver.h"
#include "mockwms.h"
#include "ts/network/networkclient.h"
#include "ts/network/tilediskcache.h"
#include "ts/providers/providerregistry.h"
#include "ts/tiling/tileloader.h"
#include "ts/time/timeextent.h"
#include "ts/wms/wmscapabilities.h"
#include "ts/wms/wmscatalogue.h"
#include "ts/wms/wmsfeatureinfo.h"
#include "ts/wms/wmsimageryprovider.h"
#include "ts/wms/wmssource.h"

namespace
{

using ts::test::MockHttpServer;
using ts::test::MockWmsBehaviour;

QByteArray fixture(const QString& name)
{
  QFile file(QStringLiteral(TS_TEST_DATA_DIR "/wms/") + name);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

ts::WmsCapabilities capabilitiesOf(const char* name)
{
  QString error;
  const std::optional<ts::WmsCapabilities> parsed =
      ts::parseWmsCapabilities(fixture(QLatin1String(name)), &error);
  if (!parsed) {
    qWarning("%s: %s", name, qPrintable(error));
  }
  return parsed.value_or(ts::WmsCapabilities{});
}

ts::NetworkSettings testNetwork()
{
  ts::NetworkSettings settings;
  settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
  settings.retryDelay = std::chrono::milliseconds(20);
  settings.attempts = 2;
  settings.timeout = std::chrono::milliseconds(5000);
  return settings;
}

/** A source for the mock server's "pattern" layer. */
ts::WmsSource mockSource(const MockHttpServer& server,
                         const QString& crs = QStringLiteral("EPSG:4326"),
                         const QString& version = QStringLiteral("1.3.0"))
{
  ts::WmsSource source;
  source.url = server.url(QStringLiteral("/wms"));
  source.version = version;
  source.layers = QStringList{QStringLiteral("pattern")};
  source.styles = QStringList{QString()};
  source.crs = crs;
  source.title = QStringLiteral("Test pattern");
  return source;
}

const std::atomic<bool> notCancelled{false};

QUrlQuery queryOf(const QUrl& url)
{
  return QUrlQuery(url);
}

} // namespace

/** Unit tests for ts/wms. */
class TestWms : public QObject
{
  Q_OBJECT

private slots:
  // --- Capabilities: real-world documents ------------------------------------

  void realDocuments_data()
  {
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("version");
    QTest::addColumn<QString>("layer");
    QTest::addColumn<QString>("host");
    QTest::addColumn<QString>("crs");
    QTest::addColumn<int32_t>("minimumLayers");
    QTest::newRow("terrestris 1.3.0")
        << QStringLiteral("terrestris-130.xml") << QStringLiteral("1.3.0")
        << QStringLiteral("OSM-WMS") << QStringLiteral("ows.terrestris.de")
        << QStringLiteral("EPSG:4326") << 5;
    QTest::newRow("terrestris 1.1.1")
        << QStringLiteral("terrestris-111.xml") << QStringLiteral("1.1.1")
        << QStringLiteral("OSM-WMS") << QStringLiteral("ows.terrestris.de")
        << QStringLiteral("EPSG:4326") << 5;
    QTest::newRow("GEBCO") << QStringLiteral("gebco-130.xml")
                           << QStringLiteral("1.3.0")
                           << QStringLiteral("GEBCO_LATEST")
                           << QStringLiteral("wms.gebco.net")
                           << QStringLiteral("EPSG:4326") << 3;
    QTest::newRow("USGS") << QStringLiteral("usgs-130.xml")
                          << QStringLiteral("1.3.0") << QStringLiteral("0")
                          << QStringLiteral("basemap.nationalmap.gov")
                          << QStringLiteral("CRS:84") << 1;
    QTest::newRow("EOX") << QStringLiteral("eox-111.xml")
                         << QStringLiteral("1.1.1")
                         << QStringLiteral("terrain-light")
                         << QStringLiteral("tiles.maps.eox.at")
                         << QStringLiteral("EPSG:4326") << 20;
    QTest::newRow("nowCOAST")
        << QStringLiteral("nowcoast-130.xml") << QStringLiteral("1.3.0")
        << QStringLiteral("") << QStringLiteral("nowcoast.noaa.gov")
        << QStringLiteral("CRS:84") << 5;
    QTest::newRow("GIBS") << QStringLiteral("gibs-4326-130.xml")
                          << QStringLiteral("1.3.0") << QStringLiteral("")
                          << QStringLiteral("gibs.earthdata.nasa.gov")
                          << QStringLiteral("EPSG:4326") << 20;
  }

  void realDocuments()
  {
    QFETCH(QString, file);
    QFETCH(QString, version);
    QFETCH(QString, layer);
    QFETCH(QString, host);
    QFETCH(QString, crs);
    QFETCH(int32_t, minimumLayers);
    QString error;
    const std::optional<ts::WmsCapabilities> parsed =
        ts::parseWmsCapabilities(fixture(file), &error);
    if (!parsed) {
      QFAIL(qPrintable(error));
    }
    const ts::WmsCapabilities caps = parsed.value_or(ts::WmsCapabilities{});
    QCOMPARE(caps.version, version);
    QVERIFY(!caps.title.isEmpty());
    QCOMPARE(caps.getMapUrl.host(), host);
    QVERIFY(caps.getMapFormats.contains(QStringLiteral("image/png")));
    const std::vector<const ts::WmsLayer*> named = caps.namedLayers();
    QVERIFY2(static_cast<int32_t>(named.size()) >= minimumLayers,
             qPrintable(QString::number(named.size())));
    const ts::WmsLayer* chosen =
        layer.isEmpty() ? named.at(1) : caps.findLayer(layer);
    if (!chosen) {
      QFAIL("chosen is missing");
    }
    QVERIFY(!chosen->title.isEmpty());
    // Every one can be requested as tiles, geographic where offered.
    QCOMPARE(ts::chooseCrs(chosen->crs, caps.version), crs);
    QString sourceError;
    const std::optional<ts::WmsSource> source = ts::wmsSourceFor(
        caps, QStringList{chosen->name}, {}, QString(), &sourceError);
    if (!source) {
      QFAIL(qPrintable(sourceError));
    }
    const ts::WmsSource s = source.value_or(ts::WmsSource{});
    QCOMPARE(s.crs, crs);
    QCOMPARE(s.url, caps.getMapUrl);
    QVERIFY(!ts::getMapUrl(s, ts::TileKey{2, 3, 1}).isEmpty() ||
            (s.bounds && !s.bounds->contains(22.5, -22.5)));
  }

  void realDocumentDetails()
  {
    // A few things each server does its own way.
    const ts::WmsCapabilities terrestris = capabilitiesOf("terrestris-130.xml");
    QCOMPARE(terrestris.maxWidth, 8000);
    QCOMPARE(terrestris.maxHeight, 8000);
    QCOMPARE(terrestris.fees, QStringLiteral("None"));
    QVERIFY(terrestris.accessConstraints.contains(
        QStringLiteral("OpenStreetMap contributors")));
    const ts::WmsLayer* osm = terrestris.findLayer(QStringLiteral("OSM-WMS"));
    if (!osm) {
      QFAIL("osm is missing");
    }
    QVERIFY(osm->geographicBounds.has_value());
    QVERIFY(osm->supportsCrs(QStringLiteral("EPSG:3857")));
    // The same server in 1.1.1 offers the same layers.
    const ts::WmsCapabilities old = capabilitiesOf("terrestris-111.xml");
    QCOMPARE(old.namedLayers().size(), terrestris.namedLayers().size());
    QVERIFY(
        old.findLayer(QStringLiteral("OSM-WMS"))->geographicBounds.has_value());

    // GIBS: the layer limit, a lower-case code at the root.
    const ts::WmsCapabilities gibs = capabilitiesOf("gibs-4326-130.xml");
    QCOMPARE(gibs.layerLimit, 5);
    QCOMPARE(gibs.maxWidth, 20000);
    QVERIFY(gibs.layers.front().supportsCrs(QStringLiteral("EPSG:4326")));

    // nowCOAST: children offer EPSG:3857 and CRS:84 and inherit EPSG:4326.
    const ts::WmsCapabilities nowcoast = capabilitiesOf("nowcoast-130.xml");
    const ts::WmsLayer* child = nowcoast.namedLayers().at(1);
    QVERIFY(child->supportsCrs(QStringLiteral("EPSG:4326")));
    QVERIFY(child->supportsCrs(QStringLiteral("EPSG:3857")));

    // EOX: an empty SRS is ignored; EPSG:900913 is Web Mercator.
    const ts::WmsCapabilities eox = capabilitiesOf("eox-111.xml");
    for (const ts::WmsLayer* layer : eox.namedLayers()) {
      QVERIFY(!layer->crs.contains(QString()));
    }
    QCOMPARE(eox.getMapUrl.toString(),
             QStringLiteral("http://tiles.maps.eox.at/?"));

    // USGS: ArcGIS's CRS:84 is preferred over its latitude-first EPSG:4326.
    const ts::WmsCapabilities usgs = capabilitiesOf("usgs-130.xml");
    QVERIFY(
        usgs.namedLayers().front()->supportsCrs(QStringLiteral("EPSG:102100")));
  }

  // --- Capabilities: unusual and broken documents ----------------------------

  void inheritance()
  {
    const ts::WmsCapabilities caps =
        capabilitiesOf("synthetic-111-inheritance.xml");
    QCOMPARE(caps.version, QStringLiteral("1.1.1"));
    QCOMPARE(caps.getMapFormats, (QStringList{QStringLiteral("image/png"),
                                              QStringLiteral("image/jpeg")}));
    // The GET address, not POST, with its own query.
    QCOMPARE(caps.getMapUrl.toString(),
             QStringLiteral(
                 "http://example.invalid/cgi-bin/mapserv?map=/maps/world.map"));
    // The group without a name is a layer of the tree, not a named one.
    QCOMPARE(caps.namedLayers().size(), std::size_t{4});
    QCOMPARE(caps.layers.size(), std::size_t{1});
    QCOMPARE(caps.layers.front().children.size(), std::size_t{3});
    QVERIFY(caps.layers.front().children.front().name.isEmpty());

    const ts::WmsLayer* relief = caps.findLayer(QStringLiteral("relief"));
    if (!relief) {
      QFAIL("relief is missing");
    }
    // SRS: two from one element at the root, one from the group.
    QCOMPARE(relief->crs, (QStringList{QStringLiteral("EPSG:4326"),
                                       QStringLiteral("EPSG:3857"),
                                       QStringLiteral("EPSG:32633")}));
    // Styles added to the root's.
    QCOMPARE(relief->styles.size(), std::size_t{2});
    QCOMPARE(relief->styles.at(0).name, QStringLiteral("default"));
    QCOMPARE(relief->styles.at(1).name, QStringLiteral("grey"));
    QCOMPARE(relief->styles.at(1).legendUrl.toString(),
             QStringLiteral("http://example.invalid/legend.png"));
    // Attributes: its own, and inherited from the group.
    QVERIFY(relief->opaque);
    QVERIFY(relief->queryable);
    // Its own box replaces the root's.
    QVERIFY(relief->geographicBounds.has_value());
    QCOMPARE(relief->geographicBounds.value_or(ts::GeoRect{}).westDeg, 5.0);
    QCOMPARE(relief->geographicBounds.value_or(ts::GeoRect{}).northDeg, 55.0);
    // ScaleHint in pixel diagonals to scale denominators.
    QVERIFY(std::abs(relief->minScaleDenominator -
                     0.5 / std::sqrt(2.0) / 0.00028) < 1e-6);
    QVERIFY(std::abs(relief->maxScaleDenominator -
                     5000.0 / std::sqrt(2.0) / 0.00028) < 1e-3);
    QCOMPARE(relief->attributionTitle, QStringLiteral("Example Agency"));
    QCOMPARE(relief->attributionUrl.toString(),
             QStringLiteral("http://example.invalid/about"));

    const ts::WmsLayer* rivers = caps.findLayer(QStringLiteral("rivers"));
    QVERIFY(!rivers->queryable); // its own attribute wins
    QVERIFY(!rivers->opaque);
    QCOMPARE(rivers->attributionTitle, QStringLiteral("River Survey"));
    QCOMPARE(rivers->geographicBounds.value_or(ts::GeoRect{}).westDeg,
             -180.0); // from the root
    QCOMPARE(caps.findLayer(QStringLiteral("poster"))->noSubsets, true);
    QCOMPARE(caps.findLayer(QStringLiteral("fixed"))->fixedWidth, 512);
    QVERIFY(caps.findLayer(QStringLiteral("nothing")) == nullptr);
  }

  void dimensions()
  {
    // WMS 1.3.0: Dimension elements with their values (GIBS: monthly
    // intervals with gaps; nowCOAST: a list of instants).
    const ts::WmsCapabilities gibs = capabilitiesOf("gibs-4326-130.xml");
    const ts::WmsLayer* merra =
        gibs.findLayer(QStringLiteral("MERRA2_2m_Air_Temperature_Monthly"));
    if (!merra) {
      QFAIL("merra is missing");
    }
    const ts::WmsDimension* time = merra->timeDimension();
    if (!time) {
      QFAIL("time is missing");
    }
    QCOMPARE(time->units, QStringLiteral("ISO8601"));
    QCOMPARE(time->defaultValue, QStringLiteral("2026-08-01"));
    QVERIFY(!time->nearestValue);
    QVERIFY(
        time->extent.startsWith(QLatin1String("1980-01-01/2023-11-01/P1M,")));
    const ts::TimeExtent months = ts::TimeExtent::parse(time->extent);
    QCOMPARE(months.format(
                 months.atOrBefore(QDateTime::fromMSecsSinceEpoch(0).toUTC())
                     .value_or(QDateTime())),
             QStringLiteral("1980-01-01"));
    const ts::WmsCapabilities nowcoast = capabilitiesOf("nowcoast-130.xml");
    const ts::WmsLayer* radar = nowcoast.findLayer(
        QStringLiteral("weather_radar:conus_base_reflectivity_mosaic"));
    if (radar == nullptr) {
      QFAIL("radar is missing");
    }
    QVERIFY(radar->timeDimension() != nullptr);
    QVERIFY(radar->timeDimension()->nearestValue);
    QCOMPARE(ts::TimeExtent::parse(radar->timeDimension()->extent).count(),
             int64_t{125});
    // A layer without dimensions has none.
    QVERIFY(capabilitiesOf("gebco-130.xml")
                .namedLayers()
                .front()
                ->timeDimension() == nullptr);

    // WMS 1.1.1: Dimension and Extent apart, inherited, names in lower case.
    const ts::WmsCapabilities synthetic =
        capabilitiesOf("synthetic-111-time.xml");
    const ts::WmsLayer* monthly =
        synthetic.findLayer(QStringLiteral("monthly"));
    if (monthly == nullptr) {
      QFAIL("monthly is missing");
    }
    QVERIFY(monthly->timeDimension() != nullptr);
    QCOMPARE(monthly->timeDimension()->extent,
             QStringLiteral("2004-01-01/2004-12-01/P1M"));
    QCOMPARE(monthly->timeDimension()->defaultValue,
             QStringLiteral("2004-07-01"));
    QCOMPARE(monthly->timeDimension()->units, QStringLiteral("ISO8601"));
    const ts::WmsLayer* daily = synthetic.findLayer(QStringLiteral("daily"));
    if (daily == nullptr) {
      QFAIL("daily is missing");
    }
    QVERIFY(daily->timeDimension() != nullptr);
    QCOMPARE(daily->timeDimension()->extent,
             QStringLiteral("2020-01-01/2020-01-03/P1D"));
    QVERIFY(daily->timeDimension()->nearestValue);
    QCOMPARE(daily->dimensions.size(), std::size_t{2});
    QCOMPARE(daily->dimensions.at(1).name, QStringLiteral("elevation"));
    QCOMPARE(daily->dimensions.at(1).extent, QStringLiteral("0,100,500"));
    QCOMPARE(daily->dimensions.at(1).units, QStringLiteral("EPSG:5030"));

    // Dimension values in GetMap: TIME, ELEVATION, DIM_ for others.
    QCOMPARE(ts::wmsDimensionParameter(QStringLiteral("time")),
             QStringLiteral("TIME"));
    QCOMPARE(ts::wmsDimensionParameter(QStringLiteral("elevation")),
             QStringLiteral("ELEVATION"));
    QCOMPARE(ts::wmsDimensionParameter(QStringLiteral("band")),
             QStringLiteral("DIM_BAND"));
  }

  void featureInfoCapabilities()
  {
    // GetFeatureInfo's address and formats; sources of queryable layers
    // keep them, with the format chosen (GeoJSON, then GML, …).
    const ts::WmsCapabilities nowcoast = capabilitiesOf("nowcoast-130.xml");
    QVERIFY(nowcoast.getFeatureInfoUrl.toString().startsWith(
        QLatin1String("https://nowcoast.noaa.gov/geoserver/ows")));
    QVERIFY(nowcoast.getFeatureInfoFormats.contains(
        QStringLiteral("application/json")));
    QCOMPARE(ts::chooseInfoFormat(nowcoast.getFeatureInfoFormats),
             QStringLiteral("application/json"));
    const ts::WmsCapabilities gebco = capabilitiesOf("gebco-130.xml");
    QCOMPARE(ts::chooseInfoFormat(gebco.getFeatureInfoFormats),
             QStringLiteral("application/vnd.ogc.gml"));
    QCOMPARE(ts::chooseInfoFormat(
                 capabilitiesOf("usgs-130.xml").getFeatureInfoFormats),
             QStringLiteral("application/geo+json"));
    QCOMPARE(ts::chooseInfoFormat(
                 capabilitiesOf("terrestris-130.xml").getFeatureInfoFormats),
             QStringLiteral("text/xml"));
    QCOMPARE(ts::chooseInfoFormat({QStringLiteral("image/png")}), QString());
    QCOMPARE(
        ts::chooseInfoFormat({QStringLiteral("text/xml; subtype=gml/3.2")}),
        QStringLiteral("text/xml; subtype=gml/3.2"));

    QString error;
    const ts::WmsLayer* queryable = nullptr;
    for (const ts::WmsLayer* layer : gebco.namedLayers()) {
      if (layer->queryable) {
        queryable = layer;
      }
    }
    if (!queryable) {
      QFAIL("queryable is missing");
    }
    const std::optional<ts::WmsSource> source = ts::wmsSourceFor(
        gebco, {queryable->name}, {QString()}, QString(), &error);
    if (!source) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(source->featureInfoUrl.host(), QStringLiteral("wms.gebco.net"));
    QCOMPARE(source->infoFormat, QStringLiteral("application/vnd.ogc.gml"));
    // Kept in JSON, and not part of the id.
    const std::optional<ts::WmsSource> back =
        ts::WmsSource::fromJson(source->toJson(), &error);
    if (!back) {
      QFAIL("back is missing");
    }
    QCOMPARE(back->featureInfoUrl, source->featureInfoUrl);
    QCOMPARE(back->infoFormat, source->infoFormat);
    ts::WmsSource closedSource = *source;
    closedSource.featureInfoUrl.clear();
    QCOMPARE(closedSource.id(), source->id());
    // Not queryable: no feature info.
    ts::WmsCapabilities closedCaps = gebco;
    const std::function<void(std::vector<ts::WmsLayer>&)> close =
        [&close](std::vector<ts::WmsLayer>& layers) {
          for (ts::WmsLayer& layer : layers) {
            layer.queryable = false;
            close(layer.children);
          }
        };
    close(closedCaps.layers);
    const std::optional<ts::WmsSource> notQueryable = ts::wmsSourceFor(
        closedCaps, {queryable->name}, {QString()}, QString(), &error);
    if (!notQueryable) {
      QFAIL("notQueryable is missing");
    }
    QVERIFY(notQueryable->featureInfoUrl.isEmpty());
    QVERIFY(!notQueryable->toJson().contains(QStringLiteral("featureInfo")));
  }

  void featureInfoRequests_data()
  {
    QTest::addColumn<QString>("version");
    QTest::addColumn<QString>("crs");
    QTest::addColumn<QString>("bbox");
    QTest::addColumn<QString>("iName");
    QTest::addColumn<int32_t>("i");
    QTest::addColumn<int32_t>("j");
    // Quadtree tile (3, 9, 2): lon 22.5 to 45, lat 22.5 to 45; the point
    // (30, 40) is a third of the way across and two ninths down.
    QTest::newRow("1.3.0 EPSG:4326, latitude first")
        << "1.3.0" << "EPSG:4326" << "22.5,22.5,45,45" << "I" << 85 << 56;
    QTest::newRow("1.3.0 CRS:84")
        << "1.3.0" << "CRS:84" << "22.5,22.5,45,45" << "I" << 85 << 56;
    QTest::newRow("1.1.1 X and Y")
        << "1.1.1" << "EPSG:4326" << "22.5,22.5,45,45" << "X" << 85 << 56;
    // Web Mercator: rows even in northing, which stretches the north of
    // the tile, so (30, 40) is lower down.
    QTest::newRow("Web Mercator")
        << "1.3.0" << "EPSG:3857"
        << "2504688.5428486555,2571663.0471736453,5009377.085697311,"
           "5621521.486192066"
        << "I" << 85 << 63;
  }

  void featureInfoRequests()
  {
    QFETCH(QString, version);
    QFETCH(QString, crs);
    QFETCH(QString, bbox);
    QFETCH(QString, iName);
    QFETCH(int32_t, i);
    QFETCH(int32_t, j);
    ts::WmsSource source;
    source.url = QUrl(QStringLiteral("https://example.org/wms?map=a"));
    source.version = version;
    source.crs = crs;
    source.layers = QStringList{QStringLiteral("a"), QStringLiteral("b")};
    source.styles = QStringList{QString(), QString()};
    source.dimensions = {
        {QStringLiteral("time"), QStringLiteral("2026-11-05")}};
    const ts::TileKey key{3, 9, 2};
    // Not queryable: nothing.
    QVERIFY(ts::getFeatureInfoUrl(source, key, 30.0, 40.0).isEmpty());
    source.featureInfoUrl =
        QUrl(QStringLiteral("https://info.example.org/fi?map=b"));
    source.infoFormat = QStringLiteral("application/json");
    const QUrl url = ts::getFeatureInfoUrl(source, key, 30.0, 40.0, 5);
    QCOMPARE(url.host(), QStringLiteral("info.example.org"));
    const QUrlQuery query(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("REQUEST")),
             QStringLiteral("GetFeatureInfo"));
    QCOMPARE(query.queryItemValue(QStringLiteral("map")), QStringLiteral("b"));
    QCOMPARE(query.queryItemValue(QStringLiteral("LAYERS")),
             QStringLiteral("a,b"));
    QCOMPARE(query.queryItemValue(QStringLiteral("QUERY_LAYERS")),
             QStringLiteral("a,b"));
    QCOMPARE(
        query.queryItemValue(QStringLiteral("INFO_FORMAT"), QUrl::FullyDecoded),
        QStringLiteral("application/json"));
    QCOMPARE(query.queryItemValue(QStringLiteral("FEATURE_COUNT")),
             QStringLiteral("5"));
    QCOMPARE(query.queryItemValue(QStringLiteral("TIME")),
             QStringLiteral("2026-11-05"));
    QCOMPARE(query.queryItemValue(QStringLiteral("WIDTH")),
             QStringLiteral("256"));
    // To about a micrometre: the last digits of the Web Mercator
    // northings differ between platforms' maths libraries.
    const QStringList asked =
        query.queryItemValue(QStringLiteral("BBOX"), QUrl::FullyDecoded)
            .split(QLatin1Char(','));
    const QStringList expected = bbox.split(QLatin1Char(','));
    QCOMPARE(asked.size(), expected.size());
    for (int32_t k = 0; k < asked.size(); ++k) {
      QVERIFY2(std::abs(asked.at(k).toDouble() - expected.at(k).toDouble()) <
                   1e-6,
               qPrintable(asked.join(QLatin1Char(','))));
    }
    QCOMPARE(query.queryItemValue(iName).toInt(), i);
    QCOMPARE(query
                 .queryItemValue(iName == QLatin1String("I")
                                     ? QStringLiteral("J")
                                     : QStringLiteral("Y"))
                 .toInt(),
             j);
    QVERIFY(!query.hasQueryItem(QStringLiteral("TRANSPARENT")));
    // A point outside the tile: nothing.
    QVERIFY(ts::getFeatureInfoUrl(source, key, 10.0, 40.0).isEmpty());
  }

  void featureInfoAnswers_data()
  {
    QTest::addColumn<QString>("file");
    QTest::addColumn<QString>("type");
    QTest::addColumn<int32_t>("features");
    QTest::addColumn<QString>("layer");
    QTest::addColumn<QString>("id");
    QTest::addColumn<QString>("name");
    QTest::addColumn<QString>("value");
    QTest::newRow("GeoJSON")
        << "geoserver.json" << "application/json" << 1 << "topp:states"
        << "topp:states.13" << "STATE_NAME" << "Illinois";
    QTest::newRow("GeoJSON by sniffing")
        << "geoserver.json" << "" << 1 << "topp:states" << "topp:states.13"
        << "PERSONS" << "11430602";
    QTest::newRow("GeoJSON, nothing")
        << "geoserver-empty.json" << "application/json" << 0 << "" << "" << ""
        << "";
    QTest::newRow("GML 2") << "geoserver-gml.xml" << "application/vnd.ogc.gml"
                           << 1 << "states" << "states.13" << "STATE_NAME"
                           << "Illinois";
    QTest::newRow("MapServer GML")
        << "mapserver-gml.xml" << "application/vnd.ogc.gml" << 1
        << "GEBCO_LATEST" << "" << "value_0" << "-3412";
    QTest::newRow("ArcGIS FIELDS")
        << "arcgis-fields.xml" << "application/vnd.esri.wms_featureinfo_xml"
        << 1 << "" << "" << "NAME" << "Lake Michigan";
    QTest::newRow("ArcGIS collection")
        << "arcgis-collection.xml" << "text/xml" << 1 << "Rivers" << ""
        << "NAME" << "Thames";
    QTest::newRow("HTML table") << "geoserver.html" << "text/html" << 2
                                << "states" << "" << "STATE_NAME" << "Illinois";
    QTest::newRow("GeoServer text")
        << "geoserver-plain.txt" << "text/plain" << 1
        << "http://www.openplans.org/topp:states" << "" << "STATE_NAME"
        << "Illinois";
    QTest::newRow("MapServer text") << "mapserver-plain.txt" << "text/plain"
                                    << 2 << "roads" << "12" << "NAME" << "A1";
    QTest::newRow("nothing, text")
        << "nothing-plain.txt" << "text/plain" << 0 << "" << "" << "" << "";
  }

  void featureInfoAnswers()
  {
    QFETCH(QString, file);
    QFETCH(QString, type);
    QFETCH(int32_t, features);
    QFETCH(QString, layer);
    QFETCH(QString, id);
    QFETCH(QString, name);
    QFETCH(QString, value);
    QString error;
    const std::optional<ts::WmsFeatureInfo> info = ts::parseFeatureInfo(
        fixture(QStringLiteral("featureinfo/") + file), type, &error);
    if (!info) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(static_cast<int32_t>(info->features.size()), features);
    QCOMPARE(info->isEmpty(), features == 0);
    if (features == 0) {
      return;
    }
    const ts::FeatureInfoFeature& first = info->features.front();
    QCOMPARE(first.layer, layer);
    QCOMPARE(first.id, id);
    bool found = false;
    for (const std::pair<QString, QString>& attribute : first.attributes) {
      if (attribute.first == name) {
        QCOMPARE(attribute.second, value);
        found = true;
      }
      // Geometry is left out.
      QVERIFY(!attribute.second.contains(QLatin1String("88.07")));
      QVERIFY(!attribute.first.contains(QLatin1String("geom")));
    }
    QVERIFY2(found, qPrintable(name));
  }

  void featureInfoOddAnswers()
  {
    QString error;
    // GeoJSON values of every kind as text.
    const std::optional<ts::WmsFeatureInfo> json = ts::parseFeatureInfo(
        fixture(QStringLiteral("featureinfo/geoserver.json")),
        QStringLiteral("application/json"), &error);
    if (!json) {
      QFAIL("json is missing");
    }
    std::map<QString, QString> values(json->features.front().attributes.begin(),
                                      json->features.front().attributes.end());
    QCOMPARE(values.at(QStringLiteral("LAND_KM")), QStringLiteral("143986.61"));
    QCOMPARE(values.at(QStringLiteral("MALE")), QStringLiteral("5552233"));
    QCOMPARE(values.at(QStringLiteral("NOTES")), QString());
    QCOMPARE(values.at(QStringLiteral("TAGS")),
             QStringLiteral("[\"a\",\"b\"]"));
    // HTML: entities decoded, scripts dropped, nothing loaded.
    const std::optional<ts::WmsFeatureInfo> table = ts::parseFeatureInfo(
        fixture(QStringLiteral("featureinfo/geoserver.html")),
        QStringLiteral("text/html"), &error);
    if (!table) {
      QFAIL("table is missing");
    }
    QCOMPARE(table->features.at(1).attributes.at(1).second,
             QStringLiteral("Indiana & more"));
    QCOMPARE(table->features.at(1).attributes.at(0),
             (std::pair<QString, QString>{QStringLiteral("fid"),
                                          QStringLiteral("states.14")}));
    const std::optional<ts::WmsFeatureInfo> prose =
        ts::parseFeatureInfo(fixture(QStringLiteral("featureinfo/prose.html")),
                             QStringLiteral("text/html"), &error);
    if (!prose) {
      QFAIL("prose is missing");
    }
    QVERIFY(prose->features.empty());
    QCOMPARE(prose->text,
             QStringLiteral("Sea surface temperature\nAt this point: 14.2 °C "
                            "<estimated>"));
    // A service exception: its message.
    QVERIFY(!ts::parseFeatureInfo(
        fixture(QStringLiteral("featureinfo/exception.xml")),
        QStringLiteral("application/vnd.ogc.se_xml"), &error));
    QVERIFY2(error.contains(QLatin1String("not queryable")), qPrintable(error));
    // Broken answers.
    QVERIFY(!ts::parseFeatureInfo(
        "{\"type\":", QStringLiteral("application/json"), &error));
    QVERIFY(!ts::parseFeatureInfo("<a><b></a>", QStringLiteral("text/xml"),
                                  &error));
    // Other XML: its text.
    const std::optional<ts::WmsFeatureInfo> other =
        ts::parseFeatureInfo("<Result><Depth>-30 m</Depth></Result>",
                             QStringLiteral("text/xml"), &error);
    if (!other) {
      QFAIL("other is missing");
    }
    QCOMPARE(other->text, QStringLiteral("-30 m"));
  }

  void axesAndOddities()
  {
    const ts::WmsCapabilities caps = capabilitiesOf("synthetic-130-axes.xml");
    QCOMPARE(caps.version, QStringLiteral("1.3.0"));
    QCOMPARE(caps.layerLimit, 2);
    QCOMPARE(caps.maxWidth, 200);
    QCOMPARE(caps.getMapUrl.toString(),
             QStringLiteral("https://example.invalid/wms?"));
    // A latitude-first EPSG:4326 box is read as such.
    const ts::WmsLayer* lakes = caps.findLayer(QStringLiteral("lakes"));
    QVERIFY(lakes->geographicBounds.has_value());
    QCOMPARE(lakes->geographicBounds.value_or(ts::GeoRect{}).westDeg, -10.0);
    QCOMPARE(lakes->geographicBounds.value_or(ts::GeoRect{}).southDeg, 40.0);
    QCOMPARE(lakes->geographicBounds.value_or(ts::GeoRect{}).eastDeg, 30.0);
    QCOMPARE(lakes->geographicBounds.value_or(ts::GeoRect{}).northDeg, 60.0);
    QCOMPARE(lakes->minScaleDenominator, 1000.0);
    QCOMPARE(lakes->maxScaleDenominator, 5.0e7);
    // CRS:84 boxes are longitude first.
    const ts::WmsLayer* cities = caps.findLayer(QStringLiteral("cities"));
    QVERIFY(cities->geographicBounds.has_value());
    QCOMPARE(cities->geographicBounds.value_or(ts::GeoRect{}).westDeg, -10.0);
    QCOMPARE(cities->geographicBounds.value_or(ts::GeoRect{}).southDeg, 40.0);
    QVERIFY(!caps.findLayer(QStringLiteral("roads"))->geographicBounds);
    // The lower-case code counts; the empty element doesn't.
    QCOMPARE(lakes->crs, QStringList{QStringLiteral("epsg:4326")});
    // Requested in the usual spelling.
    QCOMPARE(ts::chooseCrs(lakes->crs, caps.version),
             QStringLiteral("EPSG:4326"));
    QCOMPARE(ts::chooseCrs(cities->crs, caps.version),
             QStringLiteral("CRS:84"));
    // Web Mercator only, under an old code.
    const ts::WmsLayer* tiles = caps.findLayer(QStringLiteral("tiles"));
    QCOMPARE(ts::chooseCrs(tiles->crs, caps.version),
             QStringLiteral("EPSG:900913"));
  }

  void brokenDocuments_data()
  {
    QTest::addColumn<QByteArray>("document");
    QTest::addColumn<QString>("message");
    QTest::newRow("service exception")
        << fixture(QStringLiteral("exception-111.xml"))
        << QStringLiteral("Unsupported VERSION parameter value");
    QTest::newRow("HTML page") << fixture(QStringLiteral("error-page.html"))
                               << QStringLiteral("web page");
    QTest::newRow("truncated") << fixture(QStringLiteral("truncated-130.xml"))
                               << QStringLiteral("not valid XML");
    QTest::newRow("empty") << QByteArray() << QStringLiteral("empty");
    QTest::newRow("another document")
        << QByteArray("<kml><Document/></kml>") << QStringLiteral("<kml>");
    QTest::newRow("no GetMap")
        << QByteArray("<WMS_Capabilities version=\"1.3.0\"><Capability><Layer>"
                      "<Name>a</Name></Layer></Capability></WMS_Capabilities>")
        << QStringLiteral("where to send");
    QTest::newRow("no named layer")
        << QByteArray(
               "<WMS_Capabilities version=\"1.3.0\"><Capability><Request>"
               "<GetMap><DCPType><HTTP><Get><OnlineResource "
               "href=\"http://a/\"/></Get></HTTP></DCPType></GetMap>"
               "</Request><Layer><Title>t</Title></Layer></Capability>"
               "</WMS_Capabilities>")
        << QStringLiteral("no layers");
  }

  void brokenDocuments()
  {
    QFETCH(QByteArray, document);
    QFETCH(QString, message);
    QString error;
    QVERIFY(!ts::parseWmsCapabilities(document, &error));
    QVERIFY2(error.contains(message), qPrintable(error));
  }

  // --- Requests and axis order
  // --------------------------------------------------

  void axisOrder_data()
  {
    QTest::addColumn<QString>("version");
    QTest::addColumn<QString>("crs");
    QTest::addColumn<QString>("bbox");
    const QString lonFirst = QStringLiteral("-45,-22.5,-22.5,0");
    const QString latFirst = QStringLiteral("-22.5,-45,0,-22.5");
    QTest::newRow("1.1.1 EPSG:4326")
        << QStringLiteral("1.1.1") << QStringLiteral("EPSG:4326") << lonFirst;
    QTest::newRow("1.3.0 EPSG:4326")
        << QStringLiteral("1.3.0") << QStringLiteral("EPSG:4326") << latFirst;
    QTest::newRow("1.3.0 lower case")
        << QStringLiteral("1.3.0") << QStringLiteral("epsg:4326") << latFirst;
    QTest::newRow("1.3.0 CRS:84")
        << QStringLiteral("1.3.0") << QStringLiteral("CRS:84") << lonFirst;
    QTest::newRow("1.1.1 CRS:84")
        << QStringLiteral("1.1.1") << QStringLiteral("CRS:84") << lonFirst;
    QTest::newRow("1.3.0 EPSG:3857")
        << QStringLiteral("1.3.0") << QStringLiteral("EPSG:3857")
        << QStringLiteral(
               "-5009377.085697311,-2571663.0471736453,-2504688.5428486555,0");
    QTest::newRow("1.1.1 EPSG:900913")
        << QStringLiteral("1.1.1") << QStringLiteral("EPSG:900913")
        << QStringLiteral(
               "-5009377.085697311,-2571663.0471736453,-2504688.5428486555,0");
    QTest::newRow("unusable CRS")
        << QStringLiteral("1.3.0") << QStringLiteral("EPSG:32633")
        << QStringLiteral("");
  }

  void axisOrder()
  {
    // Tile 4/6/9: 45° W to 22.5° W, 22.5° S to the equator.
    QFETCH(QString, version);
    QFETCH(QString, crs);
    QFETCH(QString, bbox);
    const ts::GeoRect rect = ts::TileKey{3, 6, 4}.bounds();
    QCOMPARE(rect.westDeg, -45.0);
    QCOMPARE(rect.southDeg, -22.5);
    const QString actual = ts::bboxParameter(version, crs, rect);
    // Number by number: Web Mercator northings come from log() and tan(),
    // whose last bit differs between C libraries (MSVC's and glibc's).
    const QStringList got = actual.split(QLatin1Char(','));
    const QStringList want = bbox.split(QLatin1Char(','));
    QCOMPARE(got.size(), want.size());
    for (int32_t i = 0; i < got.size(); ++i) {
      bool okGot = false;
      bool okWant = false;
      const double g = got.at(i).toDouble(&okGot);
      const double w = want.at(i).toDouble(&okWant);
      QVERIFY2(okGot == okWant, qPrintable(actual));
      QVERIFY2(std::abs(g - w) <= 1e-12 * std::max(1.0, std::abs(w)),
               qPrintable(actual + QStringLiteral(" vs ") + bbox));
    }
  }

  void webMercatorEdges()
  {
    // The whole world: x from −πa to +πa (the east edge doesn't wrap), y
    // clipped to the Mercator limit, where the map is square.
    const QStringList world =
        ts::bboxParameter(QStringLiteral("1.3.0"), QStringLiteral("EPSG:3857"),
                          ts::GeoRect{-180.0, -90.0, 180.0, 90.0})
            .split(QLatin1Char(','));
    QCOMPARE(world.size(), 4);
    QVERIFY(std::abs(world.at(0).toDouble() + 20037508.342789244) < 1e-6);
    QVERIFY(std::abs(world.at(2).toDouble() - 20037508.342789244) < 1e-6);
    QVERIFY(std::abs(world.at(3).toDouble() - 20037508.342789244) < 1e-3);
    QVERIFY(std::abs(world.at(1).toDouble() + 20037508.342789244) < 1e-3);
    // Beyond the limit nothing is left.
    QVERIFY(!ts::webMercatorCoverage(ts::GeoRect{0.0, 85.2, 10.0, 90.0}));
    QVERIFY(ts::bboxParameter(QStringLiteral("1.3.0"),
                              QStringLiteral("EPSG:3857"),
                              ts::GeoRect{0.0, 85.2, 10.0, 90.0})
                .isEmpty());
    const std::optional<ts::GeoRect> clipped =
        ts::webMercatorCoverage(ts::GeoRect{0.0, 80.0, 10.0, 90.0});
    QVERIFY(clipped && clipped->northDeg < 85.06 && clipped->southDeg == 80.0);
  }

  void getMapRequests()
  {
    ts::WmsSource source;
    source.url = QUrl(QStringLiteral(
        "http://example.invalid/cgi-bin/mapserv?map=/maps/world.map&"
        "REQUEST=GetCapabilities&service=wms&Layers=old"));
    source.version = QStringLiteral("1.3.0");
    source.layers =
        QStringList{QStringLiteral("land"), QStringLiteral("roads")};
    source.styles = QStringList{QString(), QStringLiteral("thin")};
    source.format = QStringLiteral("image/png");
    source.crs = QStringLiteral("EPSG:4326");
    const QUrl url = ts::getMapUrl(source, ts::TileKey{3, 6, 4});
    QCOMPARE(url.host(), QStringLiteral("example.invalid"));
    QCOMPARE(url.path(), QStringLiteral("/cgi-bin/mapserv"));
    const QUrlQuery query = queryOf(url);
    // MapServer's map= stays; the WMS parameters in the base URL go.
    QCOMPARE(query.queryItemValue(QStringLiteral("map")),
             QStringLiteral("/maps/world.map"));
    QCOMPARE(query.allQueryItemValues(QStringLiteral("REQUEST")),
             QStringList{QStringLiteral("GetMap")});
    QVERIFY(!query.hasQueryItem(QStringLiteral("service")));
    QVERIFY(!query.hasQueryItem(QStringLiteral("Layers")));
    QCOMPARE(query.queryItemValue(QStringLiteral("SERVICE")),
             QStringLiteral("WMS"));
    QCOMPARE(query.queryItemValue(QStringLiteral("VERSION")),
             QStringLiteral("1.3.0"));
    QCOMPARE(query.queryItemValue(QStringLiteral("LAYERS")),
             QStringLiteral("land,roads"));
    QCOMPARE(query.queryItemValue(QStringLiteral("STYLES")),
             QStringLiteral(",thin"));
    QCOMPARE(query.queryItemValue(QStringLiteral("CRS")),
             QStringLiteral("EPSG:4326"));
    QVERIFY(!query.hasQueryItem(QStringLiteral("SRS")));
    QCOMPARE(query.queryItemValue(QStringLiteral("BBOX")),
             QStringLiteral("-22.5,-45,0,-22.5"));
    QCOMPARE(query.queryItemValue(QStringLiteral("WIDTH")),
             QStringLiteral("256"));
    QCOMPARE(query.queryItemValue(QStringLiteral("HEIGHT")),
             QStringLiteral("256"));
    QCOMPARE(query.queryItemValue(QStringLiteral("FORMAT")),
             QStringLiteral("image/png"));
    QCOMPARE(query.queryItemValue(QStringLiteral("TRANSPARENT")),
             QStringLiteral("TRUE"));
    QCOMPARE(query.queryItemValue(QStringLiteral("EXCEPTIONS")),
             QStringLiteral("XML"));
    // 1.1.1: SRS, longitude first, its exception format.
    source.version = QStringLiteral("1.1.1");
    source.transparent = false;
    const QUrlQuery old = queryOf(ts::getMapUrl(source, ts::TileKey{3, 6, 4}));
    QCOMPARE(old.queryItemValue(QStringLiteral("SRS")),
             QStringLiteral("EPSG:4326"));
    QVERIFY(!old.hasQueryItem(QStringLiteral("CRS")));
    QCOMPARE(old.queryItemValue(QStringLiteral("BBOX")),
             QStringLiteral("-45,-22.5,-22.5,0"));
    QCOMPARE(old.queryItemValue(QStringLiteral("TRANSPARENT")),
             QStringLiteral("FALSE"));
    QCOMPARE(old.queryItemValue(QStringLiteral("EXCEPTIONS")),
             QStringLiteral("application/vnd.ogc.se_xml"));
    // Outside the source's bounds: nothing to request.
    source.bounds = ts::GeoRect{0.0, 40.0, 20.0, 60.0};
    QVERIFY(ts::getMapUrl(source, ts::TileKey{3, 6, 4}).isEmpty());
    QVERIFY(!ts::getMapUrl(source, ts::TileKey{3, 8, 1}).isEmpty());
    // A URL ending in "?" makes a valid request too.
    source.url = QUrl(QStringLiteral("http://tiles.maps.eox.at/?"));
    source.bounds.reset();
    const QUrl eox = ts::getMapUrl(source, ts::TileKey{0, 0, 0});
    QCOMPARE(eox.path(), QStringLiteral("/"));
    QVERIFY(eox.query().startsWith(QStringLiteral("SERVICE=WMS")));
  }

  void capabilitiesRequests()
  {
    const QUrl url = ts::capabilitiesUrl(QUrl(QStringLiteral(
        "https://wms.gebco.net/mapserv?map=x&request=GetMap&VERSION=1.1.1")));
    const QUrlQuery query = queryOf(url);
    QCOMPARE(query.queryItemValue(QStringLiteral("map")), QStringLiteral("x"));
    QCOMPARE(query.queryItemValue(QStringLiteral("SERVICE")),
             QStringLiteral("WMS"));
    QCOMPARE(query.queryItemValue(QStringLiteral("REQUEST")),
             QStringLiteral("GetCapabilities"));
    QCOMPARE(query.allQueryItemValues(QStringLiteral("VERSION")),
             QStringList{QStringLiteral("1.3.0")});
    QVERIFY(!query.hasQueryItem(QStringLiteral("request")));
    QCOMPARE(queryOf(ts::capabilitiesUrl(QUrl(QStringLiteral("http://a/b")),
                                         QStringLiteral("1.1.1")))
                 .queryItemValue(QStringLiteral("VERSION")),
             QStringLiteral("1.1.1"));
  }

  void choices()
  {
    const QStringList offered = {QStringLiteral("EPSG:3857"),
                                 QStringLiteral("EPSG:4326"),
                                 QStringLiteral("CRS:84")};
    QCOMPARE(ts::chooseCrs(offered, QStringLiteral("1.3.0")),
             QStringLiteral("CRS:84"));
    QCOMPARE(ts::chooseCrs(offered, QStringLiteral("1.1.1")),
             QStringLiteral("EPSG:4326"));
    QCOMPARE(
        ts::chooseCrs({QStringLiteral("EPSG:102100")}, QStringLiteral("1.3.0")),
        QStringLiteral("EPSG:102100"));
    // Another EPSG system PROJ knows, reprojected; one it doesn't, refused.
    QCOMPARE(
        ts::chooseCrs({QStringLiteral("EPSG:25832")}, QStringLiteral("1.3.0")),
        QStringLiteral("EPSG:25832"));
    QVERIFY(
        ts::chooseCrs({QStringLiteral("EPSG:999999")}, QStringLiteral("1.3.0"))
            .isEmpty());
    for (const char* code : {"EPSG:3857", "epsg:900913", "EPSG:3785",
                             "EPSG:102100", "EPSG:102113"}) {
      QVERIFY(ts::isWebMercatorCrs(QLatin1String(code)));
    }
    QVERIFY(!ts::isWebMercatorCrs(QStringLiteral("EPSG:3395")));
    QVERIFY(ts::isGeographicCrs(QStringLiteral("crs:84")));
    const QStringList formats = {QStringLiteral("image/jpeg"),
                                 QStringLiteral(" image/png "),
                                 QStringLiteral("text/html")};
    QCOMPARE(ts::chooseFormat(formats, false), QStringLiteral("image/png"));
    QCOMPARE(ts::chooseFormat(formats, true), QStringLiteral("image/jpeg"));
    QCOMPARE(ts::chooseFormat({QStringLiteral("image/png; mode=8bit")}, false),
             QStringLiteral("image/png; mode=8bit"));
    QVERIFY(ts::chooseFormat({QStringLiteral("image/tiff")}, false).isEmpty());
    QVERIFY(ts::isTransparentFormat(QStringLiteral("image/png8")));
    QVERIFY(!ts::isTransparentFormat(QStringLiteral("image/jpeg")));
  }

  void sourcesFromCapabilities()
  {
    const ts::WmsCapabilities synthetic =
        capabilitiesOf("synthetic-111-inheritance.xml");
    QString error;
    // Two layers: the CRS both offer, the union of their boxes.
    std::optional<ts::WmsSource> source = ts::wmsSourceFor(
        synthetic, {QStringLiteral("relief"), QStringLiteral("rivers")},
        {QStringLiteral("grey")}, QString(), &error);
    if (!source) {
      QFAIL(qPrintable(error));
    }
    ts::WmsSource s = source.value_or(ts::WmsSource{});
    QCOMPARE(s.version, QStringLiteral("1.1.1"));
    QCOMPARE(s.crs, QStringLiteral("EPSG:4326"));
    QCOMPARE(s.layers,
             (QStringList{QStringLiteral("relief"), QStringLiteral("rivers")}));
    QCOMPARE(s.styles, (QStringList{QStringLiteral("grey"), QString()}));
    QCOMPARE(s.title, QStringLiteral("Shaded relief, Rivers"));
    QCOMPARE(s.attribution, QStringLiteral("Example Agency; River Survey"));
    QVERIFY(s.bounds.has_value());
    QCOMPARE(s.bounds.value_or(ts::GeoRect{}).westDeg, -180.0);
    // An opaque layer: JPEG, not transparent.
    QCOMPARE(s.format, QStringLiteral("image/jpeg"));
    QVERIFY(!s.transparent);
    source = ts::wmsSourceFor(synthetic, {QStringLiteral("rivers")}, {},
                              QString(), &error);
    QCOMPARE(source.value_or(ts::WmsSource{}).format,
             QStringLiteral("image/png"));
    QVERIFY(source.value_or(ts::WmsSource{}).transparent);
    QCOMPARE(source.value_or(ts::WmsSource{}).tileSizePx, 256);
    // What can't be tiled, or doesn't exist.
    QVERIFY(!ts::wmsSourceFor(synthetic, {QStringLiteral("poster")}, {}, {},
                              &error));
    QVERIFY(error.contains(QStringLiteral("fixed size")));
    QVERIFY(!ts::wmsSourceFor(synthetic, {QStringLiteral("fixed")}, {}, {},
                              &error));
    QVERIFY(
        !ts::wmsSourceFor(synthetic, {QStringLiteral("x")}, {}, {}, &error));
    QVERIFY(error.contains(QStringLiteral("\"x\"")));
    QVERIFY(!ts::wmsSourceFor(synthetic, {}, {}, {}, &error));

    const ts::WmsCapabilities axes = capabilitiesOf("synthetic-130-axes.xml");
    // MaxWidth 200: 128-pixel tiles. A non-PNG transparent format.
    source = ts::wmsSourceFor(axes, {QStringLiteral("lakes")}, {}, {}, &error);
    QCOMPARE(source.value_or(ts::WmsSource{}).tileSizePx, 128);
    QCOMPARE(source.value_or(ts::WmsSource{}).format,
             QStringLiteral("image/png; mode=8bit"));
    // More layers than allowed.
    QVERIFY(
        !ts::wmsSourceFor(axes,
                          {QStringLiteral("lakes"), QStringLiteral("cities"),
                           QStringLiteral("roads")},
                          {}, {}, &error));
    QVERIFY(error.contains(QStringLiteral("at most 2")));
    // Nothing in common: lakes is geographic only, tiles Mercator only.
    QVERIFY(!ts::wmsSourceFor(
        axes, {QStringLiteral("lakes"), QStringLiteral("tiles")}, {}, {},
        &error));
    // Mercator only: drawn reprojected.
    source = ts::wmsSourceFor(axes, {QStringLiteral("tiles")}, {}, {}, &error);
    QCOMPARE(source.value_or(ts::WmsSource{}).imageProjection(),
             ts::TileImageProjection::WebMercator);
  }

  void sourceJson()
  {
    ts::WmsSource source;
    source.url = QUrl(QStringLiteral("https://example.invalid/wms?map=a"));
    source.version = QStringLiteral("1.1.1");
    source.layers = QStringList{QStringLiteral("a"), QStringLiteral("b")};
    source.styles = QStringList{QString(), QStringLiteral("s")};
    source.format = QStringLiteral("image/jpeg");
    source.transparent = false;
    source.crs = QStringLiteral("EPSG:3857");
    source.tileSizePx = 512;
    source.maximumLevel = 12;
    source.bounds = ts::GeoRect{-10.0, 20.0, 30.0, 40.0};
    source.title = QStringLiteral("A and B");
    source.attribution = QStringLiteral("Someone");
    const QJsonObject json = source.toJson();
    QCOMPARE(json.value(QStringLiteral("kind")).toString(),
             QStringLiteral("wms"));
    QString error;
    const std::optional<ts::WmsSource> back =
        ts::WmsSource::fromJson(json, &error);
    if (!back) {
      QFAIL(qPrintable(error));
    }
    const ts::WmsSource b = back.value_or(ts::WmsSource{});
    QCOMPARE(b.id(), source.id());
    QCOMPARE(b.toJson(), json);
    QCOMPARE(b.bounds.value_or(ts::GeoRect{}).northDeg, 40.0);
    QCOMPARE(b.imageProjection(), ts::TileImageProjection::WebMercator);
    // Different requests, different ids.
    ts::WmsSource other = source;
    other.styles = QStringList{QString(), QString()};
    QVERIFY(other.id() != source.id());
    // Dimension values: kept, sent, and part of the id.
    other = source;
    other.dimensions = {{QStringLiteral("time"), QStringLiteral("2004-07-01")},
                        {QStringLiteral("band"), QStringLiteral("3")}};
    QVERIFY(other.id() != source.id());
    const std::optional<ts::WmsSource> timed =
        ts::WmsSource::fromJson(other.toJson(), &error);
    if (!timed) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(timed->dimensions, other.dimensions);
    QCOMPARE(timed->id(), other.id());
    const QUrlQuery dimensionQuery(ts::getMapUrl(other, ts::TileKey{1, 2, 0}));
    QCOMPARE(dimensionQuery.queryItemValue(QStringLiteral("TIME")),
             QStringLiteral("2004-07-01"));
    QCOMPARE(dimensionQuery.queryItemValue(QStringLiteral("DIM_BAND")),
             QStringLiteral("3"));

    QJsonObject bad = json;
    bad.insert(QStringLiteral("url"), QStringLiteral("ftp://x/"));
    QVERIFY(!ts::WmsSource::fromJson(bad, &error));
    bad = json;
    bad.insert(QStringLiteral("layers"), QJsonArray());
    QVERIFY(!ts::WmsSource::fromJson(bad, &error));
    bad = json;
    bad.insert(QStringLiteral("crs"), QStringLiteral("EPSG:999999"));
    QVERIFY(!ts::WmsSource::fromJson(bad, &error));
    QVERIFY(error.contains(QStringLiteral("EPSG:999999")));
  }

  // --- Catalogue
  // ----------------------------------------------------------------

  void catalogue()
  {
    // The catalogue in the repository (data/wms-catalogue.json).
    QFile file(QStringLiteral(TS_REPO_DATA_DIR "/wms-catalogue.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QString error;
    const std::optional<std::vector<ts::WmsCatalogueEntry>> entries =
        ts::parseWmsCatalogue(file.readAll(), &error);
    if (!entries) {
      QFAIL(qPrintable(error));
    }
    const std::vector<ts::WmsCatalogueEntry> list =
        entries.value_or(std::vector<ts::WmsCatalogueEntry>{});
    QVERIFY(list.size() >= 3);
    for (const ts::WmsCatalogueEntry& entry : list) {
      QVERIFY(!entry.title.isEmpty());
      QCOMPARE(entry.url.scheme(), QStringLiteral("https"));
      QVERIFY(!entry.description.isEmpty());
      QVERIFY(!entry.attribution.isEmpty());
      QVERIFY(entry.termsUrl.isValid());
    }
    // Entries without a title or a web address are left out.
    const std::optional<std::vector<ts::WmsCatalogueEntry>> partial =
        ts::parseWmsCatalogue(
            "{\"format\": \"terrasoar-wms-catalogue\", \"version\": 1, "
            "\"services\": [ "
            "{\"title\": \"ok\", \"url\": \"http://a/wms\"}, "
            "{\"title\": \"\", \"url\": \"http://b/wms\"}, "
            "{\"title\": \"file\", \"url\": \"file:///etc/passwd\"}]}",
            &error);
    QCOMPARE(partial.value_or(std::vector<ts::WmsCatalogueEntry>{}).size(),
             std::size_t{1});
    QVERIFY(!ts::parseWmsCatalogue("[]", &error));
    QVERIFY(!ts::parseWmsCatalogue("{\"format\": \"x\"}", &error));
    QVERIFY(!ts::parseWmsCatalogue("{\"format\": \"terrasoar-wms-catalogue\", "
                                   "\"version\": 99, \"services\": []}",
                                   &error));
    QVERIFY(error.contains(QStringLiteral("newer")));
  }

  // --- The provider against the mock server ---------------------------------

  void mockServerImagesAgreeAcrossCrs()
  {
    // The mock's picture is the same in every CRS (the reference for the
    // tests below and for the golden images).
    QUrlQuery geographic;
    geographic.addQueryItem(QStringLiteral("VERSION"), QStringLiteral("1.3.0"));
    geographic.addQueryItem(QStringLiteral("CRS"), QStringLiteral("CRS:84"));
    geographic.addQueryItem(QStringLiteral("BBOX"),
                            QStringLiteral("0,0,60,60"));
    geographic.addQueryItem(QStringLiteral("WIDTH"), QStringLiteral("120"));
    geographic.addQueryItem(QStringLiteral("HEIGHT"), QStringLiteral("120"));
    geographic.addQueryItem(QStringLiteral("TRANSPARENT"),
                            QStringLiteral("TRUE"));
    QUrlQuery latFirst = geographic;
    latFirst.removeAllQueryItems(QStringLiteral("CRS"));
    latFirst.addQueryItem(QStringLiteral("CRS"), QStringLiteral("EPSG:4326"));
    const QImage a = ts::test::mockWmsImage(geographic);
    const QImage b = ts::test::mockWmsImage(latFirst);
    QVERIFY(!a.isNull());
    QCOMPARE(a, b); // a square box reads the same both ways
    // The disc at 30° N 30° E is red.
    QCOMPARE(qRed(a.pixel(60, 60)), 220);
    QCOMPARE(qAlpha(a.pixel(5, 100)), 0);
  }

  void providerLoadsAndCaches()
  {
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(testNetwork());
    QTemporaryDir cacheDir;
    ts::WmsProviderSettings settings;
    settings.cacheDirectory = cacheDir.path();
    settings.blocks = false; // single tiles (blocks: providerFetchesBlocks)
    const ts::TileKey key{3, 9, 2};
    {
      ts::WmsImageryProvider provider(mockSource(server), network, settings);
      QCOMPARE(provider.tileSizePx(), 256);
      QCOMPARE(provider.preferredLoaderThreads(), 6);
      QCOMPARE(provider.imageProjection(), ts::TileImageProjection::Geographic);
      QCOMPARE(provider.name(), QStringLiteral("Test pattern"));
      const ts::ImageLoadResult result =
          provider.loadTileImage(key, notCancelled);
      QCOMPARE(result.outcome, ts::ImageLoadResult::Outcome::Image);
      QCOMPARE(result.image.size(), QSize(256, 256));
      // The image is what the server drew for that tile.
      QUrlQuery expected(ts::getMapUrl(provider.source(), key));
      QCOMPARE(result.image.convertToFormat(QImage::Format_ARGB32),
               ts::test::mockWmsImage(expected));
      QCOMPARE(ts::test::mockGetMapCount(server), 1);
      QCOMPARE(provider.status().state, ts::ProviderStatus::State::Ok);
      // Again: from the disk cache, no request.
      QCOMPARE(provider.loadTileImage(key, notCancelled).outcome,
               ts::ImageLoadResult::Outcome::Image);
      QCOMPARE(ts::test::mockGetMapCount(server), 1);
      QCOMPARE(provider.statistics().cacheHits, 1);
      QVERIFY(provider.diskCache() != nullptr);
      QCOMPARE(provider.diskCache()->count(), 1);
    }
    // Another run of the program: still cached.
    ts::WmsImageryProvider again(mockSource(server), network, settings);
    QCOMPARE(again.loadTileImage(key, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Image);
    QCOMPARE(ts::test::mockGetMapCount(server), 1);
    // Outside the source's bounds: no data, no request.
    ts::WmsSource bounded = mockSource(server);
    bounded.bounds = ts::GeoRect{0.0, 0.0, 10.0, 10.0};
    ts::WmsImageryProvider small(bounded, network, settings);
    QCOMPARE(small.loadTileImage(ts::TileKey{3, 2, 2}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::NoData);
    QCOMPARE(ts::test::mockGetMapCount(server), 1);
  }

  void providerFetchesBlocks()
  {
    // A geographic source fetches a missing tile with its three siblings,
    // one GetMap at twice the size for their parent's area, and keeps all
    // four: each the image the server draws for that tile on its own.
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(testNetwork());
    QTemporaryDir cacheDir;
    ts::WmsProviderSettings settings;
    settings.cacheDirectory = cacheDir.path();
    ts::WmsImageryProvider provider(mockSource(server), network, settings);
    const ts::TileKey parent{2, 4, 1};
    for (int32_t i = 0; i < 4; ++i) {
      const ts::TileKey key = parent.child(i);
      const ts::ImageLoadResult result =
          provider.loadTileImage(key, notCancelled);
      QCOMPARE(result.outcome, ts::ImageLoadResult::Outcome::Image);
      QCOMPARE(result.image.convertToFormat(QImage::Format_ARGB32),
               ts::test::mockWmsImage(
                   QUrlQuery(ts::getMapUrl(provider.source(), key))));
    }
    QCOMPARE(ts::test::mockGetMapCount(server), 1);
    const QUrlQuery sent(server.requests().back().url);
    QCOMPARE(sent.queryItemValue(QStringLiteral("WIDTH")),
             QStringLiteral("512"));
    ts::WmsSource doubled = provider.source();
    doubled.tileSizePx = 512;
    QCOMPARE(sent.queryItemValue(QStringLiteral("BBOX")),
             QUrlQuery(ts::getMapUrl(doubled, parent))
                 .queryItemValue(QStringLiteral("BBOX")));
    QCOMPARE(provider.diskCache()->count(), 4);
    QCOMPARE(provider.statistics().blockRequests, 1);
    QCOMPARE(provider.statistics().cacheHits, 3);

    // The four wanted at once on four threads: still one request.
    server.resetLog();
    behaviour->delayMs = 200;
    const ts::TileKey other{2, 6, 1};
    std::vector<std::thread> threads;
    threads.reserve(4);
    std::atomic<int32_t> images{0};
    for (int32_t i = 0; i < 4; ++i) {
      threads.emplace_back([&provider, &images, other, i]() {
        const std::atomic<bool> go{false};
        if (provider.loadTileImage(other.child(i), go).outcome ==
            ts::ImageLoadResult::Outcome::Image) {
          ++images;
        }
      });
    }
    for (std::thread& thread : threads) {
      thread.join();
    }
    QCOMPARE(images.load(), 4);
    QCOMPARE(ts::test::mockGetMapCount(server), 1);
    behaviour->delayMs = 0;

    // A server that won't draw the larger image: single tiles from then on.
    server.resetLog();
    behaviour->maximumImagePx = 256;
    const ts::TileKey refused{3, 2, 2};
    QCOMPARE(provider.loadTileImage(refused, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Image);
    QCOMPARE(ts::test::mockGetMapCount(server), 2); // the block, then single
    QCOMPARE(provider.status().state, ts::ProviderStatus::State::Ok);
    QCOMPARE(provider.loadTileImage(ts::TileKey{3, 6, 2}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Image);
    QCOMPARE(ts::test::mockGetMapCount(server), 3);
    QCOMPARE(QUrlQuery(server.requests().back().url)
                 .queryItemValue(QStringLiteral("WIDTH")),
             QStringLiteral("256"));

    // Web Mercator images aren't cut: single tiles.
    MockHttpServer mercatorServer(ts::test::mockWmsHandler(
        std::make_shared<MockWmsBehaviour>(), QStringLiteral("EPSG:3857")));
    ts::WmsSource mercator = mockSource(mercatorServer);
    mercator.crs = QStringLiteral("EPSG:3857");
    ts::WmsImageryProvider flat(mercator, network, settings);
    QCOMPARE(flat.loadTileImage(ts::TileKey{3, 9, 2}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Image);
    QCOMPARE(QUrlQuery(mercatorServer.requests().back().url)
                 .queryItemValue(QStringLiteral("WIDTH")),
             QStringLiteral("256"));
    QCOMPARE(flat.statistics().blockRequests, 0);
  }

  void providerHonoursCacheHeaders()
  {
    // max-age 60 with an ETag; a fake clock moves on two minutes: the tile
    // is revalidated with If-None-Match and refreshed by the 304.
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    behaviour->maxAgeS = 60;
    behaviour->etag = true;
    MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(testNetwork());
    QTemporaryDir cacheDir;
    std::shared_ptr<std::atomic<int64_t>> clock =
        std::make_shared<std::atomic<int64_t>>(1714564800);
    ts::WmsProviderSettings settings;
    settings.cacheDirectory = cacheDir.path();
    settings.clock = [clock]() { return clock->load(); };
    // Single tiles: pieces of a block have no validators of their own.
    settings.blocks = false;
    ts::WmsImageryProvider provider(mockSource(server), network, settings);
    const ts::TileKey key{2, 5, 1};
    QVERIFY(provider.loadTileImage(key, notCancelled).outcome ==
            ts::ImageLoadResult::Outcome::Image);
    clock->fetch_add(30);
    QVERIFY(!provider.loadTileImage(key, notCancelled).image.isNull());
    QCOMPARE(ts::test::mockGetMapCount(server), 1); // still fresh
    clock->fetch_add(90);
    QVERIFY(!provider.loadTileImage(key, notCancelled).image.isNull());
    QCOMPARE(ts::test::mockGetMapCount(server), 2);
    QVERIFY(!server.requests().back().header("if-none-match").isEmpty());
    QCOMPARE(provider.statistics().revalidated, 1);
    clock->fetch_add(30); // fresh again for 60 s after the 304
    QVERIFY(!provider.loadTileImage(key, notCancelled).image.isNull());
    QCOMPARE(ts::test::mockGetMapCount(server), 2);

    // no-store: never kept.
    behaviour->noStore = true;
    const ts::TileKey other{2, 6, 1};
    QVERIFY(!provider.loadTileImage(other, notCancelled).image.isNull());
    QVERIFY(!provider.loadTileImage(other, notCancelled).image.isNull());
    QCOMPARE(ts::test::mockGetMapCount(server), 4);
  }

  void providerOffline()
  {
    // The server goes away: saved tiles are shown (stale or not), others
    // fail; after three failures in a row the server is left alone.
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    behaviour->maxAgeS = 0; // everything stale at once
    std::unique_ptr<MockHttpServer> server =
        std::make_unique<MockHttpServer>(ts::test::mockWmsHandler(behaviour));
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(testNetwork());
    QTemporaryDir cacheDir;
    ts::WmsProviderSettings settings;
    settings.cacheDirectory = cacheDir.path();
    ts::WmsImageryProvider provider(mockSource(*server), network, settings);
    std::atomic<int32_t> statusChanges{0};
    provider.setStatusCallback([&statusChanges]() { ++statusChanges; });
    const ts::TileKey saved{3, 1, 1};
    QVERIFY(!provider.loadTileImage(saved, notCancelled).image.isNull());
    server.reset();

    const ts::ImageLoadResult stale =
        provider.loadTileImage(saved, notCancelled);
    QCOMPARE(stale.outcome, ts::ImageLoadResult::Outcome::Image);
    QCOMPARE(provider.status().state, ts::ProviderStatus::State::Offline);
    QVERIFY(provider.status().message.contains(QStringLiteral("127.0.0.1")));
    QCOMPARE(statusChanges.load(), 1);
    QCOMPARE(provider.statistics().servedStale, 1);
    QCOMPARE(provider.loadTileImage(ts::TileKey{3, 2, 1}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Failed);
    QCOMPARE(provider.loadTileImage(ts::TileKey{3, 3, 1}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Failed);
    // Left alone now: no request, saved tiles still shown.
    const int32_t attempts = network->attemptsSent();
    QCOMPARE(provider.loadTileImage(ts::TileKey{3, 4, 1}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Failed);
    QCOMPARE(provider.loadTileImage(saved, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Image);
    QCOMPARE(network->attemptsSent(), attempts);
    QVERIFY(provider.statistics().skippedOffline >= 2);
    QCOMPARE(statusChanges.load(), 1); // one change, however many failures
  }

  void providerServerErrors_data()
  {
    QTest::addColumn<int32_t>("mode");
    QTest::addColumn<QString>("message");
    QTest::newRow("service exception")
        << 0 << QStringLiteral("Layer 'x' is not defined");
    QTest::newRow("HTML instead of an image")
        << 1 << QStringLiteral("text/html");
    QTest::newRow("HTTP 500") << 2 << QStringLiteral("500");
    QTest::newRow("oversized") << 3 << QStringLiteral("too large");
  }

  void providerQuietWhereCoarserShown()
  {
    // A server failing past some zoom level: an error for a tile whose
    // coarser tile came (drawn enlarged in its place) changes no status;
    // one with nothing coarser to show still says Error.
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    ts::WmsProviderSettings single;
    single.blocks = false;
    ts::WmsImageryProvider provider(
        mockSource(server), std::make_shared<ts::NetworkClient>(testNetwork()),
        single);
    QCOMPARE(provider.loadTileImage(ts::TileKey{1, 0, 0}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Image);
    behaviour->failStatus = 500;
    // Under it (its level-1 ancestor came): quiet.
    QCOMPARE(provider.loadTileImage(ts::TileKey{5, 3, 4}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Failed);
    QCOMPARE(provider.status().state, ts::ProviderStatus::State::Ok);
    QCOMPARE(provider.statistics().coveredFailures, 1);
    // Elsewhere, nothing coarser: an Error, as before.
    QCOMPARE(
        provider.loadTileImage(ts::TileKey{5, 40, 10}, notCancelled).outcome,
        ts::ImageLoadResult::Outcome::Failed);
    QCOMPARE(provider.status().state, ts::ProviderStatus::State::Error);
    QVERIFY(provider.status().message.contains(QStringLiteral("500")));
    QCOMPARE(provider.statistics().coveredFailures, 1);
  }

  void providerServerErrors()
  {
    QFETCH(int32_t, mode);
    QFETCH(QString, message);
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    behaviour->serviceException = mode == 0;
    behaviour->html = mode == 1;
    behaviour->failStatus = mode == 2 ? 500 : 0;
    behaviour->oversized = mode == 3;
    MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    ts::NetworkSettings networkSettings = testNetwork();
    networkSettings.maximumResponseBytes = qint64{1024} * 1024;
    ts::WmsImageryProvider provider(
        mockSource(server),
        std::make_shared<ts::NetworkClient>(networkSettings));
    const ts::ImageLoadResult result =
        provider.loadTileImage(ts::TileKey{1, 1, 0}, notCancelled);
    QCOMPARE(result.outcome, ts::ImageLoadResult::Outcome::Failed);
    QVERIFY(result.image.isNull());
    QCOMPARE(provider.status().state, ts::ProviderStatus::State::Error);
    QVERIFY2(provider.status().message.contains(message),
             qPrintable(provider.status().message));
    // The server recovers: so does the status.
    behaviour->serviceException = false;
    behaviour->html = false;
    behaviour->failStatus = 0;
    behaviour->oversized = false;
    QCOMPARE(provider.loadTileImage(ts::TileKey{1, 1, 0}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::Image);
    QCOMPARE(provider.status().state, ts::ProviderStatus::State::Ok);
  }

  void projectedCrs()
  {
    // Geographic and Web Mercator are still asked for first; else an EPSG
    // system PROJ knows, such as the British National Grid.
    QVERIFY(ts::isReprojectedWmsCrs(QStringLiteral("EPSG:27700")));
    QVERIFY(ts::isReprojectedWmsCrs(QStringLiteral("epsg:27700")));
    QVERIFY(!ts::isReprojectedWmsCrs(QStringLiteral("EPSG:4326")));
    QVERIFY(!ts::isReprojectedWmsCrs(QStringLiteral("EPSG:3857")));
    QVERIFY(!ts::isReprojectedWmsCrs(QStringLiteral("EPSG:999999")));
    QVERIFY(!ts::isReprojectedWmsCrs(QStringLiteral("AUTO:42001")));
    QCOMPARE(ts::chooseCrs(
                 {QStringLiteral("EPSG:27700"), QStringLiteral("EPSG:4326")},
                 QStringLiteral("1.3.0")),
             QStringLiteral("EPSG:4326"));
    QCOMPARE(ts::chooseCrs(
                 {QStringLiteral("EPSG:27700"), QStringLiteral("EPSG:3857")},
                 QStringLiteral("1.3.0")),
             QStringLiteral("EPSG:3857"));
    QCOMPARE(
        ts::chooseCrs({QStringLiteral("epsg:27700")}, QStringLiteral("1.1.1")),
        QStringLiteral("EPSG:27700"));

    // A server offering only the British National Grid: its layer is
    // drawn there, only where the grid is meant to be used.
    QString error;
    const std::optional<ts::WmsCapabilities> capabilities =
        ts::parseWmsCapabilities(
            ts::test::mockWmsCapabilities(QStringLiteral("1.3.0"),
                                          QUrl(QStringLiteral("http://x/wms")),
                                          QStringLiteral("EPSG:27700")),
            &error);
    if (!capabilities) {
      QFAIL(qPrintable(error));
    }
    const std::optional<ts::WmsSource> fromServer =
        ts::wmsSourceFor(*capabilities, {QStringLiteral("pattern")},
                         {QString()}, QString(), &error);
    if (!fromServer || !fromServer->bounds) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(fromServer->crs, QStringLiteral("EPSG:27700"));
    QVERIFY(fromServer->bounds->westDeg > -10.0 &&
            fromServer->bounds->eastDeg < 3.0 &&
            fromServer->bounds->southDeg > 49.0);
    const std::optional<ts::WmsSource> back =
        ts::WmsSource::fromJson(fromServer->toJson(), &error);
    QVERIFY2(back && back->crs == QStringLiteral("EPSG:27700"),
             qPrintable(error));

    // The tile with Big Ben in it (E 530269.9, N 179640.7): asked for
    // around it, easting first in both versions, square pixels.
    ts::WmsSource source = *fromServer;
    source.url = QUrl(QStringLiteral("http://example.com/wms"));
    const ts::TileKey key =
        ts::TileKey::containing(10, ts::Geodetic{51.5007, -0.1246, 0.0});
    const std::optional<ts::WmsProjectedRequest> request =
        ts::wmsProjectedRequest(source, key);
    if (!request) {
      QFAIL("no request");
    }
    const ts::GeoRect& extent = request->extent;
    QVERIFY(extent.westDeg < 530269.9 && extent.eastDeg > 530269.9);
    QVERIFY(extent.southDeg < 179640.7 && extent.northDeg > 179640.7);
    QCOMPARE(std::max(request->widthPx, request->heightPx), 256);
    const double across = (extent.eastDeg - extent.westDeg) / request->widthPx;
    const double down = (extent.northDeg - extent.southDeg) / request->heightPx;
    QVERIFY(std::abs(across - down) < 1e-9 * across);
    for (const char* version : {"1.3.0", "1.1.1"}) {
      source.version = QString::fromLatin1(version);
      const QUrlQuery query(ts::getMapUrl(source, key));
      QCOMPARE(query.queryItemValue(source.version == QLatin1String("1.3.0")
                                        ? QStringLiteral("CRS")
                                        : QStringLiteral("SRS")),
               QStringLiteral("EPSG:27700"));
      const QStringList bbox =
          query.queryItemValue(QStringLiteral("BBOX")).split(QLatin1Char(','));
      QCOMPARE(bbox.size(), 4);
      QCOMPARE(bbox.at(0).toDouble(), extent.westDeg);
      QCOMPARE(bbox.at(1).toDouble(), extent.southDeg);
      QCOMPARE(bbox.at(3).toDouble(), extent.northDeg);
      QCOMPARE(query.queryItemValue(QStringLiteral("WIDTH")).toInt(),
               request->widthPx);
      QCOMPARE(query.queryItemValue(QStringLiteral("HEIGHT")).toInt(),
               request->heightPx);
    }
    // Outside the grid's area: nothing asked.
    QVERIFY(ts::getMapUrl(source, ts::TileKey::containing(
                                      10, ts::Geodetic{0.0, 100.0, 0.0}))
                .isEmpty());
    // GetFeatureInfo: Big Ben's pixel in that image.
    source.version = QStringLiteral("1.3.0");
    source.featureInfoUrl = source.url;
    source.infoFormat = QStringLiteral("text/plain");
    const QUrlQuery info(ts::getFeatureInfoUrl(source, key, -0.1246, 51.5007));
    const int32_t i = info.queryItemValue(QStringLiteral("I")).toInt();
    const int32_t j = info.queryItemValue(QStringLiteral("J")).toInt();
    const ts::ProjectedImagePlacement& placement = request->placement;
    QVERIFY(std::abs(placement.left + (i + 0.5) * across - 530269.9) < across);
    QVERIFY(std::abs(placement.top - (j + 0.5) * across - 179640.7) < across);

    // A CRS with northing first (LAEA Europe): so in 1.3.0's BBOX, not in
    // 1.1.1's.
    ts::WmsSource laea = source;
    laea.crs = QStringLiteral("EPSG:3035");
    laea.bounds.reset();
    const ts::TileKey europe =
        ts::TileKey::containing(6, ts::Geodetic{50.0, 10.0, 0.0});
    const QStringList v13 = QUrlQuery(ts::getMapUrl(laea, europe))
                                .queryItemValue(QStringLiteral("BBOX"))
                                .split(QLatin1Char(','));
    laea.version = QStringLiteral("1.1.1");
    const QStringList v11 = QUrlQuery(ts::getMapUrl(laea, europe))
                                .queryItemValue(QStringLiteral("BBOX"))
                                .split(QLatin1Char(','));
    QCOMPARE(v13.size(), 4);
    QCOMPARE(v11.size(), 4);
    QCOMPARE(v13.at(0), v11.at(1));
    QCOMPARE(v13.at(1), v11.at(0));
  }

  void providerBritishNationalGrid()
  {
    // A server drawing only in the British National Grid: each tile one
    // request around it (no blocks), reprojected into the tile as loaded,
    // the same picture as the geographic one.
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    MockHttpServer server(
        ts::test::mockWmsHandler(behaviour, QStringLiteral("EPSG:27700")));
    ts::WmsImageryProvider provider(
        mockSource(server, QStringLiteral("EPSG:27700")),
        std::make_shared<ts::NetworkClient>(testNetwork()));
    QCOMPARE(provider.imageProjection(), ts::TileImageProjection::Geographic);
    // Scotland, with the edge of the red disc about 0° E, 60° N.
    const ts::TileKey key =
        ts::TileKey::containing(5, ts::Geodetic{57.0, -1.0, 0.0});
    const ts::ImageLoadResult result =
        provider.loadTileImage(key, notCancelled);
    QCOMPARE(result.outcome, ts::ImageLoadResult::Outcome::Image);
    QCOMPARE(server.requestCount(), 1);
    QCOMPARE(QUrlQuery(server.requests().back().url)
                 .queryItemValue(QStringLiteral("CRS")),
             QStringLiteral("EPSG:27700"));
    const QImage image = result.image.convertToFormat(QImage::Format_ARGB32);
    QCOMPARE(image.size(), QSize(256, 256));
    const ts::GeoRect rect = key.bounds();
    int32_t red = 0;
    int32_t wrong = 0;
    for (int32_t row = 0; row < 256; ++row) {
      const double lat = rect.northDeg - (row + 0.5) * rect.heightDeg() / 256;
      for (int32_t column = 0; column < 256; ++column) {
        const double lon =
            rect.westDeg + (column + 0.5) * rect.widthDeg() / 256;
        const QRgb expected = ts::test::mockWmsColour(lon, lat, true);
        const QRgb got = image.pixel(column, row);
        red +=
            qAlpha(got) > 128 && qRed(got) > 150 && qGreen(got) < 100 ? 1 : 0;
        wrong += std::abs(qAlpha(got) - qAlpha(expected)) > 64 ? 1 : 0;
      }
    }
    QVERIFY2(red > 1000, qPrintable(QString::number(red)));
    // Only along the disc's edge, blended between its pixels.
    QVERIFY2(wrong < 256 * 256 / 50, qPrintable(QString::number(wrong)));
  }

  void providerWebMercator()
  {
    // A Mercator-only server: requests in EPSG:3857, images delivered as
    // they are (the renderer reprojects them), nothing beyond 85°.
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    MockHttpServer server(
        ts::test::mockWmsHandler(behaviour, QStringLiteral("EPSG:3857")));
    ts::WmsImageryProvider provider(
        mockSource(server, QStringLiteral("EPSG:3857")),
        std::make_shared<ts::NetworkClient>(testNetwork()));
    QCOMPARE(provider.imageProjection(), ts::TileImageProjection::WebMercator);
    const ts::ImageLoadResult result =
        provider.loadTileImage(ts::TileKey{2, 4, 1}, notCancelled);
    QCOMPARE(result.outcome, ts::ImageLoadResult::Outcome::Image);
    const QUrlQuery sent(server.requests().back().url);
    QCOMPARE(sent.queryItemValue(QStringLiteral("CRS")),
             QStringLiteral("EPSG:3857"));
    QVERIFY(sent.queryItemValue(QStringLiteral("BBOX"))
                .startsWith(QStringLiteral("0,")));
    QCOMPARE(provider.loadTileImage(ts::TileKey{6, 3, 0}, notCancelled).outcome,
             ts::ImageLoadResult::Outcome::NoData);
  }

  void loaderCancelsTilesLeavingTheView()
  {
    // A slow server; six tiles wanted, then none: every request is
    // cancelled (its connection dropped) and nothing is delivered.
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    behaviour->delayMs = 3000;
    MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    ts::WmsProviderSettings single;
    single.blocks = false; // six requests, not three blocks
    std::shared_ptr<ts::WmsImageryProvider> provider =
        std::make_shared<ts::WmsImageryProvider>(
            mockSource(server),
            std::make_shared<ts::NetworkClient>(testNetwork()), single);
    ts::TileLoaderSettings loaderSettings;
    loaderSettings.buildMeshes = false;
    ts::TileLoader loader(provider, loaderSettings);
    QCOMPARE(loader.threadCount(), 6);
    std::vector<ts::TileLoadRequest> wanted;
    wanted.reserve(6);
    for (int32_t x = 0; x < 6; ++x) {
      wanted.push_back(ts::TileLoadRequest{ts::TileKey{3, x, 1}, 0.0});
    }
    loader.setRequests(wanted);
    QVERIFY(
        QTest::qWaitFor([&]() { return server.requestCount() == 6; }, 5000));
    loader.setRequests({});
    QVERIFY(
        QTest::qWaitFor([&]() { return loader.cancelledCount() == 6; }, 3000));
    QVERIFY(
        QTest::qWaitFor([&]() { return server.abandonedCount() == 6; }, 3000));
    QCOMPARE(loader.loadedCount(), 0);
    QVERIFY(loader.takeLoaded(100).empty());
    QCOMPARE(loader.outstanding(), 0);
  }

  void loaderGoesIdleWhenTheServerFails()
  {
    // Failures aren't delivered and aren't asked for again at once, so
    // nothing stays outstanding and the view can go idle.
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    behaviour->failStatus = 503;
    MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    std::shared_ptr<ts::WmsImageryProvider> provider =
        std::make_shared<ts::WmsImageryProvider>(
            mockSource(server),
            std::make_shared<ts::NetworkClient>(testNetwork()));
    ts::TileLoaderSettings loaderSettings;
    loaderSettings.buildMeshes = false;
    loaderSettings.failureRetryDelay = std::chrono::milliseconds(300);
    ts::TileLoader loader(provider, loaderSettings);
    const std::vector<ts::TileLoadRequest> wanted = {
        ts::TileLoadRequest{ts::TileKey{2, 1, 1}, 0.0},
        ts::TileLoadRequest{ts::TileKey{2, 2, 1}, 0.0}};
    loader.setRequests(wanted);
    QVERIFY(QTest::qWaitFor([&]() { return loader.failedCount() == 2; }, 5000));
    QCOMPARE(loader.outstanding(), 0);
    QVERIFY(loader.takeLoaded(10).empty());
    const int32_t sent = ts::test::mockGetMapCount(server);
    loader.setRequests(wanted); // too soon: not asked again
    QTest::qWait(100);
    QCOMPARE(ts::test::mockGetMapCount(server), sent);
    // The server recovers; after the delay the tiles come.
    behaviour->failStatus = 0;
    QTest::qWait(300);
    loader.setRequests(wanted);
    QVERIFY(QTest::qWaitFor([&]() { return loader.loadedCount() == 2; }, 5000));
    QCOMPARE(loader.takeLoaded(10).size(), std::size_t{2});
  }

  void registryMakesWmsProviders()
  {
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    ts::ProviderRegistry registry;
    ts::WmsProviderSettings settings;
    registry.setWmsNetwork(std::make_shared<ts::NetworkClient>(testNetwork()),
                           settings);
    ts::WmsSource source = mockSource(server);
    source.attribution = QStringLiteral("Mock Agency");
    QString error;
    const std::shared_ptr<ts::ImageryProvider> provider =
        registry.imagery(source.toJson(), &error);
    QVERIFY2(provider != nullptr, qPrintable(error));
    QCOMPARE(provider->id(), source.id());
    // Shared like any other source.
    QCOMPARE(registry.imagery(source.toJson(), &error), provider);
    QCOMPARE(registry.attribution(source.toJson()),
             QStringLiteral("Mock Agency"));
    QVERIFY(!provider->loadImage(ts::TileKey{1, 0, 0}, notCancelled).isNull());
    QJsonObject broken = source.toJson();
    broken.insert(QStringLiteral("crs"), QStringLiteral("EPSG:999999"));
    QVERIFY(registry.imagery(broken, &error) == nullptr);
    QVERIFY(!error.isEmpty());
  }

  void concurrentLoads()
  {
    // One provider, many loader threads, the disk cache shared (TSan in CI).
    std::shared_ptr<MockWmsBehaviour> behaviour =
        std::make_shared<MockWmsBehaviour>();
    MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    QTemporaryDir cacheDir;
    ts::WmsProviderSettings settings;
    settings.cacheDirectory = cacheDir.path();
    ts::WmsImageryProvider provider(
        mockSource(server), std::make_shared<ts::NetworkClient>(testNetwork()),
        settings);
    const int32_t failures = ts::test::runConcurrently(
        ts::test::concurrentThreadCount, [&provider](int32_t thread) {
          bool ok = true;
          for (int32_t i = 0; i < 6; ++i) {
            const std::atomic<bool> go{false};
            ok = ok &&
                 !provider.loadImage(ts::TileKey{4, (thread + i) % 8, 3}, go)
                      .isNull();
          }
          return ok;
        });
    QCOMPARE(failures, 0);
    // 8 tiles wanted, each fetched with its sibling (the blocks of level
    // 4, x 0–7, y 3 are 2 × 2, with y 2 too).
    QVERIFY(provider.diskCache()->count() <= 16);
  }

  void benchmarkParseCapabilities()
  {
    const QByteArray document = fixture(QStringLiteral("gibs-4326-130.xml"));
    QBENCHMARK
    {
      QString error;
      QVERIFY(ts::parseWmsCapabilities(document, &error).has_value());
    }
  }
};

QTEST_GUILESS_MAIN(TestWms)
#include "tst_wms.moc"
