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

#include "ts/layers/layertreemodel.h"

#include <algorithm>
#include <cstdint>
#include <utility>

#include <QCoreApplication>
#include <QJsonObject>
#include <QMimeData>
#include <QUuid>

namespace ts
{

/** One entry of the tree. */
struct LayerTreeModel::Node {
  enum class Kind { Layer, Collection };

  Kind kind = Kind::Layer;
  QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
  QString name;
  /** The project entry (LayerTreeModel::setProjectRoot()). */
  bool projectRoot = false;
  /** What it is to KML. */
  KmlKind kml = KmlKind::None;
  /** Its own folder on disk, relative to the project folder. */
  QString dir;
  /**
   * A layer: shown. A collection: what it last showed (its state when it
   * has no children, and what a project keeps).
   */
  bool visible = true;
  /** A collection's children whose state is Checked. */
  int32_t checkedChildren = 0;
  /** A collection's children whose state is Unchecked. */
  int32_t uncheckedChildren = 0;
  double opacity = 1.0;
  bool compositeAsGroup = false;
  LayerDefinition definition;
  Node* parent = nullptr;
  std::vector<std::unique_ptr<Node>> children;
  /**
   * Where it was last found among its siblings: checked first, so a
   * folder of 100,000 entries isn't searched each time Qt asks.
   */
  mutable std::size_t rowHint = 0;

  int32_t row() const
  {
    if (!parent) {
      return 0;
    }
    const std::vector<std::unique_ptr<Node>>& siblings = parent->children;
    if (rowHint < siblings.size() && siblings[rowHint].get() == this) {
      return static_cast<int32_t>(rowHint);
    }
    for (std::size_t i = 0; i < siblings.size(); ++i) {
      if (siblings[i].get() == this) {
        rowHint = i;
        return static_cast<int32_t>(i);
      }
    }
    return 0;
  }

  bool isAncestorOf(const Node* other) const
  {
    for (const Node* n = other; n != nullptr; n = n->parent) {
      if (n == this) {
        return true;
      }
    }
    return false;
  }

  double effectiveOpacity() const
  {
    double alpha = 1.0;
    for (const Node* n = this; n != nullptr; n = n->parent) {
      alpha *= n->opacity;
    }
    return alpha;
  }

  /**
   * A layer's tick; a collection's from its children: Checked if all are,
   * Unchecked if none is, PartiallyChecked for a mixture.
   */
  Qt::CheckState checkState() const
  {
    if (kind == Kind::Layer || children.empty()) {
      return visible ? Qt::Checked : Qt::Unchecked;
    }
    const int32_t count = static_cast<int32_t>(children.size());
    if (checkedChildren == count) {
      return Qt::Checked;
    }
    if (uncheckedChildren == count) {
      return Qt::Unchecked;
    }
    return Qt::PartiallyChecked;
  }

  /** Counts @p state among the children @p delta more times. */
  void countChild(Qt::CheckState state, int32_t delta)
  {
    if (state == Qt::Checked) {
      checkedChildren += delta;
    } else if (state == Qt::Unchecked) {
      uncheckedChildren += delta;
    }
  }

  /** Counts its children again, below it first. */
  void recount()
  {
    checkedChildren = 0;
    uncheckedChildren = 0;
    for (const std::unique_ptr<Node>& child : children) {
      child->recount();
      countChild(child->checkState(), 1);
    }
    if (kind == Kind::Collection && !children.empty()) {
      visible = checkState() != Qt::Unchecked;
    }
  }

  /** Switches it and everything below it on or off. */
  void setAll(bool on)
  {
    visible = on;
    const int32_t count = static_cast<int32_t>(children.size());
    checkedChildren = on ? count : 0;
    uncheckedChildren = on ? 0 : count;
    for (const std::unique_ptr<Node>& child : children) {
      child->setAll(on);
    }
  }

  /**
   * Shown: a layer that is ticked, a collection with anything ticked
   * below it (a collection doesn't hide what is ticked inside it).
   */
  bool effectivelyVisible() const { return checkState() != Qt::Unchecked; }

  /** Marks everything below it as KML features. */
  void markKmlBelow()
  {
    for (const std::unique_ptr<Node>& child : children) {
      child->kml = KmlKind::Feature;
      child->markKmlBelow();
    }
  }

  /** The KML document entry it is in or is; null if it isn't KML. */
  const Node* kmlDocument() const
  {
    const Node* n = this;
    while (n != nullptr && n->kml == KmlKind::Feature) {
      n = n->parent;
    }
    return n != nullptr && n->kml == KmlKind::Document ? n : nullptr;
  }
};

namespace
{

QString nodeKindName(bool collection)
{
  return collection ? QStringLiteral("collection") : QStringLiteral("layer");
}

/** The id the project entry always has. */
QString projectRootId()
{
  return QStringLiteral("project");
}

/** The name of @p kind in JSON (`kml`); empty for None. */
QString kmlKindName(LayerTreeModel::KmlKind kind)
{
  switch (kind) {
  case LayerTreeModel::KmlKind::Document:
    return QStringLiteral("document");
  case LayerTreeModel::KmlKind::Feature:
    return QStringLiteral("feature");
  case LayerTreeModel::KmlKind::None:
    break;
  }
  return QString();
}

/** The KmlKind named @p name in JSON. */
LayerTreeModel::KmlKind kmlKindNamed(const QString& name)
{
  if (name == QLatin1String("document")) {
    return LayerTreeModel::KmlKind::Document;
  }
  if (name == QLatin1String("feature")) {
    return LayerTreeModel::KmlKind::Feature;
  }
  return LayerTreeModel::KmlKind::None;
}

} // namespace

LayerTreeModel::LayerTreeModel(QObject* parent)
    : QAbstractItemModel(parent), m_root(std::make_unique<Node>())
{
  m_root->kind = Node::Kind::Collection;
}

LayerTreeModel::~LayerTreeModel() = default;

LayerTreeModel::Node* LayerTreeModel::nodeAt(const QModelIndex& index) const
{
  if (!index.isValid()) {
    return m_root.get();
  }
  return static_cast<Node*>(index.internalPointer());
}

QModelIndex LayerTreeModel::indexOf(const Node* node) const
{
  if (node == nullptr || node == m_root.get()) {
    return QModelIndex();
  }
  // Qt's internal pointer is non-const; every node is owned by this model.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
  Node* const mutableNode = const_cast<Node*>(node);
  return createIndex(node->row(), 0, mutableNode);
}

QModelIndex LayerTreeModel::index(int32_t row, int32_t column,
                                  const QModelIndex& parent) const
{
  const Node* parentNode = nodeAt(parent);
  if (column != 0 || row < 0 ||
      row >= static_cast<int32_t>(parentNode->children.size())) {
    return QModelIndex();
  }
  return createIndex(row, 0,
                     parentNode->children[static_cast<std::size_t>(row)].get());
}

QModelIndex LayerTreeModel::parent(const QModelIndex& child) const
{
  if (!child.isValid()) {
    return QModelIndex();
  }
  return indexOf(nodeAt(child)->parent);
}

int32_t LayerTreeModel::rowCount(const QModelIndex& parent) const
{
  if (parent.column() > 0) {
    return 0;
  }
  return static_cast<int32_t>(nodeAt(parent)->children.size());
}

int32_t LayerTreeModel::columnCount(const QModelIndex& /*parent*/) const
{
  return 1;
}

QVariant LayerTreeModel::data(const QModelIndex& index, int32_t role) const
{
  if (!index.isValid()) {
    return QVariant();
  }
  const Node* node = nodeAt(index);
  const bool collection = node->kind == Node::Kind::Collection;
  switch (role) {
  case Qt::DisplayRole:
  case Qt::EditRole:
    return node->name;
  case Qt::CheckStateRole:
    return node->checkState();
  case OpacityRole:
    return node->opacity;
  case IsCollectionRole:
    return collection;
  case CompositeAsGroupRole:
    return node->compositeAsGroup;
  case NodeIdRole:
    return node->id;
  case EffectiveOpacityRole:
    return node->effectiveOpacity();
  case EffectivelyVisibleRole:
    return node->effectivelyVisible();
  case LayerTypeRole:
    return collection ? -1 : static_cast<int32_t>(node->definition.type);
  case IsProjectRootRole:
    return node->projectRoot;
  case KmlKindRole:
    return static_cast<int32_t>(node->kml);
  case DirRole:
    return node->dir;
  case StatusRole:
  case StatusMessageRole:
  case Qt::DecorationRole:
  case Qt::ToolTipRole: {
    const std::map<QString, ProviderStatus>::const_iterator status =
        m_status.find(node->id);
    if (status == m_status.end()) {
      if (role == StatusRole) {
        return static_cast<int32_t>(ProviderStatus::State::Ok);
      }
      if (role == StatusMessageRole) {
        return QString();
      }
      return QVariant();
    }
    if (role == StatusRole) {
      return static_cast<int32_t>(status->second.state);
    }
    if (role == Qt::DecorationRole) {
      switch (status->second.state) {
      case ProviderStatus::State::Error:
        return m_errorIcon;
      case ProviderStatus::State::Busy:
        return m_busyIcon;
      case ProviderStatus::State::Offline:
      case ProviderStatus::State::Ok:
        break;
      }
      return m_offlineIcon;
    }
    return status->second.message;
  }
  default:
    return QVariant();
  }
}

void LayerTreeModel::setLayerStatus(const QString& nodeId,
                                    const ProviderStatus& status)
{
  const QModelIndex index = indexOfId(nodeId);
  if (!index.isValid()) {
    return;
  }
  const std::map<QString, ProviderStatus>::iterator known =
      m_status.find(nodeId);
  if (status.state == ProviderStatus::State::Ok) {
    if (known == m_status.end()) {
      return;
    }
    m_status.erase(known);
  } else if (known != m_status.end() && known->second == status) {
    return;
  } else {
    m_status[nodeId] = status;
  }
  emit dataChanged(
      index, index,
      {Qt::DecorationRole, Qt::ToolTipRole, StatusRole, StatusMessageRole});
}

void LayerTreeModel::setStatusIcons(const QIcon& offline, const QIcon& error,
                                    const QIcon& busy)
{
  m_offlineIcon = offline;
  m_errorIcon = error;
  m_busyIcon = busy;
}

bool LayerTreeModel::setLayerDefinition(const QModelIndex& index,
                                        const LayerDefinition& definition)
{
  if (!index.isValid() || nodeAt(index)->kind == Node::Kind::Collection) {
    return false;
  }
  nodeAt(index)->definition = definition;
  emitSubtreeChanged(index);
  return true;
}

bool LayerTreeModel::setData(const QModelIndex& index, const QVariant& value,
                             int32_t role)
{
  if (!index.isValid()) {
    return false;
  }
  Node* node = nodeAt(index);
  switch (role) {
  case Qt::EditRole: {
    const QString oldName = node->name;
    if (value.toString() == oldName) {
      return true;
    }
    if (node->projectRoot && value.toString().trimmed().isEmpty()) {
      return false; // a project always has a name
    }
    node->name = value.toString();
    emit dataChanged(index, index, {Qt::DisplayRole, Qt::EditRole});
    if (!node->projectRoot) {
      emit renamed(index, oldName);
    }
    return true;
  }
  case DirRole:
    node->dir = value.toString();
    emit dataChanged(index, index, {DirRole});
    return true;
  case Qt::CheckStateRole: {
    // A collection: everything below it, on or off (a mixture clicked
    // turns it all on).
    const Qt::CheckState before = node->checkState();
    const bool on = value.toInt() != Qt::Unchecked;
    if (node->kind == Node::Kind::Collection) {
      node->setAll(on);
    } else {
      node->visible = on;
    }
    childStateChanged(node, before);
    emitSubtreeChanged(index);
    return true;
  }
  case OpacityRole:
    node->opacity = std::clamp(value.toDouble(), 0.0, 1.0);
    emitSubtreeChanged(index);
    return true;
  case CompositeAsGroupRole:
    if (node->kind != Node::Kind::Collection) {
      return false;
    }
    node->compositeAsGroup = value.toBool();
    emitSubtreeChanged(index);
    return true;
  default:
    return false;
  }
}

void LayerTreeModel::emitDataChangedBelow(const QModelIndex& index)
{
  // Effective values of every descendant change too.
  emit dataChanged(index, index);
  const int32_t rows = rowCount(index);
  for (int32_t row = 0; row < rows; ++row) {
    emitDataChangedBelow(this->index(row, 0, index));
  }
}

LayerTreeModel::StackChangeBatch::StackChangeBatch(LayerTreeModel& model)
    : m_model(model)
{
  ++m_model.m_batches;
}

LayerTreeModel::StackChangeBatch::~StackChangeBatch()
{
  if (--m_model.m_batches == 0 && m_model.m_stackChangeHeld) {
    m_model.m_stackChangeHeld = false;
    emit m_model.layerStackChanged();
  }
}

void LayerTreeModel::stackChanged()
{
  if (m_batches > 0) {
    m_stackChangeHeld = true;
    return;
  }
  emit layerStackChanged();
}

void LayerTreeModel::childStateChanged(const Node* child, Qt::CheckState before)
{
  Node* parent = child->parent;
  if (parent == nullptr) {
    return;
  }
  const Qt::CheckState parentBefore = parent->checkState();
  parent->countChild(before, -1);
  parent->countChild(child->checkState(), 1);
  collectionChanged(parent, parentBefore);
}

void LayerTreeModel::collectionChanged(Node* collection, Qt::CheckState before)
{
  // Up the tree while the shown state changes: each collection's box
  // follows its children.
  if (collection == m_root.get()) {
    return;
  }
  const Qt::CheckState after = collection->checkState();
  if (!collection->children.empty()) {
    collection->visible = after != Qt::Unchecked;
  }
  if (after == before) {
    return;
  }
  const QModelIndex index = indexOf(collection);
  emit dataChanged(index, index, {Qt::CheckStateRole, EffectivelyVisibleRole});
  childStateChanged(collection, before);
}

void LayerTreeModel::emitSubtreeChanged(const QModelIndex& index)
{
  emitDataChangedBelow(index);
  stackChanged();
}

Qt::ItemFlags LayerTreeModel::flags(const QModelIndex& index) const
{
  if (!index.isValid()) {
    // Nothing beside the project entry.
    return m_projectRoot != nullptr ? Qt::NoItemFlags : Qt::ItemIsDropEnabled;
  }
  const Node* node = nodeAt(index);
  Qt::ItemFlags flags = Qt::ItemIsSelectable | Qt::ItemIsEnabled |
                        Qt::ItemIsUserCheckable | Qt::ItemIsEditable;
  if (!node->projectRoot) {
    flags |= Qt::ItemIsDragEnabled;
  }
  if (node->kind == Node::Kind::Collection) {
    flags |= Qt::ItemIsDropEnabled;
  }
  return flags;
}

bool LayerTreeModel::canMoveInto(const QStringList& ids,
                                 const QModelIndex& parent) const
{
  const Node* destination = nodeAt(parent);
  if (destination->kind != Node::Kind::Collection ||
      (destination == m_root.get() && m_projectRoot != nullptr)) {
    return false;
  }
  const Node* destinationDocument = destination->kmlDocument();
  return std::all_of(ids.begin(), ids.end(), [&](const QString& id) {
    const QModelIndex source = indexOfId(id);
    if (!source.isValid()) {
      return true;
    }
    const Node* node = nodeAt(source);
    if (node->projectRoot || node->isAncestorOf(destination)) {
      return false;
    }
    // Inside a document: into KML (another document's is a transfer).
    // Anything else: never into KML.
    return node->kml == KmlKind::Feature ? destinationDocument != nullptr
                                         : destinationDocument == nullptr;
  });
}

bool LayerTreeModel::isTransfer(const QStringList& ids,
                                const QModelIndex& parent) const
{
  const Node* destinationDocument = nodeAt(parent)->kmlDocument();
  return destinationDocument != nullptr &&
         std::any_of(ids.begin(), ids.end(), [&](const QString& id) {
           const QModelIndex source = indexOfId(id);
           return source.isValid() && nodeAt(source)->kml == KmlKind::Feature &&
                  nodeAt(source)->kmlDocument() != destinationDocument;
         });
}

bool LayerTreeModel::canDropMimeData(const QMimeData* data,
                                     Qt::DropAction action, int32_t /*row*/,
                                     int32_t /*column*/,
                                     const QModelIndex& parent) const
{
  if ((action != Qt::MoveAction && action != Qt::CopyAction) ||
      data == nullptr || !data->hasFormat(QLatin1String(mimeType))) {
    return false;
  }
  const QStringList ids = QString::fromUtf8(data->data(QLatin1String(mimeType)))
                              .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  // Copying is only of KML features into another document.
  return canMoveInto(ids, parent) &&
         (action == Qt::MoveAction || isTransfer(ids, parent));
}

Qt::DropActions LayerTreeModel::supportedDropActions() const
{
  return Qt::MoveAction | Qt::CopyAction;
}

Qt::DropActions LayerTreeModel::supportedDragActions() const
{
  return Qt::MoveAction | Qt::CopyAction;
}

QStringList LayerTreeModel::mimeTypes() const
{
  return {QLatin1String(mimeType)};
}

QMimeData* LayerTreeModel::mimeData(const QModelIndexList& indexes) const
{
  QStringList ids;
  for (const QModelIndex& index : indexes) {
    if (index.isValid()) {
      ids << nodeAt(index)->id;
    }
  }
  QMimeData* data = new QMimeData;
  data->setData(QLatin1String(mimeType), ids.join(QLatin1Char('\n')).toUtf8());
  return data;
}

bool LayerTreeModel::dropMimeData(const QMimeData* data, Qt::DropAction action,
                                  int32_t row, int32_t /*column*/,
                                  const QModelIndex& parent)
{
  if (!canDropMimeData(data, action, row, 0, parent)) {
    return false;
  }
  const QStringList ids = QString::fromUtf8(data->data(QLatin1String(mimeType)))
                              .split(QLatin1Char('\n'), Qt::SkipEmptyParts);
  // Features of another document: the documents change, then their
  // entries (the window does it).
  if (isTransfer(ids, parent)) {
    emit kmlTransferRequested(ids, parent, row < 0 ? 0 : row,
                              action == Qt::CopyAction);
    return false;
  }
  // Dropped on a collection itself (row −1): to its top.
  int32_t target = row < 0 ? 0 : row;
  for (const QString& id : ids) {
    const QModelIndex source = indexOfId(id);
    if (!source.isValid()) {
      continue;
    }
    // The drop row counts the dragged entry if it sits above it in the
    // same collection.
    int32_t finalRow = target;
    if (source.parent() == parent && source.row() < target) {
      --finalRow;
    }
    if (moveNode(source, parent, finalRow)) {
      target = finalRow + 1;
    }
  }
  return false;
}

QModelIndex LayerTreeModel::insertNode(std::unique_ptr<Node> node,
                                       const QModelIndex& parent, int32_t row)
{
  // The top of the tree is the project entry's.
  Node* parentNode = nodeAt(parent);
  if (parentNode == m_root.get()) {
    parentNode = top();
  }
  const QModelIndex into = indexOf(parentNode);
  if (parentNode->kind != Node::Kind::Collection) {
    return QModelIndex();
  }
  if (parentNode->kml != KmlKind::None) {
    node->kml = KmlKind::Feature;
    node->markKmlBelow();
  }
  const int32_t position =
      std::clamp(row, 0, static_cast<int32_t>(parentNode->children.size()));
  // Into a collection that is all off: off too (so what it hid stays
  // hidden, a NetworkLink's document loaded into it included).
  const Qt::CheckState parentBefore = parentNode->checkState();
  if (parentNode != m_root.get() && parentNode != m_projectRoot &&
      parentBefore == Qt::Unchecked) {
    node->setAll(false);
  } else {
    node->recount();
  }
  beginInsertRows(into, position, position);
  node->parent = parentNode;
  Node* raw = node.get();
  node->rowHint = static_cast<std::size_t>(position);
  parentNode->countChild(raw->checkState(), 1);
  parentNode->children.insert(parentNode->children.begin() + position,
                              std::move(node));
  endInsertRows();
  collectionChanged(parentNode, parentBefore);
  stackChanged();
  return indexOf(raw);
}

QModelIndex LayerTreeModel::addLayer(const LayerDefinition& definition,
                                     const QModelIndex& parent, int32_t row)
{
  std::unique_ptr<Node> node = std::make_unique<Node>();
  node->kind = Node::Kind::Layer;
  node->name = definition.name;
  node->definition = definition;
  return insertNode(std::move(node), parent, row);
}

QModelIndex LayerTreeModel::addCollection(const QString& name,
                                          const QModelIndex& parent,
                                          int32_t row)
{
  std::unique_ptr<Node> node = std::make_unique<Node>();
  node->kind = Node::Kind::Collection;
  node->name = name;
  return insertNode(std::move(node), parent, row);
}

bool LayerTreeModel::removeNode(const QModelIndex& index)
{
  if (!index.isValid() || nodeAt(index)->projectRoot) {
    return false;
  }
  Node* node = nodeAt(index);
  Node* parentNode = node->parent;
  const int32_t row = node->row();
  const Qt::CheckState parentBefore = parentNode->checkState();
  parentNode->countChild(node->checkState(), -1);
  beginRemoveRows(index.parent(), row, row);
  parentNode->children.erase(parentNode->children.begin() + row);
  endRemoveRows();
  collectionChanged(parentNode, parentBefore);
  stackChanged();
  return true;
}

bool LayerTreeModel::moveNode(const QModelIndex& index,
                              const QModelIndex& newParent, int32_t row)
{
  if (!index.isValid() || nodeAt(index)->projectRoot) {
    return false;
  }
  Node* node = nodeAt(index);
  Node* destination = nodeAt(newParent);
  if (destination == m_root.get()) {
    destination = top();
  }
  const QModelIndex into = indexOf(destination);
  if (destination->kind != Node::Kind::Collection ||
      node->isAncestorOf(destination)) {
    return false;
  }
  Node* source = node->parent;
  const int32_t sourceRow = node->row();
  const int32_t destinationSize =
      static_cast<int32_t>(destination->children.size());
  const int32_t finalRow = std::clamp(
      row, 0, source == destination ? destinationSize - 1 : destinationSize);
  if (source == destination && finalRow == sourceRow) {
    return true;
  }
  // Qt counts the destination row before the move.
  const int32_t destinationChild =
      source == destination && finalRow > sourceRow ? finalRow + 1 : finalRow;
  if (!beginMoveRows(index.parent(), sourceRow, sourceRow, into,
                     destinationChild)) {
    return false;
  }
  // It keeps its own state; both collections' boxes follow.
  const Qt::CheckState state = node->checkState();
  const Qt::CheckState sourceBefore = source->checkState();
  const Qt::CheckState destinationBefore = destination->checkState();
  std::unique_ptr<Node> moving =
      std::move(source->children[static_cast<std::size_t>(sourceRow)]);
  source->children.erase(source->children.begin() + sourceRow);
  source->countChild(state, -1);
  moving->parent = destination;
  moving->rowHint = static_cast<std::size_t>(finalRow);
  destination->children.insert(destination->children.begin() + finalRow,
                               std::move(moving));
  destination->countChild(state, 1);
  endMoveRows();
  if (source != destination) {
    collectionChanged(source, sourceBefore);
    collectionChanged(destination, destinationBefore);
  }
  emitSubtreeChanged(indexOf(node));
  return true;
}

void LayerTreeModel::clear()
{
  beginResetModel();
  top()->children.clear();
  m_root->recount();
  endResetModel();
  stackChanged();
}

LayerTreeModel::Node* LayerTreeModel::top() const
{
  return m_projectRoot != nullptr ? m_projectRoot : m_root.get();
}

void LayerTreeModel::setProjectRoot(const QString& name)
{
  if (m_projectRoot != nullptr) {
    m_projectRoot->name = name;
    const QModelIndex index = indexOf(m_projectRoot);
    emit dataChanged(index, index, {Qt::DisplayRole, Qt::EditRole});
    return;
  }
  beginResetModel();
  std::unique_ptr<Node> project = std::make_unique<Node>();
  project->kind = Node::Kind::Collection;
  project->id = projectRootId();
  project->name = name;
  project->projectRoot = true;
  project->children = std::move(m_root->children);
  m_root->children.clear();
  for (const std::unique_ptr<Node>& child : project->children) {
    child->parent = project.get();
  }
  project->parent = m_root.get();
  m_root->children.push_back(std::move(project));
  m_projectRoot = m_root->children.back().get();
  m_root->recount();
  endResetModel();
}

QModelIndex LayerTreeModel::projectRoot() const
{
  return indexOf(m_projectRoot);
}

QJsonObject LayerTreeModel::projectRootState() const
{
  QJsonObject state;
  if (m_projectRoot == nullptr) {
    return state;
  }
  // Only what isn't the default.
  if (m_projectRoot->checkState() == Qt::Unchecked) {
    state.insert(QStringLiteral("visible"), false);
  }
  if (m_projectRoot->opacity != 1.0) {
    state.insert(QStringLiteral("opacity"), m_projectRoot->opacity);
  }
  if (m_projectRoot->compositeAsGroup) {
    state.insert(QStringLiteral("compositeAsGroup"), true);
  }
  return state;
}

void LayerTreeModel::setProjectRootState(const QJsonObject& state)
{
  if (m_projectRoot == nullptr) {
    return;
  }
  m_projectRoot->opacity = std::clamp(
      state.value(QStringLiteral("opacity")).toDouble(1.0), 0.0, 1.0);
  m_projectRoot->compositeAsGroup =
      state.value(QStringLiteral("compositeAsGroup")).toBool(false);
  if (!state.value(QStringLiteral("visible")).toBool(true)) {
    m_projectRoot->setAll(false);
  }
  m_root->recount();
  emitSubtreeChanged(indexOf(m_projectRoot));
}

void LayerTreeModel::setKmlDocument(const QModelIndex& index)
{
  if (!index.isValid()) {
    return;
  }
  Node* node = nodeAt(index);
  node->kml = KmlKind::Document;
  node->markKmlBelow();
  emitDataChangedBelow(index);
}

LayerTreeModel::KmlKind LayerTreeModel::kmlKind(const QModelIndex& index) const
{
  return index.isValid() ? nodeAt(index)->kml : KmlKind::None;
}

QModelIndex LayerTreeModel::kmlDocument(const QModelIndex& index) const
{
  return index.isValid() ? indexOf(nodeAt(index)->kmlDocument())
                         : QModelIndex();
}

void LayerTreeModel::insertionPoint(const QModelIndex& current,
                                    QModelIndex* parent, int32_t* row) const
{
  // KML: just above its document's entry.
  const QModelIndex document = kmlDocument(current);
  const QModelIndex at = document.isValid() ? document : current;
  if (!at.isValid()) {
    *parent = projectRoot();
    *row = 0;
  } else if (!document.isValid() &&
             nodeAt(at)->kind == Node::Kind::Collection) {
    *parent = at;
    *row = 0;
  } else {
    *parent = at.parent();
    *row = at.row();
  }
}

QModelIndex LayerTreeModel::indexOfId(const QString& id) const
{
  std::vector<const Node*> pending = {m_root.get()};
  while (!pending.empty()) {
    const Node* node = pending.back();
    pending.pop_back();
    if (node != m_root.get() && node->id == id) {
      return indexOf(node);
    }
    for (const std::unique_ptr<Node>& child : node->children) {
      pending.push_back(child.get());
    }
  }
  return QModelIndex();
}

namespace
{

/** What a node inherits from its ancestors. */
struct Inherited {
  double alpha = 1.0;  ///< Product of the ancestors' opacities.
  int32_t group = -1;  ///< Enclosing composite group, or -1.
  bool visible = true; ///< All ancestors checked.
};

/** Walks the tree bottom to top, collecting what is drawn. */
class StackBuilder
{
public:
  LayerStack stack;

  void visitChildren(const LayerTreeModel& model, const QModelIndex& parent,
                     Inherited inherited)
  {
    // Row 0 is the top: walk from the last row up.
    for (int32_t row = model.rowCount(parent) - 1; row >= 0; --row) {
      visit(model, model.index(row, 0, parent), inherited);
    }
  }

private:
  void visit(const LayerTreeModel& model, const QModelIndex& index,
             Inherited inherited)
  {
    // A layer is drawn when ticked; a collection when anything in it is.
    const bool collection =
        model.data(index, LayerTreeModel::IsCollectionRole).toBool();
    const int32_t state = model.data(index, Qt::CheckStateRole).toInt();
    if (!inherited.visible ||
        (collection ? state == Qt::Unchecked : state != Qt::Checked)) {
      // Hidden, but its elevation layers still count (see
      // LayerStack::elevation).
      if (model.data(index, LayerTreeModel::IsCollectionRole).toBool()) {
        visitChildren(model, index, Inherited{0.0, -1, false});
      } else if (model.layerDefinition(index).type == LayerType::Elevation) {
        stack.elevation.push_back(ElevationStackEntry{
            model.data(index, LayerTreeModel::NodeIdRole).toString(),
            model.layerDefinition(index), false});
      }
      return;
    }
    const int32_t group = inherited.group;
    const double alpha =
        inherited.alpha *
        model.data(index, LayerTreeModel::OpacityRole).toDouble();
    if (model.data(index, LayerTreeModel::IsCollectionRole).toBool()) {
      if (group < 0 &&
          model.data(index, LayerTreeModel::CompositeAsGroupRole).toBool()) {
        // Children blend among themselves at full strength; the group
        // fades as a whole. Nested groups inside multiply.
        stack.groups.push_back(StackGroup{
            model.data(index, LayerTreeModel::NodeIdRole).toString(), alpha});
        visitChildren(model, index,
                      Inherited{1.0,
                                static_cast<int32_t>(stack.groups.size()) - 1,
                                true});
      } else {
        visitChildren(model, index, Inherited{alpha, group, true});
      }
      return;
    }
    const LayerDefinition definition = model.layerDefinition(index);
    const QString id = model.data(index, LayerTreeModel::NodeIdRole).toString();
    if (definition.type == LayerType::Imagery) {
      stack.imagery.push_back(ImageryStackEntry{id, definition, alpha, group});
    } else if (definition.type == LayerType::Vector) {
      // Vectors go above all imagery; a group's opacity still applies.
      const double vectorAlpha =
          group >= 0
              ? alpha * stack.groups[static_cast<std::size_t>(group)].alpha
              : alpha;
      stack.vectors.push_back(VectorStackEntry{id, definition, vectorAlpha});
    } else if (definition.type == LayerType::Elevation) {
      stack.elevation.push_back(ElevationStackEntry{id, definition, true});
    }
  }
};

} // namespace

LayerDefinition LayerTreeModel::layerDefinition(const QModelIndex& index) const
{
  return index.isValid() ? nodeAt(index)->definition : LayerDefinition();
}

LayerStack LayerTreeModel::layerStack() const
{
  StackBuilder builder;
  builder.visitChildren(*this, QModelIndex(), Inherited());
  // Drop groups that ended up empty, renumbering the rest.
  std::vector<int32_t> used(builder.stack.groups.size(), 0);
  for (const ImageryStackEntry& entry : builder.stack.imagery) {
    if (entry.group >= 0) {
      used[static_cast<std::size_t>(entry.group)] = 1;
    }
  }
  std::vector<int32_t> renumber(used.size(), -1);
  std::vector<StackGroup> groups;
  for (std::size_t i = 0; i < used.size(); ++i) {
    if (used[i] != 0) {
      renumber[i] = static_cast<int32_t>(groups.size());
      groups.push_back(builder.stack.groups[i]);
    }
  }
  for (ImageryStackEntry& entry : builder.stack.imagery) {
    if (entry.group >= 0) {
      entry.group = renumber[static_cast<std::size_t>(entry.group)];
    }
  }
  builder.stack.groups = std::move(groups);
  return builder.stack;
}

// --- JSON
// -----------------------------------------------------------------------

namespace
{

QJsonArray nodesToJson(const LayerTreeModel& model, const QModelIndex& parent)
{
  QJsonArray array;
  for (int32_t row = 0; row < model.rowCount(parent); ++row) {
    const QModelIndex index = model.index(row, 0, parent);
    const bool collection =
        model.data(index, LayerTreeModel::IsCollectionRole).toBool();
    QJsonObject json;
    json.insert(QStringLiteral("kind"), nodeKindName(collection));
    json.insert(QStringLiteral("id"),
                model.data(index, LayerTreeModel::NodeIdRole).toString());
    json.insert(QStringLiteral("name"), model.data(index).toString());
    // A collection with anything on is saved on (only all off is off).
    json.insert(QStringLiteral("visible"),
                model.data(index, Qt::CheckStateRole).toInt() != Qt::Unchecked);
    json.insert(QStringLiteral("opacity"),
                model.data(index, LayerTreeModel::OpacityRole).toDouble());
    const QString kml = kmlKindName(model.kmlKind(index));
    if (!kml.isEmpty()) {
      json.insert(QStringLiteral("kml"), kml);
    }
    const QString dir = model.data(index, LayerTreeModel::DirRole).toString();
    if (!dir.isEmpty()) {
      json.insert(QStringLiteral("dir"), dir);
    }
    if (collection) {
      json.insert(
          QStringLiteral("compositeAsGroup"),
          model.data(index, LayerTreeModel::CompositeAsGroupRole).toBool());
      json.insert(QStringLiteral("children"), nodesToJson(model, index));
    } else {
      json.insert(QStringLiteral("definition"),
                  model.layerDefinition(index).toJson());
    }
    array.append(json);
  }
  return array;
}

} // namespace

QJsonArray LayerTreeModel::toJson() const
{
  return nodesToJson(*this, indexOf(top()));
}

namespace
{

/** Builds nodes from JSON into @p parent; false and @p error on failure. */
template <typename NodeType>
bool nodesFromJson(const QJsonArray& array, NodeType& parent, QString* error)
{
  // An index loop, as in builtinLayerDefinitions(): no range-for spelling
  // suits QJsonArray on both Qt 5 and Qt 6.
  // NOLINTNEXTLINE(modernize-loop-convert)
  for (int32_t i = 0; i < array.size(); ++i) {
    const QJsonObject json = array.at(i).toObject();
    std::unique_ptr<NodeType> node = std::make_unique<NodeType>();
    const QString kind = json.value(QStringLiteral("kind")).toString();
    if (kind == QLatin1String("collection")) {
      node->kind = NodeType::Kind::Collection;
    } else if (kind == QLatin1String("layer")) {
      node->kind = NodeType::Kind::Layer;
    } else {
      if (error) {
        *error = QCoreApplication::translate("ts::LayerTreeModel",
                                             "Unknown layer tree entry \"%1\".")
                     .arg(kind);
      }
      return false;
    }
    const QString id = json.value(QStringLiteral("id")).toString();
    if (!id.isEmpty()) {
      node->id = id;
    }
    node->name = json.value(QStringLiteral("name")).toString();
    node->visible = json.value(QStringLiteral("visible")).toBool(true);
    node->opacity = std::clamp(
        json.value(QStringLiteral("opacity")).toDouble(1.0), 0.0, 1.0);
    node->compositeAsGroup =
        json.value(QStringLiteral("compositeAsGroup")).toBool(false);
    node->kml = kmlKindNamed(json.value(QStringLiteral("kml")).toString());
    node->dir = json.value(QStringLiteral("dir")).toString();
    if (node->kind == NodeType::Kind::Layer) {
      std::optional<LayerDefinition> definition = LayerDefinition::fromJson(
          json.value(QStringLiteral("definition")).toObject(), error);
      if (!definition) {
        return false;
      }
      node->definition = std::move(*definition);
    } else if (!nodesFromJson(json.value(QStringLiteral("children")).toArray(),
                              *node, error)) {
      return false;
    } else if (!node->visible) {
      // Saved off: everything in it is off (as projects from before a
      // collection's box followed its children drew it).
      node->setAll(false);
    }
    node->parent = &parent;
    node->rowHint = parent.children.size();
    parent.children.push_back(std::move(node));
  }
  return true;
}

} // namespace

bool LayerTreeModel::fromJson(const QJsonArray& json, QString* errorString)
{
  std::unique_ptr<Node> root = std::make_unique<Node>();
  root->kind = Node::Kind::Collection;
  if (!nodesFromJson(json, *root, errorString)) {
    return false;
  }
  beginResetModel();
  if (m_projectRoot != nullptr) {
    // Below the project entry, which stays.
    m_projectRoot->children = std::move(root->children);
    for (const std::unique_ptr<Node>& child : m_projectRoot->children) {
      child->parent = m_projectRoot;
    }
  } else {
    m_root = std::move(root);
  }
  m_root->recount();
  endResetModel();
  stackChanged();
  return true;
}

} // namespace ts
