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

#include <array>
#include <cstdint>

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTcpServer>
#include <QTemporaryDir>
#include <QtTest>

#include "fixturepack.h"
#include "mockhttpserver.h"
#include "mockwms.h"
#include "ts/layers/layertreemodel.h"
#include "ts/layers/projectfile.h"
#include "ts/wms/wmssource.h"

namespace
{

/** Output and exit state of one run of the application. */
struct Run {
  bool finished = false;
  QProcess::ExitStatus status = QProcess::CrashExit;
  int32_t exitCode = -1;
  QByteArray out;
  QByteArray err;
};

/**
 * Runs the built terrasoar with @p arguments and waits up to @p timeoutMs.
 * With @p headless the offscreen platform is used, so no display is needed.
 */
Run runApp(const QStringList& arguments, bool headless = true,
           int32_t timeoutMs = 60000,
           const QProcessEnvironment& extra = QProcessEnvironment())
{
  QProcess process;
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert(extra);
  if (headless) {
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("offscreen"));
    // Truly headless: with a display set, the offscreen platform still
    // opens it for OpenGL (GLX), which loads the GL driver.
    env.remove(QStringLiteral("DISPLAY"));
    env.remove(QStringLiteral("WAYLAND_DISPLAY"));
  }
  process.setProcessEnvironment(env);
  process.start(QStringLiteral(TS_APP_PATH), arguments);
  Run run;
  if (!process.waitForStarted(timeoutMs)) {
    run.err = process.errorString().toUtf8();
    return run;
  }
  run.finished = process.waitForFinished(timeoutMs);
  if (!run.finished) {
    process.kill();
    process.waitForFinished();
  }
  run.status = process.exitStatus();
  run.exitCode = process.exitCode();
  run.out = process.readAllStandardOutput();
  run.err = process.readAllStandardError();
  return run;
}

/** Returns stderr lines that look like Qt runtime warnings. */
QStringList qtWarnings(const QByteArray& err)
{
  static const std::array<const char*, 6> markers = {
      "QObject::", "QWidget::", "QPainter::", "QOpenGL", "ASSERT", "Cannot "};
  QStringList found;
  const QList<QByteArray> lines = err.split('\n');
  for (const QByteArray& line : lines) {
    for (const char* marker : markers) {
      if (line.contains(marker)) {
        found << QString::fromUtf8(line);
        break;
      }
    }
  }
  return found;
}

QJsonObject parseJson(const QByteArray& out)
{
  QJsonParseError error;
  const QJsonDocument document = QJsonDocument::fromJson(out, &error);
  return error.error == QJsonParseError::NoError ? document.object()
                                                 : QJsonObject();
}

/** Writes a project with one WMS layer of the mock server at @p url. */
bool writeWmsProject(const QString& path, const QUrl& url, const QString& name)
{
  ts::WmsSource source;
  source.url = url;
  source.layers = QStringList{QStringLiteral("pattern")};
  source.styles = QStringList{QString()};
  source.title = name;
  source.attribution = QStringLiteral("Mock Agency");
  ts::LayerDefinition definition;
  definition.id = QStringLiteral("wms:smoke");
  definition.origin = ts::LayerOrigin::Catalogue;
  definition.type = ts::LayerType::Imagery;
  definition.name = name;
  definition.source = source.toJson();
  ts::LayerTreeModel model;
  model.addLayer(definition);
  ts::Project project;
  project.camera = ts::CameraPose{20.0, 10.0, 2.0e7, 0.0, 0.0};
  project.layers = model.toJson();
  QString error;
  return ts::saveProject(path, project, &error);
}

void verifyCleanExit(const Run& run)
{
  QVERIFY2(run.finished, run.err.constData());
  // A crash: show what it printed (a sanitizer report, a Qt fatal).
  QVERIFY2(run.status == QProcess::NormalExit, run.err.constData());
  QVERIFY2(run.exitCode == 0, run.err.constData());
  const QStringList warnings = qtWarnings(run.err);
  QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));
}

} // namespace

/**
 * Build smoke tests: the real executable starts headless, shows and closes
 * its window, and reports measurements.
 */
class TestSmoke : public QObject
{
  Q_OBJECT

  /**
   * The projects folder and the settings of the programs started: never
   * the user's own (the program makes its default project at start-up).
   */
  QTemporaryDir m_home;

private slots:
  void initTestCase()
  {
    QVERIFY(m_home.isValid());
    qputenv("TS_PROJECTS_DIR",
            QDir(m_home.path()).filePath(QStringLiteral("projects")).toUtf8());
    qputenv("TS_CONFIG_DIR",
            QDir(m_home.path()).filePath(QStringLiteral("config")).toUtf8());
  }

  void startsAndExitsCleanly()
  {
    verifyCleanExit(runApp({QStringLiteral("--smoke-test")}));
  }

  void startsWithPseudoLocale()
  {
    verifyCleanExit(runApp(
        {QStringLiteral("--smoke-test"), QStringLiteral("--pseudo-locale")}));
  }

  void startsWithOtherLocale()
  {
    verifyCleanExit(
        runApp({QStringLiteral("--smoke-test"), QStringLiteral("--locale"),
                QStringLiteral("de_DE")}));
  }

  void version()
  {
    const Run run = runApp({QStringLiteral("--version")});
    QCOMPARE(run.exitCode, 0);
    QVERIFY2(run.out.contains(TS_VERSION_STRING), run.out.constData());
  }

  void badArgumentIsUsageError()
  {
    const Run run =
        runApp({QStringLiteral("--measure"), QStringLiteral("-"),
                QStringLiteral("--idle-seconds"), QStringLiteral("soon")});
    QVERIFY(run.finished);
    QCOMPARE(run.exitCode, 2);
  }

  void measureReportsStartup()
  {
    const Run run = runApp({QStringLiteral("--measure"), QStringLiteral("-")});
    verifyCleanExit(run);
    const QJsonObject result = parseJson(run.out);
    QVERIFY2(!result.isEmpty(), run.out.constData());
    const double startupMs =
        result.value(QStringLiteral("startup_ms")).toDouble();
    const double residentBytes =
        result.value(QStringLiteral("resident_bytes")).toDouble();
    qInfo("start-up %.1f ms, resident %.1f MB", startupMs,
          residentBytes / (1024.0 * 1024.0));
    QVERIFY(startupMs > 0.0);
    QVERIFY(residentBytes > 0.0);
    QVERIFY(result.value(QStringLiteral("peak_resident_bytes")).toDouble() >=
            residentBytes);
    // The empty shell must leave nearly all of the 256 MB budget free.
    QVERIFY(residentBytes < 128.0 * 1024.0 * 1024.0);
  }

  void idleUsesNoCpu()
  {
    const Run run =
        runApp({QStringLiteral("--measure"), QStringLiteral("-"),
                QStringLiteral("--idle-seconds"), QStringLiteral("2")});
    verifyCleanExit(run);
    const QJsonObject result = parseJson(run.out);
    const double percent =
        result.value(QStringLiteral("idle_cpu_percent")).toDouble(-1.0);
    qInfo("idle CPU %.2f%%", percent);
    QVERIFY(percent >= 0.0);
    QVERIFY2(percent < 5.0, run.out.constData());
  }

  /**
   * The application with its globe view on the real platform: opens,
   * draws and closes without warnings. Skipped without OpenGL 3.3 unless
   * TS_REQUIRE_GL=1.
   */
  void startsWithGlobe()
  {
    const Run glCheck = runApp({QStringLiteral("--gl-check")}, false);
    if (glCheck.exitCode != 0 &&
        qEnvironmentVariableIntValue("TS_REQUIRE_GL") == 0) {
      QSKIP("No OpenGL 3.3 here; set TS_REQUIRE_GL=1 to fail instead.");
    }
    const Run run = runApp({QStringLiteral("--smoke-test")}, false);
    QVERIFY2(run.finished, run.err.constData());
    // A crash: show what it printed (a sanitizer report, a Qt fatal).
    QVERIFY2(run.status == QProcess::NormalExit, run.err.constData());
    QCOMPARE(run.exitCode, 0);
    const QStringList warnings = qtWarnings(run.err);
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join(QLatin1Char('\n'))));
    QVERIFY2(!run.err.contains("Globe view:"), run.err.constData());
  }

  /**
   * Offline start: the application, on the real platform with the fixture
   * base pack and every proxy pointing at a closed port (so any network
   * access would fail), starts with the base layers on the globe: the
   * graticule and shoreline over Blue Marble, their sources credited, and
   * tiles drawn. Terra Soar has no network code yet (WMS comes in Phase 5);
   * this keeps it working offline once it has.
   */
  void offlineBaseLayers()
  {
    const Run glCheck = runApp({QStringLiteral("--gl-check")}, false);
    if (glCheck.exitCode != 0 &&
        qEnvironmentVariableIntValue("TS_REQUIRE_GL") == 0) {
      QSKIP("No OpenGL 3.3 here; set TS_REQUIRE_GL=1 to fail instead.");
    }
    const QTemporaryDir pack;
    ts::test::writeFixtureBasePack(pack.path());
    QProcessEnvironment offline;
    offline.insert(QStringLiteral("TS_BASEPACK_DIR"), pack.path());
    // A projects folder and settings of its own: it starts in a default
    // project made now, with the base layers.
    const QTemporaryDir projects;
    offline.insert(QStringLiteral("TS_PROJECTS_DIR"), projects.path());
    offline.insert(QStringLiteral("TS_CONFIG_DIR"), projects.path());
    for (const char* name : {"http_proxy", "https_proxy", "HTTP_PROXY",
                             "HTTPS_PROXY", "all_proxy", "ALL_PROXY"}) {
      offline.insert(QLatin1String(name),
                     QStringLiteral("http://127.0.0.1:9")); // discard port
    }
    offline.insert(QStringLiteral("no_proxy"), QString());
    const Run run =
        runApp({QStringLiteral("--measure"), QStringLiteral("-"),
                QStringLiteral("--idle-seconds"), QStringLiteral("2")},
               false, 60000, offline);
    verifyCleanExit(run);
    const QJsonObject state =
        parseJson(run.out).value(QStringLiteral("state")).toObject();
    qInfo("%s",
          QJsonDocument(state).toJson(QJsonDocument::Compact).constData());
    QCOMPARE(state.value(QStringLiteral("base_pack")).toString(),
             QStringLiteral("ok"));
    QCOMPARE(
        state.value(QStringLiteral("layers")).toArray(),
        (QJsonArray{QStringLiteral("Graticule"), QStringLiteral("Shoreline"),
                    QStringLiteral("Blue Marble")}));
    QCOMPARE(state.value(QStringLiteral("attributions")).toArray().size(), 2);
    QCOMPARE(state.value(QStringLiteral("imagery_layers")).toInt(), 1);
    QCOMPARE(state.value(QStringLiteral("vector_layers")).toInt(), 2);
    QVERIFY(state.value(QStringLiteral("imagery_tiles_drawn")).toInt() > 0);
    QVERIFY(state.value(QStringLiteral("vector_tiles_drawn")).toInt() > 0);
  }

  /**
   * A project given on the command line opens at start-up: here one
   * saved in the 2D map view with the Miller projection, which the window
   * then shows, with tiles drawn and a scale bar.
   */
  void opensMapProject()
  {
    const Run glCheck = runApp({QStringLiteral("--gl-check")}, false);
    if (glCheck.exitCode != 0 &&
        qEnvironmentVariableIntValue("TS_REQUIRE_GL") == 0) {
      QSKIP("No OpenGL 3.3 here; set TS_REQUIRE_GL=1 to fail instead.");
    }
    // A copy: the program writes to the project it opens.
    QTemporaryDir copy;
    QVERIFY(QDir(copy.path()).mkdir(QStringLiteral("v3-map")));
    const QString project =
        copy.filePath(QStringLiteral("v3-map/v3-map.terrasoar"));
    QVERIFY(QFile::copy(
        QDir(QStringLiteral(TS_TEST_DATA_DIR))
            .filePath(QStringLiteral("projects/v3-map/v3-map.terrasoar")),
        project));
    const Run run =
        runApp({QStringLiteral("--measure"), QStringLiteral("-"),
                QStringLiteral("--idle-seconds"), QStringLiteral("1"), project},
               false);
    verifyCleanExit(run);
    const QJsonObject state =
        parseJson(run.out).value(QStringLiteral("state")).toObject();
    qInfo("%s",
          QJsonDocument(state).toJson(QJsonDocument::Compact).constData());
    QCOMPARE(state.value(QStringLiteral("view")).toString(),
             QStringLiteral("map"));
    QCOMPARE(state.value(QStringLiteral("projection")).toString(),
             QStringLiteral("miller"));
    QVERIFY(state.value(QStringLiteral("imagery_tiles_drawn")).toInt() > 0);
    QVERIFY(state.value(QStringLiteral("scale_bar"))
                .toString()
                .contains(QStringLiteral("km")));
  }

  void missingProjectIsAnError()
  {
    const Run run = runApp({QStringLiteral("--smoke-test"),
                            QStringLiteral("no-such-file.terrasoar")});
    QVERIFY(run.finished);
    // A crash: show what it printed (a sanitizer report, a Qt fatal).
    QVERIFY2(run.status == QProcess::NormalExit, run.err.constData());
    QCOMPARE(run.exitCode, 1);
    QVERIFY2(run.err.contains("no-such-file.terrasoar"), run.err.constData());
  }

  /**
   * A project with a WMS layer: the program fetches tiles from a local
   * mock server, draws them, credits the source and still goes idle.
   */
  void drawsWmsLayer()
  {
    const Run glCheck = runApp({QStringLiteral("--gl-check")}, false);
    if (glCheck.exitCode != 0 &&
        qEnvironmentVariableIntValue("TS_REQUIRE_GL") == 0) {
      QSKIP("No OpenGL 3.3 here; set TS_REQUIRE_GL=1 to fail instead.");
    }
    ts::test::MockHttpServer server(ts::test::mockWmsHandler(
        std::make_shared<ts::test::MockWmsBehaviour>()));
    const QTemporaryDir dir;
    const QString project =
        QDir(dir.path()).filePath(QStringLiteral("wms.terrasoar"));
    QVERIFY(writeWmsProject(project, server.url(QStringLiteral("/wms")),
                            QStringLiteral("Test pattern")));
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("XDG_CACHE_HOME"), dir.path());
    for (const char* name :
         {"http_proxy", "HTTP_PROXY", "all_proxy", "ALL_PROXY"}) {
      environment.insert(QLatin1String(name), QString());
    }
    const Run run =
        runApp({QStringLiteral("--measure"), QStringLiteral("-"),
                QStringLiteral("--idle-seconds"), QStringLiteral("1"), project},
               false, 60000, environment);
    verifyCleanExit(run);
    const QJsonObject state =
        parseJson(run.out).value(QStringLiteral("state")).toObject();
    qInfo("%s",
          QJsonDocument(state).toJson(QJsonDocument::Compact).constData());
    QCOMPARE(state.value(QStringLiteral("layers")).toArray(),
             QJsonArray{QStringLiteral("Test pattern")});
    QVERIFY(state.value(QStringLiteral("imagery_tiles_drawn")).toInt() > 0);
    QVERIFY(state.value(QStringLiteral("layer_problems")).toObject().isEmpty());
    QVERIFY(state.value(QStringLiteral("attributions"))
                .toArray()
                .contains(QStringLiteral("Mock Agency")));
    QVERIFY(ts::test::mockGetMapCount(server) > 0);
  }

  /**
   * The same with the server gone: the layer is reported offline, and the
   * program still settles and exits (failed tiles aren't asked for every
   * frame).
   */
  void wmsServerUnreachable()
  {
    const Run glCheck = runApp({QStringLiteral("--gl-check")}, false);
    if (glCheck.exitCode != 0 &&
        qEnvironmentVariableIntValue("TS_REQUIRE_GL") == 0) {
      QSKIP("No OpenGL 3.3 here; set TS_REQUIRE_GL=1 to fail instead.");
    }
    quint16 closedPort = 0;
    {
      QTcpServer probe;
      QVERIFY(probe.listen(QHostAddress::LocalHost, 0));
      closedPort = probe.serverPort();
    }
    const QTemporaryDir dir;
    const QString project =
        QDir(dir.path()).filePath(QStringLiteral("gone.terrasoar"));
    QVERIFY(writeWmsProject(
        project,
        QUrl(QStringLiteral("http://127.0.0.1:%1/wms").arg(closedPort)),
        QStringLiteral("Unreachable")));
    QProcessEnvironment environment;
    environment.insert(QStringLiteral("XDG_CACHE_HOME"), dir.path());
    const Run run =
        runApp({QStringLiteral("--measure"), QStringLiteral("-"),
                QStringLiteral("--idle-seconds"), QStringLiteral("1"), project},
               false, 90000, environment);
    verifyCleanExit(run);
    const QJsonObject state =
        parseJson(run.out).value(QStringLiteral("state")).toObject();
    qInfo("%s",
          QJsonDocument(state).toJson(QJsonDocument::Compact).constData());
    QCOMPARE(state.value(QStringLiteral("layer_problems")).toObject(),
             (QJsonObject{
                 {QStringLiteral("Unreachable"), QStringLiteral("offline")}}));
  }

  /**
   * Software-rendering smoke test: on the real platform (not offscreen),
   * the app creates an OpenGL 3.3 core context. CI runs this on Mesa
   * llvmpipe (Linux, under Xvfb) and on Qt's software OpenGL (Windows).
   */
  void createsOpenGl33Context()
  {
    QStringList arguments{QStringLiteral("--gl-check")};
#ifdef Q_OS_WIN
    if (qEnvironmentVariableIntValue("TS_EXPECT_SOFTWARE_GL") != 0) {
      arguments << QStringLiteral("--software-gl");
    }
#endif
    const Run run = runApp(arguments, false);
    const QJsonObject result = parseJson(run.out);
    qInfo("%s", run.out.trimmed().constData());
    if (run.exitCode != 0 &&
        qEnvironmentVariableIntValue("TS_REQUIRE_GL") == 0) {
      QSKIP("No OpenGL 3.3 here; set TS_REQUIRE_GL=1 to fail instead.");
    }
    QVERIFY2(run.finished && run.exitCode == 0, run.err.constData());
    QVERIFY(result.value(QStringLiteral("ok")).toBool());
    QVERIFY(result.value(QStringLiteral("core_profile")).toBool());
    if (qEnvironmentVariableIntValue("TS_EXPECT_SOFTWARE_GL") != 0) {
      QVERIFY2(result.value(QStringLiteral("software")).toBool(),
               run.out.constData());
    }
  }
};

QTEST_GUILESS_MAIN(TestSmoke)
#include "tst_smoke.moc"
