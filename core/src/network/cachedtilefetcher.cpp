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

#include "ts/network/cachedtilefetcher.h"

#include <cstdint>
#include <optional>
#include <utility>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>

#include "ts/network/httpcache.h"
#include "ts/network/networkclient.h"
#include "ts/network/tilediskcache.h"

namespace ts
{

namespace
{

std::unique_ptr<TileDiskCache> makeCache(const QString& sourceId,
                                         const WebTileSettings& settings)
{
  if (settings.cacheDirectory.isEmpty()) {
    return nullptr;
  }
  return std::make_unique<TileDiskCache>(
      QDir(settings.cacheDirectory).filePath(webCacheFileName(sourceId)),
      settings.cacheBytes);
}

} // namespace

QString webCacheFileName(const QString& sourceId)
{
  return QString::fromLatin1(QCryptographicHash::hash(sourceId.toUtf8(),
                                                      QCryptographicHash::Sha1)
                                 .toHex()) +
         QStringLiteral(".sqlite");
}

// The source, then its server's name.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
CachedTileFetcher::CachedTileFetcher(
    const QString& sourceId, QString host,
    std::shared_ptr<NetworkClient> network, WebTileSettings settings,
    Messages messages, std::function<void(const ProviderStatus&)> report)
    // NOLINTEND(bugprone-easily-swappable-parameters)
    : m_host(std::move(host)), m_network(std::move(network)),
      m_settings(std::move(settings)), m_messages(std::move(messages)),
      m_report(std::move(report)), m_cache(makeCache(sourceId, m_settings))
{
}

CachedTileFetcher::~CachedTileFetcher() = default;

WebTileStatistics CachedTileFetcher::statistics() const
{
  const std::lock_guard<std::mutex> lock(m_mutex);
  return m_statistics;
}

RegionTileResult CachedTileFetcher::fetchForRegion(
    TileKey key, const QUrl& url, int64_t region,
    const std::function<bool(const QByteArray&)>& isTile,
    const std::atomic<bool>& cancelled)
{
  using Outcome = RegionTileResult::Outcome;
  RegionTileResult result;
  if (!m_cache) {
    result.errorString = QCoreApplication::translate(
        "ts::CachedTileFetcher", "There is no disk cache to keep tiles in.");
    return result;
  }
  const int64_t nowS = now();
  const std::optional<CachedTile> cached = m_cache->find(key);
  if (cached && nowS < cached->expiresS &&
      (region == 0 || m_cache->pin(region, key))) {
    result.outcome = Outcome::AlreadyCached;
    result.bytes = cached->data.size();
    return result;
  }

  HttpRequest request;
  request.url = url;
  request.allowHttp2 = true;
  if (cached) {
    request.headers = revalidationHeaders(cached->etag, cached->lastModified);
  }
  countRequest();
  const HttpResponse response = m_network->fetch(request, cancelled);
  if (response.error == NetworkError::Cancelled || cancelled.load()) {
    result.outcome = Outcome::Cancelled;
    return result;
  }
  if (response.error == NetworkError::TooLarge) {
    result.errorString = QCoreApplication::translate(
        "ts::CachedTileFetcher",
        "The server sent a tile that is far too large.");
    return result;
  }
  if (response.error != NetworkError::None) {
    result.unreachable = true;
    result.errorString = QCoreApplication::translate("ts::CachedTileFetcher",
                                                     "Can't reach %1 (%2).")
                             .arg(m_host, response.errorString);
    return result;
  }
  if (response.status == 304 && cached) {
    const HttpFreshness renewed =
        revalidatedFreshness(HttpFreshness{true, cached->expiresS, cached->etag,
                                           cached->lastModified},
                             response, nowS, m_settings.defaultLifetimeS);
    m_cache->refresh(key, renewed.expiresS, renewed.etag, renewed.lastModified);
    if (region == 0 || m_cache->pin(region, key)) {
      result.outcome = Outcome::Revalidated;
      result.bytes = cached->data.size();
    }
    return result;
  }
  if (m_messages.notFoundIsNoData &&
      (response.status == 404 || response.status == 204)) {
    result.outcome = Outcome::NoData;
    return result;
  }
  if (response.status < 200 || response.status >= 300) {
    result.errorString = m_messages.statusError(response);
    return result;
  }
  if (!isTile(response.body)) {
    result.errorString = m_messages.notATile(response);
    return result;
  }
  const HttpFreshness freshness =
      httpFreshness(response, nowS, m_settings.defaultLifetimeS);
  if (!freshness.storable) {
    result.errorString = QCoreApplication::translate(
        "ts::CachedTileFetcher",
        "The server doesn't allow its tiles to be kept (no-store).");
    return result;
  }
  if (!m_cache->store(key,
                      CachedTile{response.body, response.header("content-type"),
                                 freshness.expiresS, freshness.etag,
                                 freshness.lastModified},
                      region)) {
    result.errorString =
        QCoreApplication::translate("ts::CachedTileFetcher",
                                    "The tile could not be saved: %1")
            .arg(m_cache->errorString());
    return result;
  }
  result.outcome = Outcome::Downloaded;
  result.bytes = response.body.size();
  return result;
}

void CachedTileFetcher::countRequest()
{
  const std::lock_guard<std::mutex> lock(m_mutex);
  ++m_statistics.requests;
}

int64_t CachedTileFetcher::now() const
{
  return m_settings.clock ? m_settings.clock()
                          : QDateTime::currentSecsSinceEpoch();
}

FetchOutcome CachedTileFetcher::fromCache(
    TileKey key, bool stale,
    const std::function<bool(const QByteArray&)>& accept)
{
  // The caller found it in the cache moments ago; read it again.
  const std::optional<CachedTile> cached =
      m_cache ? m_cache->find(key) : std::nullopt;
  if (!cached) {
    return FetchOutcome::Failed;
  }
  if (!accept(cached->data)) {
    m_cache->remove(key);
    return FetchOutcome::Failed;
  }
  if (stale) {
    const std::lock_guard<std::mutex> lock(m_mutex);
    ++m_statistics.servedStale;
  }
  noteDelivered(key);
  return FetchOutcome::Data;
}

void CachedTileFetcher::noteDelivered(TileKey key)
{
  // A bound on memory: a long session forgets and starts again (the
  // coarse tiles are asked for first, so they come back soon).
  constexpr std::size_t remembered = 200000;
  const std::lock_guard<std::mutex> lock(m_mutex);
  if (m_delivered.size() >= remembered) {
    m_delivered.clear();
  }
  m_delivered.insert(key);
}

bool CachedTileFetcher::coveredByDelivered(TileKey key) const
{
  const std::lock_guard<std::mutex> lock(m_mutex);
  while (key.level > 0) {
    key = key.parent();
    if (m_delivered.count(key) != 0) {
      return true;
    }
  }
  return false;
}

void CachedTileFetcher::noteSuccess()
{
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_unreachableInARow = 0;
  }
  if (m_report) {
    m_report(ProviderStatus{});
  }
}

void CachedTileFetcher::noteUnreachable(const QString& detail)
{
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    ++m_statistics.failures;
    if (++m_unreachableInARow >= m_settings.failuresBeforeOffline) {
      m_leftAloneUntil =
          std::chrono::steady_clock::now() + m_settings.offlineRetry;
    }
  }
  if (m_report) {
    m_report(ProviderStatus{
        ProviderStatus::State::Offline,
        QCoreApplication::translate("ts::CachedTileFetcher",
                                    "Can't reach %1 (%2). Saved tiles are "
                                    "shown where there are some.")
            .arg(m_host, detail)});
  }
}

void CachedTileFetcher::noteServerError(const QString& message,
                                        std::optional<TileKey> key)
{
  // A coarser tile is drawn in its place: the layer shows a map, so no
  // Error for it.
  const bool covered = key && coveredByDelivered(*key);
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    ++m_statistics.failures;
    m_unreachableInARow = 0;
    if (covered) {
      ++m_statistics.coveredFailures;
    }
  }
  if (m_report && !covered) {
    m_report(ProviderStatus{ProviderStatus::State::Error, message});
  }
}

FetchOutcome CachedTileFetcher::staleOrFailed(
    TileKey key, bool haveCached,
    const std::function<bool(const QByteArray&)>& accept)
{
  return haveCached ? fromCache(key, true, accept) : FetchOutcome::Failed;
}

bool CachedTileFetcher::leftAlone()
{
  const std::lock_guard<std::mutex> lock(m_mutex);
  if (std::chrono::steady_clock::now() < m_leftAloneUntil) {
    ++m_statistics.skippedOffline;
    return true;
  }
  return false;
}

FetchOutcome CachedTileFetcher::revalidated(
    TileKey key, const CachedTile& cached, const HttpResponse& response,
    int64_t nowS, const std::function<bool(const QByteArray&)>& accept)
{
  const HttpFreshness previous{true, cached.expiresS, cached.etag,
                               cached.lastModified};
  const HttpFreshness renewed = revalidatedFreshness(
      previous, response, nowS, m_settings.defaultLifetimeS);
  m_cache->refresh(key, renewed.expiresS, renewed.etag, renewed.lastModified);
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    ++m_statistics.revalidated;
  }
  noteSuccess();
  return fromCache(key, false, accept);
}

void CachedTileFetcher::store(TileKey key, const HttpResponse& response,
                              int64_t nowS)
{
  if (!m_cache) {
    return;
  }
  const HttpFreshness freshness =
      httpFreshness(response, nowS, m_settings.defaultLifetimeS);
  if (freshness.storable) {
    m_cache->store(key,
                   CachedTile{response.body, response.header("content-type"),
                              freshness.expiresS, freshness.etag,
                              freshness.lastModified});
  }
}

bool CachedTileFetcher::fromFreshCache(
    TileKey key, const std::function<bool(const QByteArray&)>& accept)
{
  const std::optional<CachedTile> cached =
      m_cache ? m_cache->find(key) : std::nullopt;
  if (!cached || now() >= cached->expiresS || !accept(cached->data)) {
    return false;
  }
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    ++m_statistics.cacheHits;
  }
  noteDelivered(key);
  return true;
}

BlockFetch CachedTileFetcher::fetchBlock(
    const QUrl& url,
    const std::function<std::vector<BlockPiece>(const QByteArray&)>& split,
    const std::atomic<bool>& cancelled)
{
  BlockFetch result;
  if (leftAlone()) {
    return result;
  }
  HttpRequest request;
  request.url = url;
  request.allowHttp2 = true;
  request.finishIfCancelled = true;
  countRequest();
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    ++m_statistics.blockRequests;
  }
  const int64_t nowS = now();
  const HttpResponse response = m_network->fetch(request, cancelled);
  if (response.error == NetworkError::Cancelled) {
    result.outcome = FetchOutcome::Cancelled;
    return result;
  }
  const bool late = cancelled.load();
  if (response.error == NetworkError::TooLarge) {
    result.refused = true;
    return result;
  }
  if (response.error != NetworkError::None) {
    noteUnreachable(response.errorString);
    return result;
  }
  if (response.status < 200 || response.status >= 300) {
    result.refused = true;
    return result;
  }
  const std::vector<BlockPiece> pieces = split(response.body);
  if (pieces.empty()) {
    result.refused = true;
    return result;
  }
  noteSuccess();
  for (const BlockPiece& piece : pieces) {
    noteDelivered(piece.key);
  }
  const HttpFreshness freshness =
      httpFreshness(response, nowS, m_settings.defaultLifetimeS);
  if (m_cache && freshness.storable) {
    for (const BlockPiece& piece : pieces) {
      // Without the block's validators: they don't belong to the piece.
      m_cache->store(
          piece.key,
          CachedTile{
              piece.data, piece.contentType, freshness.expiresS, {}, {}});
    }
  }
  result.outcome = late ? FetchOutcome::Cancelled : FetchOutcome::Data;
  return result;
}

FetchOutcome
CachedTileFetcher::fetch(TileKey key, const QUrl& url,
                         const std::function<bool(const QByteArray&)>& accept,
                         const std::atomic<bool>& cancelled)
{
  const int64_t nowS = now();
  const std::optional<CachedTile> cached =
      m_cache ? m_cache->find(key) : std::nullopt;
  if (cached && nowS < cached->expiresS) {
    if (accept(cached->data)) {
      {
        const std::lock_guard<std::mutex> lock(m_mutex);
        ++m_statistics.cacheHits;
      }
      noteDelivered(key);
      return FetchOutcome::Data;
    }
    m_cache->remove(key);
  }
  if (leftAlone()) {
    return staleOrFailed(key, cached.has_value(), accept);
  }

  HttpRequest request;
  request.url = url;
  request.allowHttp2 = true;
  if (cached) {
    request.headers = revalidationHeaders(cached->etag, cached->lastModified);
  }
  // A tile cancelled while it arrives is let finish, and kept in the
  // cache: aborting it would close its connection.
  request.finishIfCancelled = true;
  countRequest();
  const HttpResponse response = m_network->fetch(request, cancelled);
  if (response.error == NetworkError::Cancelled) {
    return FetchOutcome::Cancelled;
  }
  const bool late = cancelled.load();
  const FetchOutcome outcome = answered(key, cached, response, nowS, accept);
  return late ? FetchOutcome::Cancelled : outcome;
}

FetchOutcome CachedTileFetcher::answered(
    TileKey key, const std::optional<CachedTile>& cached,
    const HttpResponse& response, int64_t nowS,
    const std::function<bool(const QByteArray&)>& accept)
{
  if (response.error == NetworkError::TooLarge) {
    noteServerError(QCoreApplication::translate(
        "ts::CachedTileFetcher",
        "The server sent a tile that is far too large."));
    return FetchOutcome::Failed;
  }
  if (response.error != NetworkError::None) {
    noteUnreachable(response.errorString);
    return staleOrFailed(key, cached.has_value(), accept);
  }
  if (response.status == 304 && cached) {
    return revalidated(key, *cached, response, nowS, accept);
  }
  if (m_messages.notFoundIsNoData &&
      (response.status == 404 || response.status == 204)) {
    noteSuccess();
    return FetchOutcome::NoData;
  }
  if (response.status < 200 || response.status >= 300) {
    noteServerError(m_messages.statusError(response), key);
    return staleOrFailed(key, cached.has_value(), accept);
  }
  if (!accept(response.body)) {
    noteServerError(m_messages.notATile(response), key);
    return staleOrFailed(key, cached.has_value(), accept);
  }
  store(key, response, nowS);
  noteSuccess();
  noteDelivered(key);
  return FetchOutcome::Data;
}

} // namespace ts
