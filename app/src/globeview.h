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
 * The 3D globe view widget.
 */
#ifndef TS_APP_GLOBEVIEW_H
#define TS_APP_GLOBEVIEW_H

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QMetaType>
#include <QOpenGLWidget>
#include <QPoint>
#include <QPointF>
#include <QPolygonF>
#include <QString>
#include <QStringList>
#include <QTimer>

#include "labelimage.h"
#include "navigationoverlay.h"
#include "ts/camera/cameracontroller.h"
#include "ts/geo/geodetic.h"
#include "ts/globe/globerenderer.h"
#include "ts/globe/layerstackdraws.h"
#include "ts/globe/tilerenderer.h"
#include "ts/kml/kmldocument.h"
#include "ts/perf/frametimestats.h"
#include "ts/regions/regiongeometry.h"
#include "ts/render/framepacer.h"
#include "ts/render/renderdevice.h"

class QKeyEvent;
class QMouseEvent;
class QTimer;
class QPainter;
class QWheelEvent;

namespace ts
{

class GlRenderDevice;
class GlobeRenderer;
class Projection;

/** How the heights of shapes drawn over the view are measured. */
enum class OverlayHeight : uint8_t {
  /** On the ground (the terrain where shown); heights ignored. */
  Ground,
  /** Above the ground (the terrain where shown). */
  Relative,
  /** Above sea level (the ellipsoid). */
  Absolute
};

/**
 * An icon with its label drawn on the screen at a place (KML placemarks):
 * upright on the globe, the maps and through the morph.
 */
struct BillboardDraw {
  /** Its height, metres (see height). */
  double heightM = 0.0;
  /** How heightM is measured. */
  OverlayHeight height = OverlayHeight::Ground;
  /** A stalk from the ground up to it, in stalkColor. */
  bool stalk = false;
  /** The stalk's colour. */
  QColor stalkColor = QColor(255, 255, 255);
  /** Its latitude, degrees. */
  double latDeg = 0.0;
  /** Its longitude, degrees. */
  double lonDeg = 0.0;
  /** The icon, already tinted; null for none. */
  QImage icon;
  /** Its size on the screen, logical pixels (the larger side). */
  double sizePx = 32.0;
  /** The point of the icon on the place, as fractions from the top left. */
  QPointF hotSpot{0.5, 1.0};
  /** Degrees clockwise from north (the icon turns, not the label). */
  double headingDeg = 0.0;
  /** The label; empty for none. */
  QString label;
  /** Its colour. */
  QColor labelColor = QColor(255, 255, 255);
  /** Its size as a factor of the normal; 0 hides it. */
  double labelScale = 1.0;
  /**
   * How opaque the icon, label and stalk are: the layer's opacity in the
   * tree; 0 hides it.
   */
  double opacity = 1.0;
};

/**
 * A line or polygon above the ground drawn over the view (KML), with walls
 * down to the ground if extruded. Not hidden by terrain in front of it.
 */
struct RaisedShapeDraw {
  /**
   * The line, or the polygon's outer boundary then its holes: longitude,
   * latitude (degrees) and height (metres, see height) per point.
   */
  std::vector<std::vector<Geodetic>> rings;
  /** How the heights are measured (Relative or Absolute). */
  OverlayHeight height = OverlayHeight::Absolute;
  /** Closed (a polygon or ring). */
  bool closed = false;
  /** A polygon: its top is filled with fill. */
  bool surface = false;
  /** Walls down to the ground, filled with fill. */
  bool walls = false;
  /** The line's colour; transparent for none. */
  QColor line;
  /** The line's width, pixels. */
  double widthPx = 1.0;
  /** The fill of the top and walls; transparent for none. */
  QColor fill;
};

/**
 * A point of a shape being edited (KML): a vertex to drag, or the middle
 * of an edge, which becomes a vertex when dragged.
 */
struct EditHandleDraw {
  /** Where it is. */
  LonLat at;
  /** True for the middle of an edge. */
  bool middle = false;
  /** True for the centre of a ground overlay (moves it whole): a cross. */
  bool centre = false;
  /**
   * True for the middle of a ground overlay's side (resizes it across
   * that side): a T, its bar along the side and its stem pointing in.
   */
  bool side = false;
  /** For a side: the handle it points towards (the centre). */
  int32_t towards = -1;
  /** For a side: a handle along the side from it (one of its corners). */
  int32_t along = -1;
};

/** A picture fixed to the screen over the view (a KML ScreenOverlay). */
struct ScreenOverlayDraw {
  /** The picture, already tinted. */
  QImage image;
  /** Where it goes (kmlScreenRect()). */
  KmlScreenPlacement placement;
  /** Higher ones are drawn over lower ones. */
  int32_t drawOrder = 0;
  /** How opaque it is: the layer's opacity in the tree. */
  double opacity = 1.0;
};

/**
 * Shows the globe and turns mouse and keyboard input into camera motion.
 *
 * Renders only when something changes: input, or camera motion that
 * continues on its own (inertia, fly-to, held keys). While moving, frames
 * are paced to the screen's refresh rate (FramePacer); when still, no
 * timer runs and the view uses no CPU.
 *
 * Mouse: left drag pans (the grabbed point stays under the pointer); right
 * or middle drag, or Ctrl + left drag, turns and tilts; the wheel zooms at
 * the pointer; a double click flies to the point, closer. Keys: arrows or
 * W/A/S/D move, Page Up/Down or +/− zoom, Q/E turn, R/F tilt, Home goes
 * back to the start view.
 *
 * The view is the 3D globe or a flat map in one of the projections()
 * (setViewMode(), setMapProjection()); changing between them is animated.
 * The map looks straight down with north up, so there dragging and the
 * keys slide it and turning and tilting do nothing. A scale bar in the
 * bottom-left corner shows a ground distance at the centre of the view.
 *
 * For offline regions the view can draw a region's outline
 * (setRegionOutlines()) and let the user draw a new one
 * (startRegionDrawing()): a rectangle by dragging, or a polygon by
 * clicking its corners (double-click or Enter finishes, Backspace takes
 * the last corner back); Esc cancels. Right drags and the wheel still
 * move the camera meanwhile.
 *
 * @guithread
 */
class GlobeView : public QOpenGLWidget
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(GlobeView)

public:
  /** Creates the view. @param parent Usual QWidget parent. */
  explicit GlobeView(QWidget* parent = nullptr);

  /** Releases the GPU resources. */
  ~GlobeView() override;

  /** Returns the camera controller. */
  const CameraController& controller() const { return m_controller; }

  /** Returns the pose the view starts at and Home returns to. */
  static CameraPose homePose();

  /**
   * Returns true if the platform can show an OpenGL view: not the
   * offscreen or minimal platforms (headless runs), and OpenGL contexts
   * can be created. Free when Qt already made its global share context
   * (Qt::AA_ShareOpenGLContexts, as main() sets); otherwise creates and
   * discards a context.
   */
  static bool isOpenGlAvailable();

  /** Shows or hides the debug overlay (frame times, camera). */
  void setDebugOverlayVisible(bool visible);

  /** Returns true if the debug overlay is shown. */
  bool isDebugOverlayVisible() const { return m_overlayVisible; }

  /**
   * Sets the imagery layers drawn on the globe (from the layer tree, see
   * imageryDrawsForStack()). Shown in the next frame.
   */
  void setImageryDraws(const ImageryDraws& draws);

  /** Returns the number of imagery layers drawn. */
  int32_t imageryLayerCount() const
  {
    return static_cast<int32_t>(m_draws.layers.size());
  }

  /** Sets the vector layers (and the graticule), bottom to top. */
  void setVectorDraws(const std::vector<VectorLayerDraw>& draws);

  /** Sets the terrain (see elevationDrawForStack()). */
  void setElevationDraw(const ElevationDraw& draw);

  /** Returns true if terrain is shown. */
  bool terrainShown() const;

  /** Returns the number of vector layers drawn (the graticule included). */
  int32_t vectorLayerCount() const
  {
    return static_cast<int32_t>(m_vectorDraws.size());
  }

  /**
   * Sets the attributions shown in the bottom corner of the view while
   * their layers are on screen.
   */
  void setAttributions(const QStringList& attributions);

  /** Returns the attributions shown. */
  const QStringList& attributions() const { return m_attributions; }

  /** Shows or hides the attributions in the corner of the view. */
  void setAttributionsVisible(bool visible);

  /** Returns true if the attributions are shown (the default). */
  bool isAttributionsVisible() const { return m_attributionsVisible; }

  /** Returns what the tile renderer did in the last frame. */
  TileStatistics tileStatistics() const;

  /** Returns what the vector renderer did in the last frame. */
  VectorStatistics vectorStatistics() const;

  /** Returns the stored tiles of @p provider drawn in the last frame. */
  std::vector<TileKey> drawnVectorTiles(const FeatureProvider* provider) const;

  /**
   * Returns false where composite groups fall back to multiplied opacity
   * (software rendering), true otherwise.
   */
  bool isGroupCompositingAvailable() const;

  /**
   * Shows the globe or the flat map. @p animate true changes over about a
   * second (less on software renderers), false at once.
   */
  void setViewMode(ViewMode mode, bool animate);

  /** Returns what is shown (what is being changed to, during a change). */
  ViewMode viewMode() const { return m_controller.viewMode(); }

  /** Sets the projection of the flat map; null is ignored. */
  void setMapProjection(const Projection* projection);

  /** Returns the projection of the flat map. */
  const Projection* mapProjection() const;

  /** Returns how long an animated change of view mode takes, seconds. */
  double morphDurationS() const;

  /**
   * Shows or hides the on-screen navigation controls (shown by default);
   * hidden, their clicks go to the view.
   */
  void setNavigationControlsVisible(bool visible);

  /** Returns true if the navigation controls are shown. */
  bool isNavigationControlsVisible() const;

  /** Puts the navigation controls in @p corner of the view. */
  void setNavigationControlsCorner(OverlayCorner corner);

  /** Returns the navigation controls (never null). */
  NavigationOverlay* navigationOverlay() const { return m_navigation; }

  /** Returns what the navigation controls show of the camera now. */
  NavigationState navigationState() const;

  /** Shows or hides the scale bar. */
  void setScaleBarVisible(bool visible);

  /** Returns true if the scale bar is shown. */
  bool isScaleBarVisible() const { return m_scaleBarVisible; }

  /**
   * Returns the text of the scale bar as last drawn, e.g. "500 km"; empty
   * if it wasn't drawn.
   */
  const QString& scaleBarText() const { return m_scaleBarText; }

  /**
   * Sets the icons and labels drawn over the view (KML placemarks). They
   * are hidden behind the globe, and thinned where they crowd: one icon
   * per few pixels, labels that don't overlap, at most a few hundred.
   */
  void setBillboards(std::vector<BillboardDraw> billboards);

  /**
   * Sets the lines and polygons above the ground drawn over the view (KML),
   * nearest last; flat on the maps.
   */
  void setRaisedShapes(std::vector<RaisedShapeDraw> shapes);

  /**
   * Sets the handles of the shape being edited (none to stop): drawn on
   * the ground; left-dragging one moves it (handleDragged() as it goes,
   * handleMoved() when let go, handleDragCancelled() and back where it
   * was if Escape is pressed first), right-clicking a vertex asks for it
   * to go (handleDeleteRequested()). Shift or Ctrl, held at the press or
   * pressed at any time during the drag, counts as held until the drag
   * ends.
   */
  void setEditHandles(std::vector<EditHandleDraw> handles);

  /**
   * Moves the handles to @p positions (one per handle, else ignored)
   * without ending a drag: the others a dragged one moves with it.
   */
  void moveEditHandles(const std::vector<LonLat>& positions);

  /**
   * Draws @p image on the ground where @p box places it, over the imagery,
   * at @p opacity (its layer's), with its outline (a null image: the
   * outline only): a GroundOverlay being reshaped, its picture in @p crs
   * (KmlFeature::pictureCrs). Shown until clearGroundOverlayPreview().
   */
  void setGroundOverlayPreview(QImage image, const KmlLatLonBox& box,
                               double opacity = 1.0,
                               const QString& crs = QString());

  /** Stops drawing the ground overlay preview. */
  void clearGroundOverlayPreview();

  /** Returns true while a ground overlay preview is drawn (for tests). */
  bool hasGroundOverlayPreview() const { return m_overlayPreview.has_value(); }

  /** Returns the handles set. */
  const std::vector<EditHandleDraw>& editHandles() const
  {
    return m_editHandles;
  }

  /**
   * Drags handle @p index to @p to as the user would, with @p modifiers
   * held (for tests).
   */
  void dragHandle(int32_t index, LonLat to,
                  Qt::KeyboardModifiers modifiers = Qt::NoModifier);

  /** Sets the pictures fixed to the screen, drawn in order (KML). */
  void setScreenOverlays(std::vector<ScreenOverlayDraw> overlays);

  /** Returns the screen overlays set (for tests). */
  const std::vector<ScreenOverlayDraw>& screenOverlays() const
  {
    return m_screens;
  }

  /** Returns the raised shapes set (for tests). */
  const std::vector<RaisedShapeDraw>& raisedShapes() const { return m_raised; }

  /** Returns the vector layers drawn (for tests). */
  const std::vector<VectorLayerDraw>& vectorDraws() const
  {
    return m_vectorDraws;
  }

  /** Returns how many raised shapes the last frame drew (for tests). */
  int32_t raisedShapesDrawn() const { return m_raisedDrawn; }

  /**
   * Sets the round markers drawn on the GPU, instanced (satellites): at
   * their place on the globe, at the point below on the maps, hidden
   * behind the Earth by depth.
   */
  void setMarkers(std::vector<GlobeMarker> markers);

  /** Returns the markers set (for tests). */
  const std::vector<GlobeMarker>& markers() const { return m_markers; }

  /**
   * Sets the lines through space of @p group (0: satellite tracks and
   * footprints, 1: aircraft trails, 2: aircraft drop lines, 3: ship
   * trails, 4: course vectors); each group is uploaded on its own (see
   * GlobeRenderer::setSpaceLines()).
   */
  void setSpaceLines(std::vector<SpaceLine> lines, int32_t group = 0);

  /** Sets the time timed lines (trails) are drawn up to, Unix seconds. */
  void setSpaceLineTime(double timeS);

  /**
   * Returns the view as it is drawn now, at the screen's full resolution:
   * the globe or map with its layers, labels, scale bar and attributions,
   * but not the navigation controls (opaque, for File → Save Image).
   */
  QImage viewImage();

  /**
   * Sets the direction of the Sun from the Earth's centre (a unit vector,
   * ECEF axes), for day-and-night layers. Redraws only when a day-and-night
   * layer is drawn and the Sun has moved far enough to show (0.01°, about
   * 2.4 s of the Earth's turn), so a running clock costs few frames.
   */
  void setSunDirection(const Vec3& directionEcef);

  /** Returns the Sun's direction the view draws with. */
  const Vec3& sunDirection() const { return m_sunDirection; }

  /**
   * Sets the aircraft's markers and labels, drawn after the satellites'
   * (markerAt() counts them after the satellites' markers).
   */
  void setAircraft(std::vector<GlobeMarker> markers,
                   std::vector<BillboardDraw> labels);

  /**
   * Sets the ships' (and other AIS stations') markers and labels, drawn
   * after the aircraft's (markerAt() counts them after the aircraft's).
   */
  void setVessels(std::vector<GlobeMarker> markers,
                  std::vector<BillboardDraw> labels);

  /** Returns the ships' markers set (for tests). */
  const std::vector<GlobeMarker>& vesselMarkers() const
  {
    return m_vesselMarkers;
  }

  /** Returns the ships' labels set (for tests). */
  const std::vector<BillboardDraw>& vesselLabels() const
  {
    return m_vesselLabels;
  }

  /** Returns the aircraft's markers set (for tests). */
  const std::vector<GlobeMarker>& aircraftMarkers() const
  {
    return m_aircraftMarkers;
  }

  /** Returns the aircraft's labels set (for tests). */
  const std::vector<BillboardDraw>& aircraftLabels() const
  {
    return m_aircraftLabels;
  }

  /**
   * Sets the satellites' labels: billboards without icons, drawn before the
   * KML ones.
   */
  void setSatelliteLabels(std::vector<BillboardDraw> labels);

  /** Returns the satellites' labels set (for tests). */
  const std::vector<BillboardDraw>& satelliteLabels() const
  {
    return m_satelliteLabels;
  }

  /**
   * Returns the marker nearest @p positionPx within a few pixels of its
   * edge, −1 if none: satellites' first (markers()), then aircraft's
   * (aircraftMarkers(), counted on from markers().size()), then ships'
   * (vesselMarkers()).
   */
  int32_t markerAt(QPointF positionPx) const;

  /** Returns where @p marker is on the screen; nothing if hidden. */
  std::optional<QPointF> markerOnScreen(const GlobeMarker& marker) const;

  /** Returns the lines of @p group set (for tests). */
  const std::vector<SpaceLine>& spaceLines(int32_t group = 0) const
  {
    return m_spaceLines.at(static_cast<std::size_t>(group));
  }

  /** Returns how many line segments the last frame drew (for tests). */
  int32_t spaceSegmentsDrawn() const;

  /**
   * Returns true if the Earth (the ellipsoid) hides @p pointEcef from the
   * eye.
   */
  bool hiddenByEarth(const Vec3& pointEcef) const;

  /** Returns the billboards set (for tests). */
  const std::vector<BillboardDraw>& billboards() const { return m_billboards; }

  /** Returns how many billboards the last frame drew (for tests). */
  int32_t billboardsDrawn() const { return m_billboardsDrawn; }

  /** Returns how many labels the last frame drew (for tests). */
  int32_t labelsDrawn() const { return m_labelsDrawn; }

  /** Returns how many label images are kept (for tests). */
  int32_t labelImagesKept() const { return m_labelImages.size(); }

  /** Moves the camera to @p pose at once, stopping any motion. */
  void setPose(const CameraPose& pose);

  /**
   * Returns true while tiles are loading or waiting for upload (frames
   * keep coming until they are done).
   */
  bool isLoadingTiles() const;

  /** Flies back to homePose(). */
  void goHome();

  /** Flies to @p pose; @p durationS ≤ 0 picks the duration. */
  void flyTo(const CameraPose& pose, double durationS);

  /**
   * Returns why OpenGL could not be used, or an empty string if it
   * works (or hasn't been initialised yet).
   */
  const QString& errorString() const { return m_error; }

  /** Returns what the renderer runs on (empty before initialisation). */
  const RenderDeviceInfo& deviceInfo() const { return m_deviceInfo; }

  /** Returns the number of frames drawn so far. */
  int32_t framesRendered() const { return m_framesRendered; }

  /** How the user draws a region, see startRegionDrawing(). */
  enum class RegionDrawing {
    None,      ///< Not drawing.
    Rectangle, ///< Drag from corner to corner.
    Polygon,   ///< Click each corner; double-click or Enter finishes.
    Line,      ///< Click each point; double-click or Enter finishes.
  };

  /**
   * Lets the user draw a region with the left button (see the class
   * description); regionDrawn() or regionDrawingCancelled() follows.
   * RegionDrawing::None cancels drawing.
   */
  void startRegionDrawing(RegionDrawing mode);

  /** Returns how a region is being drawn (None when not). */
  RegionDrawing regionDrawing() const { return m_drawing; }

  /**
   * Draws @p points as a line over the globe (an elevation profile's
   * path; fewer than two: none), and a marker at @p marker if given.
   */
  void setProfileLine(const std::vector<LonLat>& points,
                      const std::optional<LonLat>& marker = std::nullopt);

  /** Returns the profile line drawn (setProfileLine()). */
  const std::vector<LonLat>& profileLine() const { return m_profileLine; }

  /** Draws the outlines of @p regions over the globe (none: nothing). */
  void setRegionOutlines(const std::vector<RegionGeometry>& regions);

  /** Returns the outlines being drawn. */
  const std::vector<RegionGeometry>& regionOutlines() const
  {
    return m_outlines;
  }

  /**
   * Returns the latitude/longitude rectangle around what the view shows
   * of the Earth, or nothing if the Earth isn't in view.
   */
  std::optional<RegionGeometry> visibleArea() const;

  /**
   * Returns the ground's height at the point under the pointer (as of the
   * last pointerPositionChanged()), or nothing if there are no heights
   * there or the pointer is off the globe.
   */
  std::optional<GroundHeight> pointerGround() const { return m_pointerGround; }

signals:
  /**
   * The point under the pointer changed. @p onGlobe is false when the
   * pointer is off the globe or outside the view; the angles are then
   * meaningless.
   */
  void pointerPositionChanged(bool onGlobe, double latDeg, double lonDeg);

  /** The camera moved; @p eyeHeightM is its height above the ellipsoid. */
  void cameraChanged(double eyeHeightM);

  /** setViewMode() changed what the view shows (or is changing to). */
  void viewModeChanged(ts::ViewMode mode);

  /** setMapProjection() changed the flat map's projection. */
  void mapProjectionChanged(const ts::Projection* projection);

  /** The user finished drawing a region (startRegionDrawing()). */
  void regionDrawn(const ts::RegionGeometry& region);

  /** The user finished drawing a line (RegionDrawing::Line). */
  void lineDrawn(const std::vector<ts::LonLat>& points);

  /**
   * The user clicked the globe or map at @p point (a press and release
   * without dragging, not part of a double click), where the view shows
   * @p degreesPerPixel of longitude per pixel. Not while drawing.
   */
  void pointClicked(ts::LonLat point, double degreesPerPixel);

  /**
   * The user right-clicked the globe or map at @p point (a press and
   * release without dragging, which would turn the view), at @p globalPx on
   * the screen; @p degreesPerPixel as pointClicked(). For a context menu.
   */
  void pointRightClicked(ts::LonLat point, double degreesPerPixel,
                         QPoint globalPx);

  /**
   * The user clicked marker @p index (setMarkers()); pointClicked() isn't
   * emitted then.
   */
  void markerClicked(int32_t index);

  /**
   * Edit handle @p index is being dragged and is at @p to now, with
   * @p modifiers held (emitted as the pointer moves, and as Shift or Ctrl
   * goes down, before handleMoved()): Shift resizes a ground overlay
   * about its centre, Ctrl on a corner turns it. Once pressed during the
   * drag, Shift and Ctrl stay in @p modifiers until it ends.
   */
  void handleDragged(int32_t index, ts::LonLat to,
                     Qt::KeyboardModifiers modifiers);

  /**
   * The user dragged edit handle @p index to @p to (setEditHandles()),
   * with @p modifiers held when letting go.
   */
  void handleMoved(int32_t index, ts::LonLat to,
                   Qt::KeyboardModifiers modifiers);

  /**
   * The user pressed Escape while dragging edit handle @p index: the
   * handles are back where they were, and nothing moved.
   */
  void handleDragCancelled(int32_t index);

  /** The user right-clicked vertex handle @p index: to delete it. */
  void handleDeleteRequested(int32_t index);

  /** The user cancelled drawing a region, or it was cancelled. */
  void regionDrawingCancelled();

protected:
  /** Creates the renderer. */
  void initializeGL() override;
  /** Updates the camera's viewport. */
  void resizeGL(int32_t widthPx, int32_t heightPx) override;
  /** Draws the globe and, if shown, the debug overlay. */
  void paintGL() override;
  /** Starts a pan or rotate drag. */
  void mousePressEvent(QMouseEvent* event) override;
  /** Continues a drag; updates the pointer readout. */
  void mouseMoveEvent(QMouseEvent* event) override;
  /** Ends a drag. */
  void mouseReleaseEvent(QMouseEvent* event) override;
  /** Flies to the point under the pointer. */
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  /** Zooms at the pointer. */
  void wheelEvent(QWheelEvent* event) override;
  /** Starts held-key motion. */
  void keyPressEvent(QKeyEvent* event) override;
  /** Stops held-key motion. */
  void keyReleaseEvent(QKeyEvent* event) override;
  /** Stops held-key motion when focus goes elsewhere. */
  void focusOutEvent(QFocusEvent* event) override;
  /** Clears the pointer readout. */
  void leaveEvent(QEvent* event) override;

private:
  /** The satellites' markers, then the aircraft's, then the ships'. */
  std::vector<GlobeMarker> allMarkers() const;

  double nowS() const;
  void requestFrame();
  void updateSurfaceHeight();
  void onFrameTimer();
  void connectNavigation();
  void navigationHeld(NavigationAction action, bool held);
  void navigationClicked(NavigationAction action);
  void setHeldMotion();
  void releaseGl();
  void updatePointerReadout();
  void drawBillboards();
  void drawRaisedShapes();
  void projectRing(const RaisedShapeDraw& shape,
                   const std::vector<Geodetic>& ring,
                   std::vector<std::optional<ScreenPoint>>& tops,
                   std::vector<std::optional<ScreenPoint>>& feet);
  std::optional<QPointF> billboardOnScreen(const BillboardDraw& billboard);
  void drawScreenOverlays();
  void drawEditHandles();
  /** Draws @p billboard's stalk from the ground up to @p at. */
  void drawBillboardStalk(QPainter& painter, const BillboardDraw& billboard,
                          QPointF at);
  /**
   * Re-emits handleDragged() if @p event is Shift or Ctrl going down
   * (@p down) for the first time in a handle drag; returns true if the
   * event is Shift or Ctrl during a drag (going up changes nothing).
   */
  bool handleDragModifierChanged(const QKeyEvent* event, bool down);
  /**
   * Adds Shift and Ctrl in @p held to the drag's latched modifiers and
   * returns them.
   */
  Qt::KeyboardModifiers latchDragModifiers(Qt::KeyboardModifiers held);
  /** Ends the handle drag, the handles back where it started. */
  void cancelHandleDrag();
  void drawGroundOverlayPreview();
  int32_t handleAt(QPointF positionPx);
  std::optional<QPointF> groundOnScreen(LonLat point);
  double groundHeightM(double latDeg, double lonDeg);
  Vec3 overlayEcef(double latDeg, double lonDeg, double heightM,
                   OverlayHeight height);
  void reportClick();
  double degreesPerPixelAt(QPointF positionPx, LonLat point);
  void drawOverlay();
  void drawAttributions();
  void drawScaleBar();
  void drawError();
  void drawRegions();
  void drawRegionInProgress(QPainter& painter) const;
  void drawRegionHint(QPainter& painter) const;
  void finishPolygon();
  /** Ends drawing a line, if it has two points. */
  void finishLine();
  /** Draws the profile's line and marker. */
  void drawProfileLine(QPainter& painter) const;
  std::optional<LonLat> pickLonLat(QPointF positionPx) const;
  std::vector<QPolygonF> outlineOnScreen(const std::vector<LonLat>& points,
                                         bool closed) const;

  CameraController m_controller;
  QMetaObject::Connection m_contextConnection;
  std::unique_ptr<GlRenderDevice> m_device;
  std::unique_ptr<GlobeRenderer> m_globe;
  ImageryDraws m_draws;
  std::vector<VectorLayerDraw> m_vectorDraws;
  ElevationDraw m_elevationDraw;
  QStringList m_attributions;
  bool m_attributionsVisible = true;
  RenderDeviceInfo m_deviceInfo;
  QString m_error;

  QElapsedTimer m_clock;
  QTimer m_frameTimer;
  FramePacer m_pacer;
  double m_lastAdvanceS = 0.0;
  bool m_animationClockRunning = false;
  uint32_t m_heldKeys = NoMotion;
  NavigationOverlay* m_navigation = nullptr;
  /** Motions held on the navigation controls, and since when. */
  uint32_t m_heldControls = NoMotion;
  double m_controlsHeldSinceS = 0.0;

  bool m_pointerInside = false;
  QPointF m_pointerPx;
  std::optional<GroundHeight> m_pointerGround;

  bool m_overlayVisible = false;
  bool m_scaleBarVisible = true;
  QString m_scaleBarText;
  FrameTimeStats m_cpuFrameStats;
  FrameTimeStats m_intervalStats;
  double m_lastFrameStartS = -1.0;
  int32_t m_framesRendered = 0;
  /** The globe's heightsGeneration() the camera was last kept above. */
  uint64_t m_heightsGeneration = 0;

  RegionDrawing m_drawing = RegionDrawing::None;
  std::vector<LonLat> m_profileLine;
  std::optional<LonLat> m_profileMarker;
  /** Corners drawn so far (a rectangle's first corner, a polygon's). */
  std::vector<LonLat> m_drawnPoints;
  /** True while dragging out a rectangle. */
  bool m_drawingDrag = false;
  std::vector<BillboardDraw> m_billboards;
  std::vector<GlobeMarker> m_markers;
  std::vector<BillboardDraw> m_satelliteLabels;
  std::vector<GlobeMarker> m_aircraftMarkers;
  std::vector<BillboardDraw> m_aircraftLabels;
  std::vector<GlobeMarker> m_vesselMarkers;
  std::vector<BillboardDraw> m_vesselLabels;
  std::array<std::vector<SpaceLine>, GlobeRenderer::spaceLineGroups>
      m_spaceLines;
  double m_spaceLineTimeS = 0.0;
  /** The Sun's direction drawn with (ECEF). */
  Vec3 m_sunDirection{1.0, 0.0, 0.0};
  std::vector<RaisedShapeDraw> m_raised;
  std::vector<ScreenOverlayDraw> m_screens;
  std::vector<EditHandleDraw> m_editHandles;
  /** The handle being dragged, -1 for none. */
  int32_t m_dragHandle = -1;
  /** Shift and Ctrl pressed at any time in the drag. */
  Qt::KeyboardModifiers m_dragModifiers;
  /** Where the handles were when the drag started. */
  std::vector<LonLat> m_dragStart;

  /** A ground overlay being reshaped (setGroundOverlayPreview()). */
  struct OverlayPreview {
    QImage image;
    KmlLatLonBox box;
    double opacity = 1.0;
    QString crs;
  };
  /** The ground overlay preview drawn, if any. */
  std::optional<OverlayPreview> m_overlayPreview;
  int32_t m_raisedDrawn = 0;
  int32_t m_billboardsDrawn = 0;
  int32_t m_labelsDrawn = 0;
  /** The labels, drawn once each by the raster engine. */
  LabelImageCache m_labelImages;
  /** Where a left press that may become a click was. */
  std::optional<QPointF> m_clickPressPx;
  /** Where the right button went down, until the pointer moves away. */
  std::optional<QPointF> m_rightPressPx;
  /** Waits out a double click before reporting a click. */
  QTimer* m_clickTimer = nullptr;
  /** Where the click to report was. */
  QPointF m_clickPx;
  std::vector<RegionGeometry> m_outlines;
};

} // namespace ts

// For queued connections and QSignalSpy (Qt 5 needs it declared).
Q_DECLARE_METATYPE(ts::RegionGeometry)
Q_DECLARE_METATYPE(std::vector<ts::LonLat>)
Q_DECLARE_METATYPE(ts::LonLat)

#endif // TS_APP_GLOBEVIEW_H
