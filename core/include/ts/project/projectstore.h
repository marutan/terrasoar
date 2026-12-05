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
 * Project folders: the project file, the data the project owns, its lock,
 * journal, trash and backups.
 */
#ifndef TS_PROJECT_PROJECTSTORE_H
#define TS_PROJECT_PROJECTSTORE_H

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <QDateTime>
#include <QJsonValue>
#include <QString>
#include <QStringList>

#include "ts/layers/projectfile.h"

class QLockFile;

namespace ts
{

/** One snapshot in a project's `.backups` folder. */
struct ProjectBackup {
  /** Its folder name in `.backups`, which restoreBackup() takes. */
  QString id;
  /** When it was taken (UTC). */
  QDateTime timeUtc;
};

/**
 * Called as a copy goes on with the bytes copied so far and the total;
 * returns false to cancel the copy.
 */
using CopyProgress = std::function<bool(int64_t doneBytes, int64_t totalBytes)>;

/**
 * Owns one open project folder.
 *
 * A project is a folder holding the project file (`<name>.terrasoar`) and
 * a `data` folder with the files the project owns. The data folder mirrors
 * the folders of the layer tree. Paths in the project file are relative to
 * the project folder (`data/Survey/ortho.tif`), so a project can be moved
 * or copied whole. The project file is the truth: the files follow it.
 *
 * Every change to a file in the folder replaces the file (it is written
 * elsewhere and renamed into place), never rewrites it where it is; the
 * backups rely on this, as they hold hard links to the files.
 *
 * Also in the folder, hidden by their leading dot:
 * - `.lock`: held while the project is open (one program at a time);
 * - `.journal.json`: moves of data not yet recorded in the project file;
 * - `.trash`: data taken out of the project, kept while a backup needs it;
 * - `.backups`: snapshots of the project file and the KML documents.
 *
 * See docs/design/projects.md.
 *
 * @guithread
 */
class ProjectStore
{
public:
  /** At most one backup is taken in this many seconds. */
  static constexpr int64_t backupIntervalS = 600;
  /** The number of backups kept; older ones are deleted. */
  static constexpr int32_t backupsKept = 10;
  /** The folder in a project that holds its data. */
  static constexpr const char* dataFolder = "data";

  /** Creates a store with no project open. */
  ProjectStore();
  /** Closes the project, releasing its lock. */
  ~ProjectStore();

  ProjectStore(const ProjectStore&) = delete;
  ProjectStore& operator=(const ProjectStore&) = delete;
  ProjectStore(ProjectStore&&) = delete;
  ProjectStore& operator=(ProjectStore&&) = delete;

  /**
   * Returns the folder new projects go in by default: the environment
   * variable `TS_PROJECTS_DIR` if set (the tests set it), else
   * `TerraSoar` in the user's documents folder.
   *
   * @reentrant
   */
  static QString projectsDir();

  /**
   * Returns the project file of the default project
   * (projectsDir()`/default/default.terrasoar`), which need not exist yet.
   *
   * @reentrant
   */
  static QString defaultProjectFile();

  /**
   * Returns true if @p path is a project file this build reads: a JSON
   * file of the project format, version projectFormatVersion or later.
   *
   * @reentrant
   */
  static bool isProjectFile(const QString& path);

  /**
   * Returns the project file of the project folder that @p path is in, or
   * is, searching up from it; empty if it is in no project.
   *
   * @reentrant
   */
  static QString containingProject(const QString& path);

  /**
   * Returns @p name made safe as a file or folder name on every system:
   * characters Windows forbids become `_`, leading and trailing spaces
   * and trailing dots go, reserved device names (`CON`, `COM1`…) get a
   * `_` after them, and it is cut to 100 characters. Never empty.
   *
   * @reentrant
   */
  static QString diskName(const QString& name);

  /**
   * Returns @p fileName, or the first of `name (2).ext`, `name (3).ext`…
   * that doesn't exist in the folder @p dir. A @p folder name gets the
   * number at its end (`v1.2 (2)`).
   *
   * @reentrant
   */
  static QString freeName(const QString& dir, const QString& fileName,
                          bool folder = false);

  /**
   * Copies @p sources into the folder @p dir, which is made if missing.
   * The first is the main file; the rest are files that go with it
   * (sidecars such as `ortho.tif.aux.xml`), renamed with it when its name
   * is taken. Each is copied to a `.part` file first and renamed when
   * whole. Returns the main file's new name, or nothing and sets
   * @p errorString if a copy failed or @p progress cancelled it (nothing
   * is left behind then).
   *
   * @reentrant
   */
  static std::optional<QString> copyInto(const QStringList& sources,
                                         const QString& dir,
                                         const CopyProgress& progress,
                                         QString* errorString);

  /**
   * Returns the files of the GDAL dataset at @p path: the file itself
   * followed by its sidecars (world files, `.aux.xml`, `.prj`, …). Just
   * @p path if GDAL can't open it.
   *
   * @reentrant
   */
  static QStringList datasetFiles(const QString& path);

  /**
   * Makes a new project folder @p name (made safe with diskName()) in
   * @p parentDir, holding the project file `<name>.terrasoar` with
   * @p project (its name set to @p name) and an empty data folder.
   * Refuses a folder inside another project, or one that exists and isn't
   * empty. Returns the project file, or nothing and sets @p errorString.
   * It doesn't open the project.
   */
  static std::optional<QString> create(const QString& parentDir,
                                       const QString& name,
                                       const Project& project,
                                       QString* errorString);

  /**
   * Makes a copy of the project folder @p projectDir as a new project
   * @p name in @p parentDir (refused as create() refuses), holding
   * @p project (its name set to @p name) and the data of the original.
   * Data files are hard-linked where they can be (files are only ever
   * replaced, so the two projects never change each other's), else
   * copied. Returns the new project file, or nothing and sets
   * @p errorString (nothing is left behind then).
   */
  static std::optional<QString> copyProject(const QString& projectDir,
                                            const QString& parentDir,
                                            const QString& name,
                                            const Project& project,
                                            QString* errorString);

  /**
   * Makes a new project @p name in @p parentDir (refused as create()
   * refuses) from a folder of the tree of the project folder
   * @p projectDir: @p project holds what is in it, with paths as in the
   * original. The data in the folder's own folder @p folderRelative
   * (`data/Survey`; empty for none) becomes the new project's `data`,
   * hard-linked or copied as copyProject() does it, and @p project's
   * paths in it are changed to match; other paths (linked files) are
   * kept. Returns the new project file, or nothing and sets
   * @p errorString (nothing is left behind then).
   */
  static std::optional<QString>
  copyFolderAsProject(const QString& projectDir, const QString& folderRelative,
                      const QString& parentDir, const QString& name,
                      const Project& project, QString* errorString);

  /**
   * Returns @p value with every data path in it (the `path` and `dir`
   * members, at any depth) that is @p from, or is inside @p from, moved
   * to @p to; sets @p changed if any was.
   *
   * @reentrant
   */
  static QJsonValue movedPaths(const QJsonValue& value, const QString& from,
                               const QString& to, bool* changed);

  /**
   * Opens the project whose project file is @p projectFile, closing any
   * open one first. Refuses a project another program has open (naming
   * it). Finishes any moves the journal left unrecorded, deletes
   * unfinished copies and empties the trash of data no backup needs.
   * Returns false and sets @p errorString on failure, leaving no project
   * open.
   */
  bool open(const QString& projectFile, QString* errorString);

  /** Closes the project, releasing its lock. Saves nothing. */
  void close();

  /** Returns true if a project is open. */
  bool isOpen() const { return !m_file.isEmpty(); }

  /** Returns the open project file's absolute path; empty if none. */
  QString projectFile() const { return m_file; }

  /** Returns the open project's folder; empty if none. */
  QString projectDir() const { return m_dir; }

  /** Reads the open project's file. */
  std::optional<Project> load(QString* errorString) const;

  /**
   * Writes @p project to the project file (atomically), then forgets the
   * journal: its moves are recorded now.
   */
  bool save(const Project& project, QString* errorString);

  /**
   * Returns @p value with every `path` member (at any depth) that is a
   * file or folder in the project's data given relative to the project
   * folder (`data/…`), for the project file. Other paths are kept.
   */
  QJsonValue relativePaths(const QJsonValue& value) const;

  /**
   * Returns @p value with every `path` member (at any depth) that is
   * relative to the project folder (`data/…`) made absolute: the program
   * works with absolute paths, the project file keeps relative ones.
   */
  QJsonValue absolutePaths(const QJsonValue& value) const;

  /** Returns the absolute path of @p relativePath in the project. */
  QString absolutePath(const QString& relativePath) const;

  /**
   * Returns @p path relative to the project folder (with `/`); empty if
   * it isn't inside the project.
   */
  QString relativePath(const QString& path) const;

  /**
   * Makes a folder for @p name (made safe and unique) in the project
   * folder @p parentRelative (`data` or a folder in it). Returns its
   * relative path, or nothing and sets @p errorString.
   */
  std::optional<QString> makeFolder(const QString& parentRelative,
                                    const QString& name, QString* errorString);

  /**
   * Moves the file or folder @p fromRelative into the project folder
   * @p toParentRelative, named @p newName (made safe and unique; empty
   * keeps its name), recording the move in the journal first. Returns
   * the new relative path, or nothing and sets @p errorString (nothing
   * moved then).
   *
   * Save the project with the new path at once: until it is saved, the
   * journal is what lets open() correct the project file after a crash.
   */
  std::optional<QString> move(const QString& fromRelative,
                              const QString& toParentRelative,
                              const QString& newName, QString* errorString);

  /**
   * Moves @p relativePath out of the project into the trash. It is
   * deleted when the project is next opened, unless a backup refers to
   * it.
   */
  bool trash(const QString& relativePath, QString* errorString);

  /**
   * Takes a backup if none was taken in the last backupIntervalS seconds
   * (or always if @p force): the project file and hard links to the data
   * files (a copy of KML documents where hard links can't be made).
   * Deletes the oldest past backupsKept. Returns false and sets
   * @p errorString if it failed; true if it wasn't due.
   */
  bool backup(const QDateTime& nowUtc, bool force, QString* errorString);

  /** Returns the backups, newest first. */
  std::vector<ProjectBackup> backups() const;

  /**
   * Puts the project back as backup @p id was: its project file, its KML
   * documents, and any data it refers to that has gone since (from the
   * backup's links or the trash). Takes a backup of the present state
   * first, so the restore can itself be undone. Load the project again
   * afterwards.
   */
  bool restoreBackup(const QString& id, QString* errorString);

private:
  bool finishJournal(QString* errorString);
  void emptyTrash() const;
  QString journalFile() const;

  std::unique_ptr<QLockFile> m_lock;
  QString m_file;
  QString m_dir;
};

} // namespace ts

#endif // TS_PROJECT_PROJECTSTORE_H
