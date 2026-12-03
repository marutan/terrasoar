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

#include "globeview.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_set>
#include <utility>

#include <QFocusEvent>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLineF>
#include <QLocale>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QStringList>
#include <QStyleHints>
#include <QSurfaceFormat>
#include <QTimer>
#include <QTransform>
#include <QWheelEvent>

#include "ts/camera/scalebar.h"
#include "ts/geo/ellipsoid.h"
#include "ts/geo/geodesic.h"
#include "ts/geo/geodetic.h"
#include "ts/geo/geoformat.h"
#include "ts/globe/globerenderer.h"
#include "ts/globe/tilerenderer.h"
#include "ts/kml/kmloverlays.h"
#include "ts/maths/angles.h"
#include "ts/maths/ray.h"
#include "ts/projection/projection.h"
#include "ts/providers/tileprovider.h"
#include "ts/render/glrenderdevice.h"

namespace ts
{

namespace
{

/** How far the pointer may move between press and release of a click. */
constexpr double clickSlopPx = 4.0;

/** Range factor for a double click: fly three times closer. */
constexpr double doubleClickZoom = 1.0 / 3.0;

/** The change between globe and map on a software renderer, seconds:
 *  shorter, since every frame of it is expensive there. */
constexpr double softwareMorphDurationS = 0.5;

/** Longest scale bar, logical pixels. */
constexpr double scaleBarMaximumWidthPx = 140.0;

/** Wheel angle of one notch, in eighths of a degree (Qt's unit). */
constexpr double wheelNotch = 120.0;

/** Brings a longitude difference into [−180°, 180°]: the short way round. */
double shortLonDelta(double deltaDeg)
{
  const double delta = std::fmod(deltaDeg, 360.0);
  if (delta > 180.0) {
    return delta - 360.0;
  }
  return delta < -180.0 ? delta + 360.0 : delta;
}

/**
 * Where the surface point (@p latDeg, @p lonDeg) is on the screen, or
 * nothing if it is behind the globe (or the eye).
 */
std::optional<QPointF> visibleOnScreen(const Camera& camera, double latDeg,
                                       double lonDeg)
{
  if (camera.morph() == 0.0) {
    const Vec3 point = geodeticToEcef(Geodetic{latDeg, lonDeg, 0.0});
    if (dot(point - camera.eyeEcef(), point) >= 0.0) {
      return std::nullopt;
    }
  }
  const std::optional<ScreenPoint> screen =
      camera.projectGeodetic(latDeg, lonDeg);
  if (!screen) {
    return std::nullopt;
  }
  return QPointF(screen->xPx, screen->yPx);
}

QPointF eventPosition(const QMouseEvent* event)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
  return event->position();
#else
  return event->localPos();
#endif
}

/** Returns the CameraMotion flag a key drives, or NoMotion. */
uint32_t keyMotion(int32_t key)
{
  switch (key) {
  case Qt::Key_Up:
  case Qt::Key_W:
    return MoveForward;
  case Qt::Key_Down:
  case Qt::Key_S:
    return MoveBackward;
  case Qt::Key_Left:
  case Qt::Key_A:
    return MoveLeft;
  case Qt::Key_Right:
  case Qt::Key_D:
    return MoveRight;
  case Qt::Key_PageUp:
  case Qt::Key_Plus:
  case Qt::Key_Equal:
    return ZoomIn;
  case Qt::Key_PageDown:
  case Qt::Key_Minus:
    return ZoomOut;
  case Qt::Key_Q:
    return TurnLeft;
  case Qt::Key_E:
    return TurnRight;
  case Qt::Key_R:
    return TiltUp;
  case Qt::Key_F:
    return TiltDown;
  case Qt::Key_Space:
    return MoveUp;
  case Qt::Key_C:
    return MoveDown;
  default:
    return NoMotion;
  }
}

} // namespace

GlobeView::GlobeView(QWidget* parent)
    : QOpenGLWidget(parent), m_navigation(new NavigationOverlay(this)),
      m_clickTimer(new QTimer(this))
{
  setObjectName(QStringLiteral("globeView"));
  // Qt 5 needs the type registered by name for queued connections and
  // QSignalSpy.
  qRegisterMetaType<ts::RegionGeometry>("ts::RegionGeometry");
  qRegisterMetaType<std::vector<ts::LonLat>>("std::vector<ts::LonLat>");
  qRegisterMetaType<ts::LonLat>("ts::LonLat");
  m_clickTimer->setSingleShot(true);
  connect(m_clickTimer, &QTimer::timeout, this, &GlobeView::reportClick);
  connectNavigation();
  QSurfaceFormat format = QSurfaceFormat::defaultFormat();
  format.setRenderableType(QSurfaceFormat::OpenGL);
  format.setVersion(3, 3);
  format.setProfile(QSurfaceFormat::CoreProfile);
  format.setDepthBufferSize(24);
  // The globe, graticule and markers are antialiased in their shaders, so
  // multisampling isn't needed yet (it would cost software renderers most).
  format.setSamples(0);
  format.setSwapInterval(1);
  setFormat(format);

  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setMinimumSize(64, 64);

  m_clock.start();
  m_frameTimer.setSingleShot(true);
  m_frameTimer.setTimerType(Qt::PreciseTimer);
  connect(&m_frameTimer, &QTimer::timeout, this, &GlobeView::onFrameTimer);

  m_controller.setPose(homePose());
}

GlobeView::~GlobeView()
{
  // ~QOpenGLWidget destroys the context after this destructor; its
  // aboutToBeDestroyed must not call back into the half-destroyed view.
  disconnect(m_contextConnection);
  releaseGl();
}

CameraPose GlobeView::homePose()
{
  return CameraPose{20.0, 10.0, 2.0e7, 0.0, 0.0};
}

bool GlobeView::isOpenGlAvailable()
{
  // These platforms may create bare contexts (offscreen does through GLX
  // when a display is set) but can't compose a QOpenGLWidget into a
  // window; Qt 6.4 crashes trying. Qt checks that capability only through
  // private API.
  const QString platform = QGuiApplication::platformName();
  if (platform == QLatin1String("offscreen") ||
      platform == QLatin1String("minimal")) {
    return false;
  }
  if (QOpenGLContext::globalShareContext() != nullptr) {
    return true;
  }
  QOpenGLContext context;
  return context.create();
}

double GlobeView::nowS() const
{
  return static_cast<double>(m_clock.nsecsElapsed()) * 1e-9;
}

void GlobeView::setDebugOverlayVisible(bool visible)
{
  if (m_overlayVisible != visible) {
    m_overlayVisible = visible;
    update();
  }
}

void GlobeView::goHome()
{
  flyTo(homePose(), 0.0);
}

void GlobeView::setImageryDraws(const ImageryDraws& draws)
{
  m_draws = draws;
  if (m_globe) {
    makeCurrent();
    m_globe->setImageryLayers(m_draws.layers, m_draws.groupAlphas);
    doneCurrent();
  }
  update();
}

void GlobeView::setVectorDraws(const std::vector<VectorLayerDraw>& draws)
{
  m_vectorDraws = draws;
  if (m_globe) {
    makeCurrent();
    m_globe->setVectorLayers(m_vectorDraws);
    doneCurrent();
  }
  update();
}

void GlobeView::setElevationDraw(const ElevationDraw& draw)
{
  m_elevationDraw = draw;
  if (m_globe) {
    makeCurrent();
    m_globe->setElevationProvider(m_elevationDraw.provider);
    m_globe->setTerrain(m_elevationDraw.visible, m_elevationDraw.exaggeration);
    m_globe->setHillshade(m_elevationDraw.hillshade ? 1.0 : 0.0);
    doneCurrent();
  }
  updateSurfaceHeight();
  update();
}

bool GlobeView::terrainShown() const
{
  return m_globe && m_globe->terrainShown();
}

void GlobeView::updateSurfaceHeight()
{
  // Picking and the camera's floor follow the terrain while it is shown.
  if (m_globe && m_globe->terrainShown()) {
    m_controller.setSurfaceHeight([this](double latDeg, double lonDeg) {
      return m_globe ? m_globe->terrainHeightM(latDeg, lonDeg)
                     : std::optional<double>();
    });
  } else {
    m_controller.setSurfaceHeight({});
  }
}

void GlobeView::setAttributions(const QStringList& attributions)
{
  if (m_attributions != attributions) {
    m_attributions = attributions;
    update();
  }
}

TileStatistics GlobeView::tileStatistics() const
{
  return m_globe ? m_globe->tileStatistics() : TileStatistics();
}

VectorStatistics GlobeView::vectorStatistics() const
{
  return m_globe ? m_globe->vectorStatistics() : VectorStatistics();
}

std::vector<TileKey>
GlobeView::drawnVectorTiles(const FeatureProvider* provider) const
{
  return m_globe ? m_globe->drawnVectorTiles(provider) : std::vector<TileKey>();
}

bool GlobeView::isGroupCompositingAvailable() const
{
  return !m_deviceInfo.softwareRenderer;
}

void GlobeView::setViewMode(ViewMode mode, bool animate)
{
  if (mode == m_controller.viewMode()) {
    return;
  }
  m_controller.setViewMode(mode, animate ? morphDurationS() : 0.0);
  emit viewModeChanged(mode);
  requestFrame();
  update();
}

void GlobeView::setMapProjection(const Projection* projection)
{
  if (projection == nullptr || projection == mapProjection()) {
    return;
  }
  m_controller.setMapProjection(projection);
  emit mapProjectionChanged(projection);
  update();
}

const Projection* GlobeView::mapProjection() const
{
  // The one chosen (the ARC zones following the view, say), not the zone
  // drawn now.
  return m_controller.camera().requestedMapProjection();
}

double GlobeView::morphDurationS() const
{
  return m_deviceInfo.softwareRenderer
             ? softwareMorphDurationS
             : CameraController::defaultMorphDurationS;
}

void GlobeView::setScaleBarVisible(bool visible)
{
  if (m_scaleBarVisible != visible) {
    m_scaleBarVisible = visible;
    update();
  }
}

void GlobeView::setAttributionsVisible(bool visible)
{
  if (m_attributionsVisible != visible) {
    m_attributionsVisible = visible;
    update();
  }
}

// --- Navigation controls
// ---------------------------------------------------------

namespace
{

/** The motion flag a navigation action drives. */
uint32_t actionMotion(NavigationAction action)
{
  switch (action) {
  case NavigationAction::PanUp:
    return MoveForward;
  case NavigationAction::PanDown:
    return MoveBackward;
  case NavigationAction::PanLeft:
    return MoveLeft;
  case NavigationAction::PanRight:
    return MoveRight;
  case NavigationAction::ZoomIn:
    return ZoomIn;
  case NavigationAction::ZoomOut:
    return ZoomOut;
  case NavigationAction::TurnLeft:
    return TurnLeft;
  case NavigationAction::TurnRight:
    return TurnRight;
  case NavigationAction::TiltUp:
    return TiltUp;
  case NavigationAction::MoveUp:
    return MoveUp;
  case NavigationAction::MoveDown:
    return MoveDown;
  case NavigationAction::TiltDown:
    break;
  }
  return TiltDown;
}

/** The nearest the zoom slider goes, metres of range. */
constexpr double sliderNearestRangeM = 100.0;

/** How far a click on a pan arrow moves: this much of the view's height. */
constexpr double panClickViewFraction = 0.25;

/** How long the step of a click takes, seconds. */
constexpr double clickFlightS = 0.35;

/** How much faster held arrows move each second they are held. */
constexpr double panSpeedUpPerS = 1.0;

/** The fastest held arrows move, as a multiple of the keys' speed. */
constexpr double panSpeedUpMaximum = 4.0;

} // namespace

void GlobeView::connectNavigation()
{
  connect(m_navigation, &NavigationOverlay::actionHeld, this,
          &GlobeView::navigationHeld);
  connect(m_navigation, &NavigationOverlay::actionClicked, this,
          &GlobeView::navigationClicked);
  connect(m_navigation, &NavigationOverlay::homeRequested, this,
          &GlobeView::goHome);
  connect(m_navigation, &NavigationOverlay::northUpRequested, this, [this]() {
    CameraPose pose = m_controller.camera().pose();
    pose.headingDeg = 0.0;
    flyTo(pose, 0.6);
  });
  connect(m_navigation, &NavigationOverlay::headingRequested, this,
          [this](double headingDeg) {
            CameraPose pose = m_controller.camera().pose();
            pose.headingDeg = headingDeg;
            setPose(pose);
          });
  connect(m_navigation, &NavigationOverlay::tiltRequested, this,
          [this](double tiltDeg) {
            CameraPose pose = m_controller.camera().pose();
            pose.tiltDeg = tiltDeg;
            setPose(pose);
          });
  connect(m_navigation, &NavigationOverlay::zoomRequested, this,
          [this](double fraction) {
            const Camera& camera = m_controller.camera();
            const double farthestM = camera.morph() >= 1.0
                                         ? camera.maximumMapRangeM()
                                         : Camera::maximumRangeM;
            CameraPose pose = camera.pose();
            pose.rangeM = sliderNearestRangeM *
                          std::pow(farthestM / sliderNearestRangeM,
                                   1.0 - std::clamp(fraction, 0.0, 1.0));
            flyTo(pose, clickFlightS);
          });
}

void GlobeView::setHeldMotion()
{
  m_controller.setMotion(m_heldKeys | m_heldControls);
  requestFrame();
}

void GlobeView::navigationHeld(NavigationAction action, bool held)
{
  const uint32_t motion = actionMotion(action);
  if (held) {
    if ((m_heldControls &
         (MoveForward | MoveBackward | MoveLeft | MoveRight)) == 0U) {
      m_controlsHeldSinceS = nowS();
    }
    m_heldControls |= motion;
  } else {
    m_heldControls &= ~motion;
  }
  if ((m_heldControls & (MoveForward | MoveBackward | MoveLeft | MoveRight)) ==
      0U) {
    m_controller.setPanSpeedFactor(1.0);
  }
  setHeldMotion();
}

void GlobeView::navigationClicked(NavigationAction action)
{
  const Camera& camera = m_controller.camera();
  CameraPose pose = camera.pose();
  // A step of the action: a set part of the view, a factor of 2, 15° of
  // heading or 10° of tilt, flown smoothly.
  const double stepM =
      panClickViewFraction * 2.0 * pose.rangeM * camera.tanHalfFovY();
  double towardsDeg = -1.0;
  switch (action) {
  case NavigationAction::PanUp:
    towardsDeg = 0.0;
    break;
  case NavigationAction::PanRight:
    towardsDeg = 90.0;
    break;
  case NavigationAction::PanDown:
    towardsDeg = 180.0;
    break;
  case NavigationAction::PanLeft:
    towardsDeg = 270.0;
    break;
  case NavigationAction::ZoomIn:
    pose.rangeM *= 0.5;
    break;
  case NavigationAction::ZoomOut:
    pose.rangeM *= 2.0;
    break;
  case NavigationAction::TurnLeft:
    pose.headingDeg -= 15.0;
    break;
  case NavigationAction::TurnRight:
    pose.headingDeg += 15.0;
    break;
  case NavigationAction::TiltUp:
    pose.tiltDeg += 10.0;
    break;
  case NavigationAction::TiltDown:
    pose.tiltDeg -= 10.0;
    break;
  case NavigationAction::MoveUp:
  case NavigationAction::MoveDown: {
    // The eye twice (or half) as high, looking the same way: the target
    // moves along the heading as far as the eye's distance behind it grew.
    const double factor = action == NavigationAction::MoveUp ? 2.0 : 0.5;
    const double aheadM =
        pose.rangeM * (factor - 1.0) *
        std::sin(degToRad(std::min(pose.tiltDeg, Camera::orbitTiltDeg)));
    pose.rangeM *= factor;
    if (aheadM != 0.0) {
      const GeodesicDirect end =
          rhumbDirect(pose.targetLatDeg, pose.targetLonDeg,
                      aheadM > 0.0 ? pose.headingDeg : pose.headingDeg + 180.0,
                      std::abs(aheadM));
      pose.targetLatDeg = end.latDeg;
      if (std::isfinite(end.lonDeg)) {
        pose.targetLonDeg = end.lonDeg;
      }
    }
    break;
  }
  }
  if (towardsDeg >= 0.0) {
    const GeodesicDirect end = rhumbDirect(pose.targetLatDeg, pose.targetLonDeg,
                                           pose.headingDeg + towardsDeg, stepM);
    pose.targetLatDeg = end.latDeg;
    if (std::isfinite(end.lonDeg)) {
      pose.targetLonDeg = end.lonDeg;
    }
  }
  flyTo(pose, clickFlightS);
}

void GlobeView::setNavigationControlsVisible(bool visible)
{
  m_navigation->setVisible(visible);
  if (!visible) {
    m_heldControls = NoMotion;
    setHeldMotion();
  }
}

bool GlobeView::isNavigationControlsVisible() const
{
  return m_navigation->isVisibleTo(this);
}

void GlobeView::setNavigationControlsCorner(OverlayCorner corner)
{
  m_navigation->setCorner(corner);
}

NavigationState GlobeView::navigationState() const
{
  const Camera& camera = m_controller.camera();
  const bool map = camera.morph() >= 1.0;
  NavigationState state;
  state.headingDeg = camera.pose().headingDeg;
  state.tiltDeg = camera.pose().tiltDeg;
  state.maximumTiltDeg =
      map ? Camera::maximumMapTiltDeg : Camera::maximumTiltDeg;
  const double farthestM =
      map ? camera.maximumMapRangeM() : Camera::maximumRangeM;
  const double rangeM =
      std::clamp(camera.pose().rangeM, sliderNearestRangeM, farthestM);
  state.zoomFraction = farthestM > sliderNearestRangeM
                           ? 1.0 - std::log(rangeM / sliderNearestRangeM) /
                                       std::log(farthestM / sliderNearestRangeM)
                           : 1.0;
  const QLocale locale;
  if (map) {
    // The scale at the centre: ground metres per metre of screen.
    const double metresPerPx = 2.0 * camera.pose().rangeM *
                               camera.tanHalfFovY() / camera.viewportHeightPx();
    const double screenMetresPerPx = 0.0254 / std::max(logicalDpiY(), 1);
    const double scale = metresPerPx / screenMetresPerPx;
    const double rounded =
        std::pow(10.0, std::floor(std::log10(std::max(scale, 1.0))) - 1.0);
    state.zoomText = tr("Scale 1 : %1")
                         .arg(locale.toString(
                             std::round(scale / rounded) * rounded, 'f', 0));
  } else {
    state.zoomText =
        tr("Eye height %1")
            .arg(formatDistance(camera.eyeGeodetic().heightM, locale));
  }
  return state;
}

void GlobeView::setPose(const CameraPose& pose)
{
  m_controller.setPose(pose);
  update();
}

bool GlobeView::isLoadingTiles() const
{
  return m_globe && m_globe->isBusy();
}

void GlobeView::flyTo(const CameraPose& pose, double durationS)
{
  m_controller.flyTo(pose, durationS);
  requestFrame();
}

// --- OpenGL
// -------------------------------------------------------------------

void GlobeView::initializeGL()
{
  // The context is replaced when the widget moves to another window; free
  // everything made on the old one first.
  disconnect(m_contextConnection);
  m_contextConnection = connect(context(), &QOpenGLContext::aboutToBeDestroyed,
                                this, &GlobeView::releaseGl);
  m_error.clear();
  m_device = GlRenderDevice::create(context(), &m_error);
  if (!m_device) {
    qWarning("Globe view: %s", qPrintable(m_error));
    return;
  }
  m_deviceInfo = m_device->info();
  m_globe = std::make_unique<GlobeRenderer>(*m_device);
  if (!m_globe->initialise(&m_error)) {
    qWarning("Globe view: %s", qPrintable(m_error));
    m_globe.reset();
    m_device.reset();
    return;
  }
  // Called on a loader thread: hand over to the GUI thread. With the view
  // as context, the call is dropped if the view is gone by then (the
  // loader is stopped before that anyway, in releaseGl()).
  m_globe->setTilesReadyCallback([this]() {
    QMetaObject::invokeMethod(
        this, [this]() { requestFrame(); }, Qt::QueuedConnection);
  });
  // Compositing a group costs a full-screen buffer and pass; software
  // rasterisers multiply the group's opacity into its layers instead.
  m_globe->setGroupCompositing(isGroupCompositingAvailable());
  m_globe->setImageryLayers(m_draws.layers, m_draws.groupAlphas);
  // The graticule is a layer in the tree, drawn in its order.
  GlobeStyle style = m_globe->style();
  style.graticule = false;
  m_globe->setStyle(style);
  m_globe->setVectorLayers(m_vectorDraws);
  m_globe->setElevationProvider(m_elevationDraw.provider);
  m_globe->setTerrain(m_elevationDraw.visible, m_elevationDraw.exaggeration);
  m_globe->setHillshade(m_elevationDraw.hillshade ? 1.0 : 0.0);
  m_globe->setMarkers(allMarkers());
  for (std::size_t g = 0; g < m_spaceLines.size(); ++g) {
    m_globe->setSpaceLines(m_spaceLines.at(g), static_cast<int32_t>(g));
  }
  m_globe->setSpaceLineTime(m_spaceLineTimeS);
  m_globe->setSunDirection(m_sunDirection);
  updateSurfaceHeight();
}

std::vector<GlobeMarker> GlobeView::allMarkers() const
{
  std::vector<GlobeMarker> all;
  all.reserve(m_markers.size() + m_aircraftMarkers.size() +
              m_vesselMarkers.size());
  all.insert(all.end(), m_markers.begin(), m_markers.end());
  all.insert(all.end(), m_aircraftMarkers.begin(), m_aircraftMarkers.end());
  all.insert(all.end(), m_vesselMarkers.begin(), m_vesselMarkers.end());
  return all;
}

void GlobeView::setMarkers(std::vector<GlobeMarker> markers)
{
  m_markers = std::move(markers);
  if (m_globe) {
    m_globe->setMarkers(allMarkers());
  }
  update();
}

void GlobeView::setAircraft(std::vector<GlobeMarker> markers,
                            std::vector<BillboardDraw> labels)
{
  m_aircraftMarkers = std::move(markers);
  m_aircraftLabels = std::move(labels);
  if (m_globe) {
    m_globe->setMarkers(allMarkers());
  }
  update();
}

void GlobeView::setVessels(std::vector<GlobeMarker> markers,
                           std::vector<BillboardDraw> labels)
{
  m_vesselMarkers = std::move(markers);
  m_vesselLabels = std::move(labels);
  if (m_globe) {
    m_globe->setMarkers(allMarkers());
  }
  update();
}

void GlobeView::setSpaceLines(std::vector<SpaceLine> lines, int32_t group)
{
  const std::size_t g = static_cast<std::size_t>(
      std::clamp(group, 0, GlobeRenderer::spaceLineGroups - 1));
  m_spaceLines.at(g) = std::move(lines);
  if (m_globe) {
    m_globe->setSpaceLines(m_spaceLines.at(g), static_cast<int32_t>(g));
  }
  update();
}

QImage GlobeView::viewImage()
{
  // Draws a frame into an image as paintGL() draws on the screen; the
  // navigation controls are widgets of their own, so they stay out.
  return grabFramebuffer().convertToFormat(QImage::Format_RGB32);
}

void GlobeView::setSunDirection(const Vec3& directionEcef)
{
  const double norm = length(directionEcef);
  if (!(norm > 0.0)) {
    return;
  }
  const Vec3 direction = directionEcef * (1.0 / norm);
  const bool nightDrawn =
      std::any_of(m_vectorDraws.begin(), m_vectorDraws.end(),
                  [](const VectorLayerDraw& draw) {
                    return draw.kind == VectorLayerDraw::Kind::Night;
                  });
  // Unseen moves are kept back (the night side isn't drawn, or the Sun
  // has moved less than shows): no frame for them.
  constexpr double leastMoveRad = 0.01 * 3.14159265358979323846 / 180.0;
  const double moved =
      std::acos(std::clamp(dot(direction, m_sunDirection), -1.0, 1.0));
  if (nightDrawn && !(moved >= leastMoveRad)) {
    return;
  }
  m_sunDirection = direction;
  if (m_globe) {
    m_globe->setSunDirection(m_sunDirection);
  }
  if (nightDrawn) {
    update();
  }
}

void GlobeView::setSpaceLineTime(double timeS)
{
  m_spaceLineTimeS = timeS;
  if (m_globe) {
    m_globe->setSpaceLineTime(timeS);
  }
  update();
}

int32_t GlobeView::spaceSegmentsDrawn() const
{
  return m_globe ? m_globe->spaceSegmentsDrawn() : 0;
}

bool GlobeView::hiddenByEarth(const Vec3& pointEcef) const
{
  // Is the Earth between the eye and the point? (Points high above the
  // far side can still be seen past its edge.)
  const Vec3 eye = m_controller.camera().eyeEcef();
  const Vec3 towards = pointEcef - eye;
  const double distanceM = length(towards);
  if (distanceM <= 0.0) {
    return false;
  }
  const std::optional<double> hit =
      intersectEllipsoid(Ray{eye, towards / distanceM});
  return hit && *hit < distanceM - 1.0;
}

void GlobeView::releaseGl()
{
  if (!m_device && !m_globe) {
    return;
  }
  makeCurrent();
  m_globe.reset();
  m_device.reset();
  doneCurrent();
}

void GlobeView::resizeGL(int32_t widthPx, int32_t heightPx)
{
  // QOpenGLWidget passes logical (device-independent) pixels.
  m_controller.setViewportSize(std::max(widthPx, 1), std::max(heightPx, 1));
}

void GlobeView::paintGL()
{
  const double startS = nowS();
  if (m_animationClockRunning && m_lastFrameStartS >= 0.0) {
    m_intervalStats.addFrame(startS - m_lastFrameStartS);
  }
  m_lastFrameStartS = startS;
  m_pacer.frameStarted(startS);

  if (!m_globe) {
    drawError();
    return;
  }
  const double ratio = devicePixelRatioF();
  const QSize devicePx(qRound(width() * ratio), qRound(height() * ratio));
  m_device->setDefaultFramebuffer(defaultFramebufferObject(), devicePx);
  PassDesc pass;
  pass.viewportPx = QRect(QPoint(0, 0), devicePx);
  m_globe->render(m_controller.camera(), pass, ratio);
  m_cpuFrameStats.addFrame(nowS() - startS);
  ++m_framesRendered;
  if (m_globe->heightsGeneration() != m_heightsGeneration) {
    // Heights loaded this frame (finer ones, or the first where there were
    // none) may put the ground above a still camera: it rises clear of it,
    // drawn so next frame.
    m_heightsGeneration = m_globe->heightsGeneration();
    if (m_controller.keepAboveSurface()) {
      requestFrame();
    }
  }

  drawGroundOverlayPreview();
  drawRaisedShapes();
  drawBillboards();
  drawEditHandles();
  drawScreenOverlays();
  drawAttributions();
  drawScaleBar();
  drawRegions();
  if (m_overlayVisible) {
    drawOverlay();
  }
  m_navigation->setState(navigationState());
  emit cameraChanged(m_controller.camera().eyeGeodetic().heightM);
  updatePointerReadout();
  if (m_controller.isAnimating() || m_globe->isBusy()) {
    requestFrame();
  }
}

// --- Frame scheduling
// ---------------------------------------------------------

void GlobeView::requestFrame()
{
  const double now = nowS();
  if (m_controller.isAnimating() && !m_animationClockRunning) {
    m_lastAdvanceS = now;
    m_animationClockRunning = true;
  }
  if (const QScreen* s = screen()) {
    m_pacer.setRefreshRateHz(s->refreshRate());
  }
  if (!m_frameTimer.isActive()) {
    m_frameTimer.start(
        static_cast<int32_t>(std::ceil(m_pacer.delayS(now) * 1000.0)));
  }
}

void GlobeView::onFrameTimer()
{
  if ((m_heldControls & (MoveForward | MoveBackward | MoveLeft | MoveRight)) !=
      0U) {
    // Held arrows speed up the longer they are held.
    m_controller.setPanSpeedFactor(
        std::min(1.0 + panSpeedUpPerS * (nowS() - m_controlsHeldSinceS),
                 panSpeedUpMaximum));
  }
  if (m_animationClockRunning) {
    const double now = nowS();
    m_controller.advance(now - m_lastAdvanceS);
    m_lastAdvanceS = now;
    if (!m_controller.isAnimating()) {
      m_animationClockRunning = false;
    }
  }
  update();
}

// --- Input
// --------------------------------------------------------------------

void GlobeView::mousePressEvent(QMouseEvent* event)
{
  setFocus(Qt::MouseFocusReason);
  const QPointF position = eventPosition(event);
  // An edit handle: dragged, or (a vertex, right button) deleted.
  const int32_t handle =
      m_drawing == RegionDrawing::None ? handleAt(position) : -1;
  if (handle >= 0 && event->button() == Qt::LeftButton) {
    m_dragHandle = handle;
    m_dragModifiers = Qt::NoModifier;
    latchDragModifiers(event->modifiers());
    m_dragStart.clear();
    m_dragStart.reserve(m_editHandles.size());
    for (const EditHandleDraw& at : m_editHandles) {
      m_dragStart.push_back(at.at);
    }
    event->accept();
    return;
  }
  if (handle >= 0 && event->button() == Qt::RightButton &&
      !m_editHandles[static_cast<std::size_t>(handle)].middle &&
      !m_editHandles[static_cast<std::size_t>(handle)].centre &&
      !m_editHandles[static_cast<std::size_t>(handle)].side) {
    emit handleDeleteRequested(handle);
    event->accept();
    return;
  }
  if (m_drawing != RegionDrawing::None && event->button() == Qt::LeftButton &&
      (event->modifiers() & Qt::ControlModifier) == 0) {
    const std::optional<LonLat> point = pickLonLat(position);
    if (point) {
      if (m_drawing == RegionDrawing::Rectangle) {
        m_drawnPoints = {*point};
        m_drawingDrag = true;
      } else {
        m_drawnPoints.push_back(*point);
      }
    }
    m_pointerPx = position;
    update();
    event->accept();
    return;
  }
  const bool rotate = event->button() == Qt::RightButton ||
                      event->button() == Qt::MiddleButton ||
                      (event->button() == Qt::LeftButton &&
                       (event->modifiers() & Qt::ControlModifier) != 0);
  if (rotate) {
    m_controller.beginRotate(position);
    if (event->button() == Qt::RightButton) {
      m_rightPressPx = position;
    }
  } else if (event->button() == Qt::LeftButton) {
    m_controller.beginPan(position, nowS());
    m_clickPressPx = position;
  }
  requestFrame();
  event->accept();
}

void GlobeView::mouseMoveEvent(QMouseEvent* event)
{
  m_pointerInside = true;
  m_pointerPx = eventPosition(event);
  if (m_dragHandle >= 0) {
    const std::optional<LonLat> point = pickLonLat(m_pointerPx);
    if (point) {
      m_editHandles[static_cast<std::size_t>(m_dragHandle)].at = *point;
      update();
      emit handleDragged(m_dragHandle, *point,
                         latchDragModifiers(event->modifiers()));
    }
    event->accept();
    return;
  }
  if (m_clickPressPx &&
      QLineF(*m_clickPressPx, m_pointerPx).length() > clickSlopPx) {
    m_clickPressPx.reset(); // a drag, not a click
  }
  if (m_rightPressPx &&
      QLineF(*m_rightPressPx, m_pointerPx).length() > clickSlopPx) {
    m_rightPressPx.reset(); // turning the view
  }
  if (m_drawing != RegionDrawing::None && !m_drawnPoints.empty()) {
    update(); // the rubber band follows the pointer
  }
  if (m_controller.isDragging()) {
    m_controller.dragTo(m_pointerPx, nowS());
    requestFrame();
  } else {
    updatePointerReadout();
  }
  event->accept();
}

void GlobeView::mouseReleaseEvent(QMouseEvent* event)
{
  if (m_dragHandle >= 0 && event->button() == Qt::LeftButton) {
    const int32_t handle = m_dragHandle;
    m_dragHandle = -1;
    emit handleMoved(handle, m_editHandles[static_cast<std::size_t>(handle)].at,
                     latchDragModifiers(event->modifiers()));
    event->accept();
    return;
  }
  if (m_drawing == RegionDrawing::Rectangle && m_drawingDrag &&
      event->button() == Qt::LeftButton) {
    m_drawingDrag = false;
    const std::optional<LonLat> picked = pickLonLat(eventPosition(event));
    if (picked && !m_drawnPoints.empty()) {
      const LonLat start = m_drawnPoints.front();
      const LonLat end = *picked;
      // The shorter way round between the two corners.
      const double delta = shortLonDelta(end.lonDeg - start.lonDeg);
      const double west = delta >= 0.0 ? start.lonDeg : end.lonDeg;
      const RegionGeometry rectangle = RegionGeometry::rectangle(
          west, std::min(start.latDeg, end.latDeg), west + std::abs(delta),
          std::max(start.latDeg, end.latDeg));
      if (rectangle.isValid()) {
        m_drawing = RegionDrawing::None;
        m_drawnPoints.clear();
        update();
        emit regionDrawn(rectangle);
        event->accept();
        return;
      }
    }
    m_drawnPoints.clear();
    update();
    event->accept();
    return;
  }
  if (m_controller.isDragging() && event->buttons() == Qt::NoButton) {
    m_controller.endDrag(nowS());
    requestFrame();
  }
  if (m_rightPressPx && event->button() == Qt::RightButton) {
    const QPointF pressed = *m_rightPressPx;
    m_rightPressPx.reset();
    const std::optional<LonLat> point = pickLonLat(pressed);
    if (point) {
      emit pointRightClicked(*point, degreesPerPixelAt(pressed, *point),
                             mapToGlobal(pressed.toPoint()));
    }
  }
  if (m_clickPressPx && event->button() == Qt::LeftButton) {
    // A click: reported once a double click can no longer follow.
    m_clickPx = *m_clickPressPx;
    m_clickPressPx.reset();
    m_clickTimer->start(
        QGuiApplication::styleHints()->mouseDoubleClickInterval());
  }
  event->accept();
}

std::optional<QPointF>
GlobeView::markerOnScreen(const GlobeMarker& marker) const
{
  const Camera& camera = m_controller.camera();
  if (camera.morph() > 0.0) {
    // On the map: at the point below it.
    const Geodetic below = ecefToGeodetic(marker.positionEcef);
    const std::optional<ScreenPoint> screen =
        camera.projectGeodetic(below.latDeg, below.lonDeg);
    return screen ? std::optional<QPointF>(QPointF(screen->xPx, screen->yPx))
                  : std::nullopt;
  }
  if (hiddenByEarth(marker.positionEcef)) {
    return std::nullopt;
  }
  const std::optional<ScreenPoint> screen = camera.project(marker.positionEcef);
  return screen ? std::optional<QPointF>(QPointF(screen->xPx, screen->yPx))
                : std::nullopt;
}

int32_t GlobeView::markerAt(QPointF positionPx) const
{
  int32_t best = -1;
  double bestPx = 0.0;
  const std::vector<GlobeMarker> all = allMarkers();
  for (std::size_t i = 0; i < all.size(); ++i) {
    const std::optional<QPointF> at = markerOnScreen(all[i]);
    if (!at) {
      continue;
    }
    const double reachPx = all[i].radiusPx + 4.0;
    const double distance = QLineF(*at, positionPx).length();
    if (distance <= reachPx && (best < 0 || distance < bestPx)) {
      best = static_cast<int32_t>(i);
      bestPx = distance;
    }
  }
  return best;
}

void GlobeView::setSatelliteLabels(std::vector<BillboardDraw> labels)
{
  m_satelliteLabels = std::move(labels);
  update();
}

void GlobeView::reportClick()
{
  const int32_t marker = markerAt(m_clickPx);
  if (marker >= 0) {
    emit markerClicked(marker);
    return;
  }
  const std::optional<LonLat> point = pickLonLat(m_clickPx);
  if (!point) {
    return;
  }
  emit pointClicked(*point, degreesPerPixelAt(m_clickPx, *point));
}

double GlobeView::degreesPerPixelAt(QPointF positionPx, LonLat point)
{
  // The view's scale there: a pixel to the side (or above, at the edge of
  // the globe), in degrees of longitude.
  for (const QPointF offset : {QPointF(1.0, 0.0), QPointF(-1.0, 0.0),
                               QPointF(0.0, 1.0), QPointF(0.0, -1.0)}) {
    const std::optional<LonLat> next = pickLonLat(positionPx + offset);
    if (next) {
      const double dLon = std::abs(shortLonDelta(next->lonDeg - point.lonDeg));
      const double dLat = std::abs(next->latDeg - point.latDeg);
      return std::max(dLon, dLat);
    }
  }
  return 0.0;
}

void GlobeView::mouseDoubleClickEvent(QMouseEvent* event)
{
  m_clickTimer->stop();
  m_clickPressPx.reset();
  if (event->button() != Qt::LeftButton) {
    QOpenGLWidget::mouseDoubleClickEvent(event);
    return;
  }
  if (m_drawing == RegionDrawing::Polygon) {
    // The first click of the two added the last corner.
    finishPolygon();
    event->accept();
    return;
  }
  if (m_drawing == RegionDrawing::Line) {
    finishLine();
    event->accept();
    return;
  }
  if (m_drawing != RegionDrawing::None) {
    event->accept();
    return;
  }
  const QPointF position = eventPosition(event);
  const std::optional<Geodetic> hit =
      m_controller.camera().pickGeodetic(position.x(), position.y());
  if (hit) {
    flyTo(m_controller.poseLookingAt(*hit, m_controller.camera().pose().rangeM *
                                               doubleClickZoom),
          0.0);
  }
  event->accept();
}

void GlobeView::wheelEvent(QWheelEvent* event)
{
  const double steps = event->angleDelta().y() / wheelNotch;
  if (steps != 0.0) {
    m_controller.zoomAt(event->position(), steps);
    requestFrame();
  }
  event->accept();
}

void GlobeView::keyPressEvent(QKeyEvent* event)
{
  if (handleDragModifierChanged(event, true)) {
    // Shift or Ctrl pressed mid-drag: the preview follows at once.
    event->accept();
    return;
  }
  if (m_dragHandle >= 0 && event->key() == Qt::Key_Escape) {
    cancelHandleDrag();
    event->accept();
    return;
  }
  if (m_drawing != RegionDrawing::None) {
    if (event->key() == Qt::Key_Escape) {
      startRegionDrawing(RegionDrawing::None);
      event->accept();
      return;
    }
    const bool clicked =
        m_drawing == RegionDrawing::Polygon || m_drawing == RegionDrawing::Line;
    if (clicked &&
        (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
      if (m_drawing == RegionDrawing::Line) {
        finishLine();
      } else {
        finishPolygon();
      }
      event->accept();
      return;
    }
    if (clicked && event->key() == Qt::Key_Backspace) {
      if (!m_drawnPoints.empty()) {
        m_drawnPoints.pop_back();
        update();
      }
      event->accept();
      return;
    }
  }
  const uint32_t motion = keyMotion(event->key());
  if (motion != NoMotion) {
    if (!event->isAutoRepeat()) {
      m_heldKeys |= motion;
      setHeldMotion();
      requestFrame();
    }
    event->accept();
    return;
  }
  if (event->key() == Qt::Key_Home) {
    goHome();
    event->accept();
    return;
  }
  QOpenGLWidget::keyPressEvent(event);
}

void GlobeView::keyReleaseEvent(QKeyEvent* event)
{
  if (handleDragModifierChanged(event, false)) {
    event->accept();
    return;
  }
  const uint32_t motion = keyMotion(event->key());
  if (motion != NoMotion) {
    if (!event->isAutoRepeat()) {
      m_heldKeys &= ~motion;
      setHeldMotion();
    }
    event->accept();
    return;
  }
  QOpenGLWidget::keyReleaseEvent(event);
}

void GlobeView::focusOutEvent(QFocusEvent* event)
{
  m_heldKeys = NoMotion;
  m_controller.setMotion(m_heldControls);
  QOpenGLWidget::focusOutEvent(event);
}

void GlobeView::leaveEvent(QEvent* event)
{
  m_pointerInside = false;
  m_pointerGround.reset();
  emit pointerPositionChanged(false, 0.0, 0.0);
  QOpenGLWidget::leaveEvent(event);
}

// --- Offline regions
// ------------------------------------------------------------

void GlobeView::startRegionDrawing(RegionDrawing mode)
{
  const bool wasDrawing = m_drawing != RegionDrawing::None;
  m_drawing = mode;
  m_drawnPoints.clear();
  m_drawingDrag = false;
  if (mode != RegionDrawing::None) {
    setFocus(Qt::OtherFocusReason);
  }
  update();
  if (wasDrawing && mode == RegionDrawing::None) {
    emit regionDrawingCancelled();
  }
}

void GlobeView::finishPolygon()
{
  QString error;
  std::optional<RegionGeometry> polygon =
      RegionGeometry::polygon(m_drawnPoints, &error);
  if (!polygon) {
    return; // too few corners yet: carry on drawing
  }
  m_drawing = RegionDrawing::None;
  m_drawnPoints.clear();
  update();
  emit regionDrawn(*polygon);
}

void GlobeView::finishLine()
{
  if (m_drawnPoints.size() < 2) {
    return; // carry on drawing
  }
  // A double-click adds its point twice.
  std::vector<LonLat> points;
  for (const LonLat& point : m_drawnPoints) {
    if (points.empty() ||
        std::abs(point.lonDeg - points.back().lonDeg) +
                std::abs(point.latDeg - points.back().latDeg) >
            1e-9) {
      points.push_back(point);
    }
  }
  if (points.size() < 2) {
    return;
  }
  m_drawing = RegionDrawing::None;
  m_drawnPoints.clear();
  update();
  emit lineDrawn(points);
}

void GlobeView::setProfileLine(const std::vector<LonLat>& points,
                               const std::optional<LonLat>& marker)
{
  m_profileLine = points;
  m_profileMarker = marker;
  update();
}

void GlobeView::drawProfileLine(QPainter& painter) const
{
  if (m_profileLine.size() < 2) {
    return;
  }
  std::vector<LonLat> line = m_profileLine;
  for (std::size_t i = 1; i < line.size(); ++i) {
    line[i].lonDeg =
        line[i - 1].lonDeg + shortLonDelta(line[i].lonDeg - line[i - 1].lonDeg);
  }
  painter.setPen(QPen(QColor(255, 90, 60), 2.5));
  for (const QPolygonF& piece : outlineOnScreen(line, false)) {
    painter.drawPolyline(piece);
  }
  if (m_profileMarker) {
    const std::optional<ScreenPoint> screen =
        m_controller.camera().projectGeodetic(m_profileMarker->latDeg,
                                              m_profileMarker->lonDeg);
    if (screen) {
      painter.setBrush(QColor(255, 90, 60));
      painter.setPen(QPen(Qt::white, 1.5));
      painter.drawEllipse(QPointF(screen->xPx, screen->yPx), 5.0, 5.0);
    }
  }
}

void GlobeView::setRegionOutlines(const std::vector<RegionGeometry>& regions)
{
  m_outlines = regions;
  update();
}

std::optional<LonLat> GlobeView::pickLonLat(QPointF positionPx) const
{
  const std::optional<Geodetic> hit =
      m_controller.camera().pickGeodetic(positionPx.x(), positionPx.y());
  if (!hit) {
    return std::nullopt;
  }
  return LonLat{hit->lonDeg, hit->latDeg};
}

std::optional<RegionGeometry> GlobeView::visibleArea() const
{
  // Sample the view on a grid; longitudes relative to the first hit so
  // that a view across the antimeridian stays in one piece.
  const int32_t steps = 16;
  bool any = false;
  double centreLon = 0.0;
  GeoRect box{0.0, 0.0, 0.0, 0.0};
  for (int32_t row = 0; row <= steps; ++row) {
    for (int32_t column = 0; column <= steps; ++column) {
      const std::optional<LonLat> hit = pickLonLat(QPointF(
          width() * column / double(steps), height() * row / double(steps)));
      if (!hit) {
        continue;
      }
      if (!any) {
        any = true;
        centreLon = hit->lonDeg;
        box = GeoRect{hit->lonDeg, hit->latDeg, hit->lonDeg, hit->latDeg};
        continue;
      }
      const double lon = centreLon + shortLonDelta(hit->lonDeg - centreLon);
      box.westDeg = std::min(box.westDeg, lon);
      box.eastDeg = std::max(box.eastDeg, lon);
      box.southDeg = std::min(box.southDeg, hit->latDeg);
      box.northDeg = std::max(box.northDeg, hit->latDeg);
    }
  }
  if (!any) {
    return std::nullopt;
  }
  const RegionGeometry area = RegionGeometry::rectangle(
      box.westDeg, box.southDeg, box.eastDeg, box.northDeg);
  return area.isValid() ? std::optional<RegionGeometry>(area) : std::nullopt;
}

std::vector<QPolygonF>
GlobeView::outlineOnScreen(const std::vector<LonLat>& points, bool closed) const
{
  // Each edge straight in longitude and latitude, in steps of at most a
  // degree; broken where it goes behind the globe or jumps across the
  // map's wrap.
  const Camera& camera = m_controller.camera();
  std::vector<QPolygonF> pieces(1);
  const std::size_t n = points.size();
  std::size_t edges = closed ? n : n - 1;
  if (n < 2) {
    edges = 0;
  }
  for (std::size_t i = 0; i < edges; ++i) {
    const LonLat a = points[i];
    const LonLat b = points[(i + 1) % n];
    const double length =
        std::max(std::abs(b.lonDeg - a.lonDeg), std::abs(b.latDeg - a.latDeg));
    const int32_t samples =
        std::max(1, static_cast<int32_t>(std::ceil(length)));
    for (int32_t step = i == 0 ? 0 : 1; step <= samples; ++step) {
      const double t = step / static_cast<double>(samples);
      const std::optional<QPointF> here =
          visibleOnScreen(camera, a.latDeg + t * (b.latDeg - a.latDeg),
                          a.lonDeg + t * (b.lonDeg - a.lonDeg));
      const QPolygonF& piece = pieces.back();
      const bool jumps = here && !piece.isEmpty() &&
                         std::abs(here->x() - piece.last().x()) > 0.5 * width();
      if ((!here || jumps) && !piece.isEmpty()) {
        pieces.emplace_back();
      }
      if (here) {
        pieces.back().append(*here);
      }
    }
  }
  pieces.erase(
      std::remove_if(pieces.begin(), pieces.end(),
                     [](const QPolygonF& piece) { return piece.size() < 2; }),
      pieces.end());
  return pieces;
}

void GlobeView::setBillboards(std::vector<BillboardDraw> billboards)
{
  m_billboards = std::move(billboards);
  update();
}

double GlobeView::groundHeightM(double latDeg, double lonDeg)
{
  if (!m_globe || !m_globe->terrainShown()) {
    return 0.0;
  }
  return m_globe->terrainHeightM(latDeg, lonDeg).value_or(0.0);
}

// Latitude, then longitude, as everywhere in the program.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
Vec3 GlobeView::overlayEcef(double latDeg, double lonDeg, double heightM,
                            OverlayHeight height)
{
  double h = heightM;
  if (height == OverlayHeight::Ground) {
    h = groundHeightM(latDeg, lonDeg);
  } else if (height == OverlayHeight::Relative) {
    h += groundHeightM(latDeg, lonDeg);
  }
  return geodeticToEcef(Geodetic{latDeg, lonDeg, h});
}

void GlobeView::setEditHandles(std::vector<EditHandleDraw> handles)
{
  m_editHandles = std::move(handles);
  m_dragHandle = -1;
  update();
}

void GlobeView::dragHandle(int32_t index, LonLat to,
                           Qt::KeyboardModifiers modifiers)
{
  if (index < 0 || static_cast<std::size_t>(index) >= m_editHandles.size()) {
    return;
  }
  m_editHandles[static_cast<std::size_t>(index)].at = to;
  emit handleDragged(index, to, modifiers);
  emit handleMoved(index, to, modifiers);
}

bool GlobeView::handleDragModifierChanged(const QKeyEvent* event, bool down)
{
  if (m_dragHandle < 0) {
    return false;
  }
  Qt::KeyboardModifier changed = Qt::NoModifier;
  if (event->key() == Qt::Key_Shift) {
    changed = Qt::ShiftModifier;
  } else if (event->key() == Qt::Key_Control) {
    changed = Qt::ControlModifier;
  } else {
    return false;
  }
  if (!down || m_dragModifiers.testFlag(changed)) {
    return true; // latched: letting go changes nothing
  }
  // The key's own modifier isn't always in its event yet (X11).
  emit handleDragged(m_dragHandle,
                     m_editHandles[static_cast<std::size_t>(m_dragHandle)].at,
                     latchDragModifiers(event->modifiers() | changed));
  return true;
}

Qt::KeyboardModifiers GlobeView::latchDragModifiers(Qt::KeyboardModifiers held)
{
  m_dragModifiers |= held & (Qt::ShiftModifier | Qt::ControlModifier);
  return m_dragModifiers;
}

void GlobeView::cancelHandleDrag()
{
  const int32_t handle = m_dragHandle;
  m_dragHandle = -1;
  if (m_dragStart.size() == m_editHandles.size()) {
    for (std::size_t i = 0; i < m_dragStart.size(); ++i) {
      m_editHandles[i].at = m_dragStart[i];
    }
  }
  m_dragStart.clear();
  update();
  emit handleDragCancelled(handle);
}

void GlobeView::moveEditHandles(const std::vector<LonLat>& positions)
{
  if (positions.size() != m_editHandles.size()) {
    return;
  }
  for (std::size_t i = 0; i < positions.size(); ++i) {
    m_editHandles[i].at = positions[i];
  }
  update();
}

void GlobeView::setGroundOverlayPreview(QImage image, const KmlLatLonBox& box,
                                        double opacity, const QString& crs)
{
  m_overlayPreview = OverlayPreview{std::move(image), box, opacity, crs};
  update();
}

void GlobeView::clearGroundOverlayPreview()
{
  if (m_overlayPreview) {
    m_overlayPreview.reset();
    update();
  }
}

namespace
{

/** Cells across and down a ground overlay preview. */
constexpr int32_t previewCells = 16;

/** A preview's grid of screen points (previewCells + 1 each way). */
using PreviewGrid = std::vector<std::optional<QPointF>>;

std::optional<QPointF> gridAt(const PreviewGrid& grid, int32_t i, int32_t j)
{
  return grid[static_cast<std::size_t>(j) *
                  static_cast<std::size_t>(previewCells + 1) +
              static_cast<std::size_t>(i)];
}

/** The picture in cells, each stretched between its corners on screen. */
void drawPreviewImage(QPainter& painter, const QImage& image,
                      const PreviewGrid& grid)
{
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
  const double cellW = static_cast<double>(image.width()) / previewCells;
  const double cellH = static_cast<double>(image.height()) / previewCells;
  for (int32_t j = 0; j < previewCells; ++j) {
    for (int32_t i = 0; i < previewCells; ++i) {
      const std::array<std::optional<QPointF>, 4> corners{
          gridAt(grid, i, j), gridAt(grid, i + 1, j),
          gridAt(grid, i + 1, j + 1), gridAt(grid, i, j + 1)};
      QPolygonF to;
      for (const std::optional<QPointF>& corner : corners) {
        if (corner) {
          to << *corner;
        }
      }
      const QRectF source(i * cellW, j * cellH, cellW, cellH);
      QPolygonF from;
      from << source.topLeft() << source.topRight() << source.bottomRight()
           << source.bottomLeft();
      QTransform transform;
      // A cell over the horizon or folded flat isn't drawn.
      if (to.size() == 4 && QTransform::quadToQuad(from, to, transform)) {
        painter.setTransform(transform);
        painter.drawImage(source, image, source);
      }
    }
  }
  painter.resetTransform();
}

/** The preview's outline, where it is in front. */
void drawPreviewOutline(QPainter& painter, const PreviewGrid& grid)
{
  // Round the edge of the grid: along the top, down, back, up.
  std::vector<std::pair<int32_t, int32_t>> edge;
  for (int32_t i = 0; i <= previewCells; ++i) {
    edge.emplace_back(i, 0);
  }
  for (int32_t j = 1; j <= previewCells; ++j) {
    edge.emplace_back(previewCells, j);
  }
  for (int32_t i = previewCells - 1; i >= 0; --i) {
    edge.emplace_back(i, previewCells);
  }
  for (int32_t j = previewCells - 1; j >= 0; --j) {
    edge.emplace_back(0, j);
  }
  QPainterPath outline;
  bool drawing = false;
  for (const std::pair<int32_t, int32_t>& at : edge) {
    const std::optional<QPointF> point = gridAt(grid, at.first, at.second);
    if (!point) {
      drawing = false;
    } else if (drawing) {
      outline.lineTo(*point);
    } else {
      outline.moveTo(*point);
      drawing = true;
    }
  }
  painter.setRenderHint(QPainter::Antialiasing, true);
  painter.setPen(QPen(QColor(255, 255, 255, 200), 1.5, Qt::DashLine));
  painter.setBrush(Qt::NoBrush);
  painter.drawPath(outline);
}

} // namespace

void GlobeView::drawGroundOverlayPreview()
{
  if (!m_overlayPreview) {
    return;
  }
  // Close to the picture's warp on the ground, even on the curved globe.
  PreviewGrid grid;
  grid.reserve(static_cast<std::size_t>(previewCells + 1) *
               static_cast<std::size_t>(previewCells + 1));
  for (int32_t j = 0; j <= previewCells; ++j) {
    for (int32_t i = 0; i <= previewCells; ++i) {
      const QPointF place = kmlOverlayGroundPoint(
          m_overlayPreview->box, static_cast<double>(i) / previewCells,
          static_cast<double>(j) / previewCells, m_overlayPreview->crs);
      grid.push_back(groundOnScreen(LonLat{place.x(), place.y()}));
    }
  }
  QPainter painter(this);
  if (!m_overlayPreview->image.isNull()) {
    // As faded as its layer; the outline stays plain to drag by.
    painter.setOpacity(std::clamp(m_overlayPreview->opacity, 0.0, 1.0));
    drawPreviewImage(painter, m_overlayPreview->image, grid);
    painter.setOpacity(1.0);
  }
  drawPreviewOutline(painter, grid);
}

std::optional<QPointF> GlobeView::groundOnScreen(LonLat point)
{
  const Camera& camera = m_controller.camera();
  if (camera.morph() > 0.0) {
    const std::optional<ScreenPoint> screen =
        camera.projectGeodetic(point.latDeg, point.lonDeg);
    return screen ? std::optional<QPointF>(QPointF(screen->xPx, screen->yPx))
                  : std::nullopt;
  }
  const Vec3 ecef =
      overlayEcef(point.latDeg, point.lonDeg, 0.0, OverlayHeight::Ground);
  if (dot(surfaceNormalEcef(point.latDeg, point.lonDeg),
          camera.eyeEcef() - ecef) <= 0.0) {
    return std::nullopt;
  }
  const std::optional<ScreenPoint> screen = camera.project(ecef);
  return screen ? std::optional<QPointF>(QPointF(screen->xPx, screen->yPx))
                : std::nullopt;
}

int32_t GlobeView::handleAt(QPointF positionPx)
{
  constexpr double reachPx = 8.0;
  int32_t best = -1;
  double bestPx = reachPx;
  for (std::size_t i = 0; i < m_editHandles.size(); ++i) {
    const std::optional<QPointF> at = groundOnScreen(m_editHandles[i].at);
    if (!at) {
      continue;
    }
    const double distance = QLineF(*at, positionPx).length();
    // Vertices before middles at the same distance.
    if (distance < bestPx ||
        (distance <= bestPx && best >= 0 && !m_editHandles[i].middle &&
         m_editHandles[static_cast<std::size_t>(best)].middle)) {
      best = static_cast<int32_t>(i);
      bestPx = distance;
    }
  }
  return best;
}

void GlobeView::drawEditHandles()
{
  if (m_editHandles.empty()) {
    return;
  }
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);
  // The screen direction from a handle to another, if both are in view.
  const std::function<std::optional<QPointF>(const QPointF&, int32_t)>
      directionTo =
          [this](QPointF from, int32_t other) -> std::optional<QPointF> {
    if (other < 0 || static_cast<std::size_t>(other) >= m_editHandles.size()) {
      return std::nullopt;
    }
    const std::optional<QPointF> to =
        groundOnScreen(m_editHandles[static_cast<std::size_t>(other)].at);
    if (!to) {
      return std::nullopt;
    }
    const QPointF d = *to - from;
    const double length = std::hypot(d.x(), d.y());
    if (!(length > 1e-6)) {
      return std::nullopt;
    }
    return d / length;
  };
  for (const EditHandleDraw& handle : m_editHandles) {
    const std::optional<QPointF> at = groundOnScreen(handle.at);
    if (!at) {
      continue;
    }
    if (handle.side) {
      // A T: the bar along the side, the stem pointing into the picture;
      // white on a black outline, as the centre's cross.
      constexpr double barPx = 7.0;
      constexpr double stemPx = 9.0;
      const std::optional<QPointF> inwards = directionTo(*at, handle.towards);
      std::optional<QPointF> along = directionTo(*at, handle.along);
      if (!along && inwards) {
        along = QPointF(-inwards->y(), inwards->x());
      }
      if (!inwards || !along) {
        continue;
      }
      const QLineF bar(*at - *along * barPx, *at + *along * barPx);
      const QLineF stem(*at, *at + *inwards * stemPx);
      painter.setPen(QPen(QColor(0, 0, 0), 4.0, Qt::SolidLine, Qt::SquareCap));
      painter.drawLine(bar);
      painter.drawLine(stem);
      painter.setPen(
          QPen(QColor(255, 255, 255), 2.0, Qt::SolidLine, Qt::SquareCap));
      painter.drawLine(bar);
      painter.drawLine(stem);
    } else if (handle.middle) {
      painter.setPen(QPen(QColor(0, 0, 0, 160), 1.0));
      painter.setBrush(QColor(255, 255, 255, 140));
      painter.drawEllipse(*at, 3.5, 3.5);
    } else if (handle.centre) {
      // A cross: white on a black outline, seen on any picture.
      constexpr double armPx = 7.0;
      const QLineF across(at->x() - armPx, at->y(), at->x() + armPx, at->y());
      const QLineF down(at->x(), at->y() - armPx, at->x(), at->y() + armPx);
      painter.setPen(QPen(QColor(0, 0, 0), 4.0, Qt::SolidLine, Qt::SquareCap));
      painter.drawLine(across);
      painter.drawLine(down);
      painter.setPen(
          QPen(QColor(255, 255, 255), 2.0, Qt::SolidLine, Qt::SquareCap));
      painter.drawLine(across);
      painter.drawLine(down);
    } else {
      painter.setPen(QPen(QColor(0, 0, 0), 1.5));
      painter.setBrush(QColor(255, 255, 255));
      painter.drawRect(QRectF(at->x() - 4.5, at->y() - 4.5, 9.0, 9.0));
    }
  }
}

void GlobeView::setScreenOverlays(std::vector<ScreenOverlayDraw> overlays)
{
  m_screens = std::move(overlays);
  update();
}

void GlobeView::drawScreenOverlays()
{
  if (m_screens.empty()) {
    return;
  }
  QPainter painter(this);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
  for (const ScreenOverlayDraw& overlay : m_screens) {
    const KmlScreenRect placed = kmlScreenRect(
        overlay.placement, QSizeF(overlay.image.size()), QSizeF(size()));
    if (overlay.opacity <= 0.0) {
      continue;
    }
    painter.save();
    painter.setOpacity(std::min(overlay.opacity, 1.0));
    painter.translate(placed.pivot);
    painter.rotate(placed.rotationDeg);
    painter.translate(-placed.pivot);
    painter.drawImage(placed.rect, overlay.image);
    painter.restore();
  }
}

void GlobeView::setRaisedShapes(std::vector<RaisedShapeDraw> shapes)
{
  m_raised = std::move(shapes);
  update();
}

namespace
{

/** A piece of a raised shape on the screen, drawn far to near. */
struct OverlayPiece {
  double depthM = 0.0;
  QPainterPath path;
  QBrush brush;
  QPen pen;
};

using Projected = std::vector<std::optional<ScreenPoint>>;

/** A polygon's top as it builds up from its rings. */
struct ShapeTop {
  QPainterPath path;
  double depthM = 0.0;
  int32_t count = 0;
  bool whole = true;
};

/** The walls of a ring: one quad per edge, from its top to its foot. */
bool addWalls(const RaisedShapeDraw& shape, const Projected& tops,
              const Projected& feet, const QRectF& visible,
              std::vector<OverlayPiece>& pieces)
{
  const std::size_t n = tops.size();
  const std::size_t edges = shape.closed ? n : n - 1;
  bool any = false;
  for (std::size_t i = 0; i < edges; ++i) {
    const std::size_t j = (i + 1) % n;
    if (!tops[i] || !tops[j] || !feet[i] || !feet[j]) {
      continue;
    }
    const std::array<ScreenPoint, 4> corners{
        tops[i].value_or(ScreenPoint{}), tops[j].value_or(ScreenPoint{}),
        feet[j].value_or(ScreenPoint{}), feet[i].value_or(ScreenPoint{})};
    QPainterPath quad;
    quad.moveTo(corners[0].xPx, corners[0].yPx);
    double depth = corners[0].depthM / 4.0;
    for (std::size_t k = 1; k < corners.size(); ++k) {
      quad.lineTo(corners.at(k).xPx, corners.at(k).yPx);
      depth += corners.at(k).depthM / 4.0;
    }
    quad.closeSubpath();
    if (!visible.intersects(quad.boundingRect())) {
      continue;
    }
    pieces.push_back(
        OverlayPiece{depth, quad, QBrush(shape.fill), QPen(Qt::NoPen)});
    any = true;
  }
  return any;
}

/** A ring's line: unbroken runs of the points in sight. */
bool addLine(const RaisedShapeDraw& shape, const Projected& tops,
             const QRectF& visible, std::vector<OverlayPiece>& pieces)
{
  const std::size_t n = tops.size();
  const std::size_t edges = shape.closed ? n : n - 1;
  QPainterPath run;
  double depth = 0.0;
  int32_t count = 0;
  bool open = false;
  for (std::size_t k = 0; k <= edges; ++k) {
    const std::optional<ScreenPoint>& p = tops[k % n];
    if (!p) {
      open = false;
      continue;
    }
    if (open) {
      run.lineTo(p->xPx, p->yPx);
    } else {
      run.moveTo(p->xPx, p->yPx);
      open = true;
    }
    depth += p->depthM;
    ++count;
  }
  if (count < 2 || !visible.intersects(run.boundingRect())) {
    return false;
  }
  QPen pen(shape.line, shape.widthPx);
  pen.setCapStyle(Qt::RoundCap);
  pen.setJoinStyle(Qt::RoundJoin);
  // Lines over the walls they top.
  pieces.push_back(
      OverlayPiece{depth / count - 1.0, run, QBrush(Qt::NoBrush), pen});
  return true;
}

/** Adds a ring to a polygon's top (whole only if all of it is in sight). */
void addToTop(ShapeTop& top, const Projected& tops)
{
  QPolygonF polygon;
  for (const std::optional<ScreenPoint>& p : tops) {
    if (!p) {
      top.whole = false;
      return;
    }
    polygon << QPointF(p->xPx, p->yPx);
    top.depthM += p->depthM;
    ++top.count;
  }
  top.path.addPolygon(polygon);
}

/** Draws an icon turned and placed by its hot spot; returns where. */
QRectF drawBillboardIcon(QPainter& painter, const BillboardDraw& billboard,
                         QPointF at)
{
  if (billboard.icon.isNull() || billboard.sizePx <= 0.0) {
    return QRectF();
  }
  const QSizeF size =
      QSizeF(billboard.icon.size())
          .scaled(billboard.sizePx, billboard.sizePx, Qt::KeepAspectRatio);
  QRectF iconRect(QPointF(-billboard.hotSpot.x() * size.width(),
                          -billboard.hotSpot.y() * size.height()),
                  size);
  painter.save();
  painter.translate(at);
  painter.rotate(billboard.headingDeg);
  painter.drawImage(iconRect, billboard.icon);
  painter.restore();
  iconRect.translate(at);
  return iconRect;
}

/**
 * Draws a billboard's label beside its icon, with a halo, unless it would
 * cover one of @p labels; returns true if drawn. The label is copied from
 * @p images, drawn there by the raster engine: the OpenGL engine would
 * draw it without antialiasing, losing pixels from thin strokes.
 */
bool drawBillboardLabel(QPainter& painter, const QFont& font,
                        const BillboardDraw& billboard, QPointF at,
                        const QRectF& iconRect, std::vector<QRectF>& labels,
                        LabelImageCache& images)
{
  const QFontMetricsF metrics(font);
  const QPointF origin =
      iconRect.isNull()
          ? at + QPointF(4.0, metrics.ascent() / 2.0)
          : QPointF(iconRect.right() + 2.0,
                    iconRect.center().y() + metrics.ascent() / 2.0 - 1.0);
  const QRectF labelRect(origin.x(), origin.y() - metrics.ascent(),
                         metrics.horizontalAdvance(billboard.label),
                         metrics.height());
  const bool crowded =
      std::any_of(labels.begin(), labels.end(), [&](const QRectF& other) {
        return other.intersects(labelRect);
      });
  if (crowded) {
    return false;
  }
  labels.push_back(labelRect);
  // A dark halo keeps the label legible on any imagery.
  const double dpr = painter.device()->devicePixelRatioF();
  const LabelImage& label =
      images.image(billboard.label, font, billboard.labelColor, dpr);
  // On whole device pixels, so the image is copied, not resampled.
  const QPointF snapped(std::round(origin.x() * dpr) / dpr,
                        std::round(origin.y() * dpr) / dpr);
  painter.drawImage(snapped - label.origin, label.image);
  return true;
}

} // namespace

void GlobeView::projectRing(const RaisedShapeDraw& shape,
                            const std::vector<Geodetic>& ring,
                            std::vector<std::optional<ScreenPoint>>& tops,
                            std::vector<std::optional<ScreenPoint>>& feet)
{
  // Each point on the screen: its top and, for walls, its foot.
  const Camera& camera = m_controller.camera();
  const bool onMap = camera.morph() > 0.0;
  for (const Geodetic& point : ring) {
    if (onMap) {
      tops.push_back(camera.projectGeodetic(point.latDeg, point.lonDeg));
      feet.emplace_back();
      continue;
    }
    const Vec3 upper =
        overlayEcef(point.latDeg, point.lonDeg, point.heightM, shape.height);
    const Vec3 normal = surfaceNormalEcef(point.latDeg, point.lonDeg);
    const bool facing = dot(normal, camera.eyeEcef() - upper) > 0.0;
    tops.push_back(facing ? camera.project(upper)
                          : std::optional<ScreenPoint>());
    feet.push_back(shape.walls && facing
                       ? camera.project(overlayEcef(point.latDeg, point.lonDeg,
                                                    0.0, OverlayHeight::Ground))
                       : std::optional<ScreenPoint>());
  }
}

void GlobeView::drawRaisedShapes()
{
  m_raisedDrawn = 0;
  if (m_raised.empty()) {
    return;
  }
  const bool onMap = m_controller.camera().morph() > 0.0;
  const QRectF visible =
      QRectF(rect()).adjusted(-width(), -height(), width(), height());
  std::vector<OverlayPiece> pieces;
  for (const RaisedShapeDraw& shape : m_raised) {
    const bool filled = shape.fill.alpha() > 0;
    bool any = false;
    ShapeTop top;
    top.path.setFillRule(Qt::OddEvenFill);
    for (const std::vector<Geodetic>& ring : shape.rings) {
      Projected tops;
      Projected feet;
      projectRing(shape, ring, tops, feet);
      if (shape.walls && !onMap && filled) {
        any = addWalls(shape, tops, feet, visible, pieces) || any;
      }
      if (shape.line.alpha() > 0) {
        any = addLine(shape, tops, visible, pieces) || any;
      }
      if (shape.surface && filled) {
        addToTop(top, tops);
      }
    }
    if (shape.surface && filled && top.whole && top.count > 0 &&
        visible.intersects(top.path.boundingRect())) {
      pieces.push_back(OverlayPiece{top.depthM / top.count, top.path,
                                    QBrush(shape.fill), QPen(Qt::NoPen)});
      any = true;
    }
    m_raisedDrawn += any ? 1 : 0;
  }
  std::stable_sort(pieces.begin(), pieces.end(),
                   [](const OverlayPiece& a, const OverlayPiece& b) {
                     return a.depthM > b.depthM;
                   });
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);
  for (const OverlayPiece& piece : pieces) {
    painter.setPen(piece.pen);
    painter.setBrush(piece.brush);
    painter.drawPath(piece.path);
  }
}

std::optional<QPointF>
GlobeView::billboardOnScreen(const BillboardDraw& billboard)
{
  const Camera& camera = m_controller.camera();
  if (camera.morph() > 0.0) {
    const std::optional<ScreenPoint> screen =
        camera.projectGeodetic(billboard.latDeg, billboard.lonDeg);
    return screen ? std::optional<QPointF>(QPointF(screen->xPx, screen->yPx))
                  : std::nullopt;
  }
  const Vec3 ecef = overlayEcef(billboard.latDeg, billboard.lonDeg,
                                billboard.heightM, billboard.height);
  if (billboard.height == OverlayHeight::Absolute &&
      billboard.heightM > 100e3) {
    // High up (a satellite): hidden only where the Earth is in the way.
    if (hiddenByEarth(ecef)) {
      return std::nullopt;
    }
  } else {
    // Behind the globe: the ellipsoid faces away from the eye there.
    const Vec3 normal = surfaceNormalEcef(billboard.latDeg, billboard.lonDeg);
    if (dot(normal, camera.eyeEcef() - ecef) <= 0.0) {
      return std::nullopt;
    }
  }
  const std::optional<ScreenPoint> screen = camera.project(ecef);
  return screen ? std::optional<QPointF>(QPointF(screen->xPx, screen->yPx))
                : std::nullopt;
}

void GlobeView::drawBillboards()
{
  m_billboardsDrawn = 0;
  m_labelsDrawn = 0;
  m_labelImages.endFrame();
  if (m_billboards.empty() && m_satelliteLabels.empty() &&
      m_aircraftLabels.empty() && m_vesselLabels.empty()) {
    return;
  }
  constexpr double cellPx = 6.0;
  constexpr int32_t mostLabels = 400;
  constexpr double marginPx = 64.0;
  const Camera& camera = m_controller.camera();
  const bool onMap = camera.morph() > 0.0;
  QPainter painter(this);
  painter.setRenderHint(QPainter::SmoothPixmapTransform, true);
  painter.setRenderHint(QPainter::Antialiasing, true);
  QFont font = painter.font();
  const double basePt = font.pointSizeF() > 0.0 ? font.pointSizeF() : 10.0;
  std::unordered_set<uint64_t> cells;
  std::vector<QRectF> labels;
  const QRectF visible =
      QRectF(rect()).adjusted(-marginPx, -marginPx, marginPx, marginPx);
  // Satellites' labels first: KML icons can't then crowd them out.
  std::vector<const BillboardDraw*> all;
  all.reserve(m_satelliteLabels.size() + m_aircraftLabels.size() +
              m_vesselLabels.size() + m_billboards.size());
  for (const BillboardDraw& billboard : m_satelliteLabels) {
    all.push_back(&billboard);
  }
  for (const BillboardDraw& billboard : m_aircraftLabels) {
    all.push_back(&billboard);
  }
  for (const BillboardDraw& billboard : m_vesselLabels) {
    all.push_back(&billboard);
  }
  for (const BillboardDraw& billboard : m_billboards) {
    all.push_back(&billboard);
  }
  for (const BillboardDraw* drawn : all) {
    const BillboardDraw& billboard = *drawn;
    if (billboard.opacity <= 0.0) {
      continue; // a layer faded right out: nothing, not even its cell
    }
    const std::optional<QPointF> at = billboardOnScreen(billboard);
    if (!at || !visible.contains(*at)) {
      continue;
    }
    painter.setOpacity(std::min(billboard.opacity, 1.0));
    if (billboard.stalk && !onMap) {
      drawBillboardStalk(painter, billboard, *at);
    }
    // One icon per cell where they crowd.
    const uint64_t cell =
        (static_cast<uint64_t>(
             static_cast<int64_t>(std::floor(at->x() / cellPx)))
         << 32) ^
        static_cast<uint64_t>(
            static_cast<int64_t>(std::floor(at->y() / cellPx)));
    if (!cells.insert(cell).second) {
      continue;
    }
    ++m_billboardsDrawn;
    const QRectF iconRect = drawBillboardIcon(painter, billboard, *at);
    if (billboard.label.isEmpty() || billboard.labelScale <= 0.0 ||
        m_labelsDrawn >= mostLabels) {
      continue;
    }
    font.setPointSizeF(basePt * billboard.labelScale);
    if (drawBillboardLabel(painter, font, billboard, *at, iconRect, labels,
                           m_labelImages)) {
      ++m_labelsDrawn;
    }
  }
}

void GlobeView::drawBillboardStalk(QPainter& painter,
                                   const BillboardDraw& billboard, QPointF at)
{
  const std::optional<ScreenPoint> foot =
      m_controller.camera().project(overlayEcef(
          billboard.latDeg, billboard.lonDeg, 0.0, OverlayHeight::Ground));
  if (foot) {
    painter.setPen(QPen(billboard.stalkColor, 1.5));
    painter.drawLine(QPointF(foot->xPx, foot->yPx), at);
  }
}

void GlobeView::drawRegions()
{
  if (m_outlines.empty() && m_drawing == RegionDrawing::None &&
      m_profileLine.size() < 2) {
    return;
  }
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);
  drawProfileLine(painter);
  painter.setPen(QPen(QColor(255, 200, 40), 2.0));
  for (const RegionGeometry& region : m_outlines) {
    for (const std::vector<LonLat>& ring : region.rings()) {
      for (const QPolygonF& piece : outlineOnScreen(ring, true)) {
        painter.drawPolyline(piece);
      }
    }
  }
  if (m_drawing != RegionDrawing::None) {
    drawRegionInProgress(painter);
    drawRegionHint(painter);
  }
}

void GlobeView::drawRegionInProgress(QPainter& painter) const
{
  // What is being drawn, with a rubber band to the pointer.
  std::vector<LonLat> drawn = m_drawnPoints;
  const std::optional<LonLat> pointer =
      m_pointerInside ? pickLonLat(m_pointerPx) : std::nullopt;
  if (pointer && !drawn.empty()) {
    if (m_drawing == RegionDrawing::Rectangle && m_drawingDrag) {
      const LonLat start = drawn.front();
      drawn = {start, LonLat{pointer->lonDeg, start.latDeg}, *pointer,
               LonLat{start.lonDeg, pointer->latDeg}};
    } else if (m_drawing == RegionDrawing::Polygon ||
               m_drawing == RegionDrawing::Line) {
      drawn.push_back(*pointer);
    }
  }
  painter.setPen(QPen(QColor(80, 220, 255), 2.0, Qt::DashLine));
  // Corners may lie either way round the antimeridian: keep each edge the
  // short way.
  for (std::size_t i = 1; i < drawn.size(); ++i) {
    drawn[i].lonDeg = drawn[i - 1].lonDeg +
                      shortLonDelta(drawn[i].lonDeg - drawn[i - 1].lonDeg);
  }
  const bool closed = m_drawing == RegionDrawing::Rectangle ||
                      (m_drawing == RegionDrawing::Polygon && drawn.size() > 2);
  for (const QPolygonF& piece : outlineOnScreen(drawn, closed)) {
    painter.drawPolyline(piece);
  }
  for (const LonLat& corner : m_drawnPoints) {
    const std::optional<ScreenPoint> screen =
        m_controller.camera().projectGeodetic(corner.latDeg, corner.lonDeg);
    if (screen) {
      painter.drawEllipse(QPointF(screen->xPx, screen->yPx), 3.0, 3.0);
    }
  }
}

void GlobeView::drawRegionHint(QPainter& painter) const
{
  // How to draw, at the top.
  QString text;
  if (m_drawing == RegionDrawing::Rectangle) {
    text = tr("Drag across the area to keep for offline use. Esc cancels.");
  } else if (m_drawing == RegionDrawing::Line) {
    text = tr("Click each point of the line to profile; double-click or "
              "press Enter to finish. Backspace removes a point, Esc "
              "cancels.");
  } else {
    text = tr("Click each corner of the area; double-click or press Enter "
              "to finish. Backspace removes a corner, Esc cancels.");
  }
  const QFontMetrics metrics(painter.font());
  const int32_t margin = 6;
  const int32_t textWidth =
      std::min(width() - 4 * margin, metrics.horizontalAdvance(text));
  const QRect box((width() - textWidth) / 2 - margin, margin,
                  textWidth + 2 * margin, metrics.height() + 2 * margin);
  painter.fillRect(box, QColor(0, 0, 0, 160));
  painter.setPen(QColor(235, 240, 250));
  painter.drawText(box, Qt::AlignCenter,
                   metrics.elidedText(text, Qt::ElideRight, textWidth));
}

void GlobeView::updatePointerReadout()
{
  if (!m_pointerInside) {
    return;
  }
  const std::optional<Geodetic> hit =
      m_controller.camera().pickGeodetic(m_pointerPx.x(), m_pointerPx.y());
  m_pointerGround = hit && m_globe
                        ? m_globe->groundHeight(hit->latDeg, hit->lonDeg)
                        : std::nullopt;
  emit pointerPositionChanged(hit.has_value(), hit ? hit->latDeg : 0.0,
                              hit ? hit->lonDeg : 0.0);
}

// --- Overlays
// -----------------------------------------------------------------

void GlobeView::drawOverlay()
{
  const QLocale locale;
  const Camera& camera = m_controller.camera();
  const CameraPose& pose = camera.pose();
  QStringList lines;
  lines << tr("Renderer: %1").arg(m_deviceInfo.renderer);
  lines << tr("CPU per frame: %1 ms mean, %2 ms max")
               .arg(locale.toString(m_cpuFrameStats.meanS() * 1000.0, 'f', 2),
                    locale.toString(m_cpuFrameStats.maxS() * 1000.0, 'f', 2));
  if (m_intervalStats.count() > 0) {
    lines << tr("While moving: %1 frames per second")
                 .arg(locale.toString(m_intervalStats.meanFps(), 'f', 1));
  }
  lines << tr("Frames drawn: %1").arg(locale.toString(m_framesRendered));
  if (m_globe) {
    const TileStatistics tiles = m_globe->tileStatistics();
    lines << tr("Tiles: %1 drawn (deepest level %2), %3 on the GPU (%4 MB), "
                "%5 wanted")
                 .arg(locale.toString(tiles.rendered),
                      locale.toString(tiles.deepestLevel),
                      locale.toString(tiles.resident),
                      locale.toString(static_cast<double>(tiles.gpuBytes) /
                                          (1024.0 * 1024.0),
                                      'f', 1),
                      locale.toString(tiles.requested));
    const VectorStatistics vectors = m_globe->vectorStatistics();
    lines << tr("Vectors: %1 tiles drawn, %2 triangles, %3 segments, %4 on "
                "the GPU (%5 MB)")
                 .arg(locale.toString(vectors.tilesDrawn),
                      locale.toString(vectors.triangles),
                      locale.toString(vectors.segments),
                      locale.toString(vectors.resident),
                      locale.toString(static_cast<double>(vectors.gpuBytes) /
                                          (1024.0 * 1024.0),
                                      'f', 1));
  }
  lines << tr("Target: %1, %2")
               .arg(formatLatitude(pose.targetLatDeg, locale),
                    formatLongitude(pose.targetLonDeg, locale));
  lines << tr("Range: %1, heading %2°, tilt %3°")
               .arg(formatDistance(pose.rangeM, locale),
                    locale.toString(pose.headingDeg, 'f', 1),
                    locale.toString(pose.tiltDeg, 'f', 1));
  lines << tr("Eye height: %1")
               .arg(formatDistance(camera.eyeGeodetic().heightM, locale));
  if (camera.morph() > 0.0) {
    lines << tr("Map: %1, %2 % of the way from the globe")
                 .arg(camera.mapProjection()->displayName(),
                      locale.toString(camera.morph() * 100.0, 'f', 0));
  }

  QPainter painter(this);
  painter.setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  const QFontMetrics metrics = painter.fontMetrics();
  int32_t textWidth = 0;
  for (const QString& line : lines) {
    textWidth = std::max(textWidth, metrics.horizontalAdvance(line));
  }
  const int32_t margin = 6;
  const int32_t lineHeight = metrics.lineSpacing();
  const QRect box(margin, margin, textWidth + 2 * margin,
                  lineHeight * static_cast<int32_t>(lines.size()) + 2 * margin);
  painter.fillRect(box, QColor(0, 0, 0, 160));
  painter.setPen(QColor(230, 235, 245));
  int32_t y = box.top() + margin + metrics.ascent();
  for (const QString& line : lines) {
    painter.drawText(box.left() + margin, y, line);
    y += lineHeight;
  }
}

void GlobeView::drawAttributions()
{
  if (!m_attributionsVisible || m_attributions.isEmpty()) {
    return;
  }
  // Small text on a translucent band in the bottom-right corner, one
  // line per source.
  QPainter painter(this);
  QFont font = painter.font();
  font.setPointSizeF(font.pointSizeF() * 0.85);
  painter.setFont(font);
  const QFontMetrics metrics(font);
  const int32_t margin = 4;
  int32_t textWidth = 0;
  for (const QString& line : m_attributions) {
    textWidth = std::max(textWidth, metrics.horizontalAdvance(line));
  }
  const int32_t lineHeight = metrics.lineSpacing();
  const int32_t boxHeight =
      lineHeight * static_cast<int32_t>(m_attributions.size()) + 2 * margin;
  const QRect box(width() - textWidth - 2 * margin, height() - boxHeight,
                  textWidth + 2 * margin, boxHeight);
  painter.fillRect(box, QColor(0, 0, 0, 120));
  painter.setPen(QColor(225, 230, 240));
  int32_t y = box.top() + margin + metrics.ascent();
  for (const QString& line : m_attributions) {
    painter.drawText(box.right() - margin - metrics.horizontalAdvance(line), y,
                     line);
    y += lineHeight;
  }
}

void GlobeView::drawScaleBar()
{
  m_scaleBarText.clear();
  if (!m_scaleBarVisible || m_controller.isMorphing()) {
    return;
  }
  const std::optional<ScaleBar> bar =
      scaleBarFor(m_controller.camera(), scaleBarMaximumWidthPx);
  if (!bar) {
    return;
  }
  const QLocale locale;
  // Where the scale changes over the view, say where the bar holds.
  m_scaleBarText = bar->variesAcrossView
                       ? tr("%1 at %2")
                             .arg(formatRoundDistance(bar->lengthM, locale),
                                  formatWholeLatitude(bar->latDeg, locale))
                       : formatRoundDistance(bar->lengthM, locale);
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, false);
  const QFontMetrics metrics = painter.fontMetrics();
  const int32_t margin = 6;
  const int32_t tick = 5;
  const int32_t barWidth = qRound(bar->widthPx);
  const int32_t boxWidth =
      std::max(barWidth, metrics.horizontalAdvance(m_scaleBarText)) +
      2 * margin;
  const int32_t boxHeight = metrics.lineSpacing() + tick + 2 * margin;
  const QRect box(margin, height() - boxHeight - margin, boxWidth, boxHeight);
  painter.fillRect(box, QColor(0, 0, 0, 120));
  painter.setPen(QColor(235, 238, 245));
  painter.drawText(box.left() + margin, box.top() + margin + metrics.ascent(),
                   m_scaleBarText);
  const int32_t left = box.left() + margin;
  const int32_t bottom = box.bottom() - margin;
  painter.drawLine(left, bottom, left + barWidth, bottom);
  painter.drawLine(left, bottom - tick, left, bottom);
  painter.drawLine(left + barWidth, bottom - tick, left + barWidth, bottom);
}

void GlobeView::drawError()
{
  QPainter painter(this);
  painter.fillRect(rect(), QColor(16, 18, 24));
  painter.setPen(QColor(230, 235, 245));
  const QString message =
      m_error.isEmpty()
          ? tr("The globe could not be drawn.")
          : tr("The globe needs OpenGL 3.3, which is not available:\n%1")
                .arg(m_error);
  painter.drawText(rect().adjusted(16, 16, -16, -16),
                   Qt::AlignCenter | Qt::TextWordWrap, message);
}

} // namespace ts
