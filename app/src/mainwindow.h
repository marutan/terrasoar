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
 * The application's main window.
 */
#ifndef TS_APP_MAINWINDOW_H
#define TS_APP_MAINWINDOW_H

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include <QDateTime>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QMainWindow>
#include <QPoint>
#include <QPointer>
#include <QString>

#include "ts/camera/camera.h"
#include "ts/kml/kmledit.h"
#include "ts/layers/layerdefinition.h"
#include "ts/packs/packmanifest.h"
#include "ts/providers/tileprovider.h"
#include "ts/regions/regiongeometry.h"
#include "ts/vector/vectorstyle.h"

class QAction;
class QCloseEvent;
class QActionGroup;
class QModelIndex;
class QDragEnterEvent;
class QDropEvent;
class QEvent;
class QLabel;
class QMenu;
class QTimer;
class QToolBar;
class QToolButton;

namespace ts
{

class BalloonWindow;
class ClockWidget;
class AircraftInfoWindow;
class AircraftLayers;
class AircraftListDialog;
class SatelliteInfoWindow;
class VesselInfoWindow;
class VesselLayers;
class VesselListDialog;
class SatelliteLayers;
class SatelliteListDialog;
class IconCache;
class KmlLinks;
struct KmlViewParameters;
struct KmlBillboard;
class ElevationProfileDialog;
class FeatureInfoWindow;
struct AboutDataRow;

class CountryAreas;
struct BillboardDraw;
struct FeatureInfoLocal;
class GlobeView;
class ImageryProvider;
class LayerTreeDock;
class LayerTreeModel;
class NewRegionDialog;
class OfflineRegionManager;
class OfflineRegionsDialog;
class PackManager;
class PackManagerDialog;
class ProjectAutosaver;
class ProjectFolderSync;
class ProjectStore;
struct Project;
class ProgramClock;
class ProviderRegistry;
class TimeBar;
struct LayerStack;

/**
 * The top-level window: the globe view, the layer tree dock, menus and
 * the status bar, which shows the position under the pointer and the eye
 * height. Projects (layer tree, camera and view) are opened and saved
 * from the File menu, which also opens the offline regions (areas of WMS
 * layers kept for use without a network). The View menu changes between the
 * 3D globe and the 2D map and picks the map's projection. Layers are added
 * from the Local Sources and Online Sources menus, aircraft, ships and
 * satellites from the Tracks menu, and the Tools menu holds the elevation
 * profile.
 *
 * All text is set in retranslateUi(), which runs again when the language
 * changes, so installing a translator at run time updates the window.
 *
 * @guithread
 */
class MainWindow : public QMainWindow
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(MainWindow)

public:
  /** Creates the window. @param parent Usual QWidget parent. */
  explicit MainWindow(QWidget* parent = nullptr);

  /** Destroys the window and its children. */
  ~MainWindow() override;

  /** Returns the layer tree. */
  LayerTreeModel* layerModel() const { return m_layers; }

  /**
   * Opens the project whose project file is @p path (File → Open
   * Project): saves and closes the one open, then shows the new one's
   * layers, camera and clock, and remembers it as the project to start
   * in. Returns false and sets @p errorString on failure (the current
   * project stays open).
   */
  bool openProject(const QString& path, QString* errorString);

  /**
   * Opens the project to start in: the one used last, else the default
   * project (made if missing). Sets @p message to why the last one
   * wasn't opened, if it wasn't. Returns false if no project could be
   * opened; the window then works without one, saving nothing.
   */
  bool openStartupProject(QString* message);

  /**
   * Makes the project @p name in the folder @p parentDir, with the layers
   * a new project starts with, and opens it (File → New Project). Refused
   * inside another project.
   */
  bool newProject(const QString& parentDir, const QString& name,
                  QString* errorString);

  /** Opens the default project, made if missing (File → Open Default Project).
   */
  bool openDefaultProject(QString* errorString);

  /**
   * Saves the open project now if anything is waiting to be saved (it is
   * saved soon after each change anyway). Returns false and sets
   * @p errorString if it couldn't be.
   */
  bool saveProject(QString* errorString);

  /**
   * Sets what asks whether a data file added to the project is copied
   * into it (true) or linked (false); nothing cancels the adding. By
   * default an ImportModeDialog asks. For tests.
   */
  void setImportModeChooser(
      std::function<std::optional<bool>(const QString& path, int64_t bytes)>
          chooser)
  {
    m_importModeChooser = std::move(chooser);
  }

  /** Returns true while data is being copied into the project. */
  bool isCopyingData() const { return !m_copies.empty(); }

  /**
   * Saves the tree's folder @p folderId, with what is in it and its data,
   * as a new project @p name in @p parentDir
   * (ProjectStore::copyFolderAsProject()); this project stays open.
   * Returns false and sets @p errorString on failure.
   */
  bool saveFolderAsProject(const QString& folderId, const QString& parentDir,
                           const QString& name, QString* errorString);

  /**
   * Saves a copy of the open project as the new project @p name in
   * @p parentDir (File → Save Copy of Project As); the open project stays
   * open. With no project open, what is shown is saved as the new project,
   * which is then the open one.
   */
  bool saveProjectCopy(const QString& parentDir, const QString& name,
                       QString* errorString);

  /**
   * Puts the open project back as it was in backup @p id (File → Restore
   * Earlier Version) and shows it.
   */
  bool restoreProjectBackup(const QString& id, QString* errorString);

  /** Saves the project as it is and closes it: no project is open. */
  void closeProject();

  /** Returns the open project, or null if there is none. */
  ProjectStore* projectStore() const { return m_store.get(); }

  /** Returns what saves the project when it changes. */
  ProjectAutosaver* autosaver() const { return m_autosaver; }

  /** Returns what a new project starts with: the default layers. */
  Project newProjectContent() const;

  /**
   * Opens @p path: a KML or KMZ file (openKml()), else a project. Returns
   * false and sets @p errorString if it can't be read.
   */
  bool openFile(const QString& path, QString* errorString);

  /**
   * Adds the KML or KMZ file at @p path to the layer tree: a collection
   * for its document with one for each folder, the placemarks of each in
   * a vector layer, visibility as the file has it; flies to the
   * document's view if it has one. Returns false and sets @p errorString
   * if it can't be read.
   */
  bool openKml(const QString& path, QString* errorString);

  /** Returns the NetworkLinks of the layer tree. */
  KmlLinks* kmlLinks() const { return m_kmlLinks; }

  /**
   * Checks the Regions of the KML in the layer tree against the view now
   * (it is done when the view stops moving): layers out of sight are left
   * out, links that come into sight are fetched.
   */
  void updateKmlRegions();

  /**
   * Returns the KML of the layer tree's entry @p nodeId as it would be
   * saved: the file read again with its text kept, the whole document for
   * its top entry, else a document holding just that folder, overlay or
   * link. Nothing (with @p errorString) if it isn't KML or can't be read.
   */
  std::optional<KmlDocument> kmlNodeDocument(const QString& nodeId,
                                             QString* errorString) const;

  /**
   * Starts a new KML document to draw in, where the user is in the layer
   * tree (in a project: in a folder of its own there, written at once);
   * returns its key (KmlEditDocument::key()).
   */
  QString newKmlDocument();

  /**
   * Makes the KML document holding the layer tree's entry @p nodeId
   * editable (read again with its text kept), its entries made again in
   * place (expanded, selected and faded as they were); returns its key,
   * empty if it isn't KML or can't be read. One already editable keeps its
   * key. Every edit does this first: the user never needs to.
   */
  QString ensureKmlEditable(const QString& nodeId);

  /**
   * Returns the document edits go into: the selected entry's (made
   * editable), else the one edited last, else a new one.
   */
  QString editableKmlDocument();

  /** Returns true if the KML file @p path is in the open project. */
  bool isProjectKml(const QString& path) const;

  /** Returns the document being edited with @p key, or null. */
  KmlEditDocument* kmlEditDocument(const QString& key) const;

  /**
   * Returns the key of the document edits go to: the selected entry's, or
   * the last one edited; empty if none.
   */
  QString activeKmlDocument() const;

  /**
   * Selects the feature at @p path of the document @p key (its handles
   * drawn to drag); an empty @p key selects nothing.
   */
  void selectKmlFeature(const QString& key, const QString& path);

  /** Returns the path of the selected feature; nothing if none. */
  std::optional<QString> selectedKmlFeature() const;

  /**
   * Makes layer tree entry @p nodeId the current one, its collections
   * opened and the tree scrolled to show it.
   */
  void showLayerNode(const QString& nodeId);

  /**
   * Returns the menu for a right click on the map at @p point (scale
   * @p degreesPerPixel): for the KML element there, its entry made current
   * in the layer tree, with Properties. Null if no KML element is there.
   */
  std::unique_ptr<QMenu> kmlMapMenu(LonLat point, double degreesPerPixel);

  /** Adds a placemark at @p at to the active document (as drawing does). */
  bool addKmlPlacemark(LonLat at);

  /** Adds a path through @p points to the active document. */
  bool addKmlPath(const std::vector<LonLat>& points);

  /** Adds a polygon with the corners @p corners to the active document. */
  bool addKmlPolygon(const std::vector<LonLat>& corners);

  /** Adds a hole with the corners @p corners to the selected polygon. */
  bool addKmlHole(const std::vector<LonLat>& corners);

  /** Adds the picture @p image over @p area to the active document. */
  bool addKmlGroundOverlay(const QString& image, const RegionGeometry& area,
                           const QString& crs = QString());

  /** Adds a folder to the active document. */
  bool addKmlFolder();

  /**
   * Gives the feature at @p path of document @p key the properties
   * @p feature, and the shared style @p shared its values (as the
   * Properties dialog does).
   */
  bool setKmlFeature(const QString& key, const QString& path,
                     const KmlFeature& feature,
                     const std::optional<KmlStyle>& shared);

  /**
   * Gives the element of layer tree entry @p nodeId the properties
   * @p feature (and @p shared its shared style's values), as Properties…
   * in the entry's menu does. A document opened as it is becomes the
   * editable copy first (ensureKmlEditable()), but only if something
   * changes. Returns false if nothing changed or it can't be changed.
   */
  bool setKmlEntryFeature(const QString& nodeId, const KmlFeature& feature,
                          const std::optional<KmlStyle>& shared);

  /**
   * The KML feature @p nodeId's entry shows, if it is one Properties can
   * change: a placemark or ground overlay of an opened document's own
   * file (not one a network link fetched).
   */
  const KmlFeature* kmlEntryFeature(const QString& nodeId) const;

  /**
   * Moves (or, if @p copy, copies) the KML features of entries @p ids
   * into the document entry or folder @p parent at @p row: dropped there
   * from other documents. Both documents are made editable; their changes
   * share an undo group, so Undo in either undoes both. The styles the
   * features use go with them, and the files they use are copied into the
   * target's folder in the project.
   */
  void transferKmlFeatures(const QStringList& ids, const QModelIndex& parent,
                           int32_t row, bool copy);

  /** Undoes the active document's last change. */
  bool undoKml();

  /** Redoes the active document's last undone change. */
  bool redoKml();

  /** Copies the selected feature (and to the clipboard as KML). */
  bool copyKml();

  /** Copies and deletes the selected feature. */
  bool cutKml();

  /** Pastes what was copied into the active document. */
  bool pasteKml();

  /** Deletes the selected feature. */
  bool deleteKml();

  /**
   * Saves the document @p key to @p path (KML or KMZ), noting it saved
   * there; false (with a message box) if it can't be.
   */
  bool saveKmlDocument(const QString& key, const QString& path);

  /** Returns the KML menu. */
  QMenu* kmlMenu() const { return m_kmlMenu; }

  /** Returns the KML nodes out of their Regions' sight (for tests). */
  QStringList kmlHiddenNodes() const
  {
    return QStringList(m_kmlInactive.begin(), m_kmlInactive.end());
  }

  /** Returns the balloon window, or null before the first balloon. */
  BalloonWindow* balloonWindow() const { return m_balloon; }

  /**
   * Saves the globe or map as it is drawn now to @p path as a PNG image
   * (File → Save Image). Returns false and sets @p errorString if there is
   * no view or the file can't be written.
   */
  bool saveImage(const QString& path, QString* errorString);

  /**
   * Returns the datasets for the About window: the base pack's and the
   * installed packs', with their sources, licences and attributions.
   */
  std::vector<AboutDataRow> aboutData() const;

  /**
   * Opens the Add Web Map Service (WMS) Layer dialog and adds what the user
   * chooses. With @p address, connects to it at once (tests).
   */
  void addWmsLayer(const QString& address = QString());

  /**
   * Opens the Add Web Map Tile Service (WMTS) Layer dialog and adds what the
   * user chooses. With @p address, connects to it at once (tests).
   */
  void addWmtsLayer(const QString& address = QString());

  /** Opens the Add XYZ Tile Layer dialog and adds what the user chooses. */
  void addXyzLayer();

  /**
   * Opens the Add Web Feature Service (WFS) Layer dialog and adds what the
   * user chooses. With @p address, connects to it at once (tests).
   */
  void addWfsLayer(const QString& address = QString());

  /**
   * Asks for a raster file (a GeoTIFF, an RPF A.TOC, …) and adds it as an
   * imagery layer.
   */
  void addImageryFile();

  /**
   * Adds the raster file @p path as a visible imagery layer at the top,
   * or returns false (and the reason in @p errorString) if it can't be
   * used.
   */
  bool addImageryLayer(const QString& path, QString* errorString = nullptr);

  /**
   * Asks for a DEM file and what its heights are measured from, and adds
   * it as an elevation layer.
   */
  void addElevationFile();

  /**
   * Adds the DEM file @p path, its heights above @p datum ("egm2008",
   * "egm96" or "ellipsoid"), as a visible elevation layer above the
   * others, with the terrain's current exaggeration.
   */
  // The file, then its datum.
  // NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
  void addElevationLayer(const QString& path, const QString& datum);

  /**
   * Opens the Add Web Terrain dialog and adds what the user chooses.
   */
  void addWebTerrain();

  /**
   * Adds the elevation layer @p layer, visible, above the other
   * elevation layers (so it takes priority over them), with the terrain's
   * current exaggeration.
   */
  void addElevationDefinition(const LayerDefinition& layer);

  /**
   * Shows the Elevation Profile window (not modal) and starts drawing a
   * line on the globe; returns the window (null without an OpenGL view).
   */
  ElevationProfileDialog* showElevationProfile();

  /**
   * Computes the profile along @p points (longitude, latitude) on a worker
   * thread and shows it in the Elevation Profile window (lines drawn on
   * the globe come here; tests call it directly).
   */
  void profileLine(const std::vector<LonLat>& points);

  /** Points of an elevation profile. */
  static constexpr int32_t profileSamples = 512;

  /**
   * Shows the Offline Regions window (not modal) and returns it.
   */
  OfflineRegionsDialog* showOfflineRegions();

  /**
   * Opens the New Offline Region dialog (not modal) for the WMS layers in
   * the project and returns it; null (after telling the user) if there
   * are none. Accepting it adds the region and starts its download.
   */
  NewRegionDialog* newOfflineRegion();

  /** Returns the offline regions. */
  OfflineRegionManager& offlineRegions() const { return *m_offlineRegions; }

  /** Shows the Data Packs window (not modal) and returns it. */
  PackManagerDialog* showDataPacks();

  /** Returns the extra data packs. */
  PackManager& packs() const { return *m_packs; }

  /** Returns the globe view, or null without OpenGL (tests). */
  GlobeView* globeView() const { return m_globeView; }
  /** Returns the sources of the vector layers drawn (for tests). */
  const QJsonArray& drawnVectorSources() const { return m_drawnVectors; }

  /**
   * Returns true while the globe view is loading tiles (false without
   * one).
   */
  bool isLoadingTiles() const;

  /** Returns the provider registry (tests). */
  ProviderRegistry& registry() const { return *m_registry; }

  /** Returns the program's clock, which layers with times follow. */
  ProgramClock* clock() const { return m_clock; }

  /** Returns the time slider (for tests). */
  TimeBar* timeBar() const { return m_timeBar; }

  /** Returns the clock in the status bar. */
  ClockWidget* clockWidget() const { return m_clockWidget; }

  /** Returns the satellites of the layer tree. */
  SatelliteLayers* satellites() const { return m_satellites; }

  /** Opens the Add Satellites dialog and adds what the user chooses. */
  void addSatellites();

  /**
   * Adds the satellite layer @p definition, visible, at the top of the
   * layer tree; returns its node id.
   */
  QString addSatelliteLayer(const LayerDefinition& definition);

  /**
   * Adds the TLE or OMM file @p path as a satellite layer; false (with
   * @p errorString) if it has no element sets.
   */
  bool addSatelliteFile(const QString& path, QString* errorString);

  /**
   * Shows the list of the satellites of layer @p nodeId (not modal) and
   * returns it; null if it isn't a satellite layer.
   */
  SatelliteListDialog* showSatelliteList(const QString& nodeId);

  /** Selects satellite @p catalogueNumber of layer @p nodeId, its details
   * shown. */
  void selectSatellite(const QString& nodeId, int32_t catalogueNumber);

  /** Downloads (or reads) layer @p nodeId's element sets again. */
  void refreshSatellites(const QString& nodeId);

  /** Returns the satellite details window, or null before the first. */
  SatelliteInfoWindow* satelliteInfoWindow() const { return m_satelliteInfo; }

  /** Returns the aircraft of the layer tree. */
  AircraftLayers* aircraft() const { return m_aircraft; }

  /** Opens the Import Aircraft ADS-B Data dialog (for @p path, if given). */
  void importAdsbData(const QString& path = QString());

  /** Opens the Connect to Aircraft ADS-B Receiver dialog. */
  void connectAdsbReceiver();

  /**
   * Adds the aircraft layer @p definition, visible, at the top of the
   * layer tree; returns its node id.
   */
  QString addAircraftLayer(const LayerDefinition& definition);

  /**
   * Adds the recording @p path as an aircraft layer if its format can be
   * told and read without asking (SBS, timed raw messages, readsb JSON,
   * traces); otherwise opens the import dialog for it. False (with
   * @p errorString) if it isn't ADS-B data.
   */
  bool openAdsbFile(const QString& path, QString* errorString);

  /**
   * Shows the list of the aircraft of layer @p nodeId (not modal) and
   * returns it; null if it isn't an aircraft layer.
   */
  AircraftListDialog* showAircraftList(const QString& nodeId);

  /** Selects aircraft @p address of layer @p nodeId, its details shown. */
  void selectAircraft(const QString& nodeId, std::optional<uint32_t> address);

  /** Returns the aircraft details window, or null before the first. */
  AircraftInfoWindow* aircraftInfoWindow() const { return m_aircraftInfo; }

  /** Makes the camera follow the selected aircraft (or stop). */
  void setFollowingAircraft(bool follow);

  /** Returns true while the camera follows the selected aircraft. */
  bool isFollowingAircraft() const { return m_followAircraft; }

  /** Returns the ships of the layer tree. */
  VesselLayers* vessels() const { return m_vessels; }

  /** Opens the Import Maritime AIS Data dialog (for @p path, if given). */
  void importAisData(const QString& path = QString());

  /** Opens the Add Maritime AIS Source dialog (a receiver or an open feed). */
  void addAisSource();

  /** Adds the ship layer @p definition; returns its node id. */
  QString addVesselLayer(const LayerDefinition& definition);

  /**
   * Adds the AIS recording @p path as a ship layer if it can be read
   * without asking (NMEA with times, CSV with NOAA's columns); otherwise
   * opens the import dialog. False (with @p errorString) if it isn't AIS.
   */
  bool openAisFile(const QString& path, QString* errorString);

  /** Shows the list of layer @p nodeId's stations; null if not ships. */
  VesselListDialog* showVesselList(const QString& nodeId);

  /** Selects station @p mmsi of layer @p nodeId, its details shown. */
  void selectVessel(const QString& nodeId, std::optional<uint32_t> mmsi);

  /** Returns the ship details window, or null before the first. */
  VesselInfoWindow* vesselInfoWindow() const { return m_vesselInfo; }

  /** Makes the camera follow the selected station (or stop). */
  void setFollowingVessel(bool follow);

  /** Returns true while the camera follows the selected station. */
  bool isFollowingVessel() const { return m_followVessel; }

  /** Opens layer @p nodeId's ship properties (modal). */
  void showVesselProperties(const QString& nodeId);

  /**
   * Exports station @p mmsi of layer @p nodeId's track to @p path (KML,
   * GPX or CSV by its suffix); false with @p errorString if not.
   */
  bool exportVesselTrack(const QString& nodeId, uint32_t mmsi,
                         const QString& path, QString* errorString);

  /** Opens layer @p nodeId's aircraft properties (modal). */
  void showAircraftProperties(const QString& nodeId);

  /**
   * Exports aircraft @p address of layer @p nodeId's track to @p path
   * (KML, GPX or CSV by its suffix); false with @p errorString if not.
   */
  bool exportAircraftTrack(const QString& nodeId, uint32_t address,
                           const QString& path, QString* errorString);

  /**
   * Asks the visible WMS layers that can be queried what they have at
   * @p point (GetFeatureInfo, at the scale of @p degreesPerPixel) and shows
   * the answers in the What Is Here window. Returns the number of layers
   * asked; none if Tools → What Is Here on Click is off.
   */
  int32_t identifyAt(LonLat point, double degreesPerPixel);

  /** Returns the What Is Here window, or null before the first click. */
  FeatureInfoWindow* featureInfoWindow() const { return m_featureInfoWindow; }

  /** Returns the open project's file, empty if no project is open. */
  QString projectPath() const;

  /** What is known about the base pack. */
  enum class BasePackState {
    Missing,  ///< No base pack was found.
    Checking, ///< Found; its checksums are being verified.
    Ok,       ///< Found and intact.
    Damaged,  ///< Found, but a file is missing or changed.
  };

  /** Returns the base pack's state. */
  BasePackState basePackState() const { return m_basePackState; }

  /** Returns the base pack's directory, empty if there is none. */
  const QString& basePackDirectory() const { return m_basePackDirectory; }

  /**
   * Returns what the window shows, as JSON for `--measure`: the base
   * pack's state, the layers drawn (top first), layers whose source is
   * offline or failing, the attributions, the
   * view (globe or map, the projection, the scale bar's text) and the
   * last frame's tile counts.
   */
  QJsonObject stateReport() const;

signals:
  /** The base pack's checksums have been verified (see basePackState()). */
  void basePackVerified();

protected:
  /** Re-applies all text on QEvent::LanguageChange. */
  void changeEvent(QEvent* event) override;
  /** Saves the project before the window closes. */
  void closeEvent(QCloseEvent* event) override;
  /** Accepts KML, KMZ and project files dragged onto the window. */
  void dragEnterEvent(QDragEnterEvent* event) override;
  /** Opens the KML, KMZ or project files dropped on the window. */
  void dropEvent(QDropEvent* event) override;

private:
  void createActions();
  QModelIndex topmostElevationLayer() const;
  void syncTerrainActions();
  void createMenus();
  /** The toolbar under the menu bar, above the Layers panel and the view. */
  void createToolBar();
  /** Fills the toolbar's Quick Maps menu (mainwindowquickmaps.cpp). */
  void createQuickMaps();
  /**
   * Adds Quick Maps entry @p index at once, with the choices the Add dialog
   * would make, or says in the status bar why it can't.
   */
  void addQuickMap(std::size_t index);
  /**
   * Sets the 2D Map action's toolbar icon and tooltip to the view a click
   * goes to: "2D" on the globe, "3D" on the map.
   */
  void updateMapViewIcon();

  /** Draws the toolbar's icons again, in the palette's text colour. */
  void updateToolBarIcons();
  void createKmlEditing();
  void retranslateKmlEditing();
  void updateKmlActions();
  void refreshKmlDocument(const QString& key);
  /**
   * The opacity of each entry under @p index that is not fully opaque,
   * keyed by kmlEntryKey(), so refreshKmlDocument() can give it back to
   * the entry made again.
   */
  std::map<QString, double> kmlEntryOpacities(const QModelIndex& index) const;
  /** Gives each entry under @p index its opacity from @p opacities. */
  void restoreKmlEntryOpacities(const QModelIndex& index,
                                const std::map<QString, double>& opacities);
  /**
   * The key for the entry @p index across a refresh: its feature's path in
   * the document and its name, so an entry whose path now names another
   * feature (one before it deleted) does not take its opacity. Empty if
   * the entry is not one of a document's.
   */
  QString kmlEntryKey(const QModelIndex& index) const;
  QString kmlKeyOf(const QString& nodeId) const;
  QString kmlTargetFolder(const QString& key) const;
  bool addKmlFeatureToActive(const QString& description, KmlFeature feature);
  bool kmlClicked(LonLat point, double degreesPerPixel);
  /** A KML element drawn on the map (kmlItemAt()). */
  struct KmlHit {
    /** Its document's path (or key, being edited). */
    QString file;
    /** Its path in the document. */
    QString path;
    /** Its layer tree entry, or its nearest ancestor's; empty if none. */
    QString nodeId;
  };
  std::optional<KmlHit> kmlItemAt(LonLat point, double degreesPerPixel);
  QString kmlNodeFor(const QString& file, QString path) const;
  void kmlRightClicked(LonLat point, double degreesPerPixel, QPoint globalPx);
  void startKmlDrawing(int32_t kind);
  void kmlLineDrawn(const std::vector<LonLat>& points);
  void kmlRegionDrawn(const RegionGeometry& region);
  void kmlHandleDragged(int32_t index, LonLat to,
                        Qt::KeyboardModifiers modifiers);
  void kmlHandleMoved(int32_t index, LonLat to,
                      Qt::KeyboardModifiers modifiers);
  void endKmlDragPreview();
  void kmlHandleDeleted(int32_t index);
  void showKmlHandles();
  void showKmlProperties();
  /** Properties… on a KML entry in the layer tree. */
  void showKmlEntryProperties(const QString& nodeId);
  /** The view as a KML view, for the Properties dialog's View tab. */
  KmlView currentKmlView() const;
  /**
   * KML → Export KML or KMZ…: the selected document (else the one edited
   * last) written to a file the user chooses.
   */
  bool exportKmlActive();
  /** The entry of the KML document the selected entry is in, or invalid. */
  QModelIndex selectedKmlRoot() const;
  /** @p path relative to the project if it is the project's KML, else as is. */
  QString projectKmlPath(const QString& path) const;
  /** Undoes (or redoes) the active document's change, and its group's. */
  bool undoOrRedoKml(bool undo);
  /**
   * The address a KML file at @p where gets in a document whose folder is
   * @p targetDir (copied into its files/; empty dir: none, the address as
   * it is). Empty keeps the address the feature had.
   */
  static QString relocatedKmlFile(const QString& where,
                                  const QString& targetDir);
  /**
   * The documents' own features among entries @p ids that are not in the
   * document whose entry is @p targetRootId: (root entry id, feature
   * path) pairs, for transferKmlFeatures().
   */
  std::vector<std::pair<QString, QString>>
  kmlFeaturesFromOthers(const QStringList& ids,
                        const QString& targetRootId) const;
  /**
   * Takes the features at the paths of @p fromKeys (document key → paths)
   * out of their documents, as one edit each in undo group @p group.
   */
  void takeKmlFeatures(std::map<QString, std::vector<QString>>& fromKeys,
                       int64_t group);
  /** Whether KML feature path @p a comes after @p b in its document. */
  static bool kmlPathAfter(const QString& a, const QString& b);
  /**
   * Writes the project's own KML documents that changed, each to its
   * folder; false and @p errorString if one couldn't be.
   */
  bool flushKmlDocuments(QString* errorString);
  /** Data moved in the project from @p from to @p to (relative paths). */
  void kmlDataMoved(const QString& from, const QString& to);
  void kmlNodesMoved();
  QJsonArray kmlProjectEntries();
  void openKmlProjectEntries(const QJsonArray& entries);
  QJsonArray kmlProjectLayers(const QJsonArray& entries) const;
  void syncKmlEntry(const QModelIndex& index);
  /** Writes the visibility switched in the tree into the documents. */
  void applyKmlVisibility();
  std::optional<KmlDocument> kmlToPaste() const;
  std::shared_ptr<const KmlDocument>
  kmlProjectDocument(const QJsonObject& entry, QString* path);
  void fillKmlEntry(const QModelIndex& node, const KmlDocument& document);
  QJsonObject withKmlRevision(QJsonObject source) const;
  void retranslateUi();
  void showAbout();
  void showPointerPosition(bool onGlobe, double latDeg, double lonDeg);
  void showEyeHeight(double eyeHeightM);
  void refreshLayers();
  void watchLayerStatus(const LayerStack& stack);
  void clockMoved();
  void updateSun();
  void createSatellites();
  void refreshSatelliteLayers(const LayerStack& stack);
  void satellitesDrawn();
  void satelliteSetLoaded(const QJsonObject& source);
  void satelliteMarkerClicked(int32_t index);
  void updateSatelliteInfo();
  void satellitePointerSettled();
  std::vector<QAction*> satelliteNodeActions(const QString& id,
                                             QObject* parent);
  void showSatelliteProperties(const QString& nodeId);
  void createShips();
  void refreshVesselLayers(const LayerStack& stack);
  void vesselsDrawn();
  void vesselTrailsChanged();
  void vesselSetChanged(const QJsonObject& source);
  void vesselMarkerClicked(int32_t index);
  void updateVesselInfo();
  std::vector<QAction*> vesselNodeActions(const QString& id, QObject* parent);
  void createAircraft();
  void refreshAircraftLayers(const LayerStack& stack);
  void aircraftDrawn();
  void aircraftTrailsChanged();
  void aircraftSetChanged(const QJsonObject& source);
  void aircraftMarkerClicked(int32_t index);
  void updateAircraftInfo();
  std::vector<QAction*> aircraftNodeActions(const QString& id, QObject* parent);
  void openKmlDialog();
  /**
   * Adds the entries of @p container at @p row under @p parent (the top of
   * the tree if invalid) and returns its own. A document's top entry
   * (@p featurePath empty) outside KML is marked as a KML document.
   */
  QModelIndex addKmlFeature(const KmlDocument& document,
                            const KmlFeature& container,
                            const QString& featurePath,
                            const QModelIndex& parent, int32_t row);
  void addKmlFeatureEntries(const KmlDocument& document,
                            const KmlFeature& container,
                            const QString& featurePath,
                            const QModelIndex& parent, int32_t row);
  std::vector<QAction*> nodeActions(const QModelIndex& index, QObject* parent);
  /**
   * Returns the default style of the built-in vector layer with tree node
   * @p nodeId (Shoreline, Land, the Graticule); none for other entries.
   */
  std::optional<VectorStyle> builtinVectorDefaults(const QString& nodeId) const;
  /** Lets the user change a built-in vector layer's colours and width. */
  void showVectorProperties(const QString& nodeId);
  bool isNightLayer(const QString& nodeId) const;
  void showNightProperties(const QString& nodeId);
  /** True for an imagery or terrain layer (not a collection). */
  bool isTileLayer(const QString& nodeId) const;
  /** Lets the user change a tile layer's name (and imagery's opacity). */
  void showTileProperties(const QString& nodeId);
  bool showBalloonAt(LonLat point, double degreesPerPixel);
  std::vector<FeatureInfoLocal> localFeatureInfo(const LayerStack& stack,
                                                 LonLat point,
                                                 double degreesPerPixel) const;
  void refreshBillboards(const LayerStack& stack);
  BillboardDraw billboardDraw(const KmlBillboard& billboard);
  void createPackLayers();
  void updatePackLayers();
  void refreshPackLabels();
  void updatePackLabelTimer(const LayerStack& stack);
  static bool hasLabelLayers(const LayerStack& stack);
  QImage tintedIcon(const QString& where, const QColor& tint,
                    bool pushpin = true);
  /**
   * Runs @p work on another thread while the window keeps going (a busy
   * dialog saying @p text if it takes a while); returns what it does.
   */
  bool runBusy(const QString& text, const std::function<bool(QString*)>& work,
               QString* errorString);
  /**
   * Copies the KML or KMZ file @p path into the project, in a folder of
   * its own in the folder of @p parent (`doc.kml` and the files it uses).
   * Returns that folder, relative to the project folder.
   */
  std::optional<QString> importKml(const QString& path,
                                   const QModelIndex& parent,
                                   QString* errorString);
  std::shared_ptr<const KmlDocument> readKmlInBackground(const QString& path,
                                                         QString* errorString);
  void addKmlChildren(const KmlDocument& document, const KmlFeature& container,
                      const QString& featurePath,
                      const QModelIndex& collection);
  void addKmlPlaces(const KmlDocument& document, const QString& featurePath,
                    const QModelIndex& collection, int32_t row, bool deep);
  /**
   * Adds @p placemark (at @p featurePath) as an entry of its own: a layer
   * of that placemark alone, named after it.
   */
  void addKmlPlace(const KmlDocument& document, const KmlFeature& placemark,
                   const QString& featurePath, const QModelIndex& collection,
                   int32_t row);
  /**
   * The name of @p feature's entry in the layer tree: its own, else one
   * for its kind (a placemark's for its geometry).
   */
  static QString kmlEntryName(const KmlFeature& feature);
  /** A KML entry chosen in the layer tree: its element is selected. */
  void kmlEntryChosen(const QModelIndex& index);
  void addKmlLink(const KmlDocument& document, const KmlFeature& link,
                  const QString& featurePath, const QModelIndex& parent,
                  int32_t row);
  KmlViewParameters currentViewParameters() const;
  void kmlLinkLoaded(const QString& nodeId, const QString& path,
                     bool flyToView);
  void forgetRemovedKmlNodes();
  void kmlCameraMoved();
  void kmlCheckChanged(const QModelIndex& topLeft);
  const std::vector<QDateTime>& kmlBoundaries(const QJsonObject& source) const;
  /** Returns the times of all of the file a KML layer @p source is of. */
  const std::vector<QDateTime>&
  kmlFileBoundaries(const QJsonObject& source) const;
  std::vector<QAction*> flyThereActions(const QString& id, QObject* parent);
  std::optional<CameraPose> kmlNodePose(const QString& id) const;
  void addKmlOverlay(const KmlDocument& document, const KmlFeature& overlay,
                     const QString& featurePath, const QModelIndex& parent,
                     int32_t row);
  LayerStack timedStack() const;
  /**
   * Returns @p stack with each run of one KML file's layers (one after
   * another, of one revision and opacity) as one layer, the screen
   * overlays' aside: a file of 100,000 placemarks listed one by one is
   * then drawn as one source, not 100,000.
   */
  LayerStack mergeKmlLayers(const LayerStack& stack) const;
  /** Returns what is drawn now: timedStack() at the clock, merged. */
  LayerStack drawnStack() const;
  void updateTimeBar(const LayerStack& stack);
  void applyImageryDraws(const LayerStack& stack, QStringList* errors);
  void updateLayerStatus();
  void syncViewActions();
  void showProjectionSettings();
  void openProjectDialog();
  void newProjectDialog();
  void saveCopyDialog();
  void restoreBackupDialog();
  bool openStore(std::unique_ptr<ProjectStore> store, QString* errorString);
  void applyProject(const Project& project);
  Project currentProject();
  bool autosave();
  void updateProjectActions();
  void saveFolderAsProjectDialog(const QString& folderId);
  /** Sets the project's name, shown by its entry and the window title. */
  void setProjectName(const QString& name);
  void createFolderSync();
  void watchForChanges();
  void saveImageDialog();
  void findBasePack();
  void pollBasePackCheck();
  void showBasePackResult(bool ok, const QString& problem);

  /** The globe, or null where the platform has no OpenGL. */
  GlobeView* m_globeView = nullptr;
  /** Shown instead of the globe without OpenGL. */
  QLabel* m_noGlobeLabel = nullptr;
  QMenu* m_fileMenu = nullptr;
  QMenu* m_viewMenu = nullptr;
  QMenu* m_toolsMenu = nullptr;
  QMenu* m_localSourcesMenu = nullptr;
  QMenu* m_onlineSourcesMenu = nullptr;
  QMenu* m_tracksMenu = nullptr;
  QMenu* m_helpMenu = nullptr;
  QToolBar* m_mainToolBar = nullptr;
  /** The toolbar's Quick Maps button and its menu of catalogue layers. */
  QToolButton* m_quickMapsButton = nullptr;
  QMenu* m_quickMapsMenu = nullptr;
  /** The toolbar's action holding the Quick Maps button. */
  QAction* m_quickMapsAction = nullptr;
  QAction* m_quitAction = nullptr;
  QAction* m_debugOverlayAction = nullptr;
  QAction* m_resetViewAction = nullptr;
  QAction* m_mapViewAction = nullptr;
  QAction* m_scaleBarAction = nullptr;
  QAction* m_attributionsAction = nullptr;
  QAction* m_navigationControlsAction = nullptr;
  QMenu* m_navigationCornerMenu = nullptr;
  QActionGroup* m_navigationCornerGroup = nullptr;
  QAction* m_ellipsoidalHeightsAction = nullptr;
  QAction* m_hillshadeAction = nullptr;
  QAction* m_profileAction = nullptr;
  QPointer<ElevationProfileDialog> m_profileDialog;
  /** Cancels the profile being computed, if any. */
  std::shared_ptr<std::atomic<bool>> m_profileCancel;
  /** The line of the profile shown. */
  std::vector<LonLat> m_profileLine;
  QAction* m_addElevationAction = nullptr;
  QAction* m_addImageryAction = nullptr;
  QAction* m_addWebTerrainAction = nullptr;
  QMenu* m_projectionMenu = nullptr;
  QActionGroup* m_projectionGroup = nullptr;
  QAction* m_projectionSettingsAction = nullptr;
  QMenu* m_exaggerationMenu = nullptr;
  QActionGroup* m_exaggerationGroup = nullptr;
  QAction* m_newProjectAction = nullptr;
  QAction* m_openAction = nullptr;
  QAction* m_openDefaultAction = nullptr;
  QAction* m_saveCopyAction = nullptr;
  QAction* m_restoreAction = nullptr;
  QAction* m_saveImageAction = nullptr;
  /** Where the last image was saved (the next one is offered there). */
  QString m_imageDirectory;
  LayerTreeDock* m_layerDock = nullptr;
  /** The open project; null if none could be opened. */
  std::unique_ptr<ProjectStore> m_store;
  ProjectAutosaver* m_autosaver = nullptr;
  /** Keeps the project's data folders in step with the tree's. */
  ProjectFolderSync* m_folderSync = nullptr;
  /** A layer's data being copied into the project, on a thread. */
  struct DataCopy {
    std::thread thread;
    std::atomic<bool> cancel{false};
    std::atomic<bool> finished{false};
    std::atomic<int64_t> doneBytes{0};
    std::atomic<int64_t> totalBytes{0};
    /** Set by the thread before finished: the main file's new name. */
    std::optional<QString> copied;
    /** Set by the thread before finished: why it failed. */
    QString error;
    /** The folder it goes in (absolute). */
    QString dir;
  };
  /**
   * Asks whether the local file of @p definition's source is copied into
   * the project (true) or linked (false); nothing if the user cancels.
   * False with no question when there is no project, no local file, or
   * it is already in the project, or for RPF charts (A.TOC, always
   * linked).
   */
  std::optional<bool> askToCopy(const LayerDefinition& definition);
  /**
   * Copies layer @p nodeId's file (and those that go with it) into its
   * folder's folder in the project, on a thread; the layer shows the file
   * where it is meanwhile, its status saying so, and changes to the copy
   * when it is done. Removing the layer cancels it.
   */
  void startDataCopy(const QString& nodeId);
  /** Looks at the copies going on: progress, the finished ones. */
  void checkDataCopies();
  /** A copy finished (or cancelled): its layer takes it, or not. */
  void finishDataCopy(const QString& nodeId, DataCopy& copy);
  /** Cancels every copy and waits for them (a project closing). */
  void cancelDataCopies();
  /** The copies going on, by node id. */
  std::map<QString, std::unique_ptr<DataCopy>> m_copies;
  /** Runs only while copies go on. */
  QTimer* m_copyTimer = nullptr;
  std::function<std::optional<bool>(const QString&, int64_t)>
      m_importModeChooser;
  /** The open project's name (shown in the title). */
  QString m_projectName;
  QAction* m_userGuideAction = nullptr;
  QAction* m_aboutAction = nullptr;
  QLabel* m_statusLabel = nullptr;
  QLabel* m_pointerLabel = nullptr;
  QLabel* m_eyeLabel = nullptr;
  LayerTreeModel* m_layers = nullptr;
  std::unique_ptr<ProviderRegistry> m_registry;
  QAction* m_addWmsAction = nullptr;
  QAction* m_addWmtsAction = nullptr;
  QAction* m_addXyzAction = nullptr;
  QAction* m_addWfsAction = nullptr;
  QAction* m_openKmlAction = nullptr;
  BalloonWindow* m_balloon = nullptr;
  /** The KML documents being edited, by key. */
  std::map<QString, std::unique_ptr<KmlEditDocument>> m_kmlEdits;
  /** Each KML document's entry in the layer tree: node id → path. */
  std::map<QString, QString> m_kmlRoots;
  /**
   * The documents of opened files and loaded links, by the id of their
   * entry: kept while it is, so that a file isn't read again whenever
   * nothing of it is drawn (switched off).
   */
  std::map<QString, std::shared_ptr<const KmlDocument>> m_kmlOpened;
  /** Forgets removed KML entries soon after rows go. */
  QTimer* m_kmlForgetTimer = nullptr;
  /**
   * Visibility of the elements of documents being edited, switched in the
   * layer tree and not yet written: document key → element path → shown.
   */
  std::map<QString, std::map<QString, bool>> m_kmlVisibility;
  /** Writes m_kmlVisibility once the switching is done. */
  QTimer* m_kmlVisibilityTimer = nullptr;
  /** The document edited last (its key). */
  QString m_kmlActive;
  /** The selected feature: document key and path. */
  std::optional<std::pair<QString, QString>> m_kmlSelection;
  /** The handles shown for it. */
  std::vector<KmlHandle> m_kmlHandles;
  /**
   * While a ground overlay's corner is dragged: it (document key, path),
   * not drawn by its layer but previewed by the view.
   */
  std::optional<std::pair<QString, QString>> m_kmlDragOverlay;
  /** Its picture for the preview (null: the outline only). */
  QImage m_kmlDragPicture;
  /** The dragged overlay's opacity in the tree, for its preview. */
  double m_kmlDragAlpha = 1.0;
  /** What is being drawn for KML (KmlDrawing in mainwindowkml.cpp). */
  int32_t m_kmlDrawing = 0;
  /** The picture of the ground overlay being drawn. */
  QString m_kmlOverlayImage;
  /** Its projection (KmlFeature::pictureCrs). */
  QString m_kmlOverlayCrs;
  /** What was copied: a document holding it and the styles it uses. */
  std::optional<KmlDocument> m_kmlClipboard;
  QMenu* m_kmlMenu = nullptr;
  QAction* m_newKmlAction = nullptr;
  QAction* m_addPlacemarkAction = nullptr;
  QAction* m_addPathAction = nullptr;
  QAction* m_addPolygonAction = nullptr;
  QAction* m_addHoleAction = nullptr;
  QAction* m_addOverlayAction = nullptr;
  QAction* m_addFolderAction = nullptr;
  QAction* m_kmlPropertiesAction = nullptr;
  QAction* m_kmlCutAction = nullptr;
  QAction* m_kmlCopyAction = nullptr;
  QAction* m_kmlPasteAction = nullptr;
  QAction* m_kmlDeleteAction = nullptr;
  QAction* m_kmlUndoAction = nullptr;
  QAction* m_kmlRedoAction = nullptr;
  QAction* m_kmlExportAction = nullptr;
  /** The last undo group given to a change of several documents. */
  int64_t m_kmlEditGroup = 0;
  IconCache* m_icons = nullptr;
  KmlLinks* m_kmlLinks = nullptr;
  /** Waits for the view to stop before checking KML Regions. */
  QTimer* m_kmlViewTimer = nullptr;
  /** Follows the view with the pack layers' labels (Phase 21). */
  QTimer* m_packLabelTimer = nullptr;
  /** The pack layers' labels, drawn with the KML billboards. */
  std::vector<BillboardDraw> m_packLabels;
  std::optional<CameraPose> m_lastKmlPose;
  /** KML layers out of their Regions' sight: left out of the stack. */
  std::set<QString> m_kmlInactive;
  /** KML radio folders (ListStyle radioFolder) by node id. */
  std::set<QString> m_kmlRadio;
  /** Set while the main window changes KML nodes itself. */
  bool m_refreshingKml = false;
  /** The vector sources drawn (KML's change with the clock). */
  QJsonArray m_drawnVectors;
  /** Each KML layer's time boundaries, by path, container and depth. */
  mutable std::map<QString, std::vector<QDateTime>> m_kmlBoundaries;
  /** Icons tinted by their IconStyle colour: address and colour → image. */
  std::map<std::pair<QString, QRgb>, QImage> m_tintedIcons;
  /** KML nodes of the layer tree: node id → file and feature path. */
  std::map<QString, std::pair<QString, QString>> m_kmlNodes;
  QAction* m_featureInfoAction = nullptr;
  FeatureInfoWindow* m_featureInfoWindow = nullptr;
  QAction* m_offlineRegionsAction = nullptr;
  /** Destroyed before the registry. */
  std::unique_ptr<OfflineRegionManager> m_offlineRegions;
  QPointer<OfflineRegionsDialog> m_offlineRegionsDialog;
  QPointer<NewRegionDialog> m_newRegionDialog;
  QAction* m_dataPacksAction = nullptr;
  /** Destroyed before the registry. */
  std::unique_ptr<PackManager> m_packs;
  QPointer<PackManagerDialog> m_packsDialog;
  QLabel* m_downloadLabel = nullptr;
  /** The imagery layers' providers, by node id, for their status. */
  std::vector<std::pair<QString, std::shared_ptr<ImageryProvider>>>
      m_layerProviders;
  /** Layers whose source can't be opened, by node id, with the reason. */
  std::vector<std::pair<QString, QString>> m_brokenLayers;
  /** Passes status changes from loader threads to this window. */
  std::shared_ptr<QTimer> m_statusRelay;
  ProgramClock* m_clock = nullptr;
  TimeBar* m_timeBar = nullptr;
  ClockWidget* m_clockWidget = nullptr;
  QMenu* m_clockMenu = nullptr;
  SatelliteLayers* m_satellites = nullptr;
  SatelliteInfoWindow* m_satelliteInfo = nullptr;
  QPointer<SatelliteListDialog> m_satelliteList;
  QAction* m_addSatellitesAction = nullptr;
  /** Waits for the pointer to stop before finding passes under it. */
  QTimer* m_satellitePointerTimer = nullptr;
  /** Old elements already pointed out, by source. */
  std::set<QString> m_oldSatelliteNotes;
  VesselLayers* m_vessels = nullptr;
  VesselInfoWindow* m_vesselInfo = nullptr;
  QPointer<VesselListDialog> m_vesselList;
  QAction* m_importAisAction = nullptr;
  QAction* m_addAisSourceAction = nullptr;
  bool m_followVessel = false;
  /** Ship recordings whose start the clock was moved to, by source. */
  std::set<QString> m_vesselsStarted;
  AircraftLayers* m_aircraft = nullptr;
  AircraftInfoWindow* m_aircraftInfo = nullptr;
  QPointer<AircraftListDialog> m_aircraftList;
  QAction* m_importAdsbAction = nullptr;
  QAction* m_connectReceiverAction = nullptr;
  bool m_followAircraft = false;
  /** Recordings whose start the clock was moved to, by source. */
  std::set<QString> m_aircraftStarted;
  /** The imagery sources last drawn, as drawn at the clock's time. */
  QJsonArray m_drawnImagery;
  /** True once the time slider was shown for a layer with times. */
  bool m_timeBarOffered = false;
  QString m_basePackDirectory;
  /** The base pack's country outlines, if it has them (read when needed). */
  QString m_countriesFile;
  std::shared_ptr<const CountryAreas> m_countries;
  BasePackState m_basePackState = BasePackState::Missing;
  QString m_basePackProblem;
  /** Verifies the base pack off the GUI thread; joined on destruction. */
  std::thread m_basePackCheck;
  std::atomic<bool> m_cancelBasePackCheck{false};
  /** The check's result, set by its thread, taken by pollBasePackCheck(). */
  std::optional<PackVerification> m_basePackResult;
  std::mutex m_basePackMutex;
  QTimer* m_basePackPoll = nullptr;
  bool m_pointerOnGlobe = false;
  double m_pointerLatDeg = 0.0;
  double m_pointerLonDeg = 0.0;
  double m_eyeHeightM = 0.0;
};

} // namespace ts

#endif // TS_APP_MAINWINDOW_H
