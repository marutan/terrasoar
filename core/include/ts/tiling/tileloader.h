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
 * Loads tiles on worker threads.
 */
#ifndef TS_TILING_TILELOADER_H
#define TS_TILING_TILELOADER_H

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <QImage>

#include "ts/tiling/lrucache.h"
#include "ts/tiling/tilekey.h"
#include "ts/tiling/tilemesh.h"
#include "ts/tiling/tileselector.h"

namespace ts
{

class ImageryProvider;

/** A tile loaded on a worker, ready to go to the GPU. */
struct LoadedTile {
  /** The tile. */
  TileKey key;
  /** Its imagery; null if the provider has none there. */
  QImage image;
  /**
   * True if every pixel of the image is opaque, so that it hides the
   * layers below it entirely (isFullyOpaque()).
   */
  bool opaque = false;
  /** Its mesh. */
  TileMesh mesh;
};

/**
 * Returns true if @p image is not null and every pixel of it is fully
 * opaque.
 *
 * @threadsafe
 */
bool isFullyOpaque(const QImage& image);

/** Settings of a TileLoader. */
struct TileLoaderSettings {
  /**
   * Worker threads (the reference PC has 4 hardware threads). A provider
   * that asks for more (ImageryProvider::preferredLoaderThreads(), a
   * network source waiting on its server) gets what it asks for.
   */
  int32_t threads = 2;
  /**
   * After a tile failed to load (ImageLoadResult::Outcome::Failed), it is
   * not asked for again for this long, so an unreachable server isn't
   * asked every frame and the view can go idle.
   */
  std::chrono::milliseconds failureRetryDelay{30000};
  /** Budget of the decoded-image cache in bytes (common use: 48 MB). */
  std::size_t cacheBytes = std::size_t{48} * 1024 * 1024;
  /** Grid segments of the tile meshes. */
  int32_t meshSegments = TileMesh::defaultSegments;
  /** False to load images only (the renderer builds meshes itself). */
  bool buildMeshes = true;
};

/**
 * Loads imagery tiles and builds their meshes on a pool of worker threads.
 *
 * The render thread says each frame which tiles it wants, in order of
 * priority (setRequests()); work for tiles no longer wanted is dropped,
 * and tiles being loaded that are no longer wanted are told to cancel.
 * Finished tiles wait until the render thread takes them (takeLoaded()),
 * a few per frame. Decoded images are kept in an LRU cache, so a tile
 * evicted from the GPU comes back without asking the provider again.
 *
 * A tile that failed to load (a network error, not "no data") is not
 * delivered; it is left out of the requests for failureRetryDelay and
 * then asked for again when it is still wanted. It doesn't count as
 * outstanding meanwhile.
 *
 * The tiles-ready callback is called on a worker thread after each tile
 * finishes, loaded or failed; the application uses it to schedule a frame
 * on the GUI thread (after a failure, the renderer asks for a coarser
 * tile meanwhile).
 *
 * @threadsafe
 */
class TileLoader
{
public:
  /** Starts the workers for @p provider, which must not be null. */
  TileLoader(std::shared_ptr<ImageryProvider> provider,
             const TileLoaderSettings& settings = {});

  /** Cancels outstanding work and joins the workers. */
  ~TileLoader();

  TileLoader(const TileLoader&) = delete;
  TileLoader& operator=(const TileLoader&) = delete;
  TileLoader(TileLoader&&) = delete;
  TileLoader& operator=(TileLoader&&) = delete;

  /** Returns the provider. */
  const std::shared_ptr<ImageryProvider>& provider() const
  {
    return m_provider;
  }

  /**
   * Replaces the wanted tiles with @p requests, most urgent first. Tiles
   * already loading or loaded keep going; tiles loading but no longer
   * wanted are cancelled.
   */
  void setRequests(const std::vector<TileLoadRequest>& requests);

  /** Returns up to @p maximum loaded tiles, oldest first. */
  std::vector<LoadedTile> takeLoaded(int32_t maximum);

  /** Returns how many tiles are queued, loading or waiting to be taken. */
  int32_t outstanding() const;

  /**
   * Returns true if tile @p key failed to load and waits to be asked for
   * again (see failureRetryDelay).
   */
  bool hasFailed(TileKey key) const;

  /**
   * Returns true if a tile has failed since the last setRequests(): the
   * requests should be made again with that known (see the renderer's
   * coarser stand-ins).
   */
  bool failedSinceRequests() const { return m_failedSinceRequests.load(); }

  /**
   * Sets the function called (on a worker thread) each time a tile has
   * finished loading, or failed to. Set it before requesting tiles.
   */
  void setTilesReadyCallback(std::function<void()> callback);

  /** Returns the decoded-image cache. */
  LruCache<TileKey, QImage, TileKeyHash>& cache() { return m_cache; }

  /** Returns the number of tiles loaded so far (from cache or provider). */
  int32_t loadedCount() const { return m_loadedCount.load(); }

  /** Returns the number of loads that were cancelled. */
  int32_t cancelledCount() const { return m_cancelledCount.load(); }

  /** Returns how many loads failed (and wait to be retried). */
  int32_t failedCount() const { return m_failedCount.load(); }

  /** Returns the number of worker threads. */
  int32_t threadCount() const { return static_cast<int32_t>(m_workers.size()); }

  /** Forgets every failure, so failed tiles are asked for again at once. */
  void retryFailed();

private:
  void work();
  /** The tile, or nothing if it failed or was cancelled. */
  std::optional<LoadedTile> load(TileKey key,
                                 const std::atomic<bool>& cancelled);

  std::shared_ptr<ImageryProvider> m_provider;
  TileLoaderSettings m_settings;
  LruCache<TileKey, QImage, TileKeyHash> m_cache;

  mutable std::mutex m_mutex;
  std::condition_variable m_wake;
  std::deque<TileKey> m_queue;
  std::unordered_map<TileKey, std::shared_ptr<std::atomic<bool>>, TileKeyHash>
      m_inFlight;
  std::deque<LoadedTile> m_done;
  std::unordered_set<TileKey, TileKeyHash> m_doneKeys;
  /** Failed tiles and when they may be asked for again. */
  std::unordered_map<TileKey, std::chrono::steady_clock::time_point,
                     TileKeyHash>
      m_failed;
  std::function<void()> m_callback;
  bool m_stopping = false;
  std::atomic<int32_t> m_loadedCount{0};
  std::atomic<int32_t> m_cancelledCount{0};
  std::atomic<int32_t> m_failedCount{0};
  std::atomic<bool> m_failedSinceRequests{false};
  std::vector<std::thread> m_workers;
};

} // namespace ts

#endif // TS_TILING_TILELOADER_H
