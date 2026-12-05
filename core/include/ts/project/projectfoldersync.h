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
 * Keeps a project's data folder in step with the folders of its layer
 * tree.
 */
#ifndef TS_PROJECT_PROJECTFOLDERSYNC_H
#define TS_PROJECT_PROJECTFOLDERSYNC_H

#include <optional>

#include <QModelIndex>
#include <QObject>
#include <QString>

namespace ts
{

class LayerTreeModel;
class ProjectStore;

/**
 * Keeps the open project's `data` folder in step with the folders of the
 * layer tree: the data folder mirrors the tree's folders.
 *
 * - A folder renamed in the tree that has a folder on disk (its
 *   LayerTreeModel::DirRole) has it renamed too.
 * - An entry with data in the project moved to another folder of the tree
 *   has its data moved into that folder's folder on disk, which is made
 *   if the folder has none yet: a folder's own folder, a KML document's
 *   folder, or a layer's file (`path` in its source, under `data`) with
 *   the files that go with it (ProjectStore::datasetFiles()).
 *
 * The paths in the tree follow (pathsMoved() tells of each, for paths
 * kept elsewhere). The project must be saved at once after a move
 * (moved()): until then only the journal records it. A move or rename
 * that fails on disk is undone in the tree (once control returns to the
 * event loop) and failed() says why.
 *
 * - An entry with data in the project removed from the tree has its data
 *   moved to the project's trash (ProjectStore::trash()), unless
 *   setFollowingRemovals(false) says the removal is the program's own
 *   (an entry made again).
 *
 * Nothing is done while no store is set, nor for KML features, nor for
 * moves within one folder.
 *
 * @guithread
 */
class ProjectFolderSync : public QObject
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(ProjectFolderSync)

public:
  /** Follows @p model, which must outlive it. */
  explicit ProjectFolderSync(LayerTreeModel* model, QObject* parent = nullptr);

  /** Destroys it. */
  ~ProjectFolderSync() override;

  /** Sets the open project (null for none); not owned. */
  void setStore(ProjectStore* store) { m_store = store; }

  /**
   * Sets whether entries removed from the tree take their data to the
   * trash (the default); off while the program removes entries it makes
   * again.
   */
  void setFollowingRemovals(bool following) { m_followRemovals = following; }

  /**
   * Returns the folder on disk of the tree's folder @p folder (the project
   * entry's is `data`), made now, with those of the folders it is in, if
   * it has none yet. Returns nothing and sets @p errorString on failure,
   * or if no project is open.
   */
  std::optional<QString> folderDir(const QModelIndex& folder,
                                   QString* errorString);

signals:
  /** Data is about to move on disk: write what must go with it first. */
  void aboutToMove();

  /** Data at @p from (relative to the project folder) is now at @p to. */
  void pathsMoved(const QString& from, const QString& to);

  /** Data moved on disk: save the project now. */
  void moved();

  /** A move or rename failed and was undone; @p message says why. */
  void failed(const QString& message);

private:
  void renamed(const QModelIndex& index, const QString& oldName);
  void rowsMoved(const QModelIndex& sourceParent, int32_t start, int32_t end,
                 const QModelIndex& destination, int32_t row);
  void rowsAboutToBeRemoved(const QModelIndex& parent, int32_t first,
                            int32_t last);
  void rowsRemoved();
  /** Adds the data of @p index and what is below it to m_toTrash. */
  void collectData(const QModelIndex& index);
  /** Moves @p index's data into the folder @p toParent; false on failure. */
  bool moveData(const QModelIndex& index, const QString& toParent,
                QString* errorString);
  /** Moves a layer's file and those that go with it. */
  bool moveFile(const QModelIndex& index, const QString& path,
                const QString& toParent, QString* errorString);
  /** Rewrites the paths below @p index from @p from to @p to. */
  void rewrite(const QModelIndex& index, const QString& from,
               const QString& to);

  LayerTreeModel* m_model;
  ProjectStore* m_store = nullptr;
  /** Set while undoing a change, which isn't followed. */
  bool m_undoing = false;
  /** Whether removals take data to the trash. */
  bool m_followRemovals = true;
  /** Data of the rows being removed, to go to the trash. */
  QStringList m_toTrash;
};

} // namespace ts

#endif // TS_PROJECT_PROJECTFOLDERSYNC_H
