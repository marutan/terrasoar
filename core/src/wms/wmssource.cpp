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

#include "ts/wms/wmssource.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include <QCoreApplication>
#include <QJsonArray>
#include <QLocale>
#include <QUrlQuery>

#include "ts/geo/wgs84.h"
#include "ts/maths/angles.h"
#include "ts/projection/cylindricalprojection.h"
#include "ts/wms/wmscapabilities.h"
#include "ts/wmts/projectedtile.h"
#include "ts/wmts/wmtscrs.h"

namespace ts
{

namespace
{

/** WMS parameters a base URL may carry that requests set themselves. */
const std::array<const char*, 14> wmsParameters = {
    "service", "request",     "version",    "layers", "styles",
    "crs",     "srs",         "bbox",       "width",  "height",
    "format",  "transparent", "exceptions", "bgcolor"};

bool isWmsParameter(const QString& key)
{
  return std::any_of(
      wmsParameters.begin(), wmsParameters.end(), [&key](const char* name) {
        return key.compare(QLatin1String(name), Qt::CaseInsensitive) == 0;
      });
}

/** The query items of @p url that aren't WMS parameters. */
QUrlQuery foreignItems(const QUrl& url)
{
  const QUrlQuery original(url);
  QUrlQuery kept;
  const QList<QPair<QString, QString>> items =
      original.queryItems(QUrl::FullyDecoded);
  for (const QPair<QString, QString>& item : items) {
    if (!isWmsParameter(item.first)) {
      kept.addQueryItem(item.first, item.second);
    }
  }
  return kept;
}

QString shortest(double value)
{
  return QString::number(value, 'g', QLocale::FloatingPointShortest);
}

bool sameCode(const QString& a, const char* b)
{
  return a.compare(QLatin1String(b), Qt::CaseInsensitive) == 0;
}

bool isVersion13(const QString& version)
{
  return version.startsWith(QLatin1String("1.3"));
}

const WebMercatorProjection& webMercator()
{
  static const WebMercatorProjection projection;
  return projection;
}

std::optional<WmsSource> fail(QString* errorString, const QString& message)
{
  if (errorString) {
    *errorString = message;
  }
  return std::nullopt;
}

} // namespace

// --- WmsSource
// ----------------------------------------------------------------

QString WmsSource::id() const
{
  QString id = QStringLiteral("wms:%1|%2|%3|%4|%5|%6|%7|%8")
                   .arg(url.toString(QUrl::FullyEncoded), version,
                        layers.join(QLatin1Char(',')),
                        styles.join(QLatin1Char(',')), format, crs,
                        transparent ? QStringLiteral("t") : QStringLiteral("o"))
                   .arg(tileSizePx);
  // Only with dimensions, so the ids (and disk caches) of sources without
  // stay as they were.
  for (const std::pair<QString, QString>& dimension : dimensions) {
    id += QLatin1Char('|') + dimension.first + QLatin1Char('=') +
          dimension.second;
  }
  return id;
}

TileImageProjection WmsSource::imageProjection() const
{
  // Another CRS is reprojected into geographic tiles as they are loaded.
  return isWebMercatorCrs(crs) ? TileImageProjection::WebMercator
                               : TileImageProjection::Geographic;
}

QJsonObject WmsSource::toJson() const
{
  QJsonObject json;
  json.insert(QStringLiteral("kind"), QStringLiteral("wms"));
  json.insert(QStringLiteral("url"), url.toString(QUrl::FullyEncoded));
  json.insert(QStringLiteral("version"), version);
  json.insert(QStringLiteral("layers"), QJsonArray::fromStringList(layers));
  json.insert(QStringLiteral("styles"), QJsonArray::fromStringList(styles));
  json.insert(QStringLiteral("format"), format);
  json.insert(QStringLiteral("transparent"), transparent);
  json.insert(QStringLiteral("crs"), crs);
  json.insert(QStringLiteral("tileSize"), tileSizePx);
  json.insert(QStringLiteral("maximumLevel"), maximumLevel);
  if (bounds) {
    json.insert(QStringLiteral("bounds"),
                QJsonArray{bounds->westDeg, bounds->southDeg, bounds->eastDeg,
                           bounds->northDeg});
  }
  if (!title.isEmpty()) {
    json.insert(QStringLiteral("title"), title);
  }
  if (!attribution.isEmpty()) {
    json.insert(QStringLiteral("attribution"), attribution);
  }
  if (!dimensions.empty()) {
    QJsonArray dimensionArray;
    for (const std::pair<QString, QString>& dimension : dimensions) {
      dimensionArray.append(QJsonArray{dimension.first, dimension.second});
    }
    json.insert(QStringLiteral("dimensions"), dimensionArray);
  }
  if (!featureInfoUrl.isEmpty() && !infoFormat.isEmpty()) {
    json.insert(QStringLiteral("featureInfo"),
                QJsonObject{{QStringLiteral("url"),
                             featureInfoUrl.toString(QUrl::FullyEncoded)},
                            {QStringLiteral("format"), infoFormat}});
  }
  return json;
}

std::optional<WmsSource> WmsSource::fromJson(const QJsonObject& json,
                                             QString* errorString)
{
  WmsSource source;
  source.url = QUrl(json.value(QStringLiteral("url")).toString());
  if (!source.url.isValid() ||
      (source.url.scheme() != QLatin1String("http") &&
       source.url.scheme() != QLatin1String("https"))) {
    return fail(errorString,
                QCoreApplication::translate(
                    "ts::WmsSource",
                    "The WMS layer has no valid http or https address."));
  }
  source.version =
      json.value(QStringLiteral("version")).toString(source.version);
  const QJsonArray layers = json.value(QStringLiteral("layers")).toArray();
  const QJsonArray styles = json.value(QStringLiteral("styles")).toArray();
  // NOLINTNEXTLINE(modernize-loop-convert)
  for (int32_t i = 0; i < layers.size(); ++i) {
    const QString name = layers.at(i).toString();
    if (!name.isEmpty()) {
      source.layers.append(name);
      source.styles.append(styles.at(i).toString());
    }
  }
  if (source.layers.isEmpty()) {
    return fail(errorString,
                QCoreApplication::translate("ts::WmsSource",
                                            "The WMS layer names no layers."));
  }
  source.format = json.value(QStringLiteral("format")).toString(source.format);
  source.transparent = json.value(QStringLiteral("transparent"))
                           .toBool(isTransparentFormat(source.format));
  source.crs = json.value(QStringLiteral("crs")).toString(source.crs);
  if (!isGeographicCrs(source.crs) && !isWebMercatorCrs(source.crs) &&
      !isReprojectedWmsCrs(source.crs)) {
    return fail(errorString,
                QCoreApplication::translate(
                    "ts::WmsSource",
                    "The WMS layer asks for %1, which Terra Soar can't "
                    "draw.")
                    .arg(source.crs));
  }
  source.tileSizePx = std::clamp(
      json.value(QStringLiteral("tileSize")).toInt(source.tileSizePx), 16,
      4096);
  source.maximumLevel = std::clamp(
      json.value(QStringLiteral("maximumLevel")).toInt(source.maximumLevel), 0,
      TileKey::maximumLevel);
  const QJsonArray bounds = json.value(QStringLiteral("bounds")).toArray();
  if (bounds.size() == 4) {
    const GeoRect rect{bounds.at(0).toDouble(), bounds.at(1).toDouble(),
                       bounds.at(2).toDouble(), bounds.at(3).toDouble()};
    if (rect.westDeg <= rect.eastDeg && rect.southDeg <= rect.northDeg) {
      source.bounds = rect;
    }
  }
  source.title = json.value(QStringLiteral("title")).toString();
  source.attribution = json.value(QStringLiteral("attribution")).toString();
  const QJsonArray dimensions =
      json.value(QStringLiteral("dimensions")).toArray();
  // NOLINTNEXTLINE(modernize-loop-convert)
  for (int32_t i = 0; i < dimensions.size(); ++i) {
    const QJsonArray pair = dimensions.at(i).toArray();
    const QString name = pair.at(0).toString().trimmed().toLower();
    if (pair.size() == 2 && !name.isEmpty()) {
      source.dimensions.emplace_back(name, pair.at(1).toString());
    }
  }
  const QJsonObject featureInfo =
      json.value(QStringLiteral("featureInfo")).toObject();
  const QUrl infoUrl(featureInfo.value(QStringLiteral("url")).toString());
  if (infoUrl.isValid() && (infoUrl.scheme() == QLatin1String("http") ||
                            infoUrl.scheme() == QLatin1String("https"))) {
    source.featureInfoUrl = infoUrl;
    source.infoFormat = featureInfo.value(QStringLiteral("format")).toString();
  }
  return source;
}

// --- Choices
// ------------------------------------------------------------------

bool isGeographicCrs(const QString& crs)
{
  return sameCode(crs, "EPSG:4326") || sameCode(crs, "CRS:84");
}

bool isWebMercatorCrs(const QString& crs)
{
  return sameCode(crs, "EPSG:3857") || sameCode(crs, "EPSG:900913") ||
         sameCode(crs, "EPSG:3785") || sameCode(crs, "EPSG:102100") ||
         sameCode(crs, "EPSG:102113");
}

bool isReprojectedWmsCrs(const QString& crs)
{
  return !isGeographicCrs(crs) && !isWebMercatorCrs(crs) &&
         crs.startsWith(QLatin1String("EPSG:"), Qt::CaseInsensitive) &&
         wmtsCrsInfo(crs.toUpper()).has_value();
}

QString chooseCrs(const QStringList& offered, const QString& version)
{
  std::vector<const char*> preference;
  if (isVersion13(version)) {
    preference = {"CRS:84", "EPSG:4326"};
  } else {
    preference = {"EPSG:4326"};
  }
  for (const char* code : {"EPSG:3857", "EPSG:900913", "EPSG:102100",
                           "EPSG:3785", "EPSG:102113"}) {
    preference.push_back(code);
  }
  for (const char* wanted : preference) {
    for (const QString& code : offered) {
      if (sameCode(code, wanted)) {
        return QString::fromLatin1(wanted); // in its usual spelling
      }
    }
  }
  // Else one PROJ knows (British National Grid, …), reprojected.
  for (const QString& code : offered) {
    if (isReprojectedWmsCrs(code.trimmed())) {
      return code.trimmed().toUpper();
    }
  }
  return QString();
}

QString chooseFormat(const QStringList& offered, bool opaque)
{
  const std::vector<const char*> preference =
      opaque ? std::vector<const char*>{"image/jpeg", "image/png", "image/png8",
                                        "image/png; mode=8bit", "image/gif"}
             : std::vector<const char*>{"image/png", "image/png8",
                                        "image/png; mode=8bit", "image/gif",
                                        "image/jpeg"};
  for (const char* wanted : preference) {
    for (const QString& format : offered) {
      if (sameCode(format.trimmed(), wanted)) {
        return format.trimmed();
      }
    }
  }
  return QString();
}

bool isTransparentFormat(const QString& format)
{
  return format.contains(QLatin1String("png"), Qt::CaseInsensitive) ||
         format.contains(QLatin1String("gif"), Qt::CaseInsensitive);
}

// --- Requests
// -----------------------------------------------------------------

std::optional<GeoRect> webMercatorCoverage(const GeoRect& rect)
{
  const double limit = webMercator().maximumLatDeg();
  const GeoRect clipped{rect.westDeg, std::max(rect.southDeg, -limit),
                        rect.eastDeg, std::min(rect.northDeg, limit)};
  if (!(clipped.southDeg < clipped.northDeg)) {
    return std::nullopt;
  }
  return clipped;
}

QString bboxParameter(const QString& version, const QString& crs,
                      const GeoRect& rect)
{
  const QString comma = QStringLiteral(",");
  if (isWebMercatorCrs(crs)) {
    const std::optional<GeoRect> covered = webMercatorCoverage(rect);
    if (!covered) {
      return QString();
    }
    // x without wrapping: the east edge of the world is +πa, not −πa.
    const double a = wgs84::semiMajorAxisM;
    return shortest(a * degToRad(covered->westDeg)) + comma +
           shortest(webMercator().northingM(covered->southDeg)) + comma +
           shortest(a * degToRad(covered->eastDeg)) + comma +
           shortest(webMercator().northingM(covered->northDeg));
  }
  if (!isGeographicCrs(crs)) {
    return QString();
  }
  if (isVersion13(version) && sameCode(crs, "EPSG:4326")) {
    return shortest(rect.southDeg) + comma + shortest(rect.westDeg) + comma +
           shortest(rect.northDeg) + comma + shortest(rect.eastDeg);
  }
  return shortest(rect.westDeg) + comma + shortest(rect.southDeg) + comma +
         shortest(rect.eastDeg) + comma + shortest(rect.northDeg);
}

namespace
{

// The version, then the CRS, as the request names them.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
QString projectedBboxParameter(const QString& version, const QString& crs,
                               const GeoRect& extent)
{
  // In 1.3.0 the CRS's own axis order (northing first for some); in 1.1.1
  // always easting first.
  const std::optional<WmtsCrsInfo> info = wmtsCrsInfo(crs.toUpper());
  if (!info) {
    return QString();
  }
  const QString comma = QStringLiteral(",");
  if (isVersion13(version) && info->northingFirst) {
    return shortest(extent.southDeg) + comma + shortest(extent.westDeg) +
           comma + shortest(extent.northDeg) + comma + shortest(extent.eastDeg);
  }
  return shortest(extent.westDeg) + comma + shortest(extent.southDeg) + comma +
         shortest(extent.eastDeg) + comma + shortest(extent.northDeg);
}

} // namespace

std::optional<WmsProjectedRequest> wmsProjectedRequest(const WmsSource& source,
                                                       TileKey key)
{
  if (!isReprojectedWmsCrs(source.crs)) {
    return std::nullopt;
  }
  const QString code = source.crs.toUpper();
  const WmtsCrsTransform& transform = threadCrsTransform(code);
  if (!transform.isValid()) {
    return std::nullopt;
  }
  std::optional<ProjectedTileGrid> grid =
      projectedTileGrid(key.bounds(), source.bounds, transform);
  if (!grid) {
    return std::nullopt;
  }
  // Square pixels, the longer side the tile's size, with a margin so the
  // tile's edge pixels have neighbours to blend with.
  constexpr int32_t marginPx = 2;
  const double extentW = grid->extent.eastDeg - grid->extent.westDeg;
  const double extentH = grid->extent.northDeg - grid->extent.southDeg;
  const int32_t inner = std::max(source.tileSizePx - 2 * marginPx, 8);
  const double unitsPerPixel = std::max(extentW, extentH) / inner;
  if (!(unitsPerPixel > 0.0)) {
    return std::nullopt;
  }
  WmsProjectedRequest request;
  request.widthPx =
      std::clamp(static_cast<int32_t>(std::ceil(extentW / unitsPerPixel)), 1,
                 inner) +
      2 * marginPx;
  request.heightPx =
      std::clamp(static_cast<int32_t>(std::ceil(extentH / unitsPerPixel)), 1,
                 inner) +
      2 * marginPx;
  request.placement.left = grid->extent.westDeg - marginPx * unitsPerPixel;
  request.placement.top = grid->extent.northDeg + marginPx * unitsPerPixel;
  request.placement.unitsPerPixelX = unitsPerPixel;
  request.placement.unitsPerPixelY = unitsPerPixel;
  request.extent =
      GeoRect{request.placement.left,
              request.placement.top - request.heightPx * unitsPerPixel,
              request.placement.left + request.widthPx * unitsPerPixel,
              request.placement.top};
  request.grid = std::move(*grid);
  return request;
}

QUrl getMapUrl(const WmsSource& source, TileKey key)
{
  const GeoRect rect = key.bounds();
  if (source.bounds && (rect.eastDeg <= source.bounds->westDeg ||
                        rect.westDeg >= source.bounds->eastDeg ||
                        rect.northDeg <= source.bounds->southDeg ||
                        rect.southDeg >= source.bounds->northDeg)) {
    return QUrl();
  }
  QString bbox;
  QString width = QString::number(source.tileSizePx);
  QString height = width;
  if (isReprojectedWmsCrs(source.crs)) {
    const std::optional<WmsProjectedRequest> request =
        wmsProjectedRequest(source, key);
    if (request) {
      bbox =
          projectedBboxParameter(source.version, source.crs, request->extent);
      width = QString::number(request->widthPx);
      height = QString::number(request->heightPx);
    }
  } else {
    bbox = bboxParameter(source.version, source.crs, rect);
  }
  if (bbox.isEmpty()) {
    return QUrl();
  }
  QUrlQuery query = foreignItems(source.url);
  query.addQueryItem(QStringLiteral("SERVICE"), QStringLiteral("WMS"));
  query.addQueryItem(QStringLiteral("VERSION"), source.version);
  query.addQueryItem(QStringLiteral("REQUEST"), QStringLiteral("GetMap"));
  query.addQueryItem(QStringLiteral("LAYERS"),
                     source.layers.join(QLatin1Char(',')));
  query.addQueryItem(QStringLiteral("STYLES"),
                     source.styles.join(QLatin1Char(',')));
  query.addQueryItem(isVersion13(source.version) ? QStringLiteral("CRS")
                                                 : QStringLiteral("SRS"),
                     source.crs);
  query.addQueryItem(QStringLiteral("BBOX"), bbox);
  query.addQueryItem(QStringLiteral("WIDTH"), width);
  query.addQueryItem(QStringLiteral("HEIGHT"), height);
  query.addQueryItem(QStringLiteral("FORMAT"), source.format);
  query.addQueryItem(QStringLiteral("TRANSPARENT"),
                     source.transparent ? QStringLiteral("TRUE")
                                        : QStringLiteral("FALSE"));
  query.addQueryItem(QStringLiteral("EXCEPTIONS"),
                     isVersion13(source.version)
                         ? QStringLiteral("XML")
                         : QStringLiteral("application/vnd.ogc.se_xml"));
  for (const std::pair<QString, QString>& dimension : source.dimensions) {
    if (!dimension.second.isEmpty()) {
      query.addQueryItem(wmsDimensionParameter(dimension.first),
                         dimension.second);
    }
  }
  QUrl url = source.url;
  url.setQuery(query);
  return url;
}

QString chooseInfoFormat(const QStringList& offered)
{
  static const std::array<const char*, 10> preferred = {
      "application/json",
      "application/geo+json",
      "application/geojson",
      "application/vnd.ogc.gml",
      "application/vnd.ogc.gml/3.1.1",
      "application/vnd.esri.wms_featureinfo_xml",
      "text/xml",
      "application/vnd.ogc.wms_xml",
      "text/html",
      "text/plain"};
  for (const char* format : preferred) {
    for (const QString& candidate : offered) {
      if (candidate.trimmed().compare(QLatin1String(format),
                                      Qt::CaseInsensitive) == 0) {
        return candidate.trimmed();
      }
    }
  }
  // Another XML or JSON variant (GML 3.2 and the like).
  for (const QString& candidate : offered) {
    const QString lower = candidate.toLower();
    if (lower.contains(QLatin1String("json")) ||
        lower.contains(QLatin1String("gml")) ||
        lower.contains(QLatin1String("xml"))) {
      return candidate.trimmed();
    }
  }
  return QString();
}

// Longitude then latitude, as everywhere in WMS requests.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
QUrl getFeatureInfoUrl(const WmsSource& source, TileKey key, double lonDeg,
                       double latDeg, int32_t featureCount)
// NOLINTEND(bugprone-easily-swappable-parameters)
{
  if (source.featureInfoUrl.isEmpty() || source.infoFormat.isEmpty()) {
    return QUrl();
  }
  const GeoRect rect = key.bounds();
  if (lonDeg < rect.westDeg || lonDeg > rect.eastDeg ||
      latDeg < rect.southDeg || latDeg > rect.northDeg) {
    return QUrl();
  }
  WmsSource asked = source;
  asked.url = source.featureInfoUrl;
  const QUrl map = getMapUrl(asked, key);
  if (map.isEmpty()) {
    return QUrl();
  }
  // The point's pixel in the GetMap image: rows even in latitude, or in
  // northing for Web Mercator (the image's bounds are the tile's clipped
  // to its limit), or the point in another CRS's image.
  const double size = static_cast<double>(source.tileSizePx);
  double column = (lonDeg - rect.westDeg) / rect.widthDeg() * size;
  double row = 0.0;
  int32_t lastColumn = source.tileSizePx - 1;
  int32_t lastRow = lastColumn;
  if (isReprojectedWmsCrs(source.crs)) {
    const std::optional<WmsProjectedRequest> request =
        wmsProjectedRequest(source, key);
    std::vector<std::pair<double, double>> point{{lonDeg, latDeg}};
    threadCrsTransform(source.crs.toUpper()).forward(point);
    if (!request || std::isnan(point.front().first)) {
      return QUrl();
    }
    const ProjectedImagePlacement& placement = request->placement;
    column = (point.front().first - placement.left) / placement.unitsPerPixelX;
    row = (placement.top - point.front().second) / placement.unitsPerPixelY;
    lastColumn = request->widthPx - 1;
    lastRow = request->heightPx - 1;
  } else if (isWebMercatorCrs(source.crs)) {
    const std::optional<GeoRect> covered = webMercatorCoverage(rect);
    if (!covered || latDeg > covered->northDeg || latDeg < covered->southDeg) {
      return QUrl();
    }
    const double north = webMercator().northingM(covered->northDeg);
    const double south = webMercator().northingM(covered->southDeg);
    row = (north - webMercator().northingM(latDeg)) / (north - south) * size;
  } else {
    row = (rect.northDeg - latDeg) / rect.heightDeg() * size;
  }
  const int32_t i =
      std::clamp(static_cast<int32_t>(std::floor(column)), 0, lastColumn);
  const int32_t j =
      std::clamp(static_cast<int32_t>(std::floor(row)), 0, lastRow);
  QUrlQuery query(map);
  query.removeQueryItem(QStringLiteral("REQUEST"));
  query.removeQueryItem(QStringLiteral("TRANSPARENT"));
  QUrlQuery info;
  const QList<QPair<QString, QString>> items =
      query.queryItems(QUrl::FullyDecoded);
  for (const QPair<QString, QString>& item : items) {
    info.addQueryItem(item.first, item.second);
    if (item.first == QLatin1String("VERSION")) {
      info.addQueryItem(QStringLiteral("REQUEST"),
                        QStringLiteral("GetFeatureInfo"));
    }
  }
  const bool v13 = isVersion13(source.version);
  info.addQueryItem(QStringLiteral("QUERY_LAYERS"),
                    source.layers.join(QLatin1Char(',')));
  info.addQueryItem(QStringLiteral("INFO_FORMAT"), source.infoFormat);
  info.addQueryItem(QStringLiteral("FEATURE_COUNT"),
                    QString::number(featureCount));
  info.addQueryItem(v13 ? QStringLiteral("I") : QStringLiteral("X"),
                    QString::number(i));
  info.addQueryItem(v13 ? QStringLiteral("J") : QStringLiteral("Y"),
                    QString::number(j));
  QUrl url = map;
  url.setQuery(info);
  return url;
}

QString wmsDimensionParameter(const QString& name)
{
  const QString lower = name.toLower();
  if (lower == QLatin1String("time") || lower == QLatin1String("elevation")) {
    return lower.toUpper();
  }
  return QStringLiteral("DIM_") + name.toUpper();
}

QUrl capabilitiesUrl(const QUrl& serviceUrl, const QString& version)
{
  QUrlQuery query = foreignItems(serviceUrl);
  query.addQueryItem(QStringLiteral("SERVICE"), QStringLiteral("WMS"));
  query.addQueryItem(QStringLiteral("REQUEST"),
                     QStringLiteral("GetCapabilities"));
  query.addQueryItem(QStringLiteral("VERSION"), version);
  QUrl url = serviceUrl;
  url.setQuery(query);
  return url;
}

namespace
{

QString layerTitle(const WmsLayer& layer)
{
  return layer.title.isEmpty() ? layer.name : layer.title;
}

/** Why @p layer (asked for as @p name) can't be drawn as tiles, or empty. */
QString unusableLayerReason(const WmsLayer* layer, const QString& name)
{
  if (layer == nullptr) {
    return QCoreApplication::translate("ts::WmsSource",
                                       "The server has no layer \"%1\".")
        .arg(name);
  }
  if (layer->noSubsets || layer->fixedWidth > 0 || layer->fixedHeight > 0) {
    return QCoreApplication::translate(
               "ts::WmsSource",
               "\"%1\" can only be drawn whole, at a fixed size, "
               "which doesn't work as tiles.")
        .arg(layerTitle(*layer));
  }
  return QString();
}

/** The codes in @p crs that @p layer supports too. */
QStringList crsInCommon(const QStringList& crs, const WmsLayer& layer)
{
  QStringList both;
  for (const QString& code : crs) {
    if (layer.supportsCrs(code)) {
      both.append(code);
    }
  }
  return both;
}

/** The rectangle around both, or none if either is unknown. */
std::optional<GeoRect> unitedBounds(const std::optional<GeoRect>& a,
                                    const std::optional<GeoRect>& b)
{
  if (!a || !b) {
    return std::nullopt;
  }
  return GeoRect{
      std::min(a->westDeg, b->westDeg), std::min(a->southDeg, b->southDeg),
      std::max(a->eastDeg, b->eastDeg), std::max(a->northDeg, b->northDeg)};
}

/**
 * @p bounds clipped to where @p crs is meant to be used (all of it if
 * unknown): far from it a projection runs wild, or can't be computed.
 */
std::optional<GeoRect> withinAreaOfUse(const std::optional<GeoRect>& bounds,
                                       const QString& crs)
{
  const std::optional<WmtsCrsInfo> info = wmtsCrsInfo(crs);
  if (!info || !info->areaOfUse) {
    return bounds;
  }
  const GeoRect& use = *info->areaOfUse;
  if (!bounds) {
    return use;
  }
  return GeoRect{std::max(bounds->westDeg, use.westDeg),
                 std::max(bounds->southDeg, use.southDeg),
                 std::min(bounds->eastDeg, use.eastDeg),
                 std::min(bounds->northDeg, use.northDeg)};
}

/** @p tileSizePx halved until the server can draw it. */
int32_t tileSizeWithin(const WmsCapabilities& capabilities, int32_t tileSizePx)
{
  const int32_t limit =
      std::min(capabilities.maxWidth > 0 ? capabilities.maxWidth : 4096,
               capabilities.maxHeight > 0 ? capabilities.maxHeight : 4096);
  while (tileSizePx > limit && tileSizePx > 16) {
    tileSizePx /= 2;
  }
  return tileSizePx;
}

} // namespace

// Layers and their styles are parallel lists, as LAYERS and STYLES are in
// the request itself.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
std::optional<WmsSource> wmsSourceFor(const WmsCapabilities& capabilities,
                                      const QStringList& layerNames,
                                      const QStringList& styles,
                                      const QString& format,
                                      QString* errorString)
// NOLINTEND(bugprone-easily-swappable-parameters)
{
  if (layerNames.isEmpty()) {
    return fail(errorString, QCoreApplication::translate("ts::WmsSource",
                                                         "Choose a layer."));
  }
  if (capabilities.layerLimit > 0 &&
      layerNames.size() > capabilities.layerLimit) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::WmsSource",
                                 "The server draws at most %1 layers at once.")
                                 .arg(capabilities.layerLimit));
  }
  WmsSource source;
  source.url = capabilities.getMapUrl;
  source.version = capabilities.version.isEmpty() ? QStringLiteral("1.3.0")
                                                  : capabilities.version;
  bool opaque = false;
  QStringList titles;
  QStringList commonCrs;
  QStringList attributions;
  for (int32_t i = 0; i < layerNames.size(); ++i) {
    const WmsLayer* layer = capabilities.findLayer(layerNames.at(i));
    const QString problem = unusableLayerReason(layer, layerNames.at(i));
    if (!problem.isEmpty()) {
      return fail(errorString, problem);
    }
    if (i == 0) {
      commonCrs = layer->crs;
      source.bounds = layer->geographicBounds;
    } else {
      commonCrs = crsInCommon(commonCrs, *layer);
      source.bounds = unitedBounds(source.bounds, layer->geographicBounds);
    }
    opaque = opaque || layer->opaque;
    titles.append(layerTitle(*layer));
    if (!layer->attributionTitle.isEmpty() &&
        !attributions.contains(layer->attributionTitle)) {
      attributions.append(layer->attributionTitle);
    }
    source.layers.append(layer->name);
    source.styles.append(styles.value(i));
  }
  source.crs = chooseCrs(commonCrs, source.version);
  if (source.crs.isEmpty()) {
    return fail(errorString,
                QCoreApplication::translate(
                    "ts::WmsSource",
                    "The server can't draw this in a coordinate system "
                    "Terra Soar can use (EPSG:4326, CRS:84, Web Mercator, "
                    "or another EPSG system such as the British National "
                    "Grid, EPSG:27700)."));
  }
  if (isReprojectedWmsCrs(source.crs)) {
    source.bounds = withinAreaOfUse(source.bounds, source.crs);
  }
  source.format = format.isEmpty()
                      ? chooseFormat(capabilities.getMapFormats, opaque)
                      : format;
  if (source.format.isEmpty()) {
    return fail(errorString,
                QCoreApplication::translate(
                    "ts::WmsSource",
                    "The server offers no image format Terra Soar can "
                    "show (PNG, JPEG or GIF)."));
  }
  source.transparent = isTransparentFormat(source.format) && !opaque;
  // Tiles no larger than the server draws.
  source.tileSizePx = tileSizeWithin(capabilities, source.tileSizePx);
  source.title = titles.join(QStringLiteral(", "));
  source.attribution = attributions.join(QStringLiteral("; "));
  // Features can be asked for on a click if every layer is queryable.
  const bool queryable = std::all_of(
      layerNames.begin(), layerNames.end(), [&capabilities](const QString& n) {
        const WmsLayer* layer = capabilities.findLayer(n);
        return layer != nullptr && layer->queryable;
      });
  const QString infoFormat =
      chooseInfoFormat(capabilities.getFeatureInfoFormats);
  if (queryable && !infoFormat.isEmpty()) {
    source.featureInfoUrl = capabilities.getFeatureInfoUrl.isEmpty()
                                ? capabilities.getMapUrl
                                : capabilities.getFeatureInfoUrl;
    source.infoFormat = infoFormat;
  }
  return source;
}

} // namespace ts
