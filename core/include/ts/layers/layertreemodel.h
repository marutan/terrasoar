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
 * The layer tree: layers and nestable collections, as a Qt item model.
 */
#ifndef TS_LAYERS_LAYERTREEMODEL_H
#define TS_LAYERS_LAYERTREEMODEL_H

#include <cstdint>
#include <map>
#include <memory>
#include <vector>

#include <QAbstractItemModel>
#include <QIcon>
#include <QJsonArray>
#include <QString>

#include "ts/layers/layerdefinition.h"
#include "ts/providers/tileprovider.h"

namespace ts
{

/** One imagery layer as the renderer sees it, bottom to top. */
struct ImageryStackEntry {
  /** The tree entry. */
  QString nodeId;
  /** What it draws. */
  LayerDefinition definition;
  /**
   * Opacity to draw with: the product of the layer's and its ancestors'
   * opacities, up to (not including) its composite group if it has one.
   */
  double alpha = 1.0;
  /** Index into LayerStack::groups, or −1. */
  int32_t group = -1;
};

/** A collection drawn offscreen and faded as one image. */
struct StackGroup {
  /** The collection. */
  QString nodeId;
  /** Opacity of the whole group: its own times its ancestors'. */
  double alpha = 1.0;
};

/** One vector layer as the renderer sees it, bottom to top. */
struct VectorStackEntry {
  /** The tree entry. */
  QString nodeId;
  /** What it draws. */
  LayerDefinition definition;
  /** Effective opacity (product of ancestors). */
  double alpha = 1.0;
};

/** One elevation layer of the tree (LayerStack::elevation). */
struct ElevationStackEntry {
  /** The tree entry. */
  QString nodeId;
  /** What it draws. */
  LayerDefinition definition;
  /** True if it and all its ancestors are checked. */
  bool visible = false;
};

/**
 * The visible layers flattened for drawing: imagery bottom to top (the
 * members of one composite group contiguous), then vectors bottom to top,
 * which are always drawn above all imagery.
 *
 * @reentrant
 */
struct LayerStack {
  /** Imagery, bottom to top. */
  std::vector<ImageryStackEntry> imagery;
  /** Composite groups referenced by imagery entries. */
  std::vector<StackGroup> groups;
  /** Vector layers, bottom to top. */
  std::vector<VectorStackEntry> vectors;
  /**
   * Elevation layers, bottom to top, hidden ones too: the topmost visible
   * one is the terrain drawn, and the topmost of all keeps its heights
   * loaded, so that switching it on shows the terrain at once.
   */
  std::vector<ElevationStackEntry> elevation;
};

/**
 * The layer tree: layers and collections that nest, each with a name,
 * visibility and opacity; collections can also be drawn as one composite
 * group. Rows are in drawing order from the top: row 0 is drawn above
 * row 1.
 *
 * Effective visibility is the layer's and all its ancestors'; effective
 * opacity is the product of its and its ancestors' opacities. A
 * collection with "Composite as group" is drawn offscreen and faded as one
 * image instead (layerStack()). Imagery is always drawn before vector
 * layers, whatever the tree order. See docs/design/layer-model.md.
 *
 * One column. Check state is visibility; the custom roles carry the
 * rest. Rows can be moved by drag and drop (MIME type
 * "application/x-terrasoar-layer-nodes") or moveNode().
 *
 * With setProjectRoot(), the tree has one top entry, the project's, which
 * holds everything else: it can't be moved or removed, and nothing goes
 * beside it (what is added or moved to the top goes into it). toJson()
 * and fromJson() are then of what is below it.
 *
 * KML: an entry marked KmlKind::Document (setKmlDocument()) and
 * everything below it are KML. What isn't KML can't go inside KML, and a
 * KML entry inside a document can go only into KML: dropped into another
 * document, it is a transfer the window makes (kmlTransferRequested()),
 * moved or, with Ctrl, copied.
 *
 * @guithread
 */
class LayerTreeModel : public QAbstractItemModel
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(LayerTreeModel)

public:
  /** Data roles beyond Qt's. */
  enum Role {
    /** Own opacity, double in [0, 1] (editable). */
    OpacityRole = Qt::UserRole + 1,
    /** True for collections. */
    IsCollectionRole,
    /** "Composite as group", bool (editable, collections only). */
    CompositeAsGroupRole,
    /** The entry's unique id, QString. */
    NodeIdRole,
    /** Product of the entry's and its ancestors' opacities, double. */
    EffectiveOpacityRole,
    /**
     * True if it is drawn: a layer ticked, a collection with anything
     * ticked inside it.
     */
    EffectivelyVisibleRole,
    /** LayerType of a layer as int; −1 for collections. */
    LayerTypeRole,
    /** ProviderStatus::State of a layer's source as int (Ok if unknown). */
    StatusRole,
    /** What is wrong with a layer's source, QString; empty when Ok. */
    StatusMessageRole,
    /** True for the project entry (setProjectRoot()). */
    IsProjectRootRole,
    /** KmlKind of the entry as int. */
    KmlKindRole,
    /**
     * The entry's own folder on disk, relative to the project folder
     * (`data/Survey`), QString: a folder's, or a KML document's; empty if
     * it has none (yet). Editable.
     */
    DirRole,
  };

  /** What an entry is to KML (KmlKindRole). */
  enum class KmlKind {
    /** Not KML. */
    None,
    /** The entry of a whole KML document (or file). */
    Document,
    /** An entry inside a KML document. */
    Feature,
  };

  /** MIME type of dragged entries (their ids, one per line). */
  static constexpr const char* mimeType = "application/x-terrasoar-layer-nodes";

  /** Creates an empty tree. */
  explicit LayerTreeModel(QObject* parent = nullptr);

  /** Destroys the tree. */
  ~LayerTreeModel() override;

  /** Returns the index of @p row, @p column under @p parent. */
  QModelIndex index(int32_t row, int32_t column,
                    const QModelIndex& parent = QModelIndex()) const override;
  /** Returns the parent of @p child. */
  QModelIndex parent(const QModelIndex& child) const override;
  /** Returns the number of children of @p parent. */
  int32_t rowCount(const QModelIndex& parent = QModelIndex()) const override;
  /** Returns 1. */
  int32_t columnCount(const QModelIndex& parent = QModelIndex()) const override;
  /** Returns the data of @p index for @p role. */
  QVariant data(const QModelIndex& index,
                int32_t role = Qt::DisplayRole) const override;
  /** Sets the name, visibility, opacity or composite flag. */
  bool setData(const QModelIndex& index, const QVariant& value,
               int32_t role = Qt::EditRole) override;
  /** Returns the item flags; collections and the root accept drops. */
  Qt::ItemFlags flags(const QModelIndex& index) const override;
  /**
   * Refuses drops that break the tree's rules: beside the project entry,
   * into KML for what isn't KML, out of KML for KML inside a document,
   * and copies of anything but KML features into another document.
   */
  bool canDropMimeData(const QMimeData* data, Qt::DropAction action,
                       int32_t row, int32_t column,
                       const QModelIndex& parent) const override;
  /**
   * Returns Qt::MoveAction and Qt::CopyAction (copying is only of KML
   * features into another document).
   */
  Qt::DropActions supportedDropActions() const override;
  /** Returns Qt::MoveAction and Qt::CopyAction. */
  Qt::DropActions supportedDragActions() const override;
  /** Returns the layer-node MIME type. */
  QStringList mimeTypes() const override;
  /** Returns the ids of @p indexes as MIME data. */
  QMimeData* mimeData(const QModelIndexList& indexes) const override;
  /**
   * Moves the dragged entries to @p row under @p parent, or asks for a
   * transfer of KML features into another document
   * (kmlTransferRequested()). Returns false even when it moved them, so
   * that the view doesn't remove the source rows a second time.
   */
  bool dropMimeData(const QMimeData* data, Qt::DropAction action, int32_t row,
                    int32_t column, const QModelIndex& parent) override;

  /**
   * Gives the tree a project entry named @p name holding everything in it
   * (see the class notes), or renames the one it has. A name only: it
   * changes nothing on disk.
   */
  void setProjectRoot(const QString& name);

  /** Returns the project entry, or an invalid index if there is none. */
  QModelIndex projectRoot() const;

  /**
   * Returns the project entry's own state (`visible`, `opacity`,
   * `compositeAsGroup`) for Project::root; empty without one.
   */
  QJsonObject projectRootState() const;

  /** Sets the project entry's state from Project::root. */
  void setProjectRootState(const QJsonObject& state);

  /**
   * Marks @p index, a collection or layer, as a KML document's entry and
   * everything below it as KML features. Entries added below a KML entry
   * later are KML features too.
   */
  void setKmlDocument(const QModelIndex& index);

  /** Returns @p index's KmlKind. */
  KmlKind kmlKind(const QModelIndex& index) const;

  /**
   * Returns the KML document entry @p index is in or is; invalid if it
   * isn't KML.
   */
  QModelIndex kmlDocument(const QModelIndex& index) const;

  /**
   * Returns where a new entry goes for the entry @p current selected: at
   * the top of a selected collection, else just above the selected entry,
   * else at the top of the tree. Never inside KML: for a KML entry, just
   * above its document's entry. Sets @p parent and @p row.
   */
  void insertionPoint(const QModelIndex& current, QModelIndex* parent,
                      int32_t* row) const;

  /**
   * Adds a layer showing @p definition at @p row (0 = top) under
   * @p parent (a collection, or the root). Returns its index.
   */
  QModelIndex addLayer(const LayerDefinition& definition,
                       const QModelIndex& parent = QModelIndex(),
                       int32_t row = 0);

  /**
   * Replaces the definition of the layer at @p index (to change its
   * style, such as a terrain's exaggeration). False for a collection.
   */
  bool setLayerDefinition(const QModelIndex& index,
                          const LayerDefinition& definition);

  /** Adds an empty collection named @p name. Returns its index. */
  QModelIndex addCollection(const QString& name,
                            const QModelIndex& parent = QModelIndex(),
                            int32_t row = 0);

  /** Removes @p index and everything under it (never the project entry). */
  bool removeNode(const QModelIndex& index);

  /**
   * Moves @p index under @p newParent so that it ends up at @p row there.
   * Refuses to move a collection into itself or its descendants, and the
   * project entry.
   */
  bool moveNode(const QModelIndex& index, const QModelIndex& newParent,
                int32_t row);

  /** Removes everything (but the project entry). */
  void clear();

  /** Returns the definition of the layer at @p index (empty for collections).
   */
  LayerDefinition layerDefinition(const QModelIndex& index) const;

  /** Returns the index of the entry with id @p id, or an invalid one. */
  QModelIndex indexOfId(const QString& id) const;

  /**
   * Sets how the source of layer @p nodeId is doing, shown as an icon and
   * tooltip (see setStatusIcons()). Not saved, and not a change of the
   * stack. Unknown ids are ignored.
   */
  void setLayerStatus(const QString& nodeId, const ProviderStatus& status);

  /** Sets the icons shown for offline, failing and busy sources. */
  void setStatusIcons(const QIcon& offline, const QIcon& error,
                      const QIcon& busy = QIcon());

  /** Returns the visible layers flattened for drawing. */
  LayerStack layerStack() const;

  /**
   * Holds layerStackChanged() back while it lives (nested: until the
   * last ends), then emits it once if anything changed: for adding many
   * entries at once.
   */
  class StackChangeBatch
  {
  public:
    /** Starts holding @p model's signal back. */
    explicit StackChangeBatch(LayerTreeModel& model);
    StackChangeBatch(const StackChangeBatch&) = delete;
    StackChangeBatch& operator=(const StackChangeBatch&) = delete;
    StackChangeBatch(StackChangeBatch&&) = delete;
    StackChangeBatch& operator=(StackChangeBatch&&) = delete;
    /** Emits what was held back, if this is the last. */
    ~StackChangeBatch();

  private:
    LayerTreeModel& m_model;
  };

  /** Returns the tree as JSON (top to bottom). */
  QJsonArray toJson() const;

  /**
   * Replaces the tree with @p json. On error leaves the tree unchanged,
   * returns false and sets @p errorString.
   */
  bool fromJson(const QJsonArray& json, QString* errorString);

signals:
  /** Anything that changes what is drawn changed. */
  void layerStackChanged();

  /**
   * The user (or setData()) renamed @p index, which was named
   * @p oldName. Not for the project entry.
   */
  void renamed(const QModelIndex& index, const QString& oldName);

  /**
   * KML features @p ids were dropped into another document's entry
   * @p parent at @p row, to be moved there (copied if @p copy): the
   * documents change, then their entries are made again. Nothing in the
   * tree has moved.
   */
  void kmlTransferRequested(const QStringList& ids, const QModelIndex& parent,
                            int32_t row, bool copy);

private:
  struct Node;

  Node* nodeAt(const QModelIndex& index) const;
  QModelIndex indexOf(const Node* node) const;
  QModelIndex insertNode(std::unique_ptr<Node> node, const QModelIndex& parent,
                         int32_t row);
  void emitSubtreeChanged(const QModelIndex& index);
  /** @p child's state was @p before: its collection's box follows. */
  void childStateChanged(const Node* child, Qt::CheckState before);
  /** @p collection's state was @p before: it and those above follow. */
  void collectionChanged(Node* collection, Qt::CheckState before);
  /** Emits layerStackChanged(), or notes it for the batch. */
  void stackChanged();
  void emitDataChangedBelow(const QModelIndex& index);
  /** The collection that holds the top of the tree: the project entry. */
  Node* top() const;
  /** Whether the entries @p ids may go under @p parent. */
  bool canMoveInto(const QStringList& ids, const QModelIndex& parent) const;
  /** Whether KML features of @p ids go into another document's @p parent. */
  bool isTransfer(const QStringList& ids, const QModelIndex& parent) const;

  std::unique_ptr<Node> m_root;
  /** The project entry, a child of m_root; null for none. */
  Node* m_projectRoot = nullptr;
  /** Status of the layers whose source isn't Ok, by node id. */
  std::map<QString, ProviderStatus> m_status;
  QIcon m_offlineIcon;
  QIcon m_errorIcon;
  QIcon m_busyIcon;
  /** Open StackChangeBatch objects. */
  int32_t m_batches = 0;
  /** A change held back by a batch. */
  bool m_stackChangeHeld = false;
};

} // namespace ts

#endif // TS_LAYERS_LAYERTREEMODEL_H
