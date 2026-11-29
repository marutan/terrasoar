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

#include "ts/tiling/tileloader.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include "ts/providers/tileprovider.h"

namespace ts
{

bool isFullyOpaque(const QImage& image)
{
  if (image.isNull()) {
    return false;
  }
  if (!image.hasAlphaChannel()) {
    return true;
  }
  const QImage argb =
      image.format() == QImage::Format_ARGB32 ||
              image.format() == QImage::Format_ARGB32_Premultiplied
          ? image
          : image.convertToFormat(QImage::Format_ARGB32);
  for (int32_t y = 0; y < argb.height(); ++y) {
    const QRgb* row = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
    for (int32_t x = 0; x < argb.width(); ++x) {
      if (qAlpha(row[x]) != 255) {
        return false;
      }
    }
  }
  return true;
}

TileLoader::TileLoader(std::shared_ptr<ImageryProvider> provider,
                       const TileLoaderSettings& settings)
    : m_provider(std::move(provider)), m_settings(settings),
      m_cache(settings.cacheBytes)
{
  const int32_t threads = std::clamp(
      std::max(m_settings.threads,
               m_provider ? m_provider->preferredLoaderThreads() : 0),
      1, 16);
  m_workers.reserve(static_cast<std::size_t>(threads));
  for (int32_t i = 0; i < threads; ++i) {
    m_workers.emplace_back(&TileLoader::work, this);
  }
}

TileLoader::~TileLoader()
{
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    m_stopping = true;
    m_queue.clear();
    for (const std::pair<const TileKey, std::shared_ptr<std::atomic<bool>>>&
             job : m_inFlight) {
      job.second->store(true);
    }
  }
  m_wake.notify_all();
  for (std::thread& worker : m_workers) {
    worker.join();
  }
}

void TileLoader::setTilesReadyCallback(std::function<void()> callback)
{
  const std::lock_guard<std::mutex> lock(m_mutex);
  m_callback = std::move(callback);
}

void TileLoader::setRequests(const std::vector<TileLoadRequest>& requests)
{
  {
    const std::lock_guard<std::mutex> lock(m_mutex);
    const std::chrono::steady_clock::time_point now =
        std::chrono::steady_clock::now();
    std::unordered_set<TileKey, TileKeyHash> wanted;
    m_queue.clear();
    m_failedSinceRequests.store(false);
    for (const TileLoadRequest& request : requests) {
      if (!wanted.insert(request.key).second) {
        continue;
      }
      const std::unordered_map<TileKey, std::chrono::steady_clock::time_point,
                               TileKeyHash>::iterator failed =
          m_failed.find(request.key);
      if (failed != m_failed.end()) {
        if (now < failed->second) {
          continue; // not yet
        }
        m_failed.erase(failed);
      }
      if (m_inFlight.count(request.key) == 0 &&
          m_doneKeys.count(request.key) == 0) {
        m_queue.push_back(request.key);
      }
    }
    for (const std::pair<const TileKey, std::shared_ptr<std::atomic<bool>>>&
             job : m_inFlight) {
      if (wanted.count(job.first) == 0) {
        job.second->store(true);
      }
    }
  }
  m_wake.notify_all();
}

std::vector<LoadedTile> TileLoader::takeLoaded(int32_t maximum)
{
  std::vector<LoadedTile> tiles;
  const std::lock_guard<std::mutex> lock(m_mutex);
  while (!m_done.empty() && static_cast<int32_t>(tiles.size()) < maximum) {
    m_doneKeys.erase(m_done.front().key);
    tiles.push_back(std::move(m_done.front()));
    m_done.pop_front();
  }
  return tiles;
}

int32_t TileLoader::outstanding() const
{
  const std::lock_guard<std::mutex> lock(m_mutex);
  return static_cast<int32_t>(m_queue.size() + m_inFlight.size() +
                              m_done.size());
}

bool TileLoader::hasFailed(TileKey key) const
{
  const std::lock_guard<std::mutex> lock(m_mutex);
  return m_failed.count(key) != 0;
}

void TileLoader::retryFailed()
{
  const std::lock_guard<std::mutex> lock(m_mutex);
  m_failed.clear();
}

void TileLoader::work()
{
  for (;;) {
    TileKey key;
    std::shared_ptr<std::atomic<bool>> cancelled;
    {
      std::unique_lock<std::mutex> lock(m_mutex);
      m_wake.wait(lock, [this]() { return m_stopping || !m_queue.empty(); });
      if (m_stopping) {
        return;
      }
      key = m_queue.front();
      m_queue.pop_front();
      cancelled = std::make_shared<std::atomic<bool>>(false);
      m_inFlight.emplace(key, cancelled);
    }

    std::optional<LoadedTile> tile = load(key, *cancelled);
    const bool loaded = tile.has_value();

    std::function<void()> callback;
    {
      const std::lock_guard<std::mutex> lock(m_mutex);
      m_inFlight.erase(key);
      if (cancelled->load() || m_stopping) {
        ++m_cancelledCount;
        continue;
      }
      callback = m_callback;
      if (loaded) {
        m_doneKeys.insert(key);
        m_done.push_back(std::move(*tile));
      } else {
        // Failed: try again later if it is still wanted then. Told like a
        // tile, so the renderer asks for something coarser meanwhile.
        m_failed[key] =
            std::chrono::steady_clock::now() + m_settings.failureRetryDelay;
        ++m_failedCount;
        m_failedSinceRequests.store(true);
      }
    }
    if (loaded) {
      ++m_loadedCount;
    }
    if (callback) {
      callback();
    }
  }
}

std::optional<LoadedTile> TileLoader::load(TileKey key,
                                           const std::atomic<bool>& cancelled)
{
  LoadedTile tile;
  tile.key = key;
  const std::optional<QImage> cached = m_cache.find(key);
  if (cached) {
    tile.image = *cached;
  } else {
    const ImageLoadResult result = m_provider->loadTileImage(key, cancelled);
    if (result.outcome == ImageLoadResult::Outcome::Failed ||
        result.outcome == ImageLoadResult::Outcome::Cancelled) {
      return std::nullopt;
    }
    tile.image = result.image;
    if (!tile.image.isNull() && !cancelled.load()) {
      m_cache.insert(key, tile.image,
                     static_cast<std::size_t>(tile.image.sizeInBytes()));
    }
  }
  tile.opaque = isFullyOpaque(tile.image);
  if (m_settings.buildMeshes && !cancelled.load()) {
    tile.mesh = buildTileMesh(key, m_settings.meshSegments);
  }
  return tile;
}

} // namespace ts
