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

#include "ts/project/projectstore.h"

#include <algorithm>
#include <filesystem>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <system_error>
#include <utility>

#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLockFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>

#include <cpl_error.h>
#include <cpl_string.h>
#include <gdal.h>

#include "ts/base/replacefile.h"
#include "ts/deps/gdaldataset.h"

namespace ts
{

namespace
{

// The lock, journal, trash and backups, inside a project folder.
QLatin1String lockName()
{
  return QLatin1String(".lock");
}

QLatin1String journalName()
{
  return QLatin1String(".journal.json");
}

QLatin1String trashName()
{
  return QLatin1String(".trash");
}

QLatin1String backupsName()
{
  return QLatin1String(".backups");
}

/** What unfinished copies are called until they are whole. */
QLatin1String partSuffix()
{
  return QLatin1String(".part");
}

/** Backup and trash names: the UTC time they were made. */
QLatin1String backupIdFormat()
{
  return QLatin1String("yyyyMMdd'T'HHmmsszzz'Z'");
}

/** The length of a name made with backupIdFormat(). */
constexpr int32_t backupIdLength = 19;
/** The largest project file looked at when searching for projects. */
constexpr qint64 projectFileMaxBytes = qint64{64} * 1024 * 1024;
/** Longest name diskName() gives. */
constexpr int32_t diskNameMaxLength = 100;
/** The highest number copyInto() puts in a name before giving up. */
constexpr int32_t maxCopyNumber = 100000;
/** Bytes copied at a time. */
constexpr qint64 copyChunkBytes = qint64{1} << 20;

bool fail(QString* errorString, const QString& message)
{
  if (errorString) {
    *errorString = message;
  }
  return false;
}

std::filesystem::path fsPath(const QString& path)
{
#ifdef Q_OS_WIN
  return std::filesystem::path(path.toStdWString());
#else
  const QByteArray encoded = QFile::encodeName(path);
  return std::filesystem::path(std::string(
      encoded.constData(), static_cast<std::size_t>(encoded.size())));
#endif
}

/** Splits @p name into the part numbers go after, and the rest. */
std::pair<QString, QString> splitName(const QString& name, bool folder)
{
  const int32_t dot = static_cast<int32_t>(name.lastIndexOf(QLatin1Char('.')));
  if (folder || dot <= 0) {
    return {name, QString()};
  }
  return {name.left(dot), name.mid(dot)};
}

QString numberedName(const QString& name, int32_t number, bool folder)
{
  if (number <= 1) {
    return name;
  }
  const std::pair<QString, QString> parts = splitName(name, folder);
  return QStringLiteral("%1 (%2)%3")
      .arg(parts.first)
      .arg(number)
      .arg(parts.second);
}

} // namespace

QJsonValue ProjectStore::movedPaths(const QJsonValue& value,
                                    const QString& from, const QString& to,
                                    bool* changed)
{
  if (value.isArray()) {
    QJsonArray array = value.toArray();
    // An index loop: QJsonArray's iterator yields QJsonValueConstRef on
    // Qt 6 and QJsonValue on Qt 5, so no range-for spelling suits both.
    // NOLINTNEXTLINE(modernize-loop-convert)
    for (int32_t i = 0; i < array.size(); ++i) {
      array[i] = movedPaths(array.at(i), from, to, changed);
    }
    return array;
  }
  if (!value.isObject()) {
    return value;
  }
  QJsonObject object = value.toObject();
  for (QJsonObject::iterator it = object.begin(); it != object.end(); ++it) {
    const QJsonValue member = it.value();
    if (member.isString() && (it.key() == QLatin1String("path") ||
                              it.key() == QLatin1String("dir"))) {
      const QString path = member.toString();
      if (path == from) {
        it.value() = to;
        *changed = true;
      } else if (path.startsWith(from + QLatin1Char('/'))) {
        it.value() = QString(to + path.mid(from.size()));
        *changed = true;
      }
    } else if (member.isObject() || member.isArray()) {
      it.value() = movedPaths(member, from, to, changed);
    }
  }
  return object;
}

namespace
{

/** Adds every data path (`path` and `dir` members) in @p value. */
void collectPaths(const QJsonValue& value, std::set<QString>* paths)
{
  if (value.isArray()) {
    const QJsonArray array = value.toArray();
    // An index loop: QJsonArray's iterator yields QJsonValueConstRef on
    // Qt 6 and QJsonValue on Qt 5, so no range-for spelling suits both.
    // NOLINTNEXTLINE(modernize-loop-convert)
    for (int32_t i = 0; i < array.size(); ++i) {
      collectPaths(array.at(i), paths);
    }
    return;
  }
  if (!value.isObject()) {
    return;
  }
  const QJsonObject object = value.toObject();
  for (QJsonObject::const_iterator it = object.begin(); it != object.end();
       ++it) {
    if (it.value().isString() && (it.key() == QLatin1String("path") ||
                                  it.key() == QLatin1String("dir"))) {
      paths->insert(it.value().toString());
    } else {
      collectPaths(it.value(), paths);
    }
  }
}

std::set<QString> pathsInFile(const QString& path)
{
  std::set<QString> paths;
  QFile file(path);
  if (file.open(QIODevice::ReadOnly)) {
    collectPaths(QJsonDocument::fromJson(file.readAll()).object(), &paths);
  }
  return paths;
}

/** Returns the project file in the folder @p dir, if it has one. */
QString projectFileIn(const QString& dir)
{
  const QStringList files = QDir(dir).entryList(
      {QStringLiteral("*.") + QLatin1String(projectFileSuffix)}, QDir::Files,
      QDir::Name);
  for (const QString& name : files) {
    const QString path = QDir(dir).filePath(name);
    if (ProjectStore::isProjectFile(path)) {
      return path;
    }
  }
  return QString();
}

bool writeBytes(const QString& path, const QByteArray& bytes,
                QString* errorString)
{
  QString why;
  if (replaceFile(path, bytes, &why)) {
    return true;
  }
  return fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                       "Could not write %1: %2")
                               .arg(path, why));
}

/** Copies the file @p from to @p to, replacing it. */
bool replaceWithCopy(const QString& from, const QString& to,
                     QString* errorString)
{
  QFile source(from);
  if (!source.open(QIODevice::ReadOnly)) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::ProjectStore", "Could not read %1: %2")
                                 .arg(from, source.errorString()));
  }
  QSaveFile target(to);
  if (!target.open(QIODevice::WriteOnly)) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::ProjectStore", "Could not write %1: %2")
                                 .arg(to, target.errorString()));
  }
  while (!source.atEnd()) {
    const QByteArray chunk = source.read(copyChunkBytes);
    if (chunk.isEmpty() || target.write(chunk) != chunk.size()) {
      target.cancelWriting();
      return fail(errorString, QCoreApplication::translate(
                                   "ts::ProjectStore", "Could not write %1: %2")
                                   .arg(to, target.errorString()));
    }
  }
  if (!target.commit()) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::ProjectStore", "Could not write %1: %2")
                                 .arg(to, target.errorString()));
  }
  return true;
}

/** Hard-links @p to to the file @p from; false if it can't. */
bool hardLink(const QString& from, const QString& to)
{
  std::error_code error;
  std::filesystem::create_hard_link(fsPath(from), fsPath(to), error);
  return !error;
}

bool isKmlFile(const QString& path)
{
  return path.endsWith(QLatin1String(".kml"), Qt::CaseInsensitive);
}

/** Every file under @p dir, relative to it. */
QStringList filesUnder(const QString& dir)
{
  QStringList files;
  QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot,
                  QDirIterator::Subdirectories);
  const QDir base(dir);
  while (it.hasNext()) {
    files.append(base.relativeFilePath(it.next()));
  }
  files.sort();
  return files;
}

bool removePath(const QString& path)
{
  const QFileInfo info(path);
  if (info.isDir() && !info.isSymLink()) {
    return QDir(path).removeRecursively();
  }
  return QFile::remove(path);
}

/** The names copyInto() gives @p sources with @p number (1 for none). */
QStringList copyNames(const QStringList& sources, int32_t number)
{
  const QString mainName = QFileInfo(sources.front()).fileName();
  const QString mainStem = splitName(mainName, false).first;
  const QString newStem =
      splitName(numberedName(mainName, number, false), false).first;
  QStringList names;
  for (const QString& source : sources) {
    const QString name = QFileInfo(source).fileName();
    // Sidecars named after the main file keep following it; others are
    // numbered the same way.
    names.append(name.startsWith(mainStem)
                     ? QString(newStem + name.mid(mainStem.size()))
                     : numberedName(name, number, false));
  }
  return names;
}

/** Returns true if neither @p names nor their `.part` files exist. */
bool isFree(const QDir& dir, const QStringList& names)
{
  // The part first: once it has gone, the whole file is there.
  return std::none_of(names.begin(), names.end(), [&dir](const QString& name) {
    return QFileInfo::exists(dir.filePath(name + partSuffix())) ||
           QFileInfo::exists(dir.filePath(name));
  });
}

void removeParts(std::vector<std::unique_ptr<QFile>>* parts)
{
  for (const std::unique_ptr<QFile>& part : *parts) {
    part->close();
    part->remove();
  }
  parts->clear();
}

/**
 * Makes the `.part` file of each of @p names, exclusively. Returns true
 * with @p parts filled, or with it empty if another copy took a name
 * first; false if a file couldn't be made.
 */
bool claimNames(const QDir& dir, const QStringList& names,
                std::vector<std::unique_ptr<QFile>>* parts)
{
  for (const QString& name : names) {
    parts->push_back(
        std::make_unique<QFile>(dir.filePath(name + partSuffix())));
    if (!parts->back()->open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
      // Taken by another copy (which may already have finished or let it
      // go again), unless nothing can be written here at all.
      const bool taken = QFileInfo(dir.absolutePath()).isWritable();
      parts->pop_back();
      removeParts(parts);
      return taken;
    }
  }
  // Another copy may have finished with one of the names since it was
  // seen free: with the parts held, no other copy can now take them.
  if (!std::none_of(names.begin(), names.end(), [&dir](const QString& name) {
        return QFileInfo::exists(dir.filePath(name));
      })) {
    removeParts(parts);
  }
  return true;
}

/** Copies each of @p inputs into the part with the same index. */
// From, to, as named.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool copyData(const std::vector<std::unique_ptr<QFile>>& inputs,
              const std::vector<std::unique_ptr<QFile>>& parts,
              const CopyProgress& progress, QString* errorString)
{
  int64_t total = 0;
  for (const std::unique_ptr<QFile>& input : inputs) {
    total += input->size();
  }
  int64_t done = 0;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    QFile& from = *inputs[i];
    QFile& to = *parts[i];
    while (!from.atEnd()) {
      const QByteArray chunk = from.read(copyChunkBytes);
      if (chunk.isEmpty() || to.write(chunk) != chunk.size()) {
        return fail(errorString,
                    QCoreApplication::translate("ts::ProjectStore",
                                                "Could not copy %1: %2")
                        .arg(from.fileName(), to.errorString()));
      }
      done += chunk.size();
      if (progress && !progress(done, total)) {
        return fail(errorString,
                    QCoreApplication::translate("ts::ProjectStore",
                                                "The copy was cancelled."));
      }
    }
    if (!to.flush()) {
      return fail(errorString, QCoreApplication::translate(
                                   "ts::ProjectStore", "Could not copy %1: %2")
                                   .arg(from.fileName(), to.errorString()));
    }
    to.close();
  }
  return true;
}

void deleteUnfinished(const QString& dir)
{
  const QStringList files = filesUnder(dir);
  for (const QString& file : files) {
    if (file.endsWith(partSuffix())) {
      QFile::remove(QDir(dir).filePath(file));
    }
  }
}

/**
 * Puts the files of a backup's data folder @p backupData back in the
 * project's @p data: KML documents replaced, files that have gone linked
 * back (or copied).
 */
// From, to, as named.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
bool restoreFiles(const QString& backupData, const QString& data,
                  QString* errorString)
{
  const QStringList files = filesUnder(backupData);
  for (const QString& file : files) {
    const QString from = QDir(backupData).filePath(file);
    const QString to = QDir(data).filePath(file);
    QDir().mkpath(QFileInfo(to).absolutePath());
    if (QFileInfo::exists(to)) {
      if (isKmlFile(file) && !replaceWithCopy(from, to, errorString)) {
        return false;
      }
    } else if (!hardLink(from, to) && !QFile::copy(from, to)) {
      return fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                           "Could not copy %1.")
                                   .arg(QDir::toNativeSeparators(from)));
    }
  }
  return true;
}

/** Returns where the trash entry @p pathFile came from. */
QString trashedFrom(const QString& pathFile)
{
  QFile file(pathFile);
  return file.open(QIODevice::ReadOnly) ? QString::fromUtf8(file.readAll())
                                        : QString();
}

/**
 * Moves back from the trash of the project folder @p dir what holds
 * @p wanted paths that are missing, the latest trashed first.
 */
void takeBackFromTrash(const QString& dir, const std::set<QString>& wanted)
{
  const QDir project(dir);
  const QDir trashDir(project.filePath(trashName()));
  const QStringList entries =
      trashDir.entryList({QStringLiteral("*.path")}, QDir::Files, QDir::Name);
  for (const QString& path : wanted) {
    if (!path.startsWith(QLatin1String(ProjectStore::dataFolder) +
                         QLatin1Char('/')) ||
        QFileInfo::exists(project.filePath(path))) {
      continue;
    }
    for (int32_t i = static_cast<int32_t>(entries.size()) - 1; i >= 0; --i) {
      const QString trashed = trashedFrom(trashDir.filePath(entries.at(i)));
      const bool holds =
          !trashed.isEmpty() &&
          (path == trashed || path.startsWith(trashed + QLatin1Char('/')));
      if (!holds || QFileInfo::exists(project.filePath(trashed))) {
        continue;
      }
      const QString item = trashDir.filePath(
          entries.at(i).left(static_cast<int32_t>(entries.at(i).size()) - 5));
      QDir().mkpath(QFileInfo(project.filePath(trashed)).absolutePath());
      if (QDir().rename(item, project.filePath(trashed))) {
        QFile::remove(trashDir.filePath(entries.at(i)));
        break;
      }
    }
  }
}

} // namespace

ProjectStore::ProjectStore() = default;

ProjectStore::~ProjectStore()
{
  close();
}

QString ProjectStore::projectsDir()
{
  const QString overridden = qEnvironmentVariable("TS_PROJECTS_DIR");
  if (!overridden.isEmpty()) {
    return QDir::cleanPath(QDir(overridden).absolutePath());
  }
  const QString documents =
      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
  if (!documents.isEmpty()) {
    return QDir(documents).filePath(QStringLiteral("TerraSoar"));
  }
  return QDir(QStandardPaths::writableLocation(
                  QStandardPaths::AppLocalDataLocation))
      .filePath(QStringLiteral("projects"));
}

QString ProjectStore::defaultProjectFile()
{
  return QDir(projectsDir())
      .filePath(QStringLiteral("default/default.") +
                QLatin1String(projectFileSuffix));
}

bool ProjectStore::isProjectFile(const QString& path)
{
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly) || file.size() > projectFileMaxBytes) {
    return false;
  }
  const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
  return object.value(QStringLiteral("format")).toString() ==
             QLatin1String(projectFormatName) &&
         object.value(QStringLiteral("version")).toInt(0) >=
             projectFormatVersion;
}

QString ProjectStore::containingProject(const QString& path)
{
  QString dir = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
  if (QFileInfo(dir).isFile()) {
    dir = QFileInfo(dir).absolutePath();
  }
  while (!dir.isEmpty()) {
    const QString found = projectFileIn(dir);
    if (!found.isEmpty()) {
      return found;
    }
    const QString up = QFileInfo(dir).absolutePath();
    if (up == dir) {
      break;
    }
    dir = up;
  }
  return QString();
}

QString ProjectStore::diskName(const QString& name)
{
  QString safe;
  safe.reserve(name.size());
  for (const QChar c : name) {
    const bool forbidden = c.unicode() < 0x20 || c == QLatin1Char('<') ||
                           c == QLatin1Char('>') || c == QLatin1Char(':') ||
                           c == QLatin1Char('"') || c == QLatin1Char('/') ||
                           c == QLatin1Char('\\') || c == QLatin1Char('|') ||
                           c == QLatin1Char('?') || c == QLatin1Char('*');
    safe.append(forbidden ? QLatin1Char('_') : c);
  }
  safe = safe.left(diskNameMaxLength).trimmed();
  while (safe.endsWith(QLatin1Char('.')) || safe.endsWith(QLatin1Char(' '))) {
    safe.chop(1);
  }
  // Names starting with a dot are hidden, and could meet the project's own.
  if (safe.startsWith(QLatin1Char('.'))) {
    safe[0] = QLatin1Char('_');
  }
  if (safe.isEmpty()) {
    return QStringLiteral("_");
  }
  const QString stem =
      safe.left(static_cast<int32_t>(safe.indexOf(QLatin1Char('.')))).toUpper();
  const QString base = stem.isEmpty() ? safe.toUpper() : stem;
  static const std::set<QString> reserved = {
      QStringLiteral("CON"),  QStringLiteral("PRN"),  QStringLiteral("AUX"),
      QStringLiteral("NUL"),  QStringLiteral("COM1"), QStringLiteral("COM2"),
      QStringLiteral("COM3"), QStringLiteral("COM4"), QStringLiteral("COM5"),
      QStringLiteral("COM6"), QStringLiteral("COM7"), QStringLiteral("COM8"),
      QStringLiteral("COM9"), QStringLiteral("LPT1"), QStringLiteral("LPT2"),
      QStringLiteral("LPT3"), QStringLiteral("LPT4"), QStringLiteral("LPT5"),
      QStringLiteral("LPT6"), QStringLiteral("LPT7"), QStringLiteral("LPT8"),
      QStringLiteral("LPT9")};
  if (reserved.count(base) != 0) {
    safe.insert(static_cast<int32_t>(base.size()), QLatin1Char('_'));
  }
  return safe;
}

// A folder, then a name in it.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
QString ProjectStore::freeName(const QString& dir, const QString& fileName,
                               bool folder)
{
  const QDir directory(dir);
  for (int32_t number = 1;; ++number) {
    const QString name = numberedName(fileName, number, folder);
    if (!QFileInfo::exists(directory.filePath(name)) &&
        !QFileInfo::exists(directory.filePath(name + partSuffix()))) {
      return name;
    }
  }
}

std::optional<QString> ProjectStore::copyInto(const QStringList& sources,
                                              const QString& dir,
                                              const CopyProgress& progress,
                                              QString* errorString)
{
  if (sources.isEmpty()) {
    fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                  "There is nothing to copy."));
    return std::nullopt;
  }
  if (!QDir().mkpath(dir)) {
    fail(errorString, QCoreApplication::translate(
                          "ts::ProjectStore", "Could not make the folder %1.")
                          .arg(dir));
    return std::nullopt;
  }
  std::vector<std::unique_ptr<QFile>> inputs;
  for (const QString& source : sources) {
    inputs.push_back(std::make_unique<QFile>(source));
    if (!inputs.back()->open(QIODevice::ReadOnly)) {
      fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                    "Could not read %1: %2")
                            .arg(source, inputs.back()->errorString()));
      return std::nullopt;
    }
  }
  const QDir target(dir);
  // The names: the first number free for all of them. A `.part` file is
  // made exclusively for each, which claims the name: another copy into
  // the same folder at the same time takes the next number.
  QStringList names;
  std::vector<std::unique_ptr<QFile>> parts;
  for (int32_t number = 1; parts.empty(); ++number) {
    names = copyNames(sources, number);
    if (number > maxCopyNumber ||
        (isFree(target, names) && !claimNames(target, names, &parts))) {
      fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                    "Could not write in %1.")
                            .arg(dir));
      return std::nullopt;
    }
  }
  if (!copyData(inputs, parts, progress, errorString)) {
    removeParts(&parts);
    return std::nullopt;
  }
  QStringList finished;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    const QString path = target.filePath(names.at(static_cast<int32_t>(i)));
    if (!parts[i]->rename(path)) {
      fail(errorString,
           QCoreApplication::translate("ts::ProjectStore", "Could not make %1.")
               .arg(path));
      for (const QString& made : std::as_const(finished)) {
        QFile::remove(made);
      }
      removeParts(&parts);
      return std::nullopt;
    }
    finished.append(path);
  }
  return names.front();
}

QStringList ProjectStore::datasetFiles(const QString& path)
{
  const QString main = QFileInfo(path).absoluteFilePath();
  QStringList files{main};
  // Files GDAL doesn't know are normal here: no message for them.
  CPLPushErrorHandler(CPLQuietErrorHandler);
  const GdalDataset dataset(path);
  CPLPopErrorHandler();
  if (!dataset.isOpen()) {
    return files;
  }
  char** list = GDALGetFileList(static_cast<GDALDatasetH>(dataset.handle()));
  for (char** item = list; item != nullptr && *item != nullptr; ++item) {
    const QFileInfo info(QString::fromUtf8(*item));
    if (info.isFile() && !files.contains(info.absoluteFilePath())) {
      files.append(info.absoluteFilePath());
    }
  }
  CSLDestroy(list);
  return files;
}

// A folder, then the project's name.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
std::optional<QString> ProjectStore::create(const QString& parentDir,
                                            const QString& name,
                                            const Project& project,
                                            QString* errorString)
{
  const QString folderName = diskName(name);
  const QString dir = QDir::cleanPath(
      QDir(QDir(parentDir).absolutePath()).filePath(folderName));
  const QString inside = containingProject(dir);
  if (!inside.isEmpty()) {
    fail(errorString,
         QCoreApplication::translate(
             "ts::ProjectStore",
             "A project can't be made inside another project (%1).")
             .arg(QDir::toNativeSeparators(QFileInfo(inside).absolutePath())));
    return std::nullopt;
  }
  if (QFileInfo::exists(dir) &&
      !QDir(dir).isEmpty(QDir::AllEntries | QDir::Hidden |
                         QDir::NoDotAndDotDot)) {
    fail(errorString, QCoreApplication::translate(
                          "ts::ProjectStore",
                          "The folder %1 already exists and isn't empty.")
                          .arg(QDir::toNativeSeparators(dir)));
    return std::nullopt;
  }
  if (!QDir().mkpath(QDir(dir).filePath(QLatin1String(dataFolder)))) {
    fail(errorString, QCoreApplication::translate(
                          "ts::ProjectStore", "Could not make the folder %1.")
                          .arg(QDir::toNativeSeparators(dir)));
    return std::nullopt;
  }
  Project named = project;
  named.name = name;
  QString file = QDir(dir).filePath(folderName + QLatin1Char('.') +
                                    QLatin1String(projectFileSuffix));
  if (!saveProject(file, named, errorString)) {
    return std::nullopt;
  }
  return file;
}

// The project, then where its copy goes and its name.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
std::optional<QString> ProjectStore::copyProject(const QString& projectDir,
                                                 const QString& parentDir,
                                                 const QString& name,
                                                 const Project& project,
                                                 QString* errorString)
{
  return copyFolderAsProject(projectDir, QLatin1String(dataFolder), parentDir,
                             name, project, errorString);
}

// The project and its folder, then where the copy goes and its name.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
std::optional<QString>
ProjectStore::copyFolderAsProject(const QString& projectDir,
                                  const QString& folderRelative,
                                  const QString& parentDir, const QString& name,
                                  const Project& project, QString* errorString)
// NOLINTEND(bugprone-easily-swappable-parameters)
{
  const QString data = QLatin1String(dataFolder);
  Project copy = project;
  if (!folderRelative.isEmpty() && folderRelative != data) {
    bool changed = false;
    copy.layers =
        movedPaths(copy.layers, folderRelative, data, &changed).toArray();
    copy.kml = movedPaths(copy.kml, folderRelative, data, &changed).toArray();
  }
  std::optional<QString> file = create(parentDir, name, copy, errorString);
  if (!file || folderRelative.isEmpty()) {
    return file;
  }
  const QString from = QDir(projectDir).filePath(folderRelative);
  const QString to =
      QDir(QFileInfo(*file).absolutePath()).filePath(QLatin1String(dataFolder));
  const QStringList files = filesUnder(from);
  for (const QString& path : files) {
    if (path.endsWith(partSuffix())) {
      continue;
    }
    const QString target = QDir(to).filePath(path);
    QDir().mkpath(QFileInfo(target).absolutePath());
    if (!hardLink(QDir(from).filePath(path), target) &&
        !QFile::copy(QDir(from).filePath(path), target)) {
      QDir(QFileInfo(*file).absolutePath()).removeRecursively();
      fail(errorString,
           QCoreApplication::translate("ts::ProjectStore", "Could not copy %1.")
               .arg(QDir::toNativeSeparators(QDir(from).filePath(path))));
      return std::nullopt;
    }
  }
  // Folders of the tree with nothing in them yet.
  QDirIterator folders(from, QDir::Dirs | QDir::NoDotAndDotDot,
                       QDirIterator::Subdirectories);
  while (folders.hasNext()) {
    QDir(to).mkpath(QDir(from).relativeFilePath(folders.next()));
  }
  return file;
}

bool ProjectStore::open(const QString& projectFile, QString* errorString)
{
  close();
  const QFileInfo info(projectFile);
  if (!info.isFile()) {
    return fail(errorString,
                QCoreApplication::translate("ts::ProjectStore",
                                            "There is no project file %1.")
                    .arg(QDir::toNativeSeparators(projectFile)));
  }
  const QString file = QDir::cleanPath(info.absoluteFilePath());
  const QString dir = info.absolutePath();
  if (!loadProject(file, errorString)) {
    return false;
  }
  std::unique_ptr<QLockFile> lock =
      std::make_unique<QLockFile>(QDir(dir).filePath(lockName()));
  // Only a lock whose program has gone is stale, however old it is.
  lock->setStaleLockTime(0);
  if (!lock->tryLock(0)) {
    if (lock->error() == QLockFile::LockFailedError) {
      qint64 pid = 0;
      QString host;
      QString application;
      lock->getLockInfo(&pid, &host, &application);
      return fail(errorString,
                  QCoreApplication::translate(
                      "ts::ProjectStore",
                      "The project is open in another program (%1, process "
                      "%2 on %3).")
                      .arg(application.isEmpty()
                               ? QCoreApplication::translate("ts::ProjectStore",
                                                             "unknown")
                               : application)
                      .arg(pid)
                      .arg(host.isEmpty() ? QCoreApplication::translate(
                                                "ts::ProjectStore", "unknown")
                                          : host));
    }
    return fail(errorString,
                QCoreApplication::translate("ts::ProjectStore",
                                            "Could not lock the project in %1.")
                    .arg(QDir::toNativeSeparators(dir)));
  }
  m_lock = std::move(lock);
  m_file = file;
  m_dir = dir;
  QDir(dir).mkpath(QLatin1String(dataFolder));
  if (!finishJournal(errorString)) {
    close();
    return false;
  }
  deleteUnfinished(absolutePath(QLatin1String(dataFolder)));
  const QDir backupsDir(QDir(m_dir).filePath(backupsName()));
  const QStringList unfinished = backupsDir.entryList(
      {QStringLiteral("*") + partSuffix()}, QDir::Dirs | QDir::NoDotAndDotDot);
  for (const QString& name : unfinished) {
    QDir(backupsDir.filePath(name)).removeRecursively();
  }
  emptyTrash();
  return true;
}

void ProjectStore::close()
{
  if (m_lock) {
    m_lock->unlock();
    m_lock.reset();
  }
  m_file.clear();
  m_dir.clear();
}

std::optional<Project> ProjectStore::load(QString* errorString) const
{
  if (!isOpen()) {
    fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                  "No project is open."));
    return std::nullopt;
  }
  return loadProject(m_file, errorString);
}

bool ProjectStore::save(const Project& project, QString* errorString)
{
  if (!isOpen()) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::ProjectStore", "No project is open."));
  }
  if (!saveProject(m_file, project, errorString)) {
    return false;
  }
  QFile::remove(journalFile());
  return true;
}

namespace
{

/** @p value with each `path` member changed by @p change. */
QJsonValue changedPaths(const QJsonValue& value,
                        const std::function<QString(const QString&)>& change)
{
  if (value.isArray()) {
    QJsonArray array = value.toArray();
    // NOLINTNEXTLINE(modernize-loop-convert)
    for (int32_t i = 0; i < array.size(); ++i) {
      array[i] = changedPaths(array.at(i), change);
    }
    return array;
  }
  if (!value.isObject()) {
    return value;
  }
  QJsonObject object = value.toObject();
  for (QJsonObject::iterator it = object.begin(); it != object.end(); ++it) {
    const QJsonValue member = it.value();
    if (member.isString() && it.key() == QLatin1String("path")) {
      it.value() = change(member.toString());
    } else if (member.isObject() || member.isArray()) {
      it.value() = changedPaths(member, change);
    }
  }
  return object;
}

} // namespace

QJsonValue ProjectStore::relativePaths(const QJsonValue& value) const
{
  const QString data = QLatin1String(dataFolder) + QLatin1Char('/');
  return changedPaths(value, [this, &data](const QString& path) {
    if (!QDir::isAbsolutePath(path)) {
      return path;
    }
    const QString relative = relativePath(path);
    return relative.startsWith(data) ? relative : path;
  });
}

QJsonValue ProjectStore::absolutePaths(const QJsonValue& value) const
{
  const QString data = QLatin1String(dataFolder) + QLatin1Char('/');
  return changedPaths(value, [this, &data](const QString& path) {
    return path.startsWith(data) ? absolutePath(path) : path;
  });
}

QString ProjectStore::absolutePath(const QString& relativePath) const
{
  return QDir::cleanPath(QDir(m_dir).filePath(relativePath));
}

QString ProjectStore::relativePath(const QString& path) const
{
  if (m_dir.isEmpty()) {
    return QString();
  }
  QString relative = QDir(m_dir).relativeFilePath(
      QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
  if (relative.startsWith(QLatin1String("..")) ||
      QDir::isAbsolutePath(relative) || relative == QLatin1String(".")) {
    return QString();
  }
  return relative;
}

// A folder, then a name in it. Not const: it changes the project on disk.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters,readability-make-member-function-const)
std::optional<QString> ProjectStore::makeFolder(const QString& parentRelative,
                                                const QString& name,
                                                QString* errorString)
{
  const QString parent = absolutePath(parentRelative);
  if (relativePath(parent).isEmpty() || !QDir().mkpath(parent)) {
    fail(errorString, QCoreApplication::translate(
                          "ts::ProjectStore", "Could not make a folder in %1.")
                          .arg(QDir::toNativeSeparators(parent)));
    return std::nullopt;
  }
  const QString folder = freeName(parent, diskName(name), true);
  if (!QDir(parent).mkdir(folder)) {
    fail(errorString,
         QCoreApplication::translate("ts::ProjectStore",
                                     "Could not make the folder %1.")
             .arg(QDir::toNativeSeparators(QDir(parent).filePath(folder))));
    return std::nullopt;
  }
  return relativePath(QDir(parent).filePath(folder));
}

// From, to, as named.
// NOLINTBEGIN(bugprone-easily-swappable-parameters)
std::optional<QString> ProjectStore::move(const QString& fromRelative,
                                          const QString& toParentRelative,
                                          const QString& newName,
                                          QString* errorString)
// NOLINTEND(bugprone-easily-swappable-parameters)
{
  const QString from = absolutePath(fromRelative);
  const QFileInfo info(from);
  const QString toParent = absolutePath(toParentRelative);
  if (relativePath(from).isEmpty() || relativePath(toParent).isEmpty() ||
      !info.exists()) {
    fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                  "%1 is not in the project.")
                          .arg(QDir::toNativeSeparators(from)));
    return std::nullopt;
  }
  if (info.isDir() &&
      (toParent == from || toParent.startsWith(from + QLatin1Char('/')))) {
    fail(errorString,
         QCoreApplication::translate("ts::ProjectStore",
                                     "A folder can't be moved into itself."));
    return std::nullopt;
  }
  const QString wanted =
      newName.isEmpty() ? info.fileName() : diskName(newName);
  const bool sameParent = QDir::cleanPath(info.absolutePath()) == toParent;
  if (sameParent && wanted == info.fileName()) {
    return relativePath(from);
  }
  // Only the case changes: on systems that ignore case, the name is free.
  const bool caseOnly =
      sameParent && wanted.compare(info.fileName(), Qt::CaseInsensitive) == 0;
  if (!QDir().mkpath(toParent)) {
    fail(errorString, QCoreApplication::translate(
                          "ts::ProjectStore", "Could not make the folder %1.")
                          .arg(QDir::toNativeSeparators(toParent)));
    return std::nullopt;
  }
  const QString name =
      caseOnly ? wanted : freeName(toParent, wanted, info.isDir());
  const QString to = QDir(toParent).filePath(name);
  // Recorded first: a crash after the rename leaves the journal saying so.
  QJsonArray journal;
  {
    QFile file(journalFile());
    if (file.open(QIODevice::ReadOnly)) {
      journal = QJsonDocument::fromJson(file.readAll()).array();
    }
  }
  QJsonObject entry;
  entry.insert(QStringLiteral("from"), relativePath(from));
  entry.insert(QStringLiteral("to"), relativePath(to));
  QJsonArray withEntry = journal;
  withEntry.append(entry);
  if (!writeBytes(journalFile(), QJsonDocument(withEntry).toJson(),
                  errorString)) {
    return std::nullopt;
  }
  bool moved = false;
  if (caseOnly) {
    const QString step = QDir(toParent).filePath(
        freeName(toParent, name + QStringLiteral(".renaming"), true));
    moved = QDir().rename(from, step);
    if (moved && !QDir().rename(step, to)) {
      QDir().rename(step, from);
      moved = false;
    }
  } else {
    moved = QDir().rename(from, to);
  }
  if (!moved) {
    if (journal.isEmpty()) {
      QFile::remove(journalFile());
    } else {
      writeBytes(journalFile(), QJsonDocument(journal).toJson(), nullptr);
    }
    fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                  "Could not move %1 to %2.")
                          .arg(QDir::toNativeSeparators(from),
                               QDir::toNativeSeparators(to)));
    return std::nullopt;
  }
  return relativePath(to);
}

bool ProjectStore::trash(const QString& relativePath, QString* errorString)
{
  const QString path = absolutePath(relativePath);
  if (this->relativePath(path).isEmpty() || !QFileInfo::exists(path)) {
    return fail(errorString,
                QCoreApplication::translate("ts::ProjectStore",
                                            "%1 is not in the project.")
                    .arg(QDir::toNativeSeparators(path)));
  }
  const QString trashDir = QDir(m_dir).filePath(trashName());
  if (!QDir().mkpath(trashDir)) {
    return fail(errorString,
                QCoreApplication::translate("ts::ProjectStore",
                                            "Could not make the folder %1.")
                    .arg(QDir::toNativeSeparators(trashDir)));
  }
  const QString id = freeName(
      trashDir, QDateTime::currentDateTimeUtc().toString(backupIdFormat()),
      true);
  if (!writeBytes(QDir(trashDir).filePath(id + QStringLiteral(".path")),
                  this->relativePath(path).toUtf8(), errorString)) {
    return false;
  }
  if (!QDir().rename(path, QDir(trashDir).filePath(id))) {
    QFile::remove(QDir(trashDir).filePath(id + QStringLiteral(".path")));
    return fail(errorString,
                QCoreApplication::translate("ts::ProjectStore",
                                            "Could not move %1 to the trash.")
                    .arg(QDir::toNativeSeparators(path)));
  }
  return true;
}

bool ProjectStore::backup(const QDateTime& nowUtc, bool force,
                          QString* errorString)
{
  if (!isOpen()) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::ProjectStore", "No project is open."));
  }
  if (!force) {
    const std::vector<ProjectBackup> existing = backups();
    if (!existing.empty() &&
        existing.front().timeUtc.secsTo(nowUtc) < backupIntervalS &&
        existing.front().timeUtc <= nowUtc) {
      return true;
    }
  }
  const QString backupsDir = QDir(m_dir).filePath(backupsName());
  const QString id =
      freeName(backupsDir, nowUtc.toUTC().toString(backupIdFormat()), true);
  const QString part = QDir(backupsDir).filePath(id + partSuffix());
  QDir(part).removeRecursively();
  if (!QDir().mkpath(part)) {
    return fail(errorString,
                QCoreApplication::translate("ts::ProjectStore",
                                            "Could not make the folder %1.")
                    .arg(QDir::toNativeSeparators(part)));
  }
  const QString fileName = QFileInfo(m_file).fileName();
  if (!QFile::copy(m_file, QDir(part).filePath(fileName))) {
    QDir(part).removeRecursively();
    return fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                         "Could not copy %1.")
                                 .arg(QDir::toNativeSeparators(m_file)));
  }
  const QString data = absolutePath(QLatin1String(dataFolder));
  const QStringList files = filesUnder(data);
  for (const QString& file : files) {
    if (file.endsWith(partSuffix())) {
      continue;
    }
    const QString from = QDir(data).filePath(file);
    const QString to = QDir(part).filePath(QLatin1String(dataFolder) +
                                           QLatin1Char('/') + file);
    QDir().mkpath(QFileInfo(to).absolutePath());
    // Data other than KML is never changed, only added and removed: where
    // it can't be linked, the trash keeps what a backup needs.
    if (!hardLink(from, to) && isKmlFile(file) && !QFile::copy(from, to)) {
      QDir(part).removeRecursively();
      return fail(errorString, QCoreApplication::translate("ts::ProjectStore",
                                                           "Could not copy %1.")
                                   .arg(QDir::toNativeSeparators(from)));
    }
  }
  if (!QDir().rename(part, QDir(backupsDir).filePath(id))) {
    QDir(part).removeRecursively();
    return fail(errorString,
                QCoreApplication::translate("ts::ProjectStore",
                                            "Could not make the backup %1.")
                    .arg(id));
  }
  const std::vector<ProjectBackup> all = backups();
  for (std::size_t i = static_cast<std::size_t>(backupsKept); i < all.size();
       ++i) {
    QDir(QDir(backupsDir).filePath(all[i].id)).removeRecursively();
  }
  return true;
}

std::vector<ProjectBackup> ProjectStore::backups() const
{
  std::vector<ProjectBackup> found;
  if (!isOpen()) {
    return found;
  }
  const QStringList names = QDir(QDir(m_dir).filePath(backupsName()))
                                .entryList(QDir::Dirs | QDir::NoDotAndDotDot);
  for (const QString& name : names) {
    if (name.endsWith(partSuffix())) {
      continue;
    }
    // A second backup in the same millisecond has " (2)" after the time.
    const QDateTime read =
        QDateTime::fromString(name.left(backupIdLength), backupIdFormat());
    if (read.isValid()) {
      found.push_back(
          {name, QDateTime(read.date(), read.time(), QTimeZone::utc())});
    }
  }
  std::sort(found.begin(), found.end(),
            [](const ProjectBackup& a, const ProjectBackup& b) {
              return a.timeUtc != b.timeUtc ? a.timeUtc > b.timeUtc
                                            : a.id > b.id;
            });
  return found;
}

bool ProjectStore::restoreBackup(const QString& id, QString* errorString)
{
  if (!isOpen()) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::ProjectStore", "No project is open."));
  }
  const QString backupDir =
      QDir(QDir(m_dir).filePath(backupsName())).filePath(id);
  const QString backupFile = projectFileIn(backupDir);
  if (id.isEmpty() || id.contains(QLatin1Char('/')) || backupFile.isEmpty()) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::ProjectStore", "There is no backup %1.")
                                 .arg(id));
  }
  if (!backup(QDateTime::currentDateTimeUtc(), true, errorString)) {
    return false;
  }
  // The data as it was: KML documents as they were then, and files that
  // have gone since put back; what wasn't linked from the trash.
  if (!restoreFiles(QDir(backupDir).filePath(QLatin1String(dataFolder)),
                    absolutePath(QLatin1String(dataFolder)), errorString)) {
    return false;
  }
  takeBackFromTrash(m_dir, pathsInFile(backupFile));
  QFile file(backupFile);
  if (!file.open(QIODevice::ReadOnly)) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::ProjectStore", "Could not read %1: %2")
                                 .arg(backupFile, file.errorString()));
  }
  if (!writeBytes(m_file, file.readAll(), errorString)) {
    return false;
  }
  QFile::remove(journalFile());
  return true;
}

bool ProjectStore::finishJournal(QString* errorString)
{
  QFile file(journalFile());
  if (!file.open(QIODevice::ReadOnly)) {
    return true;
  }
  const QJsonArray journal = QJsonDocument::fromJson(file.readAll()).array();
  file.close();
  QFile projectFile(m_file);
  if (!projectFile.open(QIODevice::ReadOnly)) {
    return fail(errorString, QCoreApplication::translate(
                                 "ts::ProjectStore", "Could not read %1: %2")
                                 .arg(m_file, projectFile.errorString()));
  }
  QJsonValue document = QJsonDocument::fromJson(projectFile.readAll()).object();
  projectFile.close();
  bool changed = false;
  // An index loop: QJsonArray's iterator yields QJsonValueConstRef on
  // Qt 6 and QJsonValue on Qt 5, so no range-for spelling suits both.
  // NOLINTNEXTLINE(modernize-loop-convert)
  for (int32_t i = 0; i < journal.size(); ++i) {
    const QJsonObject entry = journal.at(i).toObject();
    const QString from = entry.value(QStringLiteral("from")).toString();
    const QString to = entry.value(QStringLiteral("to")).toString();
    // Only a move that happened is recorded; one that didn't is forgotten.
    if (!from.isEmpty() && !to.isEmpty() &&
        !QFileInfo::exists(absolutePath(from)) &&
        QFileInfo::exists(absolutePath(to))) {
      document = movedPaths(document, from, to, &changed);
    }
  }
  if (changed &&
      !writeBytes(
          m_file,
          QJsonDocument(document.toObject()).toJson(QJsonDocument::Indented),
          errorString)) {
    return false;
  }
  QFile::remove(journalFile());
  return true;
}

void ProjectStore::emptyTrash() const
{
  const QDir trashDir(QDir(m_dir).filePath(trashName()));
  if (!trashDir.exists()) {
    return;
  }
  // Data a backup (or the project) refers to stays until it doesn't.
  std::set<QString> needed = pathsInFile(m_file);
  for (const ProjectBackup& backup : backups()) {
    const QString file = projectFileIn(
        QDir(QDir(m_dir).filePath(backupsName())).filePath(backup.id));
    const std::set<QString> paths = pathsInFile(file);
    needed.insert(paths.begin(), paths.end());
  }
  const QStringList entries =
      trashDir.entryList({QStringLiteral("*.path")}, QDir::Files);
  for (const QString& entry : entries) {
    QFile pathFile(trashDir.filePath(entry));
    if (!pathFile.open(QIODevice::ReadOnly)) {
      continue;
    }
    const QString trashed = QString::fromUtf8(pathFile.readAll());
    pathFile.close();
    const bool isNeeded = std::any_of(
        needed.begin(), needed.end(), [&trashed](const QString& path) {
          return path == trashed || path.startsWith(trashed + QLatin1Char('/'));
        });
    if (!isNeeded) {
      const QString item =
          trashDir.filePath(entry.left(static_cast<int32_t>(entry.size()) - 5));
      if (!QFileInfo::exists(item) || removePath(item)) {
        QFile::remove(trashDir.filePath(entry));
      }
    }
  }
}

QString ProjectStore::journalFile() const
{
  return QDir(m_dir).filePath(journalName());
}

} // namespace ts
