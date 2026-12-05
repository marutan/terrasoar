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

#include "ts/project/projectfoldersync.h"

#include <algorithm>
#include <cstdint>

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonObject>
#include <QStringList>
#include <QTimer>

#include "ts/layers/layertreemodel.h"
#include "ts/project/projectstore.h"

namespace ts
{

namespace
{

/** The folder @p relative is in (`data/a/b` → `data/a`). */
QString parentOf(const QString& relative)
{
  return relative.section(QLatin1Char('/'), 0, -2);
}

/** The name in a path (`data/a/b.tif` → `b.tif`). */
QString nameOf(const QString& relative)
{
  return relative.section(QLatin1Char('/'), -1);
}

/** True if @p path is data the project owns (in `data`). */
bool isOwnData(const QString& path)
{
  return path.startsWith(QLatin1String(ProjectStore::dataFolder) +
                         QLatin1Char('/'));
}

/**
 * The layer file of @p index in the project's data, relative to the
 * project folder (the tree may give it either way); empty if none.
 */
QString ownFile(const LayerTreeModel& model, const QModelIndex& index,
                const ProjectStore* store)
{
  if (store == nullptr ||
      model.data(index, LayerTreeModel::IsCollectionRole).toBool()) {
    return QString();
  }
  const QString path = model.layerDefinition(index)
                           .source.value(QStringLiteral("path"))
                           .toString();
  const QString relative =
      QDir::isAbsolutePath(path) ? store->relativePath(path) : path;
  return isOwnData(relative) ? relative : QString();
}

/**
 * The name a file that goes with @p oldMain gets when it is renamed to
 * @p newMain: `ortho.tif.aux.xml` → `ortho (2).tif.aux.xml`,
 * `ortho.tfw` → `ortho (2).tfw`.
 */
QString sidecarName(const QString& sidecar, const QString& oldMain,
                    const QString& newMain)
{
  if (sidecar.startsWith(oldMain)) {
    return newMain + sidecar.mid(oldMain.size());
  }
  const QString oldBase = QFileInfo(oldMain).completeBaseName();
  if (sidecar.startsWith(oldBase + QLatin1Char('.'))) {
    return QFileInfo(newMain).completeBaseName() + sidecar.mid(oldBase.size());
  }
  return sidecar;
}

} // namespace

ProjectFolderSync::ProjectFolderSync(LayerTreeModel* model, QObject* parent)
    : QObject(parent), m_model(model)
{
  connect(m_model, &LayerTreeModel::renamed, this, &ProjectFolderSync::renamed);
  connect(m_model, &QAbstractItemModel::rowsMoved, this,
          &ProjectFolderSync::rowsMoved);
  connect(m_model, &QAbstractItemModel::rowsAboutToBeRemoved, this,
          &ProjectFolderSync::rowsAboutToBeRemoved);
  connect(m_model, &QAbstractItemModel::rowsRemoved, this,
          &ProjectFolderSync::rowsRemoved);
}

void ProjectFolderSync::rowsAboutToBeRemoved(const QModelIndex& parent,
                                             int32_t first, int32_t last)
{
  if (!m_followRemovals || m_undoing || m_store == nullptr ||
      !m_store->isOpen()) {
    return;
  }
  for (int32_t row = first; row <= last; ++row) {
    collectData(m_model->index(row, 0, parent));
  }
}

void ProjectFolderSync::collectData(const QModelIndex& index)
{
  if (m_model->kmlKind(index) == LayerTreeModel::KmlKind::Feature) {
    return;
  }
  const QString dir = m_model->data(index, LayerTreeModel::DirRole).toString();
  if (!dir.isEmpty()) {
    m_toTrash.append(dir);
  }
  const QString file = ownFile(*m_model, index, m_store);
  if (!file.isEmpty()) {
    m_toTrash.append(file);
    for (const QString& other :
         ProjectStore::datasetFiles(m_store->absolutePath(file))) {
      const QString relative = m_store->relativePath(other);
      if (!relative.isEmpty() && relative != file) {
        m_toTrash.append(relative);
      }
    }
  }
  for (int32_t row = 0; row < m_model->rowCount(index); ++row) {
    collectData(m_model->index(row, 0, index));
  }
}

void ProjectFolderSync::rowsRemoved()
{
  if (m_toTrash.isEmpty()) {
    return;
  }
  QStringList paths = m_toTrash;
  m_toTrash.clear();
  // A folder's own first; what is inside it goes with it.
  paths.sort();
  QStringList trashed;
  for (const QString& path : paths) {
    const bool inside =
        std::any_of(trashed.begin(), trashed.end(), [&path](const QString& t) {
          return path == t || path.startsWith(t + QLatin1Char('/'));
        });
    if (inside || !QFileInfo::exists(m_store->absolutePath(path))) {
      continue;
    }
    QString error;
    if (m_store->trash(path, &error)) {
      trashed.append(path);
    } else {
      qWarning("Project: %s", qUtf8Printable(error));
    }
  }
}

ProjectFolderSync::~ProjectFolderSync() = default;

std::optional<QString> ProjectFolderSync::folderDir(const QModelIndex& folder,
                                                    QString* errorString)
{
  if (m_store == nullptr || !m_store->isOpen()) {
    if (errorString != nullptr) {
      *errorString = QCoreApplication::translate("ts::ProjectFolderSync",
                                                 "No project is open.");
    }
    return std::nullopt;
  }
  if (!folder.isValid() ||
      m_model->data(folder, LayerTreeModel::IsProjectRootRole).toBool()) {
    return QString(QLatin1String(ProjectStore::dataFolder));
  }
  QString dir = m_model->data(folder, LayerTreeModel::DirRole).toString();
  if (!dir.isEmpty()) {
    return dir;
  }
  const QPersistentModelIndex kept(folder);
  const std::optional<QString> parentDir =
      folderDir(folder.parent(), errorString);
  if (!parentDir) {
    return std::nullopt;
  }
  const std::optional<QString> made = m_store->makeFolder(
      *parentDir, m_model->data(kept).toString(), errorString);
  if (made) {
    m_model->setData(kept, *made, LayerTreeModel::DirRole);
  }
  return made;
}

void ProjectFolderSync::renamed(const QModelIndex& index,
                                const QString& oldName)
{
  // A folder's name only: a KML document's name is the document's, a
  // layer's file keeps its name.
  if (m_undoing || m_store == nullptr || !m_store->isOpen() ||
      m_model->kmlKind(index) != LayerTreeModel::KmlKind::None ||
      !m_model->data(index, LayerTreeModel::IsCollectionRole).toBool()) {
    return;
  }
  const QString dir = m_model->data(index, LayerTreeModel::DirRole).toString();
  if (dir.isEmpty()) {
    return;
  }
  QString error;
  emit aboutToMove();
  const std::optional<QString> to = m_store->move(
      dir, parentOf(dir), m_model->data(index).toString(), &error);
  if (!to) {
    const QString id =
        m_model->data(index, LayerTreeModel::NodeIdRole).toString();
    QTimer::singleShot(0, this, [this, id, oldName]() {
      m_undoing = true;
      m_model->setData(m_model->indexOfId(id), oldName);
      m_undoing = false;
    });
    emit failed(error);
    return;
  }
  if (*to != dir) {
    rewrite(index, dir, *to);
    emit pathsMoved(dir, *to);
    emit moved();
  }
}

void ProjectFolderSync::rowsMoved(const QModelIndex& sourceParent,
                                  int32_t start, int32_t end,
                                  const QModelIndex& destination, int32_t row)
{
  if (m_undoing || m_store == nullptr || !m_store->isOpen() ||
      sourceParent.internalPointer() == destination.internalPointer()) {
    return;
  }
  const QString sourceId =
      m_model->data(sourceParent, LayerTreeModel::NodeIdRole).toString();
  bool anyMoved = false;
  for (int32_t i = 0; i <= end - start; ++i) {
    const QModelIndex index = m_model->index(row + i, 0, destination);
    if (m_model->kmlKind(index) == LayerTreeModel::KmlKind::Feature ||
        (m_model->data(index, LayerTreeModel::DirRole).toString().isEmpty() &&
         ownFile(*m_model, index, m_store).isEmpty())) {
      continue;
    }
    QString error;
    emit aboutToMove();
    const std::optional<QString> toParent = folderDir(destination, &error);
    if (toParent && moveData(index, *toParent, &error)) {
      anyMoved = true;
      continue;
    }
    // Back where it was.
    const QString id =
        m_model->data(index, LayerTreeModel::NodeIdRole).toString();
    const int32_t from = start + i;
    QTimer::singleShot(0, this, [this, id, sourceId, from]() {
      m_undoing = true;
      const QModelIndex parent =
          sourceId.isEmpty() ? QModelIndex() : m_model->indexOfId(sourceId);
      m_model->moveNode(m_model->indexOfId(id), parent, from);
      m_undoing = false;
    });
    emit failed(error);
  }
  if (anyMoved) {
    emit moved();
  }
}

bool ProjectFolderSync::moveData(const QModelIndex& index,
                                 const QString& toParent, QString* errorString)
{
  const QString dir = m_model->data(index, LayerTreeModel::DirRole).toString();
  if (dir.isEmpty()) {
    return moveFile(index, ownFile(*m_model, index, m_store), toParent,
                    errorString);
  }
  if (parentOf(dir) == toParent) {
    return true;
  }
  const std::optional<QString> to =
      m_store->move(dir, toParent, QString(), errorString);
  if (!to) {
    return false;
  }
  rewrite(index, dir, *to);
  emit pathsMoved(dir, *to);
  return true;
}

bool ProjectFolderSync::moveFile(const QModelIndex& index, const QString& path,
                                 const QString& toParent, QString* errorString)
{
  if (parentOf(path) == toParent) {
    return true;
  }
  // Found before the move: GDAL lists the files that go with it.
  const QStringList files =
      ProjectStore::datasetFiles(m_store->absolutePath(path));
  const std::optional<QString> to =
      m_store->move(path, toParent, QString(), errorString);
  if (!to) {
    return false;
  }
  for (const QString& file : files) {
    const QString relative = m_store->relativePath(file);
    if (relative.isEmpty() || relative == path) {
      continue;
    }
    // One that can't move stays: the layer still opens without it.
    QString error;
    if (!m_store->move(relative, toParent,
                       sidecarName(nameOf(relative), nameOf(path), nameOf(*to)),
                       &error)) {
      qWarning("Project: %s", qUtf8Printable(error));
    }
  }
  rewrite(index, path, *to);
  emit pathsMoved(path, *to);
  return true;
}

void ProjectFolderSync::rewrite(const QModelIndex& index, const QString& from,
                                const QString& to)
{
  const QString dir = m_model->data(index, LayerTreeModel::DirRole).toString();
  if (dir == from || dir.startsWith(from + QLatin1Char('/'))) {
    m_model->setData(index, QString(to + dir.mid(from.size())),
                     LayerTreeModel::DirRole);
  }
  if (!m_model->data(index, LayerTreeModel::IsCollectionRole).toBool()) {
    // Paths in layer sources, relative or absolute.
    LayerDefinition definition = m_model->layerDefinition(index);
    bool changed = false;
    const QJsonObject source =
        ProjectStore::movedPaths(
            ProjectStore::movedPaths(definition.source, from, to, &changed),
            m_store->absolutePath(from), m_store->absolutePath(to), &changed)
            .toObject();
    if (changed) {
      definition.source = source;
      m_model->setLayerDefinition(index, definition);
    }
  }
  for (int32_t row = 0; row < m_model->rowCount(index); ++row) {
    rewrite(m_model->index(row, 0, index), from, to);
  }
}

} // namespace ts
