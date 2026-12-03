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
 * Draws the imagery layers on the tile quadtree over the globe.
 */
#ifndef TS_GLOBE_TILERENDERER_H
#define TS_GLOBE_TILERENDERER_H

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <QSize>
#include <QString>

#include "ts/render/renderdevice.h"
#include "ts/tiling/lrucache.h"
#include "ts/tiling/motionhold.h"
#include "ts/tiling/tilekey.h"
#include "ts/tiling/tileloader.h"
#include "ts/tiling/tileselector.h"

namespace ts
{

class ElevationProvider;
class HeightTileLoader;
struct HeightTile;

class Camera;
class ImageryProvider;

/** Budgets and quality of the tile renderer. */
struct TileRendererSettings {
  /** Level-of-detail selection. */
  TileSelectionSettings selection;
  /** Loader threads and decoded-image cache, per imagery source. */
  TileLoaderSettings loader;
  /** Budget of the terrain's height tiles in memory (64 MB). */
  std::size_t heightCacheBytes = std::size_t{64} * 1024 * 1024;
  /** Threads loading height tiles. */
  int32_t heightThreads = 2;
  /**
   * After a web elevation source failed to deliver (part of) a tile, it is
   * asked for again when still wanted this long after.
   */
  std::chrono::milliseconds heightsRetryDelay{30000};
  /** Budget of tile textures and meshes on the GPU (common use: 96 MB). */
  std::size_t gpuBytes = std::size_t{96} * 1024 * 1024;
  /** Most imagery tiles uploaded to the GPU per frame, all sources. */
  int32_t uploadsPerFrame = 8;
  /** Most tile meshes built per frame. */
  int32_t meshBuildsPerFrame = 32;
  /**
   * Draw composite groups offscreen and fade them as one image. When
   * false (the software quality tier), a group's opacity multiplies into
   * its layers instead.
   */
  bool groupCompositing = true;
  /**
   * Coarsest tiles drawn on the flat map and during the change to it
   * (TileSelectionSettings::minimumMapLevel): level 2 tiles are 45° wide,
   * so a grid segment is 2.8°, which keeps the unrolling globe smooth.
   * Where the finished map needs finer geometry the selection refines by
   * TileSelectionSettings::maximumMapGeometryErrorPx.
   */
  int32_t minimumMapLevel = 2;
  /**
   * When the camera moves too fast for detail to be worth fetching: then
   * only coarse stand-ins are requested until it settles.
   */
  MotionHoldSettings motion;
  /**
   * The time now, seconds of a steady clock (tests set their own; by
   * default std::chrono::steady_clock).
   */
  std::function<double()> clock;
};

/** One imagery layer to draw, bottom to top. */
struct ImageryLayerDraw {
  /** The source; layers with the same provider share its tiles. */
  std::shared_ptr<ImageryProvider> provider;
  /** Opacity within its group (or overall without one). */
  double alpha = 1.0;
  /** Index into the group opacities, or −1. Group members are contiguous. */
  int32_t group = -1;
};

/** The ground's height at a point (TileRenderer::groundHeight()). */
struct GroundHeight {
  /** Height above the WGS 84 ellipsoid, metres. */
  double ellipsoidalM = 0.0;
  /** Sea level (the geoid) above the ellipsoid there, metres. */
  double seaLevelM = 0.0;
  /** Returns the height above sea level, metres. */
  double aboveSeaLevelM() const { return ellipsoidalM - seaLevelM; }
  /** The level of the heights it came from (finer is more exact). */
  int32_t level = 0;
};

/** What the last frame did, for the debug overlay and tests. */
struct TileStatistics {
  /** Tiles drawn (geometry). */
  int32_t rendered = 0;
  /** Tiles the selection visited. */
  int32_t visited = 0;
  /** Imagery tiles requested from the loaders. */
  int32_t requested = 0;
  /** Imagery tiles uploaded this frame. */
  int32_t uploaded = 0;
  /** Imagery tiles on the GPU. */
  int32_t resident = 0;
  /** Bytes on the GPU (textures and meshes). */
  std::size_t gpuBytes = 0;
  /** Deepest level drawn. */
  int32_t deepestLevel = -1;
  /** Draw calls for tiles (a tile is drawn once per batch of 8 layers). */
  int32_t drawCalls = 0;
  /** Composite groups drawn offscreen. */
  int32_t groupsComposited = 0;
  /**
   * Coarse stand-ins not requested because the tile already shows an
   * image at least as fine.
   */
  int32_t standInsSkipped = 0;
  /**
   * Layers' tiles not requested, counted per drawn tile and layer: an
   * opaque layer above hides them there, or the layer is fully
   * transparent.
   */
  int32_t hiddenSkipped = 0;
  /** True if detail was held back this frame: the camera moves fast. */
  bool detailHeld = false;
};

/**
 * Selects the quadtree tiles for the camera and draws the imagery layers
 * on them.
 *
 * Geometry and imagery are separate. Tile meshes depend only on the key,
 * so they are built on the render thread as the selection asks for them,
 * and the selection refines as soon as they exist. Each imagery source
 * (one per provider, shared by every layer using it) has its own loader
 * and GPU textures; for each drawn tile a layer uses its own image if it
 * is loaded, else the nearest loaded ancestor's, stretched with a texture
 * transform, so layers sharpen as their tiles arrive and a change of
 * order or opacity shows in the next frame.
 *
 * Layers are blended bottom to top in the tile fragment shader, up to 8
 * per draw (a tile is drawn again for each further 8). Images in Web
 * Mercator (a WMS server without EPSG:4326) are reprojected per pixel
 * there: each fragment's latitude becomes a row of the image through the
 * projection's GLSL (see docs/design/wms.md). A composite group
 * is drawn into an offscreen target and faded onto the scene as one
 * image. See docs/design/tiling.md and docs/design/layer-model.md.
 *
 * Every vertex has two positions, on the globe and on the flat map, and
 * the vertex shader blends them by the camera's morph factor: the globe
 * position is stored in the mesh; the map position is computed from the
 * vertex's longitude and latitude by the projection's GLSL. On the map,
 * tiles near the edge where the world wraps around are drawn once on each
 * side. On the finished map of a cylindrical projection a tile is a
 * rectangle, drawn as one column of quads (tileMeshStripIndices()), which
 * costs software renderers a twentieth of the triangles. While the morph
 * factor is above 0, or terrain is shown, there is no ray-cast globe
 * under the tiles, so drawBase() draws the surface colour on them first,
 * and drawGraticule() the graticule. See docs/design/morph.md.
 *
 * Expects the globe's "Frame" (binding 0) and "Globe" (binding 1) uniform
 * blocks; draw() re-binds them through a callback after switching
 * targets.
 *
 * @renderthread
 */
class TileRenderer
{
public:
  /** Creates a renderer drawing through @p device. */
  explicit TileRenderer(RenderDevice& device,
                        const TileRendererSettings& settings = {});

  /** Stops the loaders and releases GPU resources. */
  ~TileRenderer();

  TileRenderer(const TileRenderer&) = delete;
  TileRenderer& operator=(const TileRenderer&) = delete;
  TileRenderer(TileRenderer&&) = delete;
  TileRenderer& operator=(TileRenderer&&) = delete;

  /** Creates shaders and shared buffers; false and @p errorString on failure.
   */
  bool initialise(QString* errorString);

  /**
   * Sets the imagery layers, bottom to top, and the opacities of their
   * composite groups. Sources no longer used are dropped with their tiles.
   */
  void setLayers(const std::vector<ImageryLayerDraw>& layers,
                 const std::vector<double>& groupAlphas);

  /** Shows only @p provider at full opacity (or nothing if null). */
  void setImageryProvider(std::shared_ptr<ImageryProvider> provider);

  /** Turns composite groups on or off (see TileRendererSettings). */
  void setGroupCompositing(bool enabled);

  /**
   * Sets the terrain's source (null for none). While there is one, its
   * heights are loaded for every tile drawn and built into the meshes,
   * whether the terrain is shown or not, so that setTerrain() needs no new
   * meshes. Drops the meshes built so far. See docs/design/terrain.md.
   */
  void setElevationProvider(std::shared_ptr<ElevationProvider> provider);

  /**
   * Shows the terrain (if there is a source) with @p exaggeration, or the
   * plain ellipsoid. The vertex shader does it (FrameBlock::terrain).
   */
  void setTerrain(bool visible, double exaggeration);

  /** Returns true if the terrain is shown (there is a source and it's on). */
  bool terrainShown() const;

  /** Returns true if the tiles are drawn as strips for @p camera. */
  bool drawsStrips(const Camera& camera) const;

  /** Returns the vertical exaggeration. */
  double exaggeration() const { return m_exaggeration; }

  /**
   * Returns how far below the ellipsoid the tiles chosen by the last
   * prepare() can lie, in metres: their meshes are flat between grid
   * lines (see tileSurfaceSagM()). 0 when no tile is drawn.
   */
  double surfaceSagM() const;

  /**
   * Returns the height above the ellipsoid the surface is drawn at, at
   * (@p latDeg, @p lonDeg) on the globe (exaggerated, the sea floor at sea
   * level), from the finest heights loaded there; 0 without terrain;
   * nothing where none are loaded yet. For picking and keeping the camera
   * above ground.
   */
  std::optional<double> terrainHeightM(double latDeg, double lonDeg);

  /**
   * Returns a number that changes whenever heights are loaded, so that
   * terrainHeightM() may have changed: the camera is then kept above it
   * again.
   */
  uint64_t heightsGeneration() const { return m_heightsGeneration; }

  /**
   * Returns the ground's real height at (@p latDeg, @p lonDeg) (not
   * exaggerated, the sea floor too) from the finest heights loaded there,
   * shown or not; nothing without a source or before any have loaded.
   * For the height readout.
   */
  std::optional<GroundHeight> groundHeight(double latDeg, double lonDeg);

  /**
   * Sets the function called (on a worker thread) when imagery tiles
   * finish loading, so the application can schedule a frame.
   */
  void setTilesReadyCallback(std::function<void()> callback);

  /**
   * Selects tiles, builds meshes, uploads finished imagery, requests what
   * is missing and evicts over budget, for @p camera. Outside a pass.
   */
  void prepare(const Camera& camera);

  /**
   * Draws the layers on the selected tiles inside @p mainPass (begun by
   * the caller). Composite groups leave and resume that pass; after each
   * resumption @p rebindUniforms is called to bind the Frame and Globe
   * blocks again. Ends inside @p mainPass.
   *
   * With @p withBase true the surface colour is drawn under the layers
   * (see drawBase()), in the same draws where it can be; pass it while
   * the camera's morph factor is above 0, unless drawBase() was called
   * already.
   */
  void draw(const PassDesc& mainPass,
            const std::function<void()>& rebindUniforms, bool withBase);

  /**
   * Draws the plain surface colour on the selected tiles, inside the
   * current pass. Only while the camera's morph factor is above 0 or
   * terrain is shown (otherwise the globe itself is ray-cast, not made of
   * tiles); does nothing otherwise.
   * Needed on its own only when something goes between the surface and
   * the layers; otherwise draw() does it without drawing the tiles twice.
   */
  void drawBase();

  /**
   * Draws the graticule on the selected tiles, inside the current pass,
   * with the "Graticule" uniform block bound by the caller, on the ground
   * when terrain is shown. Only while the camera's morph factor is above
   * 0 or terrain is shown; does nothing otherwise.
   */
  void drawGraticule();

  /**
   * Darkens the night side on the tiles, as drawGraticule() draws the
   * graticule, with the "Night" uniform block bound (at graticuleBinding)
   * by the caller.
   */
  void drawNight();

  /**
   * Returns true while frames are needed without input: tiles loading or
   * waiting for upload, or meshes still to build.
   */
  bool isBusy() const;

  /** Returns the statistics of the last prepare() and draw(). */
  const TileStatistics& statistics() const { return m_statistics; }

  /** Returns the number of distinct imagery sources (shared providers). */
  int32_t sourceCount() const { return static_cast<int32_t>(m_sources.size()); }

private:
  /**
   * Returns true if @p key's mesh is there, building it if @p builds
   * allows (or its parent was split last frame); counts @p builds down.
   */
  bool meshReady(TileKey key, int32_t& builds);
  bool imagesReadyToMerge(TileKey key) const;
  struct GpuMesh;
  struct GpuImage;
  struct Source;
  struct Layer {
    Source* source = nullptr;
    double alpha = 1.0;
    int32_t group = -1;
  };
  struct DrawTile;
  struct LayerImage;
  /** A run of layers, by index into m_layers. */
  struct LayerRange {
    std::size_t first = 0;
    std::size_t count = 0;
  };

  void uploadImages();
  void buildMeshes(const std::vector<TileLoadRequest>& wanted,
                   const std::vector<TileKey>& rebuild, int32_t budget);
  void uploadMesh(TileKey key);
  void takeHeights();
  void requestHeights(const Camera& camera, const TileSelection& selection);
  std::shared_ptr<const HeightTile> heightsFor(TileKey key, bool exact);
  std::vector<TileKey> meshesToRebuild();
  int32_t bestHeightsLevel(TileKey key);
  void sizeSkirts();
  void applySelectionSettings();
  void requestImages(const Camera& camera);
  bool requestCoarserImage(Source& source, TileKey key,
                           std::unordered_set<TileKey, TileKeyHash>& seen,
                           std::vector<TileLoadRequest>& requests) const;
  void requestSourceImage(Source& source, TileKey wanted,
                          std::unordered_set<TileKey, TileKeyHash>& seen,
                          std::vector<TileLoadRequest>& requests);
  static TileKey sourceKey(const Source& source, TileKey key);
  double effectiveAlpha(const Layer& layer) const;
  bool hidesBelow(const Layer& layer, TileKey tile) const;
  std::unordered_map<const Source*, std::vector<bool>>
  neededImages(const std::vector<TileKey>& drawn);
  bool showsFinerThanStandIn(Source& source, TileKey key,
                             int32_t coarseLevel) const;
  void requestMergingImages(Source& source, const std::vector<TileKey>& merging,
                            std::unordered_set<TileKey, TileKeyHash>& seen,
                            std::vector<TileLoadRequest>& requests);
  void requestSourceImages(Source& source, const std::vector<TileKey>& drawn,
                           const std::vector<bool>& wantedHere,
                           const std::vector<TileKey>& merging,
                           bool holdDetail);
  void bindImages();
  static void setMercatorImage(LayerImage& image, TileKey imageKey);
  void evict();
  double layerAlpha(const Layer& layer, bool hasImage) const;
  std::vector<bool> writeBatchUniforms(LayerRange batch, bool base);
  void drawLayers(LayerRange layers, bool withBase);
  void drawPlain(const Pipeline& pipeline, bool withSkirts = true);
  void composite(double alpha);

  RenderDevice& m_device;
  TileRendererSettings m_settings;
  std::function<void()> m_callback;
  TileSelector m_selector;

  std::unique_ptr<ShaderProgram> m_shader;
  std::unique_ptr<Pipeline> m_pipeline;
  std::unique_ptr<ShaderProgram> m_graticuleShader;
  std::unique_ptr<Pipeline> m_graticulePipeline;
  std::unique_ptr<ShaderProgram> m_nightShader;
  std::unique_ptr<Pipeline> m_nightPipeline;
  std::unique_ptr<ShaderProgram> m_compositeShader;
  std::unique_ptr<Pipeline> m_compositePipeline;
  std::unique_ptr<GpuBuffer> m_indices;
  int32_t m_indexCount = 0;
  /** The first of m_indices' indices: the grid, without the skirt. */
  int32_t m_gridIndexCount = 0;
  std::unique_ptr<GpuBuffer> m_stripIndices;
  int32_t m_stripIndexCount = 0;
  bool m_drawStrips = false;
  void setTileIndexBuffer();
  int32_t tileIndexCount() const;
  std::unique_ptr<GpuTexture> m_emptyTexture;
  std::unique_ptr<GpuBuffer> m_tileUniforms;
  std::size_t m_tileUniformStride = 0;
  std::size_t m_tileUniformCapacity = 0;
  std::unique_ptr<GpuBuffer> m_compositeUniforms;
  std::unique_ptr<RenderTarget> m_groupTarget;

  std::unordered_map<TileKey, std::unique_ptr<GpuMesh>, TileKeyHash> m_meshes;
  /** What the last selection split (see TileSelectionMemory). */
  TileSelectionMemory m_refined;
  /**
   * Tiles the last selection kept split until their own images are here
   * (TileSelection::merging).
   */
  std::vector<TileKey> m_merging;
  std::shared_ptr<ElevationProvider> m_elevation;
  std::unique_ptr<HeightTileLoader> m_heightLoader;
  LruCache<TileKey, std::shared_ptr<const HeightTile>, TileKeyHash> m_heights;
  /** Incomplete heights → when to ask for them again. */
  std::unordered_map<TileKey, std::chrono::steady_clock::time_point,
                     TileKeyHash>
      m_heightsRetry;
  /** Keys the source has no heights for. */
  std::unordered_set<TileKey, TileKeyHash> m_noHeights;
  bool m_terrainVisible = false;
  /** Deepest level of the heights in m_heights (where lookups start). */
  int32_t m_deepestHeights = 0;
  uint64_t m_heightsGeneration = 0;
  double m_exaggeration = 1.0;
  int32_t m_imageryDeepestLevel = 0;
  int32_t m_imageryTileSizePx = 256;
  std::vector<std::unique_ptr<Source>> m_sources;
  std::vector<Layer> m_layers;
  std::vector<double> m_groupAlphas;
  std::vector<DrawTile> m_drawTiles;
  bool m_meshesPending = false;
  /** The last requests asked for a coarser image in place of a missing one. */
  bool m_seekingCoarser = false;
  MotionHold m_motion;
  double m_morph = 0.0;
  std::uint64_t m_frame = 0;
  std::size_t m_meshBytes = 0;
  TileStatistics m_statistics;
};

} // namespace ts

#endif // TS_GLOBE_TILERENDERER_H
