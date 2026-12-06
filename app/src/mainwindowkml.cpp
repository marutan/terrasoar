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
// The main window's KML editing: new and editable documents, drawing
// elements, selecting and dragging their points, properties, the
// clipboard, undo and redo, saving, and KML in projects. The rest of the
// window is in mainwindow.cpp.

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QFileDialog>
#include <QFileInfo>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonObject>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QModelIndex>
#include <QStatusBar>
#include <QString>
#include <QTimer>
#include <QTreeView>
#include <QUuid>

#include "globeview.h"
#include "kmlexport.h"
#include "kmlpropertiesdialog.h"
#include "layertreedock.h"
#include "mainwindow.h"
#include "pictureprojection.h"
#include "ts/base/replacefile.h"
#include "ts/kml/kmlfeatureprovider.h"
#include "ts/kml/kmloverlays.h"
#include "ts/kml/kmlreader.h"
#include "ts/kml/kmlwriter.h"
#include "ts/layers/layertreemodel.h"
#include "ts/project/projectfoldersync.h"
#include "ts/project/projectstore.h"
#include "ts/providers/providerregistry.h"

namespace ts
{

namespace
{

/** What is being drawn for KML (MainWindow::m_kmlDrawing). */
enum KmlDrawing : int32_t {
  NotDrawing = 0,
  DrawingPlacemark,
  DrawingPath,
  DrawingPolygon,
  DrawingHole,
  DrawingOverlay
};

QString kmlMimeType()
{
  return QStringLiteral("application/vnd.google-earth.kml+xml");
}

std::vector<KmlCoordinate> closedRing(const std::vector<LonLat>& corners)
{
  std::vector<KmlCoordinate> ring;
  ring.reserve(corners.size() + 1);
  for (const LonLat& corner : corners) {
    ring.push_back(KmlCoordinate{corner.lonDeg, corner.latDeg, 0.0});
  }
  if (!ring.empty() && !(ring.front() == ring.back())) {
    ring.push_back(ring.front());
  }
  return ring;
}

bool isContainer(const KmlFeature* feature)
{
  return feature != nullptr && (feature->kind == KmlFeature::Kind::Document ||
                                feature->kind == KmlFeature::Kind::Folder);
}

/** A drawn element's style: the program's yellow, lines 3 pixels wide. */
KmlStyle drawnStyle()
{
  const QColor yellow(255, 200, 40);
  KmlStyle style;
  KmlLineStyle line;
  line.color = yellow;
  line.width = 3.0;
  style.line = line;
  KmlPolyStyle poly;
  QColor fill = yellow;
  fill.setAlpha(96);
  poly.color = fill;
  style.poly = poly;
  return style;
}

/**
 * Moves every placemark of the container at @p path into the container at
 * @p folder (a Places entry dragged there); false if none moved.
 */
// The container moved from, then the one moved to.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool movePlacemarks(KmlDocument& document, const QString& path,
                    const QString& folder)
{
  bool moved = false;
  for (;;) {
    const KmlFeature* container = kmlFeatureAt(document, path);
    if (container == nullptr) {
      return moved;
    }
    const std::vector<KmlFeature>& children = container->children;
    const std::vector<KmlFeature>::const_iterator placemark = std::find_if(
        children.begin(), children.end(), [](const KmlFeature& child) {
          return child.kind == KmlFeature::Kind::Placemark;
        });
    if (placemark == children.end()) {
      return moved;
    }
    const QString at =
        kmlChildPath(path, static_cast<int32_t>(placemark - children.begin()));
    if (kmlMoveFeature(document, at, folder, -1).isEmpty()) {
      return moved;
    }
    moved = true;
  }
}

QAction* newAction(QObject* parent, const char* name)
{
  QAction* action = new QAction(parent);
  action->setObjectName(QString::fromLatin1(name));
  return action;
}

/** @p layers (LayerTreeModel::toJson()) with no children under @p ids. */
QJsonArray withoutChildren(const QJsonArray& layers,
                           const std::set<QString>& ids)
{
  QJsonArray out;
  // NOLINTNEXTLINE(modernize-loop-convert)
  for (int32_t i = 0; i < layers.size(); ++i) {
    QJsonObject node = layers.at(i).toObject();
    if (ids.count(node.value(QStringLiteral("id")).toString()) != 0) {
      node.insert(QStringLiteral("children"), QJsonArray());
    } else if (node.contains(QStringLiteral("children"))) {
      node.insert(QStringLiteral("children"),
                  withoutChildren(
                      node.value(QStringLiteral("children")).toArray(), ids));
    }
    out.append(node);
  }
  return out;
}

/**
 * Gives the feature at @p path of @p document the properties @p feature
 * (its children kept), and the shared style @p shared its values.
 */
bool applyKmlProperties(KmlDocument& document, const QString& path,
                        const KmlFeature& feature,
                        const std::optional<KmlStyle>& shared)
{
  KmlFeature* target = kmlFeatureAt(document, path);
  if (target == nullptr) {
    return false;
  }
  KmlFeature updated = feature;
  updated.children = target->children;
  *target = std::move(updated);
  if (shared) {
    for (KmlStyle& style : document.root.styles) {
      if (style.id == shared->id) {
        style = *shared;
      }
    }
  }
  return true;
}

} // namespace

void MainWindow::createKmlEditing()
{
  m_newKmlAction = newAction(this, "newKmlAction");
  connect(m_newKmlAction, &QAction::triggered, this,
          [this]() { newKmlDocument(); });
  const std::vector<std::pair<QAction**, std::pair<const char*, int32_t>>>
      drawing{{&m_addPlacemarkAction, {"addPlacemarkAction", DrawingPlacemark}},
              {&m_addPathAction, {"addPathAction", DrawingPath}},
              {&m_addPolygonAction, {"addPolygonAction", DrawingPolygon}},
              {&m_addHoleAction, {"addHoleAction", DrawingHole}},
              {&m_addOverlayAction, {"addOverlayAction", DrawingOverlay}}};
  for (const std::pair<QAction**, std::pair<const char*, int32_t>>& draw :
       drawing) {
    *draw.first = newAction(this, draw.second.first);
    const int32_t kind = draw.second.second;
    connect(*draw.first, &QAction::triggered, this,
            [this, kind]() { startKmlDrawing(kind); });
  }
  m_addFolderAction = newAction(this, "addFolderAction");
  connect(m_addFolderAction, &QAction::triggered, this,
          [this]() { addKmlFolder(); });
  m_kmlPropertiesAction = newAction(this, "kmlPropertiesAction");
  m_kmlPropertiesAction->setShortcut(
      QKeySequence::fromString(QStringLiteral("Alt+Return")));
  connect(m_kmlPropertiesAction, &QAction::triggered, this,
          &MainWindow::showKmlProperties);
  m_kmlCutAction = newAction(this, "kmlCutAction");
  m_kmlCutAction->setShortcut(QKeySequence::Cut);
  connect(m_kmlCutAction, &QAction::triggered, this, [this]() { cutKml(); });
  m_kmlCopyAction = newAction(this, "kmlCopyAction");
  m_kmlCopyAction->setShortcut(QKeySequence::Copy);
  connect(m_kmlCopyAction, &QAction::triggered, this, [this]() { copyKml(); });
  m_kmlPasteAction = newAction(this, "kmlPasteAction");
  m_kmlPasteAction->setShortcut(QKeySequence::Paste);
  connect(m_kmlPasteAction, &QAction::triggered, this,
          [this]() { pasteKml(); });
  m_kmlDeleteAction = newAction(this, "kmlDeleteAction");
  m_kmlDeleteAction->setShortcut(QKeySequence::Delete);
  connect(m_kmlDeleteAction, &QAction::triggered, this,
          [this]() { deleteKml(); });
  m_kmlUndoAction = newAction(this, "kmlUndoAction");
  m_kmlUndoAction->setShortcut(QKeySequence::Undo);
  connect(m_kmlUndoAction, &QAction::triggered, this, [this]() { undoKml(); });
  m_kmlRedoAction = newAction(this, "kmlRedoAction");
  m_kmlRedoAction->setShortcut(QKeySequence::Redo);
  connect(m_kmlRedoAction, &QAction::triggered, this, [this]() { redoKml(); });
  m_kmlExportAction = newAction(this, "kmlExportAction");
  connect(m_kmlExportAction, &QAction::triggered, this,
          [this]() { exportKmlActive(); });

  m_kmlMenu = new QMenu(this);
  m_kmlMenu->setObjectName(QStringLiteral("kmlMenu"));
  menuBar()->insertMenu(m_helpMenu->menuAction(), m_kmlMenu);
  m_kmlMenu->addAction(m_newKmlAction);
  m_kmlMenu->addSeparator();
  m_kmlMenu->addAction(m_addPlacemarkAction);
  m_kmlMenu->addAction(m_addPathAction);
  m_kmlMenu->addAction(m_addPolygonAction);
  m_kmlMenu->addAction(m_addHoleAction);
  m_kmlMenu->addAction(m_addOverlayAction);
  m_kmlMenu->addAction(m_addFolderAction);
  m_kmlMenu->addSeparator();
  m_kmlMenu->addAction(m_kmlPropertiesAction);
  m_kmlMenu->addAction(m_kmlCutAction);
  m_kmlMenu->addAction(m_kmlCopyAction);
  m_kmlMenu->addAction(m_kmlPasteAction);
  m_kmlMenu->addAction(m_kmlDeleteAction);
  m_kmlMenu->addSeparator();
  m_kmlMenu->addAction(m_kmlUndoAction);
  m_kmlMenu->addAction(m_kmlRedoAction);
  m_kmlMenu->addSeparator();
  m_kmlMenu->addAction(m_kmlExportAction);
  connect(m_kmlMenu, &QMenu::aboutToShow, this, &MainWindow::updateKmlActions);
  // Choosing an element's entry in the layer tree selects the element.
  connect(m_layerDock->view()->selectionModel(),
          &QItemSelectionModel::currentChanged, this,
          &MainWindow::kmlEntryChosen);

  if (m_globeView != nullptr) {
    connect(m_globeView, &GlobeView::pointRightClicked, this,
            &MainWindow::kmlRightClicked);
    connect(m_globeView, &GlobeView::handleDragged, this,
            &MainWindow::kmlHandleDragged);
    connect(m_globeView, &GlobeView::handleMoved, this,
            &MainWindow::kmlHandleMoved);
    // Escape mid-drag: nothing moved, so only the preview goes.
    connect(m_globeView, &GlobeView::handleDragCancelled, this,
            &MainWindow::endKmlDragPreview);
    connect(m_globeView, &GlobeView::handleDeleteRequested, this,
            &MainWindow::kmlHandleDeleted);
    connect(m_globeView, &GlobeView::lineDrawn, this,
            &MainWindow::kmlLineDrawn);
    connect(m_globeView, &GlobeView::regionDrawn, this,
            &MainWindow::kmlRegionDrawn);
    connect(m_globeView, &GlobeView::regionDrawingCancelled, this,
            [this]() { m_kmlDrawing = NotDrawing; });
  }
  connect(m_layers, &QAbstractItemModel::rowsMoved, this,
          &MainWindow::kmlNodesMoved);
  // Features dropped into another document: moved there (or copied).
  connect(m_layers, &LayerTreeModel::kmlTransferRequested, this,
          [this](const QStringList& ids, const QModelIndex& parent, int32_t row,
                 bool copy) {
            const QPersistentModelIndex into(parent);
            // After the drop is over: the entries are made again.
            QTimer::singleShot(0, this, [this, ids, into, row, copy]() {
              if (into.isValid()) {
                transferKmlFeatures(ids, into, row, copy);
              }
            });
          });
  updateKmlActions();
}

void MainWindow::retranslateKmlEditing()
{
  m_kmlMenu->setTitle(tr("&KML"));
  m_newKmlAction->setText(tr("&New KML Document"));
  m_newKmlAction->setStatusTip(
      tr("Start a KML document of your own to draw places, paths and areas"));
  m_addPlacemarkAction->setText(tr("Add &Placemark"));
  m_addPlacemarkAction->setStatusTip(tr("Click where the placemark goes"));
  m_addPathAction->setText(tr("Add Pa&th"));
  m_addPathAction->setStatusTip(
      tr("Click each point of the path; double-click or Enter to finish"));
  m_addPolygonAction->setText(tr("Add Pol&ygon"));
  m_addPolygonAction->setStatusTip(
      tr("Click each corner; double-click or Enter to finish"));
  m_addHoleAction->setText(tr("Add &Hole to Polygon"));
  m_addHoleAction->setStatusTip(
      tr("Draw a hole in the selected polygon, corner by corner"));
  m_addOverlayAction->setText(tr("Add &Ground Overlay…"));
  m_addOverlayAction->setStatusTip(
      tr("Choose a picture, then drag the rectangle it covers"));
  m_addFolderAction->setText(tr("Add &Folder"));
  m_kmlPropertiesAction->setText(tr("P&roperties…"));
  m_kmlCutAction->setText(tr("Cu&t"));
  m_kmlCopyAction->setText(tr("&Copy"));
  m_kmlPasteAction->setText(tr("Pa&ste"));
  m_kmlDeleteAction->setText(tr("&Delete"));
  m_kmlExportAction->setText(tr("&Export KML or KMZ…"));
  m_kmlExportAction->setStatusTip(
      tr("Write the KML document as a file of its own, for other programs"));
  updateKmlActions();
}

void MainWindow::updateKmlActions()
{
  const QString key = activeKmlDocument();
  const KmlEditDocument* document = kmlEditDocument(key);
  const bool editing = document != nullptr;
  // Drawing goes into the selected document, made editable, else the one
  // edited last, else a new one: always possible with a view.
  for (QAction* action : {m_addPlacemarkAction, m_addPathAction,
                          m_addPolygonAction, m_addOverlayAction}) {
    action->setEnabled(m_globeView != nullptr);
  }
  m_addFolderAction->setEnabled(true);
  m_kmlExportAction->setEnabled(editing || selectedKmlRoot().isValid());
  const bool selected = m_kmlSelection.has_value();
  const KmlFeature* feature =
      selected
          ? kmlFeatureAt(kmlEditDocument(m_kmlSelection->first)->document(),
                         m_kmlSelection->second)
          : nullptr;
  m_addHoleAction->setEnabled(feature != nullptr && feature->geometry &&
                              feature->geometry->kind ==
                                  KmlGeometry::Kind::Polygon);
  for (QAction* action : {m_kmlPropertiesAction, m_kmlCutAction,
                          m_kmlCopyAction, m_kmlDeleteAction}) {
    action->setEnabled(selected);
  }
  m_kmlPasteAction->setEnabled(m_kmlClipboard.has_value());
  m_kmlUndoAction->setEnabled(editing && document->canUndo());
  m_kmlRedoAction->setEnabled(editing && document->canRedo());
  m_kmlUndoAction->setText(editing && document->canUndo()
                               ? tr("&Undo %1").arg(document->undoText())
                               : tr("&Undo"));
  m_kmlRedoAction->setText(editing && document->canRedo()
                               ? tr("&Redo %1").arg(document->redoText())
                               : tr("&Redo"));
}

KmlEditDocument* MainWindow::kmlEditDocument(const QString& key) const
{
  const std::map<QString, std::unique_ptr<KmlEditDocument>>::const_iterator
      found = m_kmlEdits.find(key);
  return found != m_kmlEdits.end() ? found->second.get() : nullptr;
}

QString MainWindow::kmlKeyOf(const QString& nodeId) const
{
  const std::map<QString, std::pair<QString, QString>>::const_iterator found =
      m_kmlNodes.find(nodeId);
  if (found == m_kmlNodes.end() || m_kmlEdits.count(found->second.first) == 0) {
    return QString();
  }
  return found->second.first;
}

QString MainWindow::activeKmlDocument() const
{
  QString selected = kmlKeyOf(
      m_layers->data(m_layerDock->currentIndex(), LayerTreeModel::NodeIdRole)
          .toString());
  if (!selected.isEmpty()) {
    return selected;
  }
  if (m_kmlEdits.count(m_kmlActive) != 0) {
    return m_kmlActive;
  }
  return m_kmlEdits.empty() ? QString() : m_kmlEdits.begin()->first;
}

QString MainWindow::kmlTargetFolder(const QString& key) const
{
  const KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return QString();
  }
  // The selected entry's folder, else the selected feature's, else the
  // document itself.
  QString path;
  const QString id =
      m_layers->data(m_layerDock->currentIndex(), LayerTreeModel::NodeIdRole)
          .toString();
  if (kmlKeyOf(id) == key) {
    path = m_kmlNodes.at(id).second;
  } else if (m_kmlSelection && m_kmlSelection->first == key) {
    path = m_kmlSelection->second;
  }
  while (!path.isEmpty() &&
         !isContainer(kmlFeatureAt(document->document(), path))) {
    path = kmlParentPath(path);
  }
  return path;
}

QJsonObject MainWindow::withKmlRevision(QJsonObject source) const
{
  // A document being edited changes: its layers' sources change with it,
  // so their providers (and tiles) are made again.
  const KmlEditDocument* document =
      kmlEditDocument(source.value(QStringLiteral("path")).toString());
  if (document != nullptr) {
    source.insert(QStringLiteral("rev"),
                  static_cast<double>(document->revision()));
  }
  return source;
}

QString MainWindow::newKmlDocument()
{
  KmlDocument document;
  document.root.kind = KmlFeature::Kind::Document;
  document.root.name = tr("Untitled");
  document.root.open = true;
  QModelIndex parent;
  int32_t row = 0;
  m_layers->insertionPoint(m_layerDock->currentIndex(), &parent, &row);
  const QPersistentModelIndex into(parent);
  // In a project: a folder of its own, the document written there at once.
  QString file;
  QString dir;
  if (m_store) {
    QString error;
    const std::optional<QString> parentDir =
        m_folderSync->folderDir(into, &error);
    const std::optional<QString> made =
        parentDir ? m_store->makeFolder(*parentDir, document.root.name, &error)
                  : std::nullopt;
    if (made) {
      const QString target = m_store->absolutePath(*made);
      document.base = target;
      if (writeKmlFolder(document, target, &error)) {
        dir = *made;
        file = QDir(target).filePath(QStringLiteral("doc.kml"));
      } else {
        QDir(target).removeRecursively();
      }
    }
    if (dir.isEmpty()) {
      statusBar()->showMessage(
          tr("The new KML document couldn't be put in the project: %1")
              .arg(error),
          10000);
      document.base.clear();
    }
  }
  const QString key = QStringLiteral("kmledit:") +
                      QUuid::createUuid().toString(QUuid::WithoutBraces);
  m_kmlEdits[key] = std::make_unique<KmlEditDocument>(document, key, file);
  const std::shared_ptr<const KmlDocument> shared = m_kmlEdits[key]->shared();
  const QModelIndex root =
      addKmlFeature(*shared, shared->root, QString(), into, row);
  if (!dir.isEmpty()) {
    m_layers->setData(root, dir, LayerTreeModel::DirRole);
  }
  m_kmlRoots[m_layers->data(root, LayerTreeModel::NodeIdRole).toString()] = key;
  m_kmlActive = key;
  m_layerDock->setCurrentIndex(root);
  updateKmlActions();
  return key;
}

QString MainWindow::ensureKmlEditable(const QString& nodeId)
{
  // The document's own entry: the top of the entries of its file.
  QModelIndex root = m_layers->indexOfId(nodeId);
  QString rootId;
  for (QModelIndex up = root; up.isValid(); up = up.parent()) {
    const QString id =
        m_layers->data(up, LayerTreeModel::NodeIdRole).toString();
    if (m_kmlRoots.count(id) != 0) {
      root = up;
      rootId = id;
    }
  }
  if (rootId.isEmpty()) {
    return QString();
  }
  QString path = m_kmlRoots.at(rootId);
  if (m_kmlEdits.count(path) != 0) {
    return path;
  }
  KmlReadOptions options;
  options.keepSource = true;
  std::optional<KmlDocument> read;
  QString error;
  runBusy(
      tr("Reading %1…").arg(QFileInfo(path).fileName()),
      [&read, &path, options](QString* readError) {
        read = readKmlFile(path, readError, options);
        return read.has_value();
      },
      &error);
  if (!read) {
    QMessageBox::warning(this, tr("Edit KML"), error);
    return QString();
  }
  const std::shared_ptr<const KmlDocument> shown =
      sharedKmlDocument(path, nullptr);
  read->webBase = shown ? shown->webBase : QString();
  const QString key = QStringLiteral("kmledit:") +
                      QUuid::createUuid().toString(QUuid::WithoutBraces);
  m_kmlEdits[key] = std::make_unique<KmlEditDocument>(*read, key, path);
  const std::shared_ptr<const KmlDocument> shared = m_kmlEdits[key]->shared();
  if (!m_layers->data(root, LayerTreeModel::IsCollectionRole).toBool()) {
    // A document of one entry: that entry made again.
    const QModelIndex parent = root.parent();
    const int32_t row = root.row();
    const QString dir =
        m_layers->data(root, LayerTreeModel::DirRole).toString();
    m_refreshingKml = true;
    m_folderSync->setFollowingRemovals(false);
    m_layers->removeNode(root);
    m_folderSync->setFollowingRemovals(true);
    forgetRemovedKmlNodes();
    m_kmlRoots.erase(rootId);
    const QModelIndex edited =
        addKmlFeature(*shared, shared->root, QString(), parent, row);
    m_layers->setData(edited, dir, LayerTreeModel::DirRole);
    m_refreshingKml = false;
    m_kmlRoots[m_layers->data(edited, LayerTreeModel::NodeIdRole).toString()] =
        key;
    m_kmlActive = key;
    updateKmlActions();
    return key;
  }
  // Its entries made again in place, from the document being edited: the
  // user sees no change.
  const QPersistentModelIndex kept(root);
  const QString current =
      m_layers->data(m_layerDock->currentIndex(), LayerTreeModel::NodeIdRole)
          .toString();
  const QString currentPath = m_kmlNodes.count(current) != 0
                                  ? m_kmlNodes.at(current).second
                                  : QString();
  const bool currentInside =
      m_kmlNodes.count(current) != 0 && m_kmlNodes.at(current).first == path;
  std::set<QString> expanded;
  for (const std::pair<const QString, std::pair<QString, QString>>& node :
       m_kmlNodes) {
    if (node.second.first == path &&
        m_layerDock->view()->isExpanded(m_layers->indexOfId(node.first))) {
      expanded.insert(node.second.second);
    }
  }
  const std::map<QString, double> opacities = kmlEntryOpacities(kept);
  fillKmlEntry(kept, *shared);
  forgetRemovedKmlNodes();
  m_kmlRoots[rootId] = key;
  m_kmlNodes[rootId] = {key, QString()};
  m_kmlOpened[rootId] = shared;
  restoreKmlEntryOpacities(kept, opacities);
  for (const QString& feature : expanded) {
    const QString id = kmlNodeFor(key, feature);
    if (!id.isEmpty()) {
      m_layerDock->view()->expand(m_layers->indexOfId(id));
    }
  }
  if (currentInside) {
    const QString id = kmlNodeFor(key, currentPath);
    m_layerDock->setCurrentIndex(id.isEmpty() ? QModelIndex(kept)
                                              : m_layers->indexOfId(id));
  }
  m_kmlActive = key;
  updateKmlActions();
  return key;
}

bool MainWindow::isProjectKml(const QString& path) const
{
  return m_store && !m_store->relativePath(path).isEmpty();
}

QString MainWindow::editableKmlDocument()
{
  const QString id =
      m_layers->data(m_layerDock->currentIndex(), LayerTreeModel::NodeIdRole)
          .toString();
  if (m_kmlNodes.count(id) != 0) {
    const QString key = ensureKmlEditable(id);
    if (!key.isEmpty()) {
      return key;
    }
  }
  const QString active = activeKmlDocument();
  return active.isEmpty() ? newKmlDocument() : active;
}

void MainWindow::refreshKmlDocument(const QString& key)
{
  const KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return;
  }
  const std::shared_ptr<const KmlDocument> shared = document->shared();
  const bool wasRefreshing = m_refreshingKml;
  m_refreshingKml = true;
  for (const std::pair<const QString, QString>& root :
       std::map<QString, QString>(m_kmlRoots)) {
    if (root.second != key) {
      continue;
    }
    const QModelIndex index = m_layers->indexOfId(root.first);
    if (!index.isValid()) {
      continue;
    }
    // Its entries made again from the document as it is now, each keeping
    // the opacity the user gave it (the document does not hold it).
    const std::map<QString, double> opacities = kmlEntryOpacities(index);
    while (m_layers->rowCount(index) > 0) {
      m_layers->removeNode(
          m_layers->index(m_layers->rowCount(index) - 1, 0, index));
    }
    forgetRemovedKmlNodes();
    m_layers->setData(
        index, shared->root.name.isEmpty() ? tr("Untitled") : shared->root.name,
        Qt::EditRole);
    if (isContainer(&shared->root)) {
      addKmlChildren(*shared, shared->root, QString(), index);
    } else if (shared->root.kind == KmlFeature::Kind::Placemark) {
      addKmlPlace(*shared, shared->root, QString(), index, 0);
    }
    restoreKmlEntryOpacities(index, opacities);
  }
  m_refreshingKml = wasRefreshing;
  // The selection, if it is still there.
  if (m_kmlSelection && m_kmlSelection->first == key &&
      kmlFeatureAt(*shared, m_kmlSelection->second) == nullptr) {
    m_kmlSelection.reset();
  }
  showKmlHandles();
  updateKmlActions();
}

QString MainWindow::kmlEntryKey(const QModelIndex& index) const
{
  const std::map<QString, std::pair<QString, QString>>::const_iterator node =
      m_kmlNodes.find(
          m_layers->data(index, LayerTreeModel::NodeIdRole).toString());
  if (node == m_kmlNodes.end()) {
    return QString();
  }
  return node->second.second + QLatin1Char('\n') +
         m_layers->data(index).toString();
}

std::map<QString, double>
MainWindow::kmlEntryOpacities(const QModelIndex& index) const
{
  std::map<QString, double> opacities;
  std::vector<QModelIndex> pending = {index};
  while (!pending.empty()) {
    const QModelIndex parent = pending.back();
    pending.pop_back();
    const int32_t rows = m_layers->rowCount(parent);
    for (int32_t row = 0; row < rows; ++row) {
      const QModelIndex child = m_layers->index(row, 0, parent);
      pending.push_back(child);
      const double opacity =
          m_layers->data(child, LayerTreeModel::OpacityRole).toDouble();
      const QString key = kmlEntryKey(child);
      if (opacity < 1.0 && !key.isEmpty()) {
        opacities[key] = opacity;
      }
    }
  }
  return opacities;
}

void MainWindow::restoreKmlEntryOpacities(
    const QModelIndex& index, const std::map<QString, double>& opacities)
{
  if (opacities.empty()) {
    return;
  }
  std::vector<QModelIndex> pending = {index};
  while (!pending.empty()) {
    const QModelIndex parent = pending.back();
    pending.pop_back();
    const int32_t rows = m_layers->rowCount(parent);
    for (int32_t row = 0; row < rows; ++row) {
      const QModelIndex child = m_layers->index(row, 0, parent);
      pending.push_back(child);
      const std::map<QString, double>::const_iterator opacity =
          opacities.find(kmlEntryKey(child));
      if (opacity != opacities.end()) {
        m_layers->setData(child, opacity->second, LayerTreeModel::OpacityRole);
      }
    }
  }
}

void MainWindow::selectKmlFeature(const QString& key, const QString& path)
{
  if (key.isEmpty() || kmlEditDocument(key) == nullptr) {
    m_kmlSelection.reset();
  } else {
    m_kmlSelection = std::make_pair(key, path);
    m_kmlActive = key;
  }
  showKmlHandles();
  updateKmlActions();
}

std::optional<QString> MainWindow::selectedKmlFeature() const
{
  return m_kmlSelection ? std::optional<QString>(m_kmlSelection->second)
                        : std::nullopt;
}

void MainWindow::showKmlHandles()
{
  endKmlDragPreview();
  m_kmlHandles.clear();
  const std::pair<QString, QString> selection =
      m_kmlSelection.value_or(std::pair<QString, QString>());
  const KmlEditDocument* document = kmlEditDocument(selection.first);
  const KmlFeature* feature =
      document != nullptr ? kmlFeatureAt(document->document(), selection.second)
                          : nullptr;
  if (feature != nullptr) {
    m_kmlHandles = kmlHandles(*feature);
  }
  if (m_globeView == nullptr) {
    return;
  }
  std::vector<EditHandleDraw> draws;
  draws.reserve(m_kmlHandles.size());
  for (const KmlHandle& handle : m_kmlHandles) {
    EditHandleDraw draw{LonLat{handle.lonDeg, handle.latDeg}, handle.middle,
                        handle.centre};
    if (handle.side) {
      // Its T points at the centre, its bar towards the side's first
      // corner.
      draw.side = true;
      draw.towards = kmlOverlayCentreHandle;
      draw.along = handle.index - kmlOverlayFirstSideHandle;
    }
    draws.push_back(draw);
  }
  m_globeView->setEditHandles(std::move(draws));
}

bool MainWindow::addKmlFeatureToActive(const QString& description,
                                       KmlFeature feature)
{
  const QString key = editableKmlDocument();
  KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return false;
  }
  const QString folder = kmlTargetFolder(key);
  QString added;
  const bool done = document->edit(description, [&](KmlDocument& changed) {
    added = kmlInsertFeature(changed, folder, std::move(feature));
    return !added.isEmpty();
  });
  if (!done) {
    return false;
  }
  m_kmlActive = key;
  refreshKmlDocument(key);
  selectKmlFeature(key, added);
  return true;
}

bool MainWindow::addKmlPlacemark(LonLat at)
{
  KmlFeature placemark;
  placemark.name = tr("Placemark");
  KmlGeometry point;
  point.coordinates = {KmlCoordinate{at.lonDeg, at.latDeg, 0.0}};
  placemark.geometry = point;
  return addKmlFeatureToActive(tr("Add Placemark"), placemark);
}

bool MainWindow::addKmlPath(const std::vector<LonLat>& points)
{
  if (points.size() < 2) {
    return false;
  }
  KmlFeature path;
  path.name = tr("Path");
  path.style = drawnStyle();
  KmlGeometry line;
  line.kind = KmlGeometry::Kind::LineString;
  line.tessellate = true;
  for (const LonLat& point : points) {
    line.coordinates.push_back(KmlCoordinate{point.lonDeg, point.latDeg, 0.0});
  }
  path.geometry = line;
  return addKmlFeatureToActive(tr("Add Path"), path);
}

bool MainWindow::addKmlPolygon(const std::vector<LonLat>& corners)
{
  if (corners.size() < 3) {
    return false;
  }
  KmlFeature polygon;
  polygon.name = tr("Polygon");
  polygon.style = drawnStyle();
  KmlGeometry area;
  area.kind = KmlGeometry::Kind::Polygon;
  area.tessellate = true;
  area.coordinates = closedRing(corners);
  polygon.geometry = area;
  return addKmlFeatureToActive(tr("Add Polygon"), polygon);
}

bool MainWindow::addKmlHole(const std::vector<LonLat>& corners)
{
  if (!m_kmlSelection || corners.size() < 3) {
    return false;
  }
  const QString key = m_kmlSelection->first;
  const QString path = m_kmlSelection->second;
  KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return false;
  }
  const bool done = document->edit(tr("Add Hole"), [&](KmlDocument& changed) {
    KmlFeature* polygon = kmlFeatureAt(changed, path);
    if (polygon == nullptr || !polygon->geometry ||
        polygon->geometry->kind != KmlGeometry::Kind::Polygon) {
      return false;
    }
    polygon->geometry->inner.push_back(closedRing(corners));
    return true;
  });
  if (done) {
    refreshKmlDocument(key);
  }
  return done;
}

bool MainWindow::addKmlGroundOverlay(const QString& image,
                                     const RegionGeometry& area,
                                     const QString& crs)
{
  if (image.isEmpty() || !area.isValid()) {
    return false;
  }
  KmlFeature overlay;
  overlay.kind = KmlFeature::Kind::GroundOverlay;
  overlay.name = QFileInfo(image).completeBaseName();
  overlay.iconHref = QFileInfo(image).absoluteFilePath();
  KmlLatLonBox box;
  const GeoRect& extent = area.extent();
  box.west = extent.westDeg;
  box.east = extent.eastDeg > 180.0 ? extent.eastDeg - 360.0 : extent.eastDeg;
  box.south = extent.southDeg;
  box.north = extent.northDeg;
  overlay.latLonBox = box;
  overlay.pictureCrs = kmlPictureIsGeographic(crs) ? QString() : crs;
  return addKmlFeatureToActive(tr("Add Ground Overlay"), overlay);
}

bool MainWindow::addKmlFolder()
{
  KmlFeature folder;
  folder.kind = KmlFeature::Kind::Folder;
  folder.name = tr("Folder");
  folder.open = true;
  return addKmlFeatureToActive(tr("Add Folder"), folder);
}

// The document's key, then the feature's path in it.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool MainWindow::setKmlFeature(const QString& key, const QString& path,
                               const KmlFeature& feature,
                               const std::optional<KmlStyle>& shared)
{
  KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return false;
  }
  const bool done =
      document->edit(tr("Change Properties"), [&](KmlDocument& changed) {
        return applyKmlProperties(changed, path, feature, shared);
      });
  if (done) {
    refreshKmlDocument(key);
  }
  return done;
}

bool MainWindow::undoKml()
{
  return undoOrRedoKml(true);
}

bool MainWindow::redoKml()
{
  return undoOrRedoKml(false);
}

bool MainWindow::undoOrRedoKml(bool undo)
{
  const QString key = activeKmlDocument();
  KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return false;
  }
  // A change made in several documents at once (a feature moved from one
  // to another) is undone, or redone, in all of them.
  const int64_t group = undo ? document->undoGroup() : document->redoGroup();
  if (!(undo ? document->undo() : document->redo())) {
    return false;
  }
  std::set<QString> touched{key};
  for (const std::pair<const QString, std::unique_ptr<KmlEditDocument>>& other :
       m_kmlEdits) {
    KmlEditDocument& edited = *other.second;
    if (group != 0 && other.first != key &&
        (undo ? edited.undoGroup() : edited.redoGroup()) == group &&
        (undo ? edited.undo() : edited.redo())) {
      touched.insert(other.first);
    }
  }
  for (const QString& changed : touched) {
    refreshKmlDocument(changed);
  }
  return true;
}

void MainWindow::transferKmlFeatures(const QStringList& ids,
                                     const QModelIndex& parent, int32_t row,
                                     bool copy)
{
  // What goes where, found before anything changes (making a document
  // editable makes its entries again).
  const QString parentId =
      m_layers->data(parent, LayerTreeModel::NodeIdRole).toString();
  const QString targetRootId =
      m_layers->data(m_layers->kmlDocument(parent), LayerTreeModel::NodeIdRole)
          .toString();
  if (m_kmlRoots.count(targetRootId) == 0 || m_kmlNodes.count(parentId) == 0 ||
      m_kmlNodes.at(parentId).first != m_kmlRoots.at(targetRootId)) {
    return; // not a document's own folder (one a link fetched, say)
  }
  const QString folder = m_kmlNodes.at(parentId).second;
  const std::vector<std::pair<QString, QString>> moving =
      kmlFeaturesFromOthers(ids, targetRootId);
  const QString targetKey = ensureKmlEditable(targetRootId);
  KmlEditDocument* target = kmlEditDocument(targetKey);
  if (moving.empty() || target == nullptr) {
    return;
  }
  std::map<QString, std::vector<QString>> fromKeys; // key → paths
  for (const std::pair<QString, QString>& m : moving) {
    const QString key = ensureKmlEditable(m.first);
    if (!key.isEmpty()) {
      fromKeys[key].push_back(m.second);
    }
  }
  // Files the features use go where the target can use them: into its
  // folder in the project.
  const QString targetDir = isProjectKml(target->filePath())
                                ? QFileInfo(target->filePath()).absolutePath()
                                : QString();
  const std::function<QString(const QString&)> relocate =
      [&targetDir](const QString& where) {
        return relocatedKmlFile(where, targetDir);
      };
  const int64_t group = ++m_kmlEditGroup;
  QStringList added;
  int32_t at = row;
  target->edit(
      copy ? tr("Copy") : tr("Move"),
      [&](KmlDocument& into) {
        for (const std::pair<const QString, std::vector<QString>>& from :
             fromKeys) {
          const KmlDocument& source = kmlEditDocument(from.first)->document();
          for (const QString& path : from.second) {
            const QString put =
                kmlCopyFeatureInto(source, path, into, folder, at, relocate);
            if (!put.isEmpty()) {
              added << put;
              ++at;
            }
          }
        }
        return !added.isEmpty();
      },
      group);
  if (added.isEmpty()) {
    return;
  }
  if (!copy) {
    takeKmlFeatures(fromKeys, group);
  }
  refreshKmlDocument(targetKey);
  m_kmlActive = targetKey;
  selectKmlFeature(targetKey, added.front());
  updateKmlActions();
}

std::vector<std::pair<QString, QString>>
MainWindow::kmlFeaturesFromOthers(const QStringList& ids,
                                  const QString& targetRootId) const
{
  std::vector<std::pair<QString, QString>> found;
  for (const QString& id : ids) {
    const QModelIndex index = m_layers->indexOfId(id);
    const QString rootId =
        m_layers->data(m_layers->kmlDocument(index), LayerTreeModel::NodeIdRole)
            .toString();
    // A document's own placemarks, overlays and folders; not its Places
    // entries, nor what a link fetched, nor what is already there.
    const bool own =
        m_kmlNodes.count(id) != 0 && m_kmlRoots.count(rootId) != 0 &&
        m_kmlNodes.at(id).first == m_kmlRoots.at(rootId) &&
        (kmlEntryFeature(id) != nullptr ||
         m_layers->data(index, LayerTreeModel::IsCollectionRole).toBool());
    if (own && rootId != targetRootId) {
      found.emplace_back(rootId, m_kmlNodes.at(id).second);
    }
  }
  return found;
}

void MainWindow::takeKmlFeatures(
    std::map<QString, std::vector<QString>>& fromKeys, int64_t group)
{
  for (std::pair<const QString, std::vector<QString>>& from : fromKeys) {
    // The last first, so that the paths of the others stay right.
    std::sort(from.second.begin(), from.second.end(), kmlPathAfter);
    kmlEditDocument(from.first)
        ->edit(
            tr("Move"),
            [&from](KmlDocument& changed) {
              bool taken = false;
              for (const QString& path : from.second) {
                taken = kmlTakeFeature(changed, path).has_value() || taken;
              }
              return taken;
            },
            group);
    refreshKmlDocument(from.first);
  }
}

QString MainWindow::relocatedKmlFile(const QString& where,
                                     const QString& targetDir)
{
  if (targetDir.isEmpty()) {
    // Not in a project: an address the target can read, unless inside a
    // KMZ (kept as it was).
    return where.startsWith(QLatin1String("/vsizip/")) ? QString() : where;
  }
  // Already in the target's folder: relative to it.
  QString inside = QDir(targetDir).relativeFilePath(where);
  if (!inside.startsWith(QLatin1String("..")) && QFileInfo::exists(where)) {
    return inside;
  }
  const QByteArray bytes = readKmlLocalFile(where);
  if (bytes.isEmpty()) {
    return QString();
  }
  const QString files = QDir(targetDir).filePath(QStringLiteral("files"));
  QDir().mkpath(files);
  const QString name =
      ProjectStore::freeName(files, QFileInfo(where).fileName(), false);
  QString error;
  if (!replaceFile(QDir(files).filePath(name), bytes, &error)) {
    return QString();
  }
  return QStringLiteral("files/") + name;
}

bool MainWindow::kmlPathAfter(const QString& a, const QString& b)
{
  // Child indices compared as numbers, deeper after.
  const QStringList x = a.split(QLatin1Char('.'));
  const QStringList y = b.split(QLatin1Char('.'));
  for (int32_t i = 0; i < std::min(x.size(), y.size()); ++i) {
    if (x.at(i).toInt() != y.at(i).toInt()) {
      return x.at(i).toInt() > y.at(i).toInt();
    }
  }
  return x.size() > y.size();
}

bool MainWindow::copyKml()
{
  const std::pair<QString, QString> selection =
      m_kmlSelection.value_or(std::pair<QString, QString>());
  const KmlEditDocument* document = kmlEditDocument(selection.first);
  if (document == nullptr) {
    return false;
  }
  // The feature with the shared styles it uses; on the clipboard as KML
  // too, for other programs.
  m_kmlClipboard = kmlExtract(*document->shared(), selection.second);
  QMimeData* mime = new QMimeData;
  const QByteArray kml = writeKml(*m_kmlClipboard);
  mime->setData(kmlMimeType(), kml);
  mime->setText(QString::fromUtf8(kml));
  QApplication::clipboard()->setMimeData(mime);
  updateKmlActions();
  return true;
}

bool MainWindow::cutKml()
{
  return copyKml() && deleteKml();
}

bool MainWindow::deleteKml()
{
  if (!m_kmlSelection) {
    return false;
  }
  const QString key = m_kmlSelection->first;
  const QString path = m_kmlSelection->second;
  KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr || path.isEmpty()) {
    return false;
  }
  const bool done = document->edit(tr("Delete"), [&](KmlDocument& changed) {
    return kmlTakeFeature(changed, path).has_value();
  });
  if (done) {
    m_kmlSelection.reset();
    refreshKmlDocument(key);
  }
  return done;
}

std::optional<KmlDocument> MainWindow::kmlToPaste() const
{
  // What was copied here, else KML on the clipboard from elsewhere.
  if (m_kmlClipboard) {
    return m_kmlClipboard;
  }
  const QMimeData* mime = QApplication::clipboard()->mimeData();
  if (mime == nullptr) {
    return std::nullopt;
  }
  const QByteArray kml = mime->hasFormat(kmlMimeType())
                             ? mime->data(kmlMimeType())
                             : mime->text().toUtf8();
  QString error;
  return parseKml(kml, QString(), &error);
}

namespace
{

/** Adds the shared styles and maps of @p from that @p into hasn't. */
void addMissingStyles(KmlDocument& into, const KmlDocument& from)
{
  if (into.root.kind != KmlFeature::Kind::Document) {
    return;
  }
  for (const KmlStyle& style : from.root.styles) {
    if (into.findStyle(style.id) == nullptr) {
      into.root.styles.push_back(style);
    }
  }
  for (const KmlStyleMap& map : from.root.styleMaps) {
    if (into.findStyleMap(map.id) == nullptr) {
      into.root.styleMaps.push_back(map);
    }
  }
}

} // namespace

bool MainWindow::pasteKml()
{
  const std::optional<KmlDocument> copied = kmlToPaste();
  if (!copied) {
    return false;
  }
  const QString key = editableKmlDocument();
  KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return false;
  }
  const KmlDocument& from = *copied;
  const QString folder = kmlTargetFolder(key);
  const std::vector<KmlFeature> features =
      isContainer(&from.root) ? from.root.children
                              : std::vector<KmlFeature>{from.root};
  QString first;
  const bool done = document->edit(tr("Paste"), [&](KmlDocument& changed) {
    for (const KmlFeature& feature : features) {
      const QString added =
          kmlInsertFeature(changed, folder, kmlWithoutSource(feature));
      first = first.isEmpty() ? added : first;
    }
    // The shared styles they use, if the document hasn't them.
    addMissingStyles(changed, from);
    return !first.isEmpty();
  });
  if (done) {
    refreshKmlDocument(key);
    selectKmlFeature(key, first);
  }
  return done;
}

// The document's key, then the file to write.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool MainWindow::saveKmlDocument(const QString& key, const QString& path)
{
  KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return false;
  }
  if (!saveKmlTo(this, document->document(), path, tr("Export KML"))) {
    return false;
  }
  // A project's document stays the project's: the file is a copy. Without
  // a project, the file is where the document now is.
  if (!isProjectKml(document->filePath())) {
    document->setSaved(path);
  }
  updateKmlActions();
  return true;
}

QModelIndex MainWindow::selectedKmlRoot() const
{
  for (QModelIndex up = m_layerDock->currentIndex(); up.isValid();
       up = up.parent()) {
    if (m_kmlRoots.count(
            m_layers->data(up, LayerTreeModel::NodeIdRole).toString()) != 0) {
      return up;
    }
  }
  return QModelIndex();
}

bool MainWindow::exportKmlActive()
{
  // What was switched in the tree is in the file.
  applyKmlVisibility();
  // The selected document, as it is shown (edited or not), else the one
  // edited last.
  const QModelIndex root = selectedKmlRoot();
  const QString key =
      root.isValid()
          ? m_kmlRoots.at(
                m_layers->data(root, LayerTreeModel::NodeIdRole).toString())
          : activeKmlDocument();
  const KmlEditDocument* edited = kmlEditDocument(key);
  const std::shared_ptr<const KmlDocument> shown =
      edited != nullptr ? edited->shared() : sharedKmlDocument(key, nullptr);
  if (!shown) {
    return false;
  }
  const QString name = shown->root.name.isEmpty()
                           ? QFileInfo(shown->path).completeBaseName()
                           : shown->root.name;
  QString path = QFileDialog::getSaveFileName(
      this, tr("Export KML or KMZ"), tr("%1.kml").arg(name),
      tr("KML (*.kml);;KMZ with its pictures (*.kmz)"));
  if (path.isEmpty()) {
    return false;
  }
  if (!path.endsWith(QLatin1String(".kml"), Qt::CaseInsensitive) &&
      !path.endsWith(QLatin1String(".kmz"), Qt::CaseInsensitive)) {
    path += QStringLiteral(".kml");
  }
  if (edited != nullptr) {
    return saveKmlDocument(key, path);
  }
  return saveKmlTo(this, *shown, path, tr("Export KML"));
}

QString MainWindow::projectKmlPath(const QString& path) const
{
  return isProjectKml(path) ? m_store->relativePath(path) : path;
}

bool MainWindow::flushKmlDocuments(QString* errorString)
{
  // The project's own documents that changed, each into its folder.
  bool written = true;
  for (const std::pair<const QString, std::unique_ptr<KmlEditDocument>>&
           edited : m_kmlEdits) {
    KmlEditDocument& document = *edited.second;
    if (!document.isModified() || !isProjectKml(document.filePath())) {
      continue;
    }
    if (writeKmlFolder(document.document(),
                       QFileInfo(document.filePath()).absolutePath(),
                       errorString)) {
      document.setSaved(document.filePath());
    } else {
      written = false;
    }
  }
  return written;
}

void MainWindow::kmlDataMoved(const QString& from, const QString& to)
{
  // Documents in what moved: their files are elsewhere now. Written
  // before the move (flushKmlDocuments()), they are shown again from
  // there, as they are on disk.
  const QString fromPath = m_store->absolutePath(from);
  const QString toPath = m_store->absolutePath(to);
  for (std::pair<const QString, QString>& root : m_kmlRoots) {
    KmlEditDocument* document = kmlEditDocument(root.second);
    const QString file =
        document != nullptr ? document->filePath() : root.second;
    if (!file.startsWith(fromPath + QLatin1Char('/'))) {
      continue;
    }
    const QString moved = toPath + file.mid(fromPath.size());
    if (document != nullptr) {
      if (m_kmlSelection && m_kmlSelection->first == root.second) {
        m_kmlSelection.reset();
      }
      if (m_kmlActive == root.second) {
        m_kmlActive.clear();
      }
      m_kmlEdits.erase(root.second);
    }
    root.second = moved;
    // Its entries made again once the move is over.
    const QString id = root.first;
    QTimer::singleShot(0, this, [this, id, moved]() {
      const QModelIndex node = m_layers->indexOfId(id);
      QString error;
      const std::shared_ptr<const KmlDocument> shown =
          sharedKmlDocument(moved, &error);
      if (!node.isValid() || !shown) {
        return;
      }
      m_kmlOpened[id] = shown;
      m_kmlNodes[id] = {moved, QString()};
      const std::map<QString, double> opacities = kmlEntryOpacities(node);
      fillKmlEntry(node, *shown);
      forgetRemovedKmlNodes();
      restoreKmlEntryOpacities(node, opacities);
      showKmlHandles();
      updateKmlActions();
    });
  }
}

void MainWindow::startKmlDrawing(int32_t kind)
{
  if (m_globeView == nullptr) {
    return;
  }
  // The document drawn in: the selected one, made editable, else the one
  // edited last, else a new one.
  if (kind != DrawingHole && editableKmlDocument().isEmpty()) {
    return;
  }
  m_kmlDrawing = kind;
  switch (kind) {
  case DrawingPlacemark:
    statusBar()->showMessage(tr("Click where the placemark goes."), 10000);
    break;
  case DrawingPath:
    m_globeView->startRegionDrawing(GlobeView::RegionDrawing::Line);
    break;
  case DrawingPolygon:
  case DrawingHole:
    m_globeView->startRegionDrawing(GlobeView::RegionDrawing::Polygon);
    break;
  case DrawingOverlay: {
    m_kmlOverlayImage = QFileDialog::getOpenFileName(
        this, tr("Choose the Picture"), QString(),
        tr("Pictures (*.png *.jpg *.jpeg *.gif *.tif *.tiff);;All files (*)"));
    if (m_kmlOverlayImage.isEmpty()) {
      m_kmlDrawing = NotDrawing;
      return;
    }
    PictureProjectionDialog projection(
        m_kmlOverlayImage, PictureProjectionDialog::lastCrs(), this);
    if (projection.exec() != QDialog::Accepted) {
      m_kmlDrawing = NotDrawing;
      return;
    }
    m_kmlOverlayCrs = projection.crs();
    PictureProjectionDialog::setLastCrs(m_kmlOverlayCrs);
    m_globeView->startRegionDrawing(GlobeView::RegionDrawing::Rectangle);
    break;
  }
  default:
    m_kmlDrawing = NotDrawing;
    break;
  }
}

void MainWindow::kmlLineDrawn(const std::vector<LonLat>& points)
{
  if (m_kmlDrawing != DrawingPath) {
    return;
  }
  m_kmlDrawing = NotDrawing;
  addKmlPath(points);
}

void MainWindow::kmlRegionDrawn(const RegionGeometry& region)
{
  const int32_t drawing = m_kmlDrawing;
  m_kmlDrawing = NotDrawing;
  switch (drawing) {
  case DrawingPolygon:
    addKmlPolygon(region.vertices());
    break;
  case DrawingHole:
    addKmlHole(region.vertices());
    break;
  case DrawingOverlay:
    addKmlGroundOverlay(m_kmlOverlayImage, region, m_kmlOverlayCrs);
    break;
  default:
    break;
  }
}

bool MainWindow::kmlClicked(LonLat point, double degreesPerPixel)
{
  if (m_kmlDrawing == DrawingPlacemark) {
    m_kmlDrawing = NotDrawing;
    addKmlPlacemark(point);
    return true;
  }
  // The element there: its entry current in the layer tree; one of a
  // document being edited selected too.
  std::optional<KmlHit> hit = kmlItemAt(point, degreesPerPixel);
  if (hit && !hit->nodeId.isEmpty()) {
    showLayerNode(hit->nodeId);
    // A project's own document is edited where it is: the element clicked
    // is selected for editing, the document made editable first. Not a
    // large one, which a click only looks at (reading it to edit takes
    // a while); any edit of it does that.
    constexpr qint64 clickEditMaxBytes = qint64{2} * 1024 * 1024;
    if (kmlEditDocument(hit->file) == nullptr && isProjectKml(hit->file) &&
        QFileInfo(hit->file).size() < clickEditMaxBytes) {
      const QString key = ensureKmlEditable(hit->nodeId);
      if (!key.isEmpty()) {
        hit->file = key;
      }
    }
  }
  if (hit && kmlEditDocument(hit->file) != nullptr) {
    selectKmlFeature(hit->file, hit->path);
    return true;
  }
  if (m_kmlSelection) {
    selectKmlFeature(QString(), QString());
  }
  return false;
}

std::optional<MainWindow::KmlHit> MainWindow::kmlItemAt(LonLat point,
                                                        double degreesPerPixel)
{
  // What is drawn, topmost first: placemarks (over the imagery), then
  // ground overlays.
  const LayerStack stack = drawnStack();
  for (std::size_t i = stack.vectors.size(); i-- > 0;) {
    const QJsonObject& source = stack.vectors[i].definition.source;
    if (source.value(QStringLiteral("kind")).toString() !=
        QLatin1String("kml")) {
      continue;
    }
    const std::shared_ptr<KmlFeatureProvider> provider =
        std::dynamic_pointer_cast<KmlFeatureProvider>(
            m_registry->features(source, nullptr));
    if (!provider) {
      continue;
    }
    const std::vector<const KmlFeature*> found = provider->placemarksAt(
        GeoPoint{point.latDeg, point.lonDeg}, 4.0 * degreesPerPixel);
    const std::optional<QString> path =
        found.empty() ? std::nullopt
                      : kmlPathOf(*provider->document(), found.front());
    if (path) {
      const QString file = provider->document()->path;
      return KmlHit{file, *path, kmlNodeFor(file, *path)};
    }
  }
  for (std::size_t i = stack.imagery.size(); i-- > 0;) {
    const QJsonObject& source = stack.imagery[i].definition.source;
    if (source.value(QStringLiteral("kind")).toString() !=
            QLatin1String("kmloverlay") ||
        stack.imagery[i].alpha <= 0.0) {
      continue;
    }
    const QString file = source.value(QStringLiteral("path")).toString();
    const QString path = source.value(QStringLiteral("feature")).toString();
    const std::shared_ptr<const KmlDocument> document =
        sharedKmlDocument(file, nullptr);
    const KmlFeature* overlay =
        document ? kmlFeatureAt(*document, path) : nullptr;
    if (overlay != nullptr && overlay->latLonBox &&
        kmlOverlayImagePoint(*overlay->latLonBox, point.lonDeg, point.latDeg,
                             overlay->pictureCrs)) {
      return KmlHit{file, path, kmlNodeFor(file, path)};
    }
  }
  return std::nullopt;
}

QString MainWindow::kmlNodeFor(const QString& file, QString path) const
{
  // The element's own entry, else the nearest enclosing one's (a place
  // listed with its folder).
  for (;;) {
    for (const std::pair<const QString, std::pair<QString, QString>>& node :
         m_kmlNodes) {
      if (node.second.first == file && node.second.second == path &&
          m_layers->indexOfId(node.first).isValid()) {
        return node.first;
      }
    }
    if (path.isEmpty()) {
      return QString();
    }
    // int in Qt 5, qsizetype in Qt 6; a path is short.
    const int32_t dot =
        static_cast<int32_t>(path.lastIndexOf(QLatin1Char('.')));
    path = dot < 0 ? QString() : path.left(dot);
  }
}

void MainWindow::showLayerNode(const QString& nodeId)
{
  const QModelIndex index = m_layers->indexOfId(nodeId);
  if (!index.isValid()) {
    return;
  }
  QTreeView* tree = m_layerDock->view();
  for (QModelIndex up = index.parent(); up.isValid(); up = up.parent()) {
    tree->expand(up);
  }
  m_layerDock->setCurrentIndex(index);
  tree->scrollTo(index);
}

std::unique_ptr<QMenu> MainWindow::kmlMapMenu(LonLat point,
                                              double degreesPerPixel)
{
  const std::optional<KmlHit> hit = kmlItemAt(point, degreesPerPixel);
  if (!hit || hit->nodeId.isEmpty()) {
    return nullptr;
  }
  showLayerNode(hit->nodeId);
  const bool edited = kmlEditDocument(hit->file) != nullptr;
  if (edited) {
    selectKmlFeature(hit->file, hit->path);
  }
  std::unique_ptr<QMenu> menu = std::make_unique<QMenu>(this);
  QAction* properties = menu->addAction(tr("Properties…"));
  properties->setObjectName(QStringLiteral("kmlMapPropertiesAction"));
  const QString nodeId = hit->nodeId;
  properties->setEnabled(edited || kmlEntryFeature(nodeId) != nullptr);
  // Queued: the dialog opens once the menu has gone.
  connect(
      properties, &QAction::triggered, this,
      [this, edited, nodeId]() {
        if (edited) {
          showKmlProperties();
        } else {
          showKmlEntryProperties(nodeId);
        }
      },
      Qt::QueuedConnection);
  return menu;
}

void MainWindow::kmlRightClicked(LonLat point, double degreesPerPixel,
                                 QPoint globalPx)
{
  if (m_kmlDrawing != NotDrawing) {
    return;
  }
  const std::unique_ptr<QMenu> menu = kmlMapMenu(point, degreesPerPixel);
  if (menu) {
    menu->exec(globalPx);
  }
}

namespace
{

/** How held keys make a handle drag: Ctrl turns, else Shift resizes about
 * the centre. */
KmlHandleDrag handleDragFor(Qt::KeyboardModifiers modifiers)
{
  if (modifiers.testFlag(Qt::ControlModifier)) {
    return KmlHandleDrag::Rotate;
  }
  return modifiers.testFlag(Qt::ShiftModifier) ? KmlHandleDrag::FromCentre
                                               : KmlHandleDrag::Normal;
}

} // namespace

void MainWindow::kmlHandleDragged(int32_t index, LonLat to,
                                  Qt::KeyboardModifiers modifiers)
{
  if (!m_kmlSelection || m_globeView == nullptr || index < 0 ||
      static_cast<std::size_t>(index) >= m_kmlHandles.size()) {
    return;
  }
  const KmlHandle handle = m_kmlHandles[static_cast<std::size_t>(index)];
  if (handle.middle) {
    return; // a vertex to be: nothing else moves
  }
  const KmlEditDocument* document = kmlEditDocument(m_kmlSelection->first);
  const KmlFeature* feature =
      document != nullptr
          ? kmlFeatureAt(document->document(), m_kmlSelection->second)
          : nullptr;
  if (feature == nullptr) {
    return;
  }
  // The feature as it would be let go here: the handles that move with
  // this one (a box's neighbouring corners, the middles of the edges).
  KmlFeature moved = *feature;
  const KmlHandleDrag drag = handleDragFor(modifiers);
  if (!kmlMoveVertex(moved, handle.ring, handle.index, to.lonDeg, to.latDeg,
                     drag)) {
    return;
  }
  const std::vector<KmlHandle> handles = kmlHandles(moved);
  if (handles.size() != m_kmlHandles.size()) {
    return;
  }
  std::vector<LonLat> positions;
  positions.reserve(handles.size());
  for (const KmlHandle& at : handles) {
    positions.push_back(LonLat{at.lonDeg, at.latDeg});
  }
  if (!handle.side && drag != KmlHandleDrag::Rotate) {
    // Under the pointer; a side's middle stays on the side, which moves
    // across itself only, and a turned corner stays as far out as it was.
    positions[static_cast<std::size_t>(index)] = to;
  }
  m_globeView->moveEditHandles(positions);
  if (moved.kind != KmlFeature::Kind::GroundOverlay || !moved.latLonBox) {
    return;
  }
  if (!m_kmlDragOverlay) {
    // The picture, small enough to draw each frame; the layer hidden.
    constexpr int32_t previewPx = 1024;
    m_kmlDragPicture = kmlOverlayLocalPicture(document->document(), *feature);
    if (m_kmlDragPicture.width() > previewPx ||
        m_kmlDragPicture.height() > previewPx) {
      m_kmlDragPicture = m_kmlDragPicture.scaled(
          previewPx, previewPx, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    m_kmlDragOverlay = m_kmlSelection;
    QStringList errors;
    applyImageryDraws(drawnStack(), &errors);
  }
  m_globeView->setGroundOverlayPreview(m_kmlDragPicture, *moved.latLonBox,
                                       m_kmlDragAlpha, moved.pictureCrs);
}

void MainWindow::endKmlDragPreview()
{
  if (!m_kmlDragOverlay) {
    return;
  }
  m_kmlDragOverlay.reset();
  m_kmlDragPicture = QImage();
  if (m_globeView != nullptr) {
    m_globeView->clearGroundOverlayPreview();
    QStringList errors;
    applyImageryDraws(drawnStack(), &errors);
  }
}

void MainWindow::kmlHandleMoved(int32_t index, LonLat to,
                                Qt::KeyboardModifiers modifiers)
{
  endKmlDragPreview();
  if (!m_kmlSelection || index < 0 ||
      static_cast<std::size_t>(index) >= m_kmlHandles.size()) {
    return;
  }
  const KmlHandle handle = m_kmlHandles[static_cast<std::size_t>(index)];
  const QString key = m_kmlSelection->first;
  const QString path = m_kmlSelection->second;
  KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return;
  }
  QString description = tr("Move Point");
  if (handle.middle) {
    description = tr("Add Point");
  } else if (handle.centre) {
    description = tr("Move Overlay");
  } else if (handle.side) {
    description = tr("Resize Overlay");
  }
  const KmlHandleDrag drag = handleDragFor(modifiers);
  // Only a ground overlay has a centre handle: its corners turn it.
  const bool overlay = std::any_of(m_kmlHandles.begin(), m_kmlHandles.end(),
                                   [](const KmlHandle& h) { return h.centre; });
  if (drag == KmlHandleDrag::Rotate && overlay && !handle.side &&
      !handle.centre) {
    description = tr("Rotate Overlay");
  }
  document->edit(description, [&](KmlDocument& changed) {
    KmlFeature* feature = kmlFeatureAt(changed, path);
    if (feature == nullptr) {
      return false;
    }
    return handle.middle ? kmlInsertVertex(*feature, handle.ring, handle.index,
                                           to.lonDeg, to.latDeg)
                         : kmlMoveVertex(*feature, handle.ring, handle.index,
                                         to.lonDeg, to.latDeg, drag);
  });
  refreshKmlDocument(key);
}

void MainWindow::kmlHandleDeleted(int32_t index)
{
  if (!m_kmlSelection || index < 0 ||
      static_cast<std::size_t>(index) >= m_kmlHandles.size()) {
    return;
  }
  const KmlHandle handle = m_kmlHandles[static_cast<std::size_t>(index)];
  const QString key = m_kmlSelection->first;
  const QString path = m_kmlSelection->second;
  KmlEditDocument* document = kmlEditDocument(key);
  if (document == nullptr) {
    return;
  }
  const bool done =
      document->edit(tr("Delete Point"), [&](KmlDocument& changed) {
        KmlFeature* feature = kmlFeatureAt(changed, path);
        return feature != nullptr &&
               kmlDeleteVertex(*feature, handle.ring, handle.index);
      });
  if (done) {
    refreshKmlDocument(key);
  } else {
    statusBar()->showMessage(
        tr("That point can't go: a path keeps two, an area three."), 10000);
  }
}

void MainWindow::showKmlProperties()
{
  if (!m_kmlSelection) {
    return;
  }
  const QString key = m_kmlSelection->first;
  const QString path = m_kmlSelection->second;
  const KmlEditDocument* document = kmlEditDocument(key);
  const KmlFeature* feature =
      document != nullptr ? kmlFeatureAt(document->document(), path) : nullptr;
  if (feature == nullptr) {
    return;
  }
  KmlPropertiesDialog dialog(
      *feature, document->document(), [this]() { return currentKmlView(); },
      this);
  if (dialog.exec() == QDialog::Accepted) {
    setKmlFeature(key, path, dialog.feature(), dialog.sharedStyle());
  }
}

KmlView MainWindow::currentKmlView() const
{
  KmlView view;
  if (m_globeView != nullptr) {
    const CameraPose& pose = m_globeView->controller().camera().pose();
    view.latDeg = pose.targetLatDeg;
    view.lonDeg = pose.targetLonDeg;
    view.rangeM = pose.rangeM;
    view.headingDeg = pose.headingDeg;
    view.tiltDeg = pose.tiltDeg;
  }
  return view;
}

const KmlFeature* MainWindow::kmlEntryFeature(const QString& nodeId) const
{
  const std::map<QString, std::pair<QString, QString>>::const_iterator node =
      m_kmlNodes.find(nodeId);
  if (node == m_kmlNodes.end()) {
    return nullptr;
  }
  // Only an element of the document the entry's top is: one a network
  // link fetched can't be edited.
  QString file;
  for (QModelIndex up = m_layers->indexOfId(nodeId); up.isValid();
       up = up.parent()) {
    const std::map<QString, QString>::const_iterator root = m_kmlRoots.find(
        m_layers->data(up, LayerTreeModel::NodeIdRole).toString());
    if (root != m_kmlRoots.end()) {
      file = root->second;
    }
  }
  if (file != node->second.first) {
    return nullptr;
  }
  const KmlEditDocument* edited = kmlEditDocument(file);
  const std::shared_ptr<const KmlDocument> shown =
      edited != nullptr ? edited->shared() : sharedKmlDocument(file, nullptr);
  const KmlFeature* feature =
      shown ? kmlFeatureAt(*shown, node->second.second) : nullptr;
  if (feature == nullptr ||
      (feature->kind != KmlFeature::Kind::Placemark &&
       feature->kind != KmlFeature::Kind::GroundOverlay)) {
    return nullptr;
  }
  return feature;
}

void MainWindow::kmlEntryChosen(const QModelIndex& index)
{
  // An element's entry of a document being edited: the element is
  // selected, as a click on it would (its handles shown, Properties and
  // the clipboard working on it).
  const QString id =
      m_layers->data(index, LayerTreeModel::NodeIdRole).toString();
  const QString key = kmlKeyOf(id);
  if (key.isEmpty() || kmlEntryFeature(id) == nullptr) {
    return;
  }
  selectKmlFeature(key, m_kmlNodes.at(id).second);
}

void MainWindow::showKmlEntryProperties(const QString& nodeId)
{
  const KmlFeature* feature = kmlEntryFeature(nodeId);
  if (feature == nullptr) {
    return;
  }
  // The document the dialog shows: the one being edited, else the file as
  // opened (kept alive while the dialog is open).
  const QString file = m_kmlNodes.at(nodeId).first;
  const KmlEditDocument* edited = kmlEditDocument(file);
  const std::shared_ptr<const KmlDocument> shown =
      edited != nullptr ? edited->shared() : sharedKmlDocument(file, nullptr);
  if (!shown) {
    return;
  }
  KmlPropertiesDialog dialog(
      *feature, *shown, [this]() { return currentKmlView(); }, this);
  if (dialog.exec() == QDialog::Accepted) {
    setKmlEntryFeature(nodeId, dialog.feature(), dialog.sharedStyle());
  }
}

bool MainWindow::setKmlEntryFeature(const QString& nodeId,
                                    const KmlFeature& feature,
                                    const std::optional<KmlStyle>& shared)
{
  if (kmlEntryFeature(nodeId) == nullptr) {
    return false;
  }
  const std::pair<QString, QString> node = m_kmlNodes.at(nodeId);
  QString key = kmlKeyOf(nodeId);
  if (key.isEmpty()) {
    // A file opened as it is: only if something changes does it become
    // the editable copy, so looking at Properties changes nothing.
    const std::shared_ptr<const KmlDocument> shown =
        sharedKmlDocument(node.first, nullptr);
    if (!shown) {
      return false;
    }
    KmlDocument changed = *shown;
    if (!applyKmlProperties(changed, node.second, feature, shared) ||
        writeKml(changed) == writeKml(*shown)) {
      return false;
    }
    key = ensureKmlEditable(nodeId);
    if (key.isEmpty()) {
      return false;
    }
  }
  const bool done = setKmlFeature(key, node.second, feature, shared);
  if (done) {
    selectKmlFeature(key, node.second);
  }
  return done;
}

void MainWindow::kmlNodesMoved()
{
  // An entry of a document being edited dragged into one of its folders:
  // the feature moves there. The model's indexes for the move may be stale
  // by now, so the entry is found by its place: the one whose folder in
  // the tree isn't its feature's in the document. Afterwards (not while the
  // model tells of the move) the documents' entries are made again, so an
  // entry dragged where it can't go goes back.
  if (m_refreshingKml || m_kmlEdits.empty()) {
    return;
  }
  std::set<QString> touched;
  for (const std::pair<const QString, std::pair<QString, QString>>& node :
       std::map<QString, std::pair<QString, QString>>(m_kmlNodes)) {
    KmlEditDocument* document = kmlEditDocument(node.second.first);
    const QModelIndex index = m_layers->indexOfId(node.first);
    if (document == nullptr || !index.isValid() ||
        m_kmlRoots.count(node.first) != 0) {
      continue;
    }
    const QString path = node.second.second;
    const bool places =
        !m_layers->data(index, LayerTreeModel::IsCollectionRole).toBool() &&
        isContainer(kmlFeatureAt(document->document(), path));
    const QString parentId =
        m_layers->data(index.parent(), LayerTreeModel::NodeIdRole).toString();
    const std::map<QString, std::pair<QString, QString>>::const_iterator
        parent = m_kmlNodes.find(parentId);
    const QString expected = places ? path : kmlParentPath(path);
    if (parent != m_kmlNodes.end() && parent->second.second == expected &&
        parent->second.first == node.second.first) {
      continue; // where it was
    }
    touched.insert(node.second.first);
    if (parent == m_kmlNodes.end() ||
        parent->second.first != node.second.first ||
        !isContainer(
            kmlFeatureAt(document->document(), parent->second.second))) {
      continue; // somewhere it can't go
    }
    const QString folder = parent->second.second;
    document->edit(tr("Move"), [&](KmlDocument& changed) {
      return places ? movePlacemarks(changed, path, folder)
                    : !kmlMoveFeature(changed, path, folder, -1).isEmpty();
    });
    break; // one move at a time
  }
  if (touched.empty()) {
    return;
  }
  // Until then the entries' paths are the document's before: nothing they
  // say (names, ticks) is passed on to it.
  m_refreshingKml = true;
  QTimer::singleShot(0, this, [this, touched]() {
    for (const QString& key : touched) {
      refreshKmlDocument(key);
    }
    m_refreshingKml = false;
  });
}

QJsonArray MainWindow::kmlProjectEntries()
{
  QJsonArray entries;
  for (const std::pair<const QString, QString>& root : m_kmlRoots) {
    if (!m_layers->indexOfId(root.first).isValid()) {
      continue;
    }
    QJsonObject entry;
    entry.insert(QStringLiteral("node"), root.first);
    KmlEditDocument* document = kmlEditDocument(root.second);
    if (document == nullptr) {
      entry.insert(QStringLiteral("path"), projectKmlPath(root.second));
      entries.append(entry);
      continue;
    }
    entry.insert(QStringLiteral("editable"), true);
    // The project's own document: its file, written by
    // flushKmlDocuments().
    if (isProjectKml(document->filePath())) {
      entry.insert(QStringLiteral("path"),
                   projectKmlPath(document->filePath()));
      entries.append(entry);
      continue;
    }
    // Changes not saved to the document's file are kept in the project:
    // the file stays as it was.
    if (document->filePath().isEmpty() || document->isModified()) {
      entry.insert(QStringLiteral("text"),
                   QString::fromUtf8(writeKml(document->document())));
      if (!document->filePath().isEmpty()) {
        entry.insert(QStringLiteral("file"), document->filePath());
      }
    } else {
      entry.insert(QStringLiteral("path"), document->filePath());
    }
    entries.append(entry);
  }
  return entries;
}

std::shared_ptr<const KmlDocument>
MainWindow::kmlProjectDocument(const QJsonObject& entry, QString* path)
{
  // A file shown as it is, or a document being edited: from its file, or
  // from the text the project kept (its changes).
  QString file = entry.contains(QStringLiteral("path"))
                     ? entry.value(QStringLiteral("path")).toString()
                     : entry.value(QStringLiteral("file")).toString();
  // The project's own documents are given relative to its folder.
  if (m_store && !file.isEmpty() && QDir::isRelativePath(file)) {
    file = m_store->absolutePath(file);
  }
  const bool text = entry.contains(QStringLiteral("text"));
  QString error;
  *path = file;
  if (!entry.value(QStringLiteral("editable")).toBool() && !text) {
    std::shared_ptr<const KmlDocument> document =
        sharedKmlDocument(file, &error);
    if (!document) {
      statusBar()->showMessage(error, 10000);
    }
    return document;
  }
  KmlReadOptions options;
  options.keepSource = true;
  std::optional<KmlDocument> read =
      text ? parseKml(entry.value(QStringLiteral("text")).toString().toUtf8(),
                      file.isEmpty() ? QString()
                                     : QFileInfo(file).absolutePath(),
                      &error, options)
           : readKmlFile(file, &error, options);
  if (!read) {
    statusBar()->showMessage(error, 10000);
    return nullptr;
  }
  *path = QStringLiteral("kmledit:") +
          QUuid::createUuid().toString(QUuid::WithoutBraces);
  std::unique_ptr<KmlEditDocument>& edited = m_kmlEdits[*path];
  edited = std::make_unique<KmlEditDocument>(*read, *path, file);
  // Changes kept in the project are changes to the file.
  if (text && !file.isEmpty()) {
    edited->adjust([](KmlDocument&) {});
  }
  return edited->shared();
}

void MainWindow::fillKmlEntry(const QModelIndex& node,
                              const KmlDocument& document)
{
  m_refreshingKml = true;
  while (m_layers->rowCount(node) > 0) {
    m_layers->removeNode(
        m_layers->index(m_layers->rowCount(node) - 1, 0, node));
  }
  if (isContainer(&document.root)) {
    addKmlChildren(document, document.root, QString(), node);
  } else if (document.root.kind == KmlFeature::Kind::Placemark) {
    addKmlPlaces(document, QString(), node, 0, false);
  }
  m_refreshingKml = false;
}

void MainWindow::openKmlProjectEntries(const QJsonArray& entries)
{
  // NOLINTNEXTLINE(modernize-loop-convert)
  for (int32_t i = 0; i < entries.size(); ++i) {
    const QJsonObject entry = entries.at(i).toObject();
    const QString id = entry.value(QStringLiteral("node")).toString();
    const QModelIndex node = m_layers->indexOfId(id);
    QString path;
    const std::shared_ptr<const KmlDocument> document =
        node.isValid() ? kmlProjectDocument(entry, &path) : nullptr;
    if (!document) {
      continue;
    }
    m_kmlRoots[id] = path;
    m_kmlOpened[id] = document;
    m_kmlNodes[id] = {path, QString()};
    fillKmlEntry(node, *document);
  }
  updateKmlActions();
}

void MainWindow::applyKmlVisibility()
{
  std::map<QString, std::map<QString, bool>> changes;
  changes.swap(m_kmlVisibility);
  for (const std::pair<const QString, std::map<QString, bool>>& document :
       changes) {
    KmlEditDocument* edited = kmlEditDocument(document.first);
    if (edited == nullptr || document.second.empty()) {
      continue;
    }
    const std::map<QString, bool>& visibility = document.second;
    edited->adjust([&visibility](KmlDocument& changed) {
      for (const std::pair<const QString, bool>& feature : visibility) {
        KmlFeature* target = kmlFeatureAt(changed, feature.first);
        if (target != nullptr) {
          target->visibility = feature.second;
        }
      }
    });
  }
}

void MainWindow::syncKmlEntry(const QModelIndex& index)
{
  // A folder (or picture or link) of a document being edited switched on
  // or off, or renamed, in the layer tree: the document follows.
  const QString id =
      m_layers->data(index, LayerTreeModel::NodeIdRole).toString();
  const QString key = kmlKeyOf(id);
  KmlEditDocument* document = kmlEditDocument(key);
  if (m_refreshingKml || document == nullptr) {
    return;
  }
  const QString path = m_kmlNodes.at(id).second;
  const KmlFeature* feature = kmlFeatureAt(document->document(), path);
  const bool collection =
      m_layers->data(index, LayerTreeModel::IsCollectionRole).toBool();
  // A layer of one element (not a folder's Places): a placemark or picture.
  const bool element =
      feature != nullptr && (feature->kind == KmlFeature::Kind::Placemark ||
                             feature->kind == KmlFeature::Kind::GroundOverlay ||
                             feature->kind == KmlFeature::Kind::ScreenOverlay);
  if (feature == nullptr || (!collection && !element)) {
    return;
  }
  const bool visible =
      m_layers->data(index, Qt::CheckStateRole).toInt() != Qt::Unchecked;
  // Gathered and made once: a folder switched switches everything in it,
  // and each change on its own would copy the whole document.
  if (feature->visibility != visible) {
    m_kmlVisibility[key][path] = visible;
    m_kmlVisibilityTimer->start();
  } else {
    m_kmlVisibility[key].erase(path);
  }
  // The name the entry was given for its kind isn't a new name.
  const QString name = m_layers->data(index).toString();
  if (name != kmlEntryName(*feature) &&
      !(feature->name.isEmpty() && path.isEmpty())) {
    document->edit(tr("Rename"), [&path, &name](KmlDocument& changed) {
      KmlFeature* target = kmlFeatureAt(changed, path);
      if (target == nullptr) {
        return false;
      }
      target->name = name;
      return true;
    });
    updateKmlActions();
  }
}

QJsonArray MainWindow::kmlProjectLayers(const QJsonArray& entries) const
{
  std::set<QString> roots;
  // NOLINTNEXTLINE(modernize-loop-convert)
  for (int32_t i = 0; i < entries.size(); ++i) {
    roots.insert(
        entries.at(i).toObject().value(QStringLiteral("node")).toString());
  }
  return withoutChildren(m_layers->toJson(), roots);
}

} // namespace ts
