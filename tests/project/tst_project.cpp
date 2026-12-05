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

#include <cstdint>
#include <optional>
#include <vector>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QtTest>

#include "ts/layers/layerdefinition.h"
#include "ts/layers/layertreemodel.h"
#include "ts/layers/projectfile.h"
#include "ts/project/projectfoldersync.h"
#include "ts/project/projectstore.h"

#include "concurrency.h"

namespace
{

QString dataPath(const char* name)
{
  return QDir(QStringLiteral(TS_TEST_DATA_DIR)).filePath(QLatin1String(name));
}

bool writeFile(const QString& path, const QByteArray& bytes)
{
  QDir().mkpath(QFileInfo(path).absolutePath());
  QFile file(path);
  return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

QByteArray readFile(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/** A project whose tree has one layer whose data is at @p path. */
ts::Project projectWith(const QString& path)
{
  QJsonObject data;
  data.insert(QStringLiteral("path"), path);
  QJsonObject source;
  source.insert(QStringLiteral("kind"), QStringLiteral("file"));
  source.insert(QStringLiteral("data"), data);
  QJsonObject definition;
  definition.insert(QStringLiteral("source"), source);
  QJsonObject node;
  node.insert(QStringLiteral("kind"), QStringLiteral("layer"));
  node.insert(QStringLiteral("definition"), definition);
  ts::Project project;
  project.layers.append(node);
  return project;
}

QString pathIn(const ts::Project& project)
{
  return project.layers.at(0)
      .toObject()
      .value(QStringLiteral("definition"))
      .toObject()
      .value(QStringLiteral("source"))
      .toObject()
      .value(QStringLiteral("data"))
      .toObject()
      .value(QStringLiteral("path"))
      .toString();
}

/** A layer showing the file at @p path. */
ts::LayerDefinition fileLayer(const QString& path)
{
  ts::LayerDefinition definition;
  definition.id = QStringLiteral("user:file");
  definition.type = ts::LayerType::Imagery;
  definition.name = QFileInfo(path).fileName();
  QJsonObject source;
  source.insert(QStringLiteral("kind"), QStringLiteral("file"));
  source.insert(QStringLiteral("path"), path);
  definition.source = source;
  return definition;
}

QString layerPath(const ts::LayerTreeModel& model, const QModelIndex& index)
{
  return model.layerDefinition(index)
      .source.value(QStringLiteral("path"))
      .toString();
}

QDateTime utc(int32_t hour, int32_t minute)
{
  return QDateTime(QDate(2026, 12, 5), QTime(hour, minute), QTimeZone::utc());
}

} // namespace

/** Unit tests for ts/project: project folders and their data. */
class TestProject : public QObject
{
  Q_OBJECT

  /** The projects folder (TS_PROJECTS_DIR) while the tests run. */
  QTemporaryDir m_projects;

private slots:
  void initTestCase()
  {
    QVERIFY(m_projects.isValid());
    qputenv("TS_PROJECTS_DIR", m_projects.path().toUtf8());
  }

  void projectsDir()
  {
    QCOMPARE(ts::ProjectStore::projectsDir(),
             QDir::cleanPath(m_projects.path()));
    QCOMPARE(ts::ProjectStore::defaultProjectFile(),
             QDir(m_projects.path())
                 .filePath(QStringLiteral("default/default.terrasoar")));
  }

  void diskNames()
  {
    QCOMPARE(ts::ProjectStore::diskName(QStringLiteral("Survey 2024")),
             QStringLiteral("Survey 2024"));
    QCOMPARE(
        ts::ProjectStore::diskName(QStringLiteral("a/b\\c:d*e?f\"g<h>i|j")),
        QStringLiteral("a_b_c_d_e_f_g_h_i_j"));
    QCOMPARE(ts::ProjectStore::diskName(QStringLiteral("  trailing dots... ")),
             QStringLiteral("trailing dots"));
    QCOMPARE(ts::ProjectStore::diskName(QStringLiteral(".hidden")),
             QStringLiteral("_hidden"));
    QCOMPARE(ts::ProjectStore::diskName(QStringLiteral("..")),
             QStringLiteral("_"));
    QCOMPARE(ts::ProjectStore::diskName(QString()), QStringLiteral("_"));
    QCOMPARE(ts::ProjectStore::diskName(QStringLiteral("con")),
             QStringLiteral("con_"));
    QCOMPARE(ts::ProjectStore::diskName(QStringLiteral("COM1.txt")),
             QStringLiteral("COM1_.txt"));
    QCOMPARE(ts::ProjectStore::diskName(QStringLiteral("Console")),
             QStringLiteral("Console"));
    QCOMPARE(ts::ProjectStore::diskName(QString(300, QLatin1Char('x'))).size(),
             100);
    QCOMPARE(ts::ProjectStore::diskName(QStringLiteral("été 東京")),
             QStringLiteral("été 東京"));
  }

  void freeNames()
  {
    QTemporaryDir dir;
    QCOMPARE(ts::ProjectStore::freeName(dir.path(), QStringLiteral("a.tif")),
             QStringLiteral("a.tif"));
    QVERIFY(writeFile(dir.filePath(QStringLiteral("a.tif")), "x"));
    QVERIFY(writeFile(dir.filePath(QStringLiteral("a (2).tif")), "x"));
    QCOMPARE(ts::ProjectStore::freeName(dir.path(), QStringLiteral("a.tif")),
             QStringLiteral("a (3).tif"));
    // A copy under way takes its name too.
    QVERIFY(writeFile(dir.filePath(QStringLiteral("a (3).tif.part")), "x"));
    QCOMPARE(ts::ProjectStore::freeName(dir.path(), QStringLiteral("a.tif")),
             QStringLiteral("a (4).tif"));
    QVERIFY(QDir(dir.path()).mkdir(QStringLiteral("v1.2")));
    QCOMPARE(
        ts::ProjectStore::freeName(dir.path(), QStringLiteral("v1.2"), true),
        QStringLiteral("v1.2 (2)"));
  }

  void createAndOpen()
  {
    QTemporaryDir parent;
    QString error;
    ts::Project project;
    project.camera.targetLatDeg = 51.5;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("My: Project"), project, &error);
    if (!file) {
      QFAIL(qPrintable(error));
    }
    // The folder and file are named safely; the name is kept as given.
    QCOMPARE(*file, QDir(parent.path())
                        .filePath(QStringLiteral(
                            "My_ Project/My_ Project.terrasoar")));
    QVERIFY(
        QFileInfo(
            QDir(parent.path()).filePath(QStringLiteral("My_ Project/data")))
            .isDir());
    QVERIFY(ts::ProjectStore::isProjectFile(*file));
    ts::ProjectStore store;
    QVERIFY(!store.isOpen());
    QVERIFY2(store.open(*file, &error), qPrintable(error));
    QVERIFY(store.isOpen());
    QCOMPARE(store.projectFile(), *file);
    QCOMPARE(store.projectDir(), QFileInfo(*file).absolutePath());
    const std::optional<ts::Project> loaded = store.load(&error);
    if (!loaded) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(loaded->name, QStringLiteral("My: Project"));
    QCOMPARE(loaded->camera.targetLatDeg, 51.5);
    // Paths in and out of the project.
    QCOMPARE(
        store.relativePath(store.absolutePath(QStringLiteral("data/x.tif"))),
        QStringLiteral("data/x.tif"));
    QVERIFY(store.relativePath(parent.path()).isEmpty());
    QVERIFY(store.relativePath(store.projectDir()).isEmpty());
    // Not again in the same place, nor inside a project.
    QVERIFY(!ts::ProjectStore::create(
        parent.path(), QStringLiteral("My: Project"), project, &error));
    QVERIFY2(error.contains(QStringLiteral("inside")) ||
                 error.contains(QStringLiteral("isn't empty")),
             qPrintable(error));
    QVERIFY(
        !ts::ProjectStore::create(store.absolutePath(QStringLiteral("data")),
                                  QStringLiteral("Inner"), project, &error));
    QVERIFY2(error.contains(QStringLiteral("inside another project")),
             qPrintable(error));
    QCOMPARE(ts::ProjectStore::containingProject(
                 store.absolutePath(QStringLiteral("data/deep/er"))),
             *file);
    QVERIFY(ts::ProjectStore::containingProject(parent.path()).isEmpty());
    // Into a folder that exists and isn't empty: refused.
    QVERIFY(
        writeFile(QDir(parent.path()).filePath(QStringLiteral("Full/x")), "x"));
    QVERIFY(!ts::ProjectStore::create(parent.path(), QStringLiteral("Full"),
                                      project, &error));
    QVERIFY2(error.contains(QStringLiteral("isn't empty")), qPrintable(error));
    // A folder that exists and is empty is fine.
    QVERIFY(QDir(parent.path()).mkdir(QStringLiteral("Empty")));
    QVERIFY2(ts::ProjectStore::create(parent.path(), QStringLiteral("Empty"),
                                      project, &error),
             qPrintable(error));
    store.close();
    QVERIFY(!store.isOpen());
  }

  void oldProjectsRefused()
  {
    QTemporaryDir dir;
    QString error;
    for (const char* name :
         {"projects/v1-basic.terrasoar", "projects/v2-map.terrasoar"}) {
      const QString copy = dir.filePath(QFileInfo(dataPath(name)).fileName());
      QVERIFY(QFile::copy(dataPath(name), copy));
      QVERIFY(!ts::ProjectStore::isProjectFile(copy));
      ts::ProjectStore store;
      QVERIFY(!store.open(copy, &error));
      QVERIFY2(error.contains(QStringLiteral("0.0.9")), qPrintable(error));
      QVERIFY(!store.isOpen());
      // Nothing was made beside it.
      QVERIFY(!QFileInfo::exists(dir.filePath(QStringLiteral(".lock"))));
    }
    // An old project doesn't make a folder a project.
    QVERIFY(ts::ProjectStore::containingProject(dir.path()).isEmpty());
    ts::ProjectStore store;
    QVERIFY(
        !store.open(dir.filePath(QStringLiteral("none.terrasoar")), &error));
  }

  void lockRefusesSecondStore()
  {
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Locked"), ts::Project(), &error);
    if (!file) {
      QFAIL(qPrintable(error));
    }
    ts::ProjectStore first;
    QVERIFY2(first.open(*file, &error), qPrintable(error));
    ts::ProjectStore second;
    QVERIFY(!second.open(*file, &error));
    QVERIFY2(error.contains(QStringLiteral("open in another program")),
             qPrintable(error));
    QVERIFY(!second.isOpen());
    first.close();
    QVERIFY2(second.open(*file, &error), qPrintable(error));
    // Opening again in the same store closes and reopens.
    QVERIFY2(second.open(*file, &error), qPrintable(error));
  }

  void copyIntoWithSidecars()
  {
    QTemporaryDir source;
    QTemporaryDir target;
    const QString main = source.filePath(QStringLiteral("ortho.tif"));
    const QString aux = source.filePath(QStringLiteral("ortho.tif.aux.xml"));
    const QString world = source.filePath(QStringLiteral("ortho.tfw"));
    const QString other = source.filePath(QStringLiteral("notes.txt"));
    constexpr int32_t mainBytes = 3 * 1024 * 1024;
    QVERIFY(writeFile(main, QByteArray(mainBytes, 'm')));
    QVERIFY(writeFile(aux, "aux"));
    QVERIFY(writeFile(world, "world"));
    QVERIFY(writeFile(other, "other"));
    const QString dir = target.filePath(QStringLiteral("data/Survey"));
    QString error;
    std::vector<int64_t> reports;
    const std::optional<QString> first = ts::ProjectStore::copyInto(
        {main, aux, world, other}, dir,
        [&reports](int64_t done, int64_t total) {
          reports.push_back(done);
          return done <= total;
        },
        &error);
    if (!first) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(*first, QStringLiteral("ortho.tif"));
    QVERIFY(reports.size() >= 3);
    QCOMPARE(reports.back(), int64_t{3} * 1024 * 1024 + 3 + 5 + 5);
    QCOMPARE(readFile(QDir(dir).filePath(QStringLiteral("ortho.tfw"))),
             QByteArray("world"));
    // The same again: renamed together, each sidecar with its main file.
    const std::optional<QString> second =
        ts::ProjectStore::copyInto({main, aux, world, other}, dir, {}, &error);
    if (!second) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(*second, QStringLiteral("ortho (2).tif"));
    for (const char* name : {"ortho (2).tif", "ortho (2).tif.aux.xml",
                             "ortho (2).tfw", "notes (2).txt"}) {
      QVERIFY2(QFileInfo::exists(QDir(dir).filePath(QLatin1String(name))),
               name);
    }
    // The originals are untouched.
    QCOMPARE(readFile(aux), QByteArray("aux"));
    // Cancelled half way: nothing is left.
    const QStringList before = QDir(dir).entryList(QDir::Files | QDir::Hidden);
    QVERIFY(!ts::ProjectStore::copyInto(
        {main, aux}, dir,
        [](int64_t done, int64_t) { return done < int64_t{1024} * 1024; },
        &error));
    QVERIFY2(error.contains(QStringLiteral("cancelled")), qPrintable(error));
    QCOMPARE(QDir(dir).entryList(QDir::Files | QDir::Hidden), before);
    // A source that isn't there.
    QVERIFY(!ts::ProjectStore::copyInto(
        {source.filePath(QStringLiteral("missing.tif"))}, dir, {}, &error));
    QVERIFY(!ts::ProjectStore::copyInto({}, dir, {}, &error));
    QCOMPARE(QDir(dir).entryList(QDir::Files | QDir::Hidden), before);
  }

  void datasetFilesHaveSidecars()
  {
    QTemporaryDir dir;
    const QString png = dir.filePath(QStringLiteral("map.png"));
    QImage image(4, 4, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(png));
    QVERIFY(writeFile(dir.filePath(QStringLiteral("map.pgw")),
                      "0.25\n0\n0\n-0.25\n-10\n50\n"));
    const QStringList files = ts::ProjectStore::datasetFiles(png);
    QCOMPARE(files.front(), QFileInfo(png).absoluteFilePath());
    QVERIFY2(files.contains(QFileInfo(dir.filePath(QStringLiteral("map.pgw")))
                                .absoluteFilePath()),
             qPrintable(files.join(QLatin1Char(','))));
    // Not a dataset: just the file.
    const QString text = dir.filePath(QStringLiteral("notes.tle"));
    QVERIFY(writeFile(text, "ISS\n"));
    QCOMPARE(ts::ProjectStore::datasetFiles(text),
             QStringList{QFileInfo(text).absoluteFilePath()});
  }

  void foldersAndMoves()
  {
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Moves"), ts::Project(), &error);
    if (!file) {
      QFAIL(qPrintable(error));
    }
    ts::ProjectStore store;
    QVERIFY2(store.open(*file, &error), qPrintable(error));
    const std::optional<QString> survey = store.makeFolder(
        QStringLiteral("data"), QStringLiteral("Survey"), &error);
    if (!survey) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(*survey, QStringLiteral("data/Survey"));
    const std::optional<QString> again = store.makeFolder(
        QStringLiteral("data"), QStringLiteral("Survey"), &error);
    QCOMPARE(again.value_or(QString()), QStringLiteral("data/Survey (2)"));
    QVERIFY(!store.makeFolder(QStringLiteral("../outside"), QStringLiteral("x"),
                              &error));
    QVERIFY(writeFile(store.absolutePath(QStringLiteral("data/Survey/a.tif")),
                      "a"));
    // Rename a folder, then move a file between folders.
    const std::optional<QString> renamed =
        store.move(QStringLiteral("data/Survey"), QStringLiteral("data"),
                   QStringLiteral("Survey 2024"), &error);
    QCOMPARE(renamed.value_or(QString()), QStringLiteral("data/Survey 2024"));
    QVERIFY(QFileInfo::exists(
        store.absolutePath(QStringLiteral("data/Survey 2024/a.tif"))));
    const std::optional<QString> moved =
        store.move(QStringLiteral("data/Survey 2024/a.tif"),
                   QStringLiteral("data/Survey (2)"), QString(), &error);
    QCOMPARE(moved.value_or(QString()),
             QStringLiteral("data/Survey (2)/a.tif"));
    // Only the case changing.
    const std::optional<QString> lower =
        store.move(QStringLiteral("data/Survey 2024"), QStringLiteral("data"),
                   QStringLiteral("survey 2024"), &error);
    QCOMPARE(lower.value_or(QString()), QStringLiteral("data/survey 2024"));
    // Unchanged: nothing to do.
    QCOMPARE(store
                 .move(QStringLiteral("data/survey 2024"),
                       QStringLiteral("data"), QString(), &error)
                 .value_or(QString()),
             QStringLiteral("data/survey 2024"));
    // Refused: into itself, from outside, something missing.
    QVERIFY(!store.move(QStringLiteral("data/survey 2024"),
                        QStringLiteral("data/survey 2024/inner"), QString(),
                        &error));
    QVERIFY(!store.move(QStringLiteral("../x"), QStringLiteral("data"),
                        QString(), &error));
    QVERIFY(!store.move(QStringLiteral("data/missing"), QStringLiteral("data"),
                        QString(), &error));
  }

  void journalAfterCrash()
  {
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Crash"), ts::Project(), &error);
    if (!file) {
      QFAIL(qPrintable(error));
    }
    {
      ts::ProjectStore store;
      QVERIFY2(store.open(*file, &error), qPrintable(error));
      QVERIFY(
          writeFile(store.absolutePath(QStringLiteral("data/A/x.tif")), "x"));
      QVERIFY(store.save(projectWith(QStringLiteral("data/A/x.tif")), &error));
      // Moved, and the program ends before saving the new path.
      QCOMPARE(store
                   .move(QStringLiteral("data/A"), QStringLiteral("data"),
                         QStringLiteral("B"), &error)
                   .value_or(QString()),
               QStringLiteral("data/B"));
      QVERIFY(QFileInfo::exists(
          QDir(store.projectDir()).filePath(QStringLiteral(".journal.json"))));
      // An unfinished copy is left behind too.
      QVERIFY(writeFile(store.absolutePath(QStringLiteral("data/B/y.tif.part")),
                        "y"));
    }
    ts::ProjectStore store;
    QVERIFY2(store.open(*file, &error), qPrintable(error));
    const std::optional<ts::Project> loaded = store.load(&error);
    if (!loaded) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(pathIn(*loaded), QStringLiteral("data/B/x.tif"));
    QVERIFY(!QFileInfo::exists(
        QDir(store.projectDir()).filePath(QStringLiteral(".journal.json"))));
    QVERIFY(!QFileInfo::exists(
        store.absolutePath(QStringLiteral("data/B/y.tif.part"))));
    // A save after a move records it and forgets the journal.
    QVERIFY(store.move(QStringLiteral("data/B"), QStringLiteral("data"),
                       QStringLiteral("C"), &error));
    QVERIFY(store.save(projectWith(QStringLiteral("data/C/x.tif")), &error));
    QVERIFY(!QFileInfo::exists(
        QDir(store.projectDir()).filePath(QStringLiteral(".journal.json"))));
    store.close();
    // A journal whose move never happened changes nothing.
    QVERIFY(writeFile(QDir(QFileInfo(*file).absolutePath())
                          .filePath(QStringLiteral(".journal.json")),
                      "[{\"from\": \"data/C\", \"to\": \"data/D\"}]"));
    QVERIFY2(store.open(*file, &error), qPrintable(error));
    const std::optional<ts::Project> unchanged = store.load(&error);
    QCOMPARE(unchanged ? pathIn(*unchanged) : QString(),
             QStringLiteral("data/C/x.tif"));
  }

  void trashAndBackups()
  {
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Backups"), ts::Project(), &error);
    if (!file) {
      QFAIL(qPrintable(error));
    }
    ts::ProjectStore store;
    QVERIFY2(store.open(*file, &error), qPrintable(error));
    const QString kml = QStringLiteral("data/Roads/doc.kml");
    const QString tif = QStringLiteral("data/ortho.tif");
    QVERIFY(writeFile(store.absolutePath(kml), "<kml>first</kml>"));
    QVERIFY(writeFile(store.absolutePath(tif), "pixels"));
    ts::Project project = projectWith(tif);
    QJsonObject entry;
    entry.insert(QStringLiteral("path"), kml);
    project.kml.append(entry);
    QVERIFY(store.save(project, &error));
    QVERIFY(store.backups().empty());
    QVERIFY2(store.backup(utc(10, 0), false, &error), qPrintable(error));
    QCOMPARE(store.backups().size(), std::size_t{1});
    // Not due again until the interval is over, unless forced.
    QVERIFY(store.backup(utc(10, 5), false, &error));
    QCOMPARE(store.backups().size(), std::size_t{1});
    QVERIFY(store.backup(utc(10, 6), true, &error));
    QCOMPARE(store.backups().size(), std::size_t{2});
    const QString first = store.backups().back().id;
    QCOMPARE(store.backups().back().timeUtc, utc(10, 0));
    // Edits after it: the KML is replaced, the imagery removed.
    {
      QSaveFile edited(store.absolutePath(kml));
      QVERIFY(edited.open(QIODevice::WriteOnly));
      edited.write("<kml>second</kml>");
      QVERIFY(edited.commit());
    }
    QVERIFY2(store.trash(tif, &error), qPrintable(error));
    QVERIFY(!QFileInfo::exists(store.absolutePath(tif)));
    QVERIFY(store.save(ts::Project(), &error));
    // The backup keeps the trashed file, so reopening doesn't delete it.
    store.close();
    QVERIFY2(store.open(*file, &error), qPrintable(error));
    QVERIFY(!QDir(QDir(store.projectDir()).filePath(QStringLiteral(".trash")))
                 .entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)
                 .isEmpty());
    // Restored: the project file, the KML as it was, the imagery back.
    QVERIFY2(store.restoreBackup(first, &error), qPrintable(error));
    const std::optional<ts::Project> restored = store.load(&error);
    QCOMPARE(restored ? pathIn(*restored) : QString(), tif);
    QCOMPARE(readFile(store.absolutePath(kml)), QByteArray("<kml>first</kml>"));
    QCOMPARE(readFile(store.absolutePath(tif)), QByteArray("pixels"));
    // The restore took a backup of what was there, so it can be undone.
    QCOMPARE(store.backups().size(), std::size_t{3});
    QVERIFY(!store.restoreBackup(QStringLiteral("nonsense"), &error));
    QVERIFY(!store.restoreBackup(QStringLiteral("../x"), &error));
    // Only so many are kept, the newest.
    for (int32_t i = 0; i < ts::ProjectStore::backupsKept + 3; ++i) {
      QVERIFY(store.backup(utc(11 + i / 6, (i % 6) * 10), false, &error));
    }
    const std::vector<ts::ProjectBackup> kept = store.backups();
    QCOMPARE(kept.size(),
             static_cast<std::size_t>(ts::ProjectStore::backupsKept));
    QVERIFY(kept.front().timeUtc > kept.back().timeUtc);
    // With no backup needing it, trashed data goes when the project opens.
    QVERIFY(store.trash(tif, &error));
    QVERIFY(store.save(ts::Project(), &error));
    for (const ts::ProjectBackup& backup : store.backups()) {
      QVERIFY(QDir(QDir(store.projectDir())
                       .filePath(QStringLiteral(".backups/") + backup.id))
                  .removeRecursively());
    }
    store.close();
    QVERIFY2(store.open(*file, &error), qPrintable(error));
    QVERIFY(QDir(QDir(store.projectDir()).filePath(QStringLiteral(".trash")))
                .entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot)
                .isEmpty());
    QVERIFY(!store.trash(QStringLiteral("data/missing"), &error));
  }

  void copyOfProject()
  {
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Original"), ts::Project(), &error);
    if (!file) {
      QFAIL(qPrintable(error));
    }
    const QString dir = QFileInfo(*file).absolutePath();
    QVERIFY(writeFile(QDir(dir).filePath(QStringLiteral("data/A/doc.kml")),
                      "<kml/>"));
    QVERIFY(QDir(dir).mkpath(QStringLiteral("data/Empty")));
    QVERIFY(
        writeFile(QDir(dir).filePath(QStringLiteral(".trash/x.path")), "x"));
    const std::optional<QString> copy = ts::ProjectStore::copyProject(
        dir, parent.path(), QStringLiteral("Copy"),
        projectWith(QStringLiteral("data/A/doc.kml")), &error);
    if (!copy) {
      QFAIL(qPrintable(error));
    }
    const QString copyDir = QFileInfo(*copy).absolutePath();
    QCOMPARE(readFile(QDir(copyDir).filePath(QStringLiteral("data/A/doc.kml"))),
             QByteArray("<kml/>"));
    QVERIFY(QFileInfo(QDir(copyDir).filePath(QStringLiteral("data/Empty")))
                .isDir());
    // Only the data: not the trash, backups or lock.
    QVERIFY(
        !QFileInfo::exists(QDir(copyDir).filePath(QStringLiteral(".trash"))));
    const std::optional<ts::Project> loaded = ts::loadProject(*copy, &error);
    QCOMPARE(loaded ? loaded->name : QString(), QStringLiteral("Copy"));
    QCOMPARE(loaded ? pathIn(*loaded) : QString(),
             QStringLiteral("data/A/doc.kml"));
    // Refused as a new project is: nothing left behind.
    QVERIFY(!ts::ProjectStore::copyProject(
        dir, QDir(dir).filePath(QStringLiteral("data")), QStringLiteral("In"),
        ts::Project(), &error));
    QVERIFY(!QFileInfo::exists(QDir(dir).filePath(QStringLiteral("data/In"))));
  }

  void folderSyncMovesData()
  {
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Sync"), ts::Project(), &error);
    ts::ProjectStore store;
    if (!file || !store.open(*file, &error)) {
      QFAIL(qPrintable(error));
    }
    const QDir project(store.projectDir());
    QImage image(4, 4, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(project.filePath(QStringLiteral("data/map.png"))));
    QVERIFY(writeFile(project.filePath(QStringLiteral("data/map.pgw")),
                      "0.25\n0\n0\n-0.25\n-10\n50\n"));
    ts::LayerTreeModel model;
    model.setProjectRoot(QStringLiteral("Sync"));
    const QModelIndex root = model.projectRoot();
    const QPersistentModelIndex layer =
        model.addLayer(fileLayer(QStringLiteral("data/map.png")));
    const QPersistentModelIndex linked = model.addLayer(
        fileLayer(parent.filePath(QStringLiteral("elsewhere.png"))), root, 1);
    const QPersistentModelIndex folder =
        model.addCollection(QStringLiteral("Survey"), root, 2);
    ts::ProjectFolderSync sync(&model);
    sync.setStore(&store);
    QSignalSpy moved(&sync, &ts::ProjectFolderSync::moved);
    QSignalSpy paths(&sync, &ts::ProjectFolderSync::pathsMoved);
    QSignalSpy failed(&sync, &ts::ProjectFolderSync::failed);

    // Into a folder with no folder on disk yet: made, the file and the one
    // that goes with it moved there.
    QVERIFY(model.moveNode(layer, folder, 0));
    QCOMPARE(model.data(folder, ts::LayerTreeModel::DirRole).toString(),
             QStringLiteral("data/Survey"));
    QVERIFY(QFileInfo::exists(
        project.filePath(QStringLiteral("data/Survey/map.png"))));
    QVERIFY(QFileInfo::exists(
        project.filePath(QStringLiteral("data/Survey/map.pgw"))));
    QVERIFY(
        !QFileInfo::exists(project.filePath(QStringLiteral("data/map.png"))));
    QCOMPARE(layerPath(model, layer), QStringLiteral("data/Survey/map.png"));
    QCOMPARE(moved.size(), 1);
    QCOMPARE(paths.size(), 1);
    QCOMPARE(paths.at(0).at(0).toString(), QStringLiteral("data/map.png"));
    QCOMPARE(paths.at(0).at(1).toString(),
             QStringLiteral("data/Survey/map.png"));

    // The folder renamed: its folder on disk too.
    QVERIFY(model.setData(folder, QStringLiteral("Roads")));
    QCOMPARE(model.data(folder, ts::LayerTreeModel::DirRole).toString(),
             QStringLiteral("data/Roads"));
    QCOMPARE(layerPath(model, layer), QStringLiteral("data/Roads/map.png"));
    QVERIFY(QFileInfo::exists(
        project.filePath(QStringLiteral("data/Roads/map.png"))));
    QCOMPARE(moved.size(), 2);

    // The folder moved into another: nested on disk.
    const QPersistentModelIndex region =
        model.addCollection(QStringLiteral("Region"), root, 0);
    QVERIFY(model.moveNode(folder, region, 0));
    QCOMPARE(model.data(folder, ts::LayerTreeModel::DirRole).toString(),
             QStringLiteral("data/Region/Roads"));
    QCOMPARE(layerPath(model, layer),
             QStringLiteral("data/Region/Roads/map.png"));
    QVERIFY(QFileInfo::exists(
        project.filePath(QStringLiteral("data/Region/Roads/map.pgw"))));

    // A linked file, and moves within a folder: nothing on disk.
    QVERIFY(model.moveNode(linked, region, 0));
    QCOMPARE(layerPath(model, linked),
             parent.filePath(QStringLiteral("elsewhere.png")));
    QVERIFY(model.moveNode(linked, region, 1));
    QCOMPARE(moved.size(), 3);
    QVERIFY(failed.isEmpty());

    // A move that fails on disk (a file is where the folder would be) is
    // undone and said.
    QVERIFY(writeFile(project.filePath(QStringLiteral("data/blocked")), "x"));
    const QPersistentModelIndex blocked =
        model.addCollection(QStringLiteral("Blocked"), root, 0);
    QVERIFY(model.setData(blocked, QStringLiteral("data/blocked/inside"),
                          ts::LayerTreeModel::DirRole));
    QVERIFY(model.moveNode(layer, blocked, 0));
    QCOMPARE(failed.size(), 1);
    QCoreApplication::processEvents();
    QCOMPARE(layer.parent(), QModelIndex(folder));
    QCOMPARE(layerPath(model, layer),
             QStringLiteral("data/Region/Roads/map.png"));
    QVERIFY(QFileInfo::exists(
        project.filePath(QStringLiteral("data/Region/Roads/map.png"))));

    // With no project, nothing.
    sync.setStore(nullptr);
    QVERIFY(model.setData(folder, QStringLiteral("Paths")));
    QCOMPARE(model.data(folder, ts::LayerTreeModel::DirRole).toString(),
             QStringLiteral("data/Region/Roads"));
  }

  void pathsRelativeOnDisk()
  {
    // The program works with absolute paths; the project file keeps the
    // project's own data relative to its folder.
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Paths"), ts::Project(), &error);
    ts::ProjectStore store;
    if (!file || !store.open(*file, &error)) {
      QFAIL(qPrintable(error));
    }
    const QString own = store.absolutePath(QStringLiteral("data/a/x.tif"));
    const QString linked = parent.filePath(QStringLiteral("elsewhere.tif"));
    QJsonObject source;
    source.insert(QStringLiteral("path"), own);
    QJsonObject other;
    other.insert(QStringLiteral("path"), linked);
    other.insert(QStringLiteral("url"), QStringLiteral("https://x.invalid/"));
    QJsonArray layers;
    layers.append(source);
    layers.append(other);
    const QJsonArray relative = store.relativePaths(layers).toArray();
    QCOMPARE(relative.at(0).toObject().value(QStringLiteral("path")).toString(),
             QStringLiteral("data/a/x.tif"));
    QCOMPARE(relative.at(1).toObject().value(QStringLiteral("path")).toString(),
             linked);
    QCOMPARE(store.absolutePaths(relative).toArray(), layers);
    // The project file itself isn't data: kept as it is.
    QJsonObject projectFile;
    projectFile.insert(QStringLiteral("path"), *file);
    QCOMPARE(store.relativePaths(projectFile).toObject(), projectFile);
  }

  void folderSyncAbsolutePaths()
  {
    // Layers with absolute paths into the project's data move as well.
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Abs"), ts::Project(), &error);
    ts::ProjectStore store;
    if (!file || !store.open(*file, &error)) {
      QFAIL(qPrintable(error));
    }
    QVERIFY(writeFile(store.absolutePath(QStringLiteral("data/x.tle")), "x"));
    ts::LayerTreeModel model;
    model.setProjectRoot(QStringLiteral("Abs"));
    const QPersistentModelIndex layer = model.addLayer(
        fileLayer(store.absolutePath(QStringLiteral("data/x.tle"))));
    const QPersistentModelIndex folder =
        model.addCollection(QStringLiteral("Sats"), model.projectRoot(), 1);
    ts::ProjectFolderSync sync(&model);
    sync.setStore(&store);
    QVERIFY(model.moveNode(layer, folder, 0));
    QCOMPARE(layerPath(model, layer),
             store.absolutePath(QStringLiteral("data/Sats/x.tle")));
    QVERIFY(QFileInfo::exists(
        store.absolutePath(QStringLiteral("data/Sats/x.tle"))));
    // Removed: to the trash.
    QVERIFY(model.removeNode(layer));
    QVERIFY(!QFileInfo::exists(
        store.absolutePath(QStringLiteral("data/Sats/x.tle"))));
  }

  void folderAsProject()
  {
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Whole"), ts::Project(), &error);
    if (!file) {
      QFAIL(qPrintable(error));
    }
    const QString dir = QFileInfo(*file).absolutePath();
    QVERIFY(writeFile(
        QDir(dir).filePath(QStringLiteral("data/Survey/Roads/doc.kml")),
        "<kml/>"));
    QVERIFY(
        writeFile(QDir(dir).filePath(QStringLiteral("data/Other/x.kml")), "x"));
    ts::Project project =
        projectWith(QStringLiteral("data/Survey/Roads/doc.kml"));
    const std::optional<QString> out = ts::ProjectStore::copyFolderAsProject(
        dir, QStringLiteral("data/Survey"), parent.path(),
        QStringLiteral("Out"), project, &error);
    if (!out) {
      QFAIL(qPrintable(error));
    }
    const QString outDir = QFileInfo(*out).absolutePath();
    // The folder's data is the new project's data; nothing else came.
    QCOMPARE(
        readFile(QDir(outDir).filePath(QStringLiteral("data/Roads/doc.kml"))),
        QByteArray("<kml/>"));
    QVERIFY(!QFileInfo::exists(
        QDir(outDir).filePath(QStringLiteral("data/Other"))));
    const std::optional<ts::Project> loaded = ts::loadProject(*out, &error);
    QCOMPARE(loaded ? pathIn(*loaded) : QString(),
             QStringLiteral("data/Roads/doc.kml"));
    QCOMPARE(loaded ? loaded->name : QString(), QStringLiteral("Out"));
    // A folder with no data: an empty data folder.
    const std::optional<QString> empty = ts::ProjectStore::copyFolderAsProject(
        dir, QString(), parent.path(), QStringLiteral("Empty"), ts::Project(),
        &error);
    if (!empty) {
      QFAIL(qPrintable(error));
    }
    QVERIFY(QDir(QDir(QFileInfo(*empty).absolutePath())
                     .filePath(QStringLiteral("data")))
                .isEmpty());
    // movedPaths: only whole names.
    bool changed = false;
    QJsonObject paths;
    paths.insert(QStringLiteral("path"), QStringLiteral("data/Survey2/a"));
    paths.insert(QStringLiteral("dir"), QStringLiteral("data/Survey"));
    const QJsonObject moved =
        ts::ProjectStore::movedPaths(paths, QStringLiteral("data/Survey"),
                                     QStringLiteral("data"), &changed)
            .toObject();
    QVERIFY(changed);
    QCOMPARE(moved.value(QStringLiteral("path")).toString(),
             QStringLiteral("data/Survey2/a"));
    QCOMPARE(moved.value(QStringLiteral("dir")).toString(),
             QStringLiteral("data"));
  }

  // Thread safety: copyInto() and the static helpers are reentrant; many
  // threads copy into their own folders and into one shared folder.
  void concurrentOwnInstances()
  {
    QTemporaryDir dir;
    const QString source = dir.filePath(QStringLiteral("source.tif"));
    constexpr int32_t sourceBytes = 64 * 1024;
    QVERIFY(writeFile(source, QByteArray(sourceBytes, 's')));
    const QString shared = dir.filePath(QStringLiteral("shared"));
    const int32_t failures = ts::test::runConcurrently(
        ts::test::concurrentThreadCount, [&](int32_t index) {
          QString error;
          const QString own = dir.filePath(QStringLiteral("own%1").arg(index));
          const std::optional<QString> mine =
              ts::ProjectStore::copyInto({source}, own, {}, &error);
          const std::optional<QString> theirs =
              ts::ProjectStore::copyInto({source}, shared, {}, &error);

          return mine && theirs &&
                 ts::ProjectStore::diskName(QStringLiteral("a:b")) ==
                     QStringLiteral("a_b") &&
                 QFileInfo(QDir(own).filePath(*mine)).size() == sourceBytes;
        });
    QCOMPARE(failures, 0);
    // Every thread's copy in the shared folder has its own name.
    QCOMPARE(static_cast<int64_t>(QDir(shared).entryList(QDir::Files).size()),
             static_cast<int64_t>(ts::test::concurrentThreadCount));
  }

  // Performance: a backup links files rather than copying them.
  void benchmarkBackup()
  {
    QTemporaryDir parent;
    QString error;
    const std::optional<QString> file = ts::ProjectStore::create(
        parent.path(), QStringLiteral("Bench"), ts::Project(), &error);
    if (!file) {
      QFAIL(qPrintable(error));
    }
    ts::ProjectStore store;
    QVERIFY2(store.open(*file, &error), qPrintable(error));
    for (int32_t i = 0; i < 200; ++i) {
      QVERIFY(writeFile(
          store.absolutePath(
              QStringLiteral("data/F%1/doc%2.kml").arg(i % 10).arg(i)),
          QByteArray(4096, 'k')));
    }
    int32_t minute = 0;
    QBENCHMARK
    {
      QVERIFY(store.backup(utc(0, 0).addSecs(int64_t{3600} * minute++), false,
                           &error));
    }
  }
};

QTEST_GUILESS_MAIN(TestProject)
#include "tst_project.moc"
