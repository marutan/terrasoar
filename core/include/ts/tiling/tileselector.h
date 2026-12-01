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
 * Picks the quadtree tiles to draw and to load for a camera.
 */
#ifndef TS_TILING_TILESELECTOR_H
#define TS_TILING_TILESELECTOR_H

#include <cstdint>
#include <functional>
#include <unordered_set>
#include <vector>

#include <QString>

#include "ts/tiling/tilekey.h"

namespace ts
{

class Camera;
struct MapFrame;
struct TileBounds;

/** Settings of the level-of-detail selection. */
struct TileSelectionSettings {
  /**
   * Largest screen-space error in pixels: a tile is split into its
   * children when one of its texels would cover more than this many
   * pixels. Larger values load fewer, coarser tiles (lower quality tiers).
   */
  double maximumScreenSpaceErrorPx = 1.5;
  /** Texels along a tile's side (the imagery tile size). */
  int32_t tileSizePx = 256;
  /** Deepest level to select. */
  int32_t maximumLevel = 18;
  /**
   * Coarsest level to select while the view is the flat map or changing
   * to it (the camera's morph factor is above 0), whatever maximumLevel
   * says: the geometry of the unrolling globe needs it.
   */
  int32_t minimumMapLevel = 0;
  /**
   * Largest error of a tile's geometry on the flat map, in pixels. A
   * tile's mesh is straight between its grid lines, where the projection
   * curves in latitude (Mercator strongly towards its edges); on the map
   * (the camera's morph factor is 1) a tile is split while the middle of
   * its most poleward grid row is off by more than this, whatever
   * maximumLevel says. See docs/design/morph.md.
   */
  double maximumMapGeometryErrorPx = 0.5;
  /**
   * How high the terrain may raise the surface, metres (0 without
   * terrain): tiles are kept while a mountain on them could still be in
   * the view or above the horizon.
   */
  double terrainHeightM = 0.0;
  /** Grid segments per side of the tile meshes (TileMesh::segments). */
  int32_t meshSegments = 16;
  /**
   * A tile split in the last selection (TileSelector::select()'s
   * wasRefined) stays split until its screen-space error falls below this
   * fraction of maximumScreenSpaceErrorPx: as the camera turns, a tile at
   * the limit would otherwise go back and forth between its children's
   * detail and its own, coarser image, frame by frame.
   */
  double keepRefinedFraction = 0.75;
  /**
   * A tile split in the last selection whose own data isn't here yet
   * (TileSelector::select()'s isMergeReady) stays split until its error
   * falls below this fraction of maximumScreenSpaceErrorPx, and is listed
   * in TileSelection::merging to be loaded. Moving away, a tile going back
   * from its children's detail to its own image would otherwise show a
   * much coarser stand-in until that image arrives.
   */
  double keepUnreadyFraction = 0.25;
};

/** A tile that should be loaded, with what makes it urgent. */
struct TileLoadRequest {
  /** The tile. */
  TileKey key;
  /** Distance from the eye to the tile's bounding sphere, metres. */
  double distanceM = 0.0;
  /** The tile's screen-space error, pixels: how much it is missed. */
  double errorPx = 0.0;
};

/** The result of TileSelector::select(). */
struct TileSelection {
  /**
   * Tiles to draw: all renderable, together covering every visible part
   * of the globe that has data, without overlapping.
   */
  std::vector<TileKey> render;
  /**
   * Tiles wanted but not renderable yet, the largest screen-space error
   * first (coarse tiles before their children), then the nearest.
   */
  std::vector<TileLoadRequest> load;
  /**
   * Tiles kept split only because their own data isn't here yet
   * (TileSelectionSettings::keepUnreadyFraction): load it, so they can go
   * back to it.
   */
  std::vector<TileKey> merging;
  /** Tiles looked at during the traversal (for statistics and tests). */
  int32_t visited = 0;
};

/**
 * Level-of-detail selection on the EPSG:4326 quadtree.
 *
 * Walks down from the two root tiles. A tile is skipped when it is
 * outside the view frustum or entirely behind the horizon. A visible tile
 * is split while its screen-space error (the size of one of its texels on
 * screen) exceeds the limit. A tile is only replaced by its children once
 * all its visible children are renderable; until then it is drawn itself
 * and the missing children are requested, so the view never has holes and
 * detail arrives coarse to fine. See docs/design/tiling.md.
 *
 * On the flat map (the camera's morph factor is 1) the same walk uses the
 * map instead: a tile is skipped when its rectangle on the map, in every
 * copy of the world, is outside the view or it lies beyond the
 * projection's latitude limits, and its screen-space error is the size of
 * a texel on the map, which grows with the projection's stretching. While
 * the view changes between the two, a tile is judged where it is drawn at
 * that moment, part of the way between globe and map: it is kept if a
 * sphere bounding it there meets the frustum (ignoring the horizon, since
 * the far side unrolls into view), and its error is that of a texel there.
 * On a turned or tilted map a tile is kept if its rectangle meets the
 * part of the map's plane in view (Camera::mapFrame()'s footprint, which
 * ends at the far limit, and with terrain takes in the relief up to
 * TileSelectionSettings::terrainHeightM), and on a tilted one its error is
 * a texel seen
 * from its nearest point's distance, so detail falls off towards the
 * horizon as on the globe. Looking straight down with north up the map's
 * selection is as it always was. See docs/design/morph.md and
 * docs/design/tiling.md.
 *
 * @reentrant
 */
class TileSelector
{
public:
  /** Creates a selector with @p settings. */
  explicit TileSelector(const TileSelectionSettings& settings = {});

  /** Returns the settings. */
  const TileSelectionSettings& settings() const { return m_settings; }

  /** Sets the settings. */
  void setSettings(const TileSelectionSettings& settings);

  /**
   * Selects the tiles for @p camera. @p isRenderable tells whether a tile
   * can be drawn now (its data is on the GPU). @p wasRefined, if given,
   * tells whether a tile was split last time: it then stays split down to
   * TileSelectionSettings::keepRefinedFraction of the error limit.
   * @p isMergeReady, if given, tells whether a tile split last time has
   * what drawing it whole instead of its children needs (its own image):
   * until then it stays split down to
   * TileSelectionSettings::keepUnreadyFraction of the limit.
   */
  TileSelection select(
      const Camera& camera,
      const std::function<bool(const TileKey&)>& isRenderable,
      const std::function<bool(const TileKey&)>& wasRefined = nullptr,
      const std::function<bool(const TileKey&)>& isMergeReady = nullptr) const;

  /** Returns true if any part of @p key may be seen from @p camera. */
  static bool isVisible(const Camera& camera, TileKey key);

  /**
   * Returns true if any part of @p key is in the view of the flat map of
   * @p camera (as if its morph factor were 1), in any copy of the world.
   */
  static bool isVisibleOnMap(const Camera& camera, TileKey key);

  /** Returns true if @p key is entirely inside the view frustum's sides. */
  static bool isInFrustum(const Camera& camera, TileKey key);

  /** Returns true if @p key is entirely hidden behind the horizon. */
  static bool isBehindHorizon(const Camera& camera, TileKey key);

  /** Returns the screen-space error of @p key seen from @p camera, pixels. */
  double screenSpaceErrorPx(const Camera& camera, TileKey key) const;

  /**
   * Returns the angle, radians, between the middle of @p camera's view
   * (its target) and the point of @p key nearest it, where that is drawn
   * (on the globe, on the map or between them; the copy of the world
   * nearest the middle on the map). 0 for the tile under the middle of
   * the screen; it grows outwards from there, whichever way.
   */
  static double offCentreRad(const Camera& camera, TileKey key);

  /**
   * Orders @p keys for fetching: the middle of @p camera's view first,
   * outwards from there (offCentreRad()); equally far, coarse first.
   */
  static void orderFromViewCentre(const Camera& camera,
                                  std::vector<TileKey>& keys);

  /**
   * Returns how far the mesh of @p key is from the projection's true
   * shape on the flat map of @p camera, in pixels (see
   * TileSelectionSettings::maximumMapGeometryErrorPx).
   */
  double mapGeometryErrorPx(const Camera& camera, TileKey key) const;

private:
  struct View;

  double mapGeometryErrorM(const MapFrame& frame, TileKey key) const;
  static double offCentreRad(const View& view, TileKey key);
  static double loadDistanceM(const View& view, TileKey key,
                              const TileBounds& bounds);
  double screenSpaceErrorPx(const View& view, TileKey key) const;
  bool wantsRefinement(const View& view, TileKey key,
                       TileSelection& selection) const;
  bool refine(const View& view, TileKey key, bool renderable,
              const std::function<bool(const TileKey&)>& isRenderable,
              TileSelection& selection) const;
  void visit(const View& view, TileKey key,
             const std::function<bool(const TileKey&)>& isRenderable,
             TileSelection& selection) const;

  TileSelectionSettings m_settings;
};

/**
 * A bounding sphere of a tile (its surface and skirt), ECEF metres.
 *
 * @reentrant
 */
struct TileBounds {
  /** Centre. */
  Vec3 centreEcef{};
  /** Radius. */
  double radiusM = 0.0;
};

/**
 * Returns a bounding sphere of @p key.
 *
 * @threadsafe
 */
TileBounds tileBounds(TileKey key);

/**
 * What a renderer's selection split last frame, for TileSelector::select()'s
 * wasRefined, so detail on the screen stays as the camera turns (see
 * TileSelectionSettings::keepRefinedFraction). Forgotten after a jump:
 * the eye moving more than half the range in a frame, or the projection,
 * morph or viewport changing, so a view looks the same however it was
 * reached.
 *
 * @reentrant
 */
class TileSelectionMemory
{
public:
  /** Starts a frame for @p camera: forgets everything after a jump. */
  void startFrame(const Camera& camera);

  /** Returns true if @p key was split in the last selection remembered. */
  bool wasRefined(TileKey key) const { return m_refined.count(key) != 0; }

  /** Returns wasRefined() as a function for TileSelector::select(). */
  std::function<bool(const TileKey&)> callback() const
  {
    return [this](TileKey key) { return wasRefined(key); };
  }

  /** Remembers @p drawn's ancestors as split. */
  void remember(const std::vector<TileKey>& drawn);

  /** Forgets everything. */
  void clear() { m_refined.clear(); }

private:
  std::unordered_set<TileKey, TileKeyHash> m_refined;
  Vec3 m_eyeEcef{};
  double m_morph = 0.0;
  QString m_projectionId;
  double m_widthPx = 0.0;
  double m_heightPx = 0.0;
};

} // namespace ts

#endif // TS_TILING_TILESELECTOR_H
