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
 * The dockable layer tree: layers and collections, order, visibility and
 * opacity.
 */
#ifndef TS_APP_LAYERTREEDOCK_H
#define TS_APP_LAYERTREEDOCK_H

#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include <QDockWidget>
#include <QJsonObject>
#include <QPointer>

#include "ts/time/layertime.h"

class QAction;
class QCheckBox;
class QEvent;
class QLabel;
class QMenu;
class QPushButton;
class QSlider;
class QToolButton;
class QTreeView;

namespace ts
{

class LayerTreeModel;
struct LayerDefinition;

/**
 * Shows the layer tree in a tree view: check boxes for visibility, drag
 * and drop to reorder or move between folders (collections), double click
 * to rename; a KML document's entry has a pin and a greyed "KML" after its
 * name. Below it: buttons to add layers and folders and to remove
 * entries (not the project's), an opacity slider and, for folders,
 * "Composite as group" for the selected entry.
 *
 * Changes go straight into the model, which the globe view follows, so
 * they show in the next frame.
 *
 * @guithread
 */
class LayerTreeDock : public QDockWidget
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(LayerTreeDock)

public:
  /** Creates the dock showing @p model. */
  LayerTreeDock(LayerTreeModel* model, QWidget* parent = nullptr);

  /** Destroys the dock. */
  ~LayerTreeDock() override;

  /** Returns the tree view. */
  QTreeView* view() const { return m_view; }

  /**
   * Sets how the dock finds a layer's time settings: the source's own
   * (LayerTime::fromSource()) unless @p lookup gives some (the registry's
   * for Blue Marble's month variants). For the Time menu.
   */
  void setTimeLookup(
      std::function<std::optional<LayerTime>(const QJsonObject&)> lookup);

  /**
   * Returns the Time menu for the layer at @p index (null if it has no
   * times): follow the clock, the clock's month if its times are monthly,
   * or one of its times. Choosing one changes the layer's definition.
   * Shown by the layer's context menu.
   */
  QMenu* timeMenu(const QModelIndex& index);

  /**
   * Sets what a double click on an entry does first: @p action returns
   * true if it did something (the entry isn't then renamed; F2 still
   * renames it).
   */
  void setDoubleClickAction(std::function<bool(const QModelIndex&)> action);

  /** Returns the entry selected, or an invalid index. */
  QModelIndex currentIndex() const;

  /** Selects @p index. */
  void setCurrentIndex(const QModelIndex& index);

  /** Double-clicks @p index as the user would (for tests). */
  void doubleClick(const QModelIndex& index);

  /**
   * Sets what adds actions for a node to its context menu (the window's
   * Fly There for KML), made with the given parent; first in the menu.
   */
  void setNodeActions(
      std::function<std::vector<QAction*>(const QModelIndex&, QObject*)>
          actions);

  /**
   * Sets what the context menu's Add Folder does for an entry: true when
   * it added the folder itself (into a KML document, say), false to add a
   * folder to the project as usual.
   */
  void setAddFolderAction(std::function<bool(const QModelIndex&)> action);

  /**
   * Returns the context menu for @p index: the node's actions, then its
   * Time menu, then Add Folder; null for no entry.
   */
  QMenu* contextMenu(const QModelIndex& index);

  /**
   * Tells the dock whether composite groups are drawn as such; when not
   * (software rendering), the option explains that opacity multiplies.
   */
  void setGroupCompositingAvailable(bool available);

  /**
   * Adds a layer showing @p definition where the user is
   * (LayerTreeModel::insertionPoint()): at the top of the selected
   * folder, else above the selected entry (above the document for KML),
   * else at the top of the project.
   */
  void addLayer(const LayerDefinition& definition);

  /** The layers one installed data pack offers (VMAP0's). */
  struct PackLayers {
    /** The pack's name, the submenu's title. */
    QString name;
    /** Its layers, in order. */
    std::vector<LayerDefinition> layers;
  };

  /**
   * Sets the installed packs' layers, listed in Add Layer under Data
   * Packs: each pack a submenu of its layers, with All Layers adding them
   * together as a collection named after the pack.
   */
  void setPackLayers(std::vector<PackLayers> packs);

  /**
   * Adds every layer of @p pack as a collection named after it, where
   * addLayer() would add one, in the pack's order (first on top).
   */
  void addPackCollection(const PackLayers& pack);

signals:
  /** The user asked to add a WMS layer (the window opens the dialog). */
  void addWmsLayerRequested();

  /** The user asked to add a WMTS layer (the window opens the dialog). */
  void addWmtsLayerRequested();

  /** The user asked to add a WFS layer (the window opens the dialog). */
  void addWfsLayerRequested();

  /** The user asked to add an XYZ tile layer (the window opens the dialog). */
  void addXyzLayerRequested();

  /** The user asked to add an imagery file (the window asks for it). */
  void addImageryFileRequested();

  /** The user asked to add an elevation file (the window asks for it). */
  void addElevationFileRequested();

  /** The user asked to add web terrain (the window opens the dialog). */
  void addWebTerrainRequested();

protected:
  /** Takes double clicks on entries with a double-click action. */
  bool eventFilter(QObject* watched, QEvent* event) override;

  /** Re-applies all text on QEvent::LanguageChange. */
  void changeEvent(QEvent* event) override;

private:
  void retranslateUi();
  void rebuildAddLayerMenu();
  void updateControls();
  void addSolidColorLayer();
  void addCollection();
  void removeCurrent();
  void setOpacityPercent(int32_t percent);
  void setCompositeAsGroup(bool composite);

  LayerTreeModel* m_model;
  QTreeView* m_view = nullptr;
  std::function<std::optional<LayerTime>(const QJsonObject&)> m_timeLookup;
  QMenu* m_timeMenu = nullptr;
  QMenu* m_contextMenu = nullptr;
  std::vector<QPointer<QAction>> m_contextActions;
  std::function<std::vector<QAction*>(const QModelIndex&, QObject*)>
      m_nodeActions;
  std::function<bool(const QModelIndex&)> m_doubleClick;
  std::function<bool(const QModelIndex&)> m_addFolder;
  QToolButton* m_addLayerButton = nullptr;
  QMenu* m_addLayerMenu = nullptr;
  QPushButton* m_addCollectionButton = nullptr;
  QPushButton* m_removeButton = nullptr;
  QLabel* m_opacityLabel = nullptr;
  QSlider* m_opacitySlider = nullptr;
  QLabel* m_opacityValue = nullptr;
  QCheckBox* m_compositeBox = nullptr;
  QLabel* m_orderNote = nullptr;
  bool m_compositingAvailable = true;
  std::vector<PackLayers> m_packLayers;
};

} // namespace ts

#endif // TS_APP_LAYERTREEDOCK_H
