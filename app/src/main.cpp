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
 * Program entry point: translators, command line and the main window.
 */
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QIcon>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QStatusBar>
#include <QTimer>
#include <QTranslator>

#include "mainwindow.h"
#include "startupmeasurement.h"
#include "ts/base/buildinfo.h"
#include "ts/deps/dependencies.h"
#include "ts/gl/glprobe.h"
#include "ts/i18n/pseudotranslator.h"
#include "ts/i18n/translationloader.h"

namespace
{

/** Exit codes, documented in docs/testing.md. */
enum ExitCode {
  ExitOk = 0,
  ExitFailure = 1,
  ExitUsage = 2,
};

/**
 * Looks for @p name in argv before QApplication exists. Some settings
 * (software OpenGL, the locale) must be known before the application object
 * or the translated --help text is created.
 */
const char* findArgument(int32_t argc, char** argv, const char* name,
                         bool wantsValue)
{
  const std::size_t length = std::strlen(name);
  for (int32_t i = 1; i < argc; ++i) {
    if (argv[i] == nullptr || std::strncmp(argv[i], name, length) != 0) {
      continue;
    }
    const char rest = argv[i][length];
    if (rest == '\0') {
      if (!wantsValue) {
        return argv[i];
      }
      return i + 1 < argc ? argv[i + 1] : nullptr;
    }
    if (rest == '=' && wantsValue) {
      return argv[i] + length + 1;
    }
  }
  return nullptr;
}

bool writeJson(const QJsonObject& object, const QString& target)
{
  const QByteArray json = QJsonDocument(object).toJson(QJsonDocument::Indented);
  if (target == QLatin1String("-")) {
    const std::size_t size = static_cast<std::size_t>(json.size());
    return std::fwrite(json.constData(), 1, size, stdout) == size &&
           std::fflush(stdout) == 0;
  }
  QFile file(target);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
    return false;
  }
  return file.write(json) == json.size();
}

int32_t runGlCheck()
{
  const ts::GlProbeResult probe = ts::probeOpenGl(3, 3);
  QJsonObject object;
  object.insert(QStringLiteral("ok"), probe.ok);
  object.insert(QStringLiteral("major"), probe.majorVersion);
  object.insert(QStringLiteral("minor"), probe.minorVersion);
  object.insert(QStringLiteral("core_profile"), probe.coreProfile);
  object.insert(QStringLiteral("vendor"), probe.vendor);
  object.insert(QStringLiteral("renderer"), probe.renderer);
  object.insert(QStringLiteral("version"), probe.version);
  object.insert(QStringLiteral("software"), probe.softwareRenderer);
  object.insert(QStringLiteral("platform"), QGuiApplication::platformName());
  if (!probe.ok) {
    object.insert(QStringLiteral("error"), probe.errorString);
  }
  writeJson(object, QStringLiteral("-"));
  return probe.ok ? ExitOk : ExitFailure;
}

} // namespace

int32_t main(int32_t argc, char* argv[])
{
  QElapsedTimer sinceMain;
  sinceMain.start();

  if (findArgument(argc, argv, "--software-gl", false) != nullptr) {
    QCoreApplication::setAttribute(Qt::AA_UseSoftwareOpenGL);
#ifdef Q_OS_WIN
    // The Mesa bundled as opengl32sw.dll picks its Gallium driver itself
    // unless told, and on a machine with a GPU that may be a hardware one
    // (D3D12, Zink) rather than llvmpipe: not what was asked for, and
    // never tested. CI and the installer test ran with
    // GALLIUM_DRIVER=llvmpipe set, so set it here too. Before
    // QApplication: Mesa reads it when the first context is made. A value
    // the user set wins.
    if (!qEnvironmentVariableIsSet("GALLIUM_DRIVER")) {
      qputenv("GALLIUM_DRIVER", QByteArrayLiteral("llvmpipe"));
    }
#endif
  }
  QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
  QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
  QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif

  QApplication app(argc, argv);
  QCoreApplication::setOrganizationName(QStringLiteral("Terra Soar"));
  QCoreApplication::setApplicationName(QStringLiteral("terrasoar"));
  QCoreApplication::setApplicationVersion(ts::buildInfo().version);
  // The window icon, and the desktop entry it belongs to (Wayland and
  // desktops match windows to their launcher by it).
  QIcon icon;
  for (const int32_t size : {16, 24, 32, 48, 64, 128, 256}) {
    icon.addFile(QStringLiteral(":/icons/terrasoar-%1.png").arg(size));
  }
  QApplication::setWindowIcon(icon);
  // PROJ's database where the packages put it: share/proj next to the
  // program (Windows) or beside its bin directory (AppImage). Elsewhere
  // PROJ's own places stand.
  const QDir programDir(QCoreApplication::applicationDirPath());
  for (const QString& candidate :
       {QStringLiteral("share/proj"), QStringLiteral("../share/proj")}) {
    if (ts::useProjData(QDir::cleanPath(programDir.filePath(candidate)))) {
      break;
    }
  }
  QGuiApplication::setDesktopFileName(
      QStringLiteral("io.github.marutan.TerraSoar"));

  // Translators go in before any user-visible text is created.
  const char* localeArgument = findArgument(argc, argv, "--locale", true);
  const QLocale locale = localeArgument
                             ? QLocale(QString::fromLocal8Bit(localeArgument))
                             : QLocale::system();
  QTranslator translator;
  if (!ts::loadTranslation(translator, locale).isEmpty()) {
    QCoreApplication::installTranslator(&translator);
  }
  std::unique_ptr<ts::PseudoTranslator> pseudoTranslator;
  if (findArgument(argc, argv, "--pseudo-locale", false) != nullptr) {
    pseudoTranslator = std::make_unique<ts::PseudoTranslator>();
    QCoreApplication::installTranslator(pseudoTranslator.get());
  }
  QGuiApplication::setApplicationDisplayName(ts::programName());

  QCommandLineParser parser;
  parser.setApplicationDescription(
      QCoreApplication::translate("main", "A 3D globe and 2D map viewer."));
  parser.addHelpOption();
  parser.addVersionOption();
  const QCommandLineOption localeOption(
      QStringLiteral("locale"),
      QCoreApplication::translate(
          "main", "Use the translation for <locale> instead of the system "
                  "language."),
      QCoreApplication::translate("main", "locale"));
  const QCommandLineOption pseudoOption(
      QStringLiteral("pseudo-locale"),
      QCoreApplication::translate(
          "main", "Show every text in a generated test language."));
  const QCommandLineOption softwareGlOption(
      QStringLiteral("software-gl"),
      QCoreApplication::translate("main", "Use software OpenGL rendering."));
  const QCommandLineOption glCheckOption(
      QStringLiteral("gl-check"),
      QCoreApplication::translate(
          "main", "Check that an OpenGL 3.3 context can be created, print "
                  "the result as JSON and exit."));
  const QCommandLineOption smokeOption(
      QStringLiteral("smoke-test"),
      QCoreApplication::translate(
          "main", "Open the main window, close it again and exit."));
  const QCommandLineOption measureOption(
      QStringLiteral("measure"),
      QCoreApplication::translate(
          "main", "Measure start-up time and memory, write them as JSON to "
                  "<file> (- for standard output) and exit."),
      QCoreApplication::translate("main", "file"));
  const QCommandLineOption idleOption(
      QStringLiteral("idle-seconds"),
      QCoreApplication::translate(
          "main", "With --measure: stay idle for <seconds> after start-up "
                  "and report the CPU used meanwhile."),
      QCoreApplication::translate("main", "seconds"), QStringLiteral("0"));
  parser.addOption(localeOption);
  parser.addOption(pseudoOption);
  parser.addOption(softwareGlOption);
  parser.addOption(glCheckOption);
  parser.addOption(smokeOption);
  parser.addOption(measureOption);
  parser.addOption(idleOption);
  parser.addPositionalArgument(
      QStringLiteral("file"),
      QCoreApplication::translate(
          "main", "Project to open, or KML or KMZ file to add to it."),
      QCoreApplication::translate("main", "[file…]"));
  parser.process(app);

  if (parser.isSet(glCheckOption)) {
    return runGlCheck();
  }

  bool idleOk = false;
  const int32_t idleS = parser.value(idleOption).toInt(&idleOk);
  if (!idleOk || idleS < 0) {
    // Nothing useful to do if stderr itself fails.
    static_cast<void>(std::fputs(
        qPrintable(QCoreApplication::translate(
            "main", "--idle-seconds needs a whole number of seconds.\n")),
        stderr));
    return ExitUsage;
  }

  ts::MainWindow window;
  // Each file given: a project, or KML and KMZ files added to it. A
  // project given is opened instead of the one used last.
  const QStringList files = parser.positionalArguments();
  const bool projectGiven =
      std::any_of(files.begin(), files.end(), [](const QString& file) {
        return file.endsWith(QLatin1String(".terrasoar"), Qt::CaseInsensitive);
      });
  if (!projectGiven) {
    QString message;
    window.openStartupProject(&message);
    if (!message.isEmpty()) {
      window.statusBar()->showMessage(message, 20000);
    }
  }
  for (const QString& file : files) {
    QString error;
    if (!window.openFile(file, &error)) {
      static_cast<void>(
          std::fputs(qPrintable(error + QLatin1Char('\n')), stderr));
      return ExitFailure;
    }
  }

  std::unique_ptr<ts::StartupMeasurement> measurement;
  if (parser.isSet(measureOption)) {
    const QString target = parser.value(measureOption);
    measurement =
        std::make_unique<ts::StartupMeasurement>(sinceMain, &window, idleS);
    // Idle means no input and no loading: wait for the base pack check
    // and for tiles (from disk or a server) before measuring it.
    measurement->setBackgroundBusy([&window]() {
      return window.basePackState() ==
                 ts::MainWindow::BasePackState::Checking ||
             window.isLoadingTiles();
    });
    measurement->setStateReport([&window]() { return window.stateReport(); });
    QObject::connect(measurement.get(), &ts::StartupMeasurement::finished,
                     &window, [&window, &measurement, target]() {
                       if (!writeJson(measurement->result(), target)) {
                         QCoreApplication::exit(ExitFailure);
                         return;
                       }
                       window.close();
                     });
    measurement->start();
  }

  window.show();

  if (parser.isSet(smokeOption) && !measurement) {
    // Close through the normal path (closeEvent, lastWindowClosed) once the
    // event loop is running.
    QTimer::singleShot(0, &window, &QWidget::close);
  }

  return QApplication::exec();
}
