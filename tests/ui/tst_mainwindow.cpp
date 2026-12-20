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

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <utility>
#include <vector>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QColor>
#include <QComboBox>
#include <QDataStream>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QFont>
#include <QFontMetrics>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMetaEnum>
#include <QMimeData>
#include <QMouseEvent>
#include <QNetworkProxy>
#include <QPainter>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QShortcut>
#include <QSignalSpy>
#include <QSlider>
#include <QSpinBox>
#include <QStandardPaths>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QStyleOptionViewItem>
#include <QTabWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTimeZone>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QUrlQuery>
#include <QWheelEvent>
#include <QtTest>

#include "aboutdialog.h"
#include "addsatellitesdialog.h"
#include "addwebterraindialog.h"
#include "addwfsdialog.h"
#include "addwmsdialog.h"
#include "addwmtsdialog.h"
#include "addxyzdialog.h"
#include "adsbdialogs.h"
#include "aircraftlayers.h"
#include "aircraftpropertiesdialog.h"
#include "aircraftwindows.h"
#include "aisdialogs.h"
#include "appsettings.h"
#include "balloonwindow.h"
#include "clockwidget.h"
#include "elevationprofiledialog.h"
#include "featureinfowindow.h"
#include "fixturepack.h"
#include "globeview.h"
#include "helpwindow.h"
#include "kmlexport.h"
#include "kmllinks.h"
#include "kmlpropertiesdialog.h"
#include "labelimage.h"
#include "layertreedock.h"
#include "mainwindow.h"
#include "mockhttpserver.h"
#include "mockpacks.h"
#include "mockwfs.h"
#include "mockwms.h"
#include "mockwmts.h"
#include "navigationoverlay.h"
#include "newprojectdialog.h"
#include "newregiondialog.h"
#include "nightpropertiesdialog.h"
#include "offlineregionmanager.h"
#include "offlineregionsdialog.h"
#include "packmanager.h"
#include "packmanagerdialog.h"
#include "pictureprojection.h"
#include "projectautosaver.h"
#include "projectionsettingsdialog.h"
#include "satelliteinfowindow.h"
#include "satellitelayers.h"
#include "satellitelistdialog.h"
#include "satellitepropertiesdialog.h"
#include "themecolours.h"
#include "tilepropertiesdialog.h"
#include "timebar.h"
#include "timemodebox.h"
#include "ts/adsb/aircraftlayer.h"
#include "ts/ais/vessellayer.h"
#include "ts/elevation/webterrainprovider.h"
#include "ts/globe/layerstackdraws.h"
#include "ts/i18n/pseudotranslator.h"
#include "ts/kml/kmledit.h"
#include "ts/kml/kmlfeatureprovider.h"
#include "ts/kml/kmlreader.h"
#include "ts/kml/kmlwriter.h"
#include "ts/layers/layerdefinition.h"
#include "ts/layers/layertreemodel.h"
#include "ts/layers/projectfile.h"
#include "ts/network/networkclient.h"
#include "ts/network/regiontilesource.h"
#include "ts/network/tilediskcache.h"
#include "ts/orbits/elementsource.h"
#include "ts/orbits/orbitalelements.h"
#include "ts/orbits/satellitelayer.h"
#include "ts/orbits/sun.h"
#include "ts/packs/packmanifest.h"
#include "ts/project/projectstore.h"
#include "ts/projection/projection.h"
#include "ts/providers/geopackagefeatureprovider.h"
#include "ts/providers/providerregistry.h"
#include "ts/regions/offlineregionstore.h"
#include "ts/time/layertime.h"
#include "ts/time/programclock.h"
#include "ts/time/timeextent.h"
#include "ts/vector/vectorstyle.h"
#include "ts/wms/wmscapabilities.h"
#include "ts/wms/wmsimageryprovider.h"
#include "ts/wms/wmssource.h"
#include "ts/xyz/xyzsource.h"
#include "userguide.h"
#include "vectorpropertiesdialog.h"
#include "vessellayers.h"
#include "vesselwindows.h"
#include "wmscataloguefile.h"

namespace
{

QString withoutMnemonic(QString text)
{
  text.replace(QStringLiteral("&&"), QStringLiteral("\x01"));
  text.remove(QLatin1Char('&'));
  text.replace(QStringLiteral("\x01"), QStringLiteral("&"));
  return text;
}

/**
 * True for Qt's own menus, such as the menu bar's overflow ("»") menu that
 * appears while the window is laid out: no object name and no title. All
 * our menus have object names.
 */
bool isQtInternalMenu(const QMenu* menu)
{
  return menu != nullptr && menu->objectName().isEmpty() &&
         menu->title().isEmpty();
}

/** Object name, or class and parent chain for unnamed (Qt-internal) ones. */
QString describe(const QObject* object)
{
  if (!object->objectName().isEmpty()) {
    return object->objectName();
  }
  QString chain = QString::fromLatin1(object->metaObject()->className());
  for (const QObject* parent = object->parent(); parent != nullptr;
       parent = parent->parent()) {
    chain += QStringLiteral(" in ") +
             (parent->objectName().isEmpty()
                  ? QString::fromLatin1(parent->metaObject()->className())
                  : parent->objectName());
  }
  return chain;
}

/** Every user-visible string of @p window, labelled for error messages. */
QList<QPair<QString, QString>> visibleTexts(QWidget& window)
{
  QList<QPair<QString, QString>> texts;
  texts << qMakePair(QStringLiteral("window title"), window.windowTitle());
  const QList<QAction*> actions = window.findChildren<QAction*>();
  for (QAction* action : actions) {
    // Names that are data, not text (Quick Maps' services, as their
    // catalogues name them), say so.
    if (action->isSeparator() || isQtInternalMenu(action->menu()) ||
        action->property("ts_untranslated").toBool()) {
      continue;
    }
    const QString name =
        action->objectName().isEmpty() && !action->text().isEmpty()
            ? action->text()
            : describe(action);
    texts << qMakePair(name + QStringLiteral(" text"), action->text());
    if (!action->statusTip().isEmpty()) {
      texts << qMakePair(name + QStringLiteral(" status tip"),
                         action->statusTip());
    }
    if (!action->toolTip().isEmpty() &&
        action->toolTip() != withoutMnemonic(action->text())) {
      texts << qMakePair(name + QStringLiteral(" tool tip"), action->toolTip());
    }
  }
  const QList<QMenu*> menus = window.findChildren<QMenu*>();
  for (QMenu* menu : menus) {
    if (isQtInternalMenu(menu)) {
      continue;
    }
    texts << qMakePair(menu->objectName() + QStringLiteral(" title"),
                       menu->title());
  }
  const QList<QLabel*> labels = window.findChildren<QLabel*>();
  for (QLabel* label : labels) {
    // A label hidden while it has nothing to say (the download progress)
    // shows no text.
    if (label->isHidden() && label->text().isEmpty()) {
      continue;
    }
    texts << qMakePair(describe(label) + QStringLiteral(" text"),
                       label->text());
  }
  return texts;
}

void verifyAllPseudo(QWidget& window)
{
  const QList<QPair<QString, QString>> texts = visibleTexts(window);
  QVERIFY(texts.size() >= 8);
  for (const QPair<QString, QString>& text : texts) {
    QVERIFY2(ts::PseudoTranslator::isPseudoTranslated(text.second),
             qPrintable(QStringLiteral("untranslated %1: \"%2\"")
                            .arg(text.first, text.second)));
  }
}

/** Sends a mouse event of @p type at @p position with @p buttons held. */
void sendMouse(QWidget* widget, QEvent::Type type, QPointF position,
               Qt::MouseButton button, Qt::MouseButtons buttons)
{
  QMouseEvent event(type, position,
                    QPointF(widget->mapToGlobal(position.toPoint())), button,
                    buttons, Qt::NoModifier);
  QCoreApplication::sendEvent(widget, &event);
}

/** Returns the path in the source of layer @p nodeId of @p model. */
QString layerPathOf(const ts::LayerTreeModel& model, const QString& nodeId)
{
  return model.layerDefinition(model.indexOfId(nodeId))
      .source.value(QStringLiteral("path"))
      .toString();
}

/** Waits (at most 10 s) for @p window's copies into its project. */
bool waitForCopies(const ts::MainWindow& window)
{
  for (int32_t waited = 0; waited < 10000 && window.isCopyingData();
       waited += 50) {
    QTest::qWait(50);
  }
  return !window.isCopyingData();
}

/** Returns the bytes of the file at @p path (empty if it can't be read). */
QByteArray fileBytes(const QString& path)
{
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

/** Returns row @p row at the top of the tree (in the project entry). */
QModelIndex topRow(const ts::LayerTreeModel* model, int32_t row)
{
  return model->index(row, 0, model->projectRoot());
}

/** Returns the number of rows at the top of the tree. */
int32_t topCount(const ts::LayerTreeModel* model)
{
  return model->rowCount(model->projectRoot());
}

/**
 * Returns the top-level entry of the KML file whose name ends
 * @p fileName (a collection, found by its children's source), or an
 * invalid index.
 */
QModelIndex kmlFileEntry(const ts::LayerTreeModel& model,
                         const QString& fileName)
{
  for (int32_t row = 0; row < topCount(&model); ++row) {
    const QModelIndex file = topRow(&model, row);
    for (int32_t c = 0; c < model.rowCount(file); ++c) {
      if (model.layerDefinition(model.index(c, 0, file))
              .source.value(QStringLiteral("path"))
              .toString()
              .endsWith(fileName)) {
        return file;
      }
    }
  }
  return QModelIndex();
}

/** Returns the child of @p parent named @p name, or an invalid index. */
QModelIndex childNamed(const ts::LayerTreeModel& model,
                       const QModelIndex& parent, const QString& name)
{
  // The top of the tree: the project entry's.
  const QModelIndex in = parent.isValid() ? parent : model.projectRoot();
  for (int32_t row = 0; row < model.rowCount(in); ++row) {
    const QModelIndex child = model.index(row, 0, in);
    if (model.data(child).toString() == name) {
      return child;
    }
  }
  return QModelIndex();
}

/** Returns true if all @p view's icons and screen overlays are at @p opacity.
 */
bool paintedAt(const ts::GlobeView& view, double opacity)
{
  return std::all_of(view.billboards().begin(), view.billboards().end(),
                     [opacity](const ts::BillboardDraw& b) {
                       return std::abs(b.opacity - opacity) < 1e-9;
                     }) &&
         std::all_of(view.screenOverlays().begin(), view.screenOverlays().end(),
                     [opacity](const ts::ScreenOverlayDraw& s) {
                       return std::abs(s.opacity - opacity) < 1e-9;
                     });
}

/**
 * Returns true if @p now's alpha is @p was's times 0.4 or 0.5 (two files'
 * opacities), rounded.
 */
bool alphaScaled(const QColor& was, const QColor& now)
{
  return std::abs(now.alpha() - qRound(was.alpha() * 0.4)) <= 1 ||
         std::abs(now.alpha() - qRound(was.alpha() * 0.5)) <= 1;
}

/** Returns the window's globe view, skipping the test without OpenGL. */
/**
 * Saves what @p window shows as the project @p name in the folder @p dir
 * (Save Copy of Project As) and, if it had no project open, closes the
 * new one again so another window can open it. Returns its project file;
 * empty, with @p error set, on failure.
 */
QString saveAsProject(ts::MainWindow& window, const QString& dir,
                      const QString& name, QString* error)
{
  const bool hadProject = window.projectStore() != nullptr;
  if (!window.saveProjectCopy(dir, name, error)) {
    return QString();
  }
  if (!hadProject) {
    window.closeProject();
  }
  return QDir(dir).filePath(name + QLatin1Char('/') + name +
                            QStringLiteral(".terrasoar"));
}

ts::GlobeView* globeOf(ts::MainWindow& window)
{
  return window.findChild<ts::GlobeView*>(QStringLiteral("globeView"));
}

/**
 * Records what reaches a main window and its globe view while the view
 * should be idle (events that can make it draw, status bar messages, the
 * base pack check and tile loading), with the time and the frame count,
 * for a test to print when frames were drawn anyway.
 *
 * Recording must not change what it records: a slow call here would let
 * several update requests merge into one frame. So each entry is only a
 * few numbers, taken with cheap getters; the text is made at the end.
 */
class IdleWitness : public QObject
{
  Q_OBJECT

public:
  IdleWitness(ts::MainWindow& window, ts::GlobeView& globe)
      : m_window(window), m_globe(globe)
  {
    m_entries.reserve(256);
    m_clock.start();
    note(Entry::Start, QEvent::None, false);
    m_window.installEventFilter(this);
    m_globe.installEventFilter(this);
    connect(m_window.statusBar(), &QStatusBar::messageChanged, this,
            [this](const QString& message) {
              m_messages << message;
              note(Entry::StatusMessage, QEvent::None, false);
            });
  }

  ~IdleWitness() override
  {
    m_window.removeEventFilter(this);
    m_globe.removeEventFilter(this);
  }

  IdleWitness(const IdleWitness&) = delete;
  IdleWitness& operator=(const IdleWitness&) = delete;
  IdleWitness(IdleWitness&&) = delete;
  IdleWitness& operator=(IdleWitness&&) = delete;

  /**
   * Returns how often the main window was activated or deactivated. The
   * window system does that (another window taking the focus); each time
   * Qt repaints the whole window, the globe view included.
   */
  int32_t activationChanges() const
  {
    return static_cast<int32_t>(std::count_if(
        m_entries.begin(), m_entries.end(), [](const Entry& entry) {
          return entry.kind == Entry::Event &&
                 entry.event == QEvent::ActivationChange && !entry.onGlobe;
        }));
  }

  /** Returns the record, one line per entry, ending with the state now. */
  QString report()
  {
    note(Entry::End, QEvent::None, false);
    QStringList lines;
    int32_t message = 0;
    for (const Entry& entry : m_entries) {
      QString what;
      switch (entry.kind) {
      case Entry::Start:
        what = QStringLiteral("start");
        break;
      case Entry::End:
        what = QStringLiteral("end");
        break;
      case Entry::StatusMessage:
        what = QStringLiteral("status bar message \"%1\"")
                   .arg(m_messages.value(message++));
        break;
      case Entry::Event:
        what = QStringLiteral("%1 on %2")
                   .arg(QString::fromLatin1(
                            QMetaEnum::fromType<QEvent::Type>().valueToKey(
                                entry.event)),
                        entry.onGlobe ? QStringLiteral("globe view")
                                      : QStringLiteral("main window"));
        break;
      }
      lines << QStringLiteral("  %1 ms, frame %2, %3 (base pack %4, %5)")
                   .arg(entry.ms, 5)
                   .arg(entry.frames)
                   .arg(what, basePackName(entry.basePack),
                        entry.loading ? QStringLiteral("loading tiles")
                                      : QStringLiteral("not loading"));
    }
    return lines.join(QLatin1Char('\n'));
  }

protected:
  bool eventFilter(QObject* watched, QEvent* event) override
  {
    switch (event->type()) {
    case QEvent::Paint:
    case QEvent::UpdateRequest:
    case QEvent::UpdateLater:
    case QEvent::Resize:
    case QEvent::Move:
    case QEvent::Show:
    case QEvent::Hide:
    case QEvent::Expose:
    case QEvent::WindowActivate:
    case QEvent::WindowDeactivate:
    case QEvent::ActivationChange:
    case QEvent::PaletteChange:
    case QEvent::StyleChange:
    case QEvent::FontChange:
    case QEvent::LayoutRequest:
    case QEvent::WindowStateChange:
    case QEvent::Enter:
    case QEvent::Leave:
    case QEvent::HoverMove:
    case QEvent::MouseMove:
    case QEvent::Timer:
      note(Entry::Event, event->type(), watched == &m_globe);
      break;
    default:
      break;
    }
    return false;
  }

private:
  /** One thing that happened. */
  struct Entry {
    enum Kind { Start, End, StatusMessage, Event };
    Kind kind;
    QEvent::Type event;
    bool onGlobe;
    int64_t ms;
    int32_t frames;
    ts::MainWindow::BasePackState basePack;
    bool loading;
  };

  static QString basePackName(ts::MainWindow::BasePackState state)
  {
    switch (state) {
    case ts::MainWindow::BasePackState::Missing:
      return QStringLiteral("missing");
    case ts::MainWindow::BasePackState::Checking:
      return QStringLiteral("checking");
    case ts::MainWindow::BasePackState::Ok:
      return QStringLiteral("ok");
    case ts::MainWindow::BasePackState::Damaged:
      return QStringLiteral("damaged");
    }
    return QString();
  }

  void note(Entry::Kind kind, QEvent::Type event, bool onGlobe)
  {
    m_entries.push_back(
        Entry{kind, event, onGlobe, m_clock.elapsed(), m_globe.framesRendered(),
              m_window.basePackState(), m_globe.isLoadingTiles()});
  }

  ts::MainWindow& m_window;
  ts::GlobeView& m_globe;
  QElapsedTimer m_clock;
  std::vector<Entry> m_entries;
  QStringList m_messages;
};

/**
 * Waits until @p globe has drawn no frame for 300 ms (the frame for the last
 * tile can still be on its way on a slow software renderer). False if it is
 * still drawing after 10 s.
 */
bool waitUntilQuiet(const ts::GlobeView* globe)
{
  int32_t frames = globe->framesRendered();
  QElapsedTimer quiet;
  quiet.start();
  return QTest::qWaitFor(
      [&]() {
        if (globe->framesRendered() != frames) {
          frames = globe->framesRendered();
          quiet.restart();
        }
        return quiet.elapsed() >= 300;
      },
      10000);
}

/**
 * Presses @p dialog's F1 shortcut and returns true if the user guide opens
 * at @p target, in a window of the dialog's.
 */
bool helpKeyOpens(QDialog* dialog, const QString& target)
{
  QShortcut* f1 = nullptr;
  for (QShortcut* shortcut : dialog->findChildren<QShortcut*>()) {
    if (shortcut->key() == QKeySequence(QKeySequence::HelpContents)) {
      f1 = shortcut;
    }
  }
  if (f1 == nullptr) {
    return false;
  }
  dialog->show();
  emit f1->activated();
  const ts::HelpWindow* shown = dialog->findChild<ts::HelpWindow*>();
  const bool opened = shown != nullptr &&
                      shown->currentPage() == ts::userguide::pageUrl(target);
  dialog->hide();
  return opened;
}

/**
 * Runs Properties… from @p index's menu in @p dock, @p edit doing in the
 * dialog what the user would; false if the menu has no such action.
 */
bool runVectorProperties(
    ts::MainWindow& window, ts::LayerTreeDock& dock, const QModelIndex& index,
    const std::function<void(ts::VectorPropertiesDialog&)>& edit)
{
  QMenu* menu = dock.contextMenu(index);
  QAction* action =
      menu == nullptr
          ? nullptr
          : menu->findChild<QAction*>(QStringLiteral("vectorPropertiesAction"));
  if (action == nullptr) {
    return false;
  }
  QTimer::singleShot(0, &window, [&edit]() {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
      if (ts::VectorPropertiesDialog* dialog =
              qobject_cast<ts::VectorPropertiesDialog*>(widget)) {
        edit(*dialog);
      }
    }
  });
  action->trigger();
  return true;
}

} // namespace

/**
 * UI tests for the main window: opens and closes cleanly, and every string
 * is translatable and fits (checked with the pseudo-locale).
 */
namespace
{

/** The mean lightness of @p action's icon's drawn pixels; -1 if none. */
int32_t iconLightness(const QAction& action)
{
  const QImage image = action.icon().pixmap(32, 32).toImage();
  int64_t sum = 0;
  int64_t count = 0;
  for (int32_t y = 0; y < image.height(); ++y) {
    for (int32_t x = 0; x < image.width(); ++x) {
      const QColor colour = image.pixelColor(x, y);
      if (colour.alpha() > 200) {
        sum += colour.lightness();
        ++count;
      }
    }
  }
  return count == 0 ? -1 : static_cast<int32_t>(sum / count);
}

/** The feature named @p name in @p feature; null if none. */
const ts::KmlFeature* find(const ts::KmlFeature& feature, const QString& name)
{
  if (feature.name == name) {
    return &feature;
  }
  for (const ts::KmlFeature& child : feature.children) {
    const ts::KmlFeature* found = find(child, name);
    if (found != nullptr) {
      return found;
    }
  }
  return nullptr;
}

} // namespace

class TestMainWindow : public QObject
{
  Q_OBJECT

private:
  /** A base pack for every test, as an installed program has. */
  QTemporaryDir m_basePack;
  /** The projects folder (TS_PROJECTS_DIR): never the user's own. */
  QTemporaryDir m_projects;

  /**
   * kmlEditing(), continued: the tree's Add Folder on an entry in the
   * document adds a folder to the document, in that entry's folder, not
   * one to the project.
   */
  void treeAddFolderInKml(ts::MainWindow& window,
                          const ts::KmlEditDocument* document,
                          const QString& key)
  {
    ts::LayerTreeModel* model = window.layerModel();
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    if (dock == nullptr) {
      QFAIL("no layer dock");
    }
    // The placemark in folder "3" (adding it made the entries again).
    const QModelIndex placemark =
        model->index(0, 0, model->index(3, 0, topRow(model, 0)));
    QVERIFY(placemark.isValid());
    const int32_t topRows = model->rowCount(QModelIndex());
    QMenu* menu = dock->contextMenu(placemark);
    if (menu == nullptr) {
      QFAIL("no menu");
    }
    QAction* addFolder =
        menu->findChild<QAction*>(QStringLiteral("addTreeFolderAction"));
    if (addFolder == nullptr) {
      QFAIL("no Add Folder");
    }
    addFolder->trigger();
    QCOMPARE(model->rowCount(QModelIndex()), topRows);
    const ts::KmlFeature& inFolder = document->document().root.children.at(3);
    QCOMPARE(inFolder.children.size(), std::size_t{2});
    QCOMPARE(inFolder.children.at(1).kind, ts::KmlFeature::Kind::Folder);
    QCOMPARE(window.selectedKmlFeature().value_or(QString()),
             QStringLiteral("3.1"));
    // Gone again, so what follows is as it was.
    QVERIFY(window.undoKml());
    QCOMPARE(document->document().root.children.at(3).children.size(),
             std::size_t{1});
    // As before: the document's entry current, the placemark selected.
    dock->setCurrentIndex(topRow(model, 0));
    window.selectKmlFeature(key, QStringLiteral("3.0"));
  }

  /**
   * The overlay of kmlEditing() (entry "overlay" under @p root, the
   * rectangle @p box reads) keeps the opacity it was given in the tree
   * when moved, turned or undone: its entry is made again from the
   * document each time.
   */
  void overlayKeepsOpacity(ts::MainWindow& window, ts::GlobeView* view,
                           ts::LayerTreeModel* model, const QModelIndex& root,
                           const std::function<ts::KmlLatLonBox()>& box)
  {
    const std::function<QModelIndex()> entry = [model, root]() {
      for (int32_t i = 0; i < model->rowCount(root); ++i) {
        const QModelIndex child = model->index(i, 0, root);
        if (model->data(child).toString() == QLatin1String("overlay")) {
          return child;
        }
      }
      return QModelIndex();
    };
    const std::function<double()> opacity = [model, &entry]() {
      return model->data(entry(), ts::LayerTreeModel::OpacityRole).toDouble();
    };
    if (!entry().isValid()) {
      QFAIL("no overlay entry");
    }
    model->setData(entry(), 0.4, ts::LayerTreeModel::OpacityRole);
    view->dragHandle(4, ts::LonLat{26.0, 3.5});
    QCOMPARE(box().west, 21.0);
    QCOMPARE(opacity(), 0.4);
    view->dragHandle(2, ts::LonLat{26.0, 9.0}, Qt::ControlModifier);
    QVERIFY(box().rotationDeg != 0.0);
    QCOMPARE(opacity(), 0.4);
    QVERIFY(window.undoKml());
    QVERIFY(window.undoKml());
    QCOMPARE(box().west, 20.0);
    QCOMPARE(opacity(), 0.4);
    model->setData(entry(), 1.0, ts::LayerTreeModel::OpacityRole);
  }

  /**
   * The overlay handle drags of kmlEditing(): the sides' Ts, Shift (about
   * the centre) and Ctrl (turning), as signals and as mouse and keys; the
   * overlay is the 20–30° E, 0–5° N rectangle @p box reads.
   */
  void overlayHandleDrags(ts::MainWindow& window, ts::GlobeView* view,
                          ts::KmlEditDocument* document,
                          const std::function<ts::KmlLatLonBox()>& box)
  {
    // A side's middle (a T pointing at the centre) moves that side only:
    // the east one, dragged out and up, widens it and nothing else.
    const ts::EditHandleDraw east = view->editHandles().at(6);
    QVERIFY(east.side && east.towards == 4 && east.along == 1);
    QCOMPARE(east.at.lonDeg, 30.0);
    QCOMPARE(east.at.latDeg, 2.5);
    emit view->handleDragged(6, ts::LonLat{33.0, 4.0}, Qt::NoModifier);
    QCOMPARE(view->editHandles().at(6).at.lonDeg, 33.0);
    QCOMPARE(view->editHandles().at(6).at.latDeg, 2.5); // on the side
    QCOMPARE(view->editHandles().at(2).at.lonDeg, 33.0);
    QCOMPARE(view->editHandles().at(2).at.latDeg, 5.0);
    QCOMPARE(view->editHandles().at(0).at.lonDeg, 20.0);
    QVERIFY(view->hasGroundOverlayPreview());
    view->dragHandle(6, ts::LonLat{33.0, 4.0});
    QVERIFY(!view->hasGroundOverlayPreview());
    QCOMPARE(box().east, 33.0);
    QCOMPARE(box().west, 20.0);
    QCOMPARE(box().south, 0.0);
    QCOMPARE(box().north, 5.0);
    QCOMPARE(document->undoText(), QStringLiteral("Resize Overlay"));
    QVERIFY(window.undoKml());
    QCOMPARE(box().east, 30.0);
    // With Shift, about the centre: the west side moves out as far as
    // the east one, the centre (25, 2.5) stays; a corner likewise.
    emit view->handleDragged(6, ts::LonLat{33.0, 4.0}, Qt::ShiftModifier);
    QCOMPARE(view->editHandles().at(8).at.lonDeg, 17.0);
    QCOMPARE(view->editHandles().at(4).at.lonDeg, 25.0);
    view->dragHandle(6, ts::LonLat{33.0, 4.0}, Qt::ShiftModifier);
    QCOMPARE(box().west, 17.0);
    QCOMPARE(box().east, 33.0);
    QCOMPARE(box().south, 0.0);
    QCOMPARE(box().north, 5.0);
    QVERIFY(window.undoKml());
    view->dragHandle(2, ts::LonLat{31.0, 6.0}, Qt::ShiftModifier);
    QCOMPARE(box().west, 19.0);
    QCOMPARE(box().east, 31.0);
    QCOMPARE(box().south, -1.0);
    QCOMPARE(box().north, 6.0);
    QVERIFY(window.undoKml());
    QCOMPARE(box().west, 20.0);
    // With Ctrl a corner turns it about its centre, its size kept: the
    // NE corner (30, 5) dragged to straight north of the centre (25, 2.5)
    // turns it anticlockwise by the corner's angle, 90° − atan(2.5 / 5).
    // The preview and the handles turn as it goes.
    const double turnDeg = 90.0 - std::atan2(2.5, 5.0) * 180.0 / M_PI;
    emit view->handleDragged(2, ts::LonLat{25.0, 9.0}, Qt::ControlModifier);
    QVERIFY(view->hasGroundOverlayPreview());
    QVERIFY(std::abs(view->editHandles().at(2).at.lonDeg - 25.0) < 1e-9);
    // Turned, the corner stays as far out as it was (not at the pointer).
    QVERIFY(std::abs(view->editHandles().at(2).at.latDeg -
                     (2.5 + std::hypot(5.0, 2.5))) < 1e-9);
    QCOMPARE(view->editHandles().at(4).at.lonDeg, 25.0);
    view->dragHandle(2, ts::LonLat{25.0, 9.0}, Qt::ControlModifier);
    QVERIFY(std::abs(box().rotationDeg - turnDeg) < 1e-9);
    QCOMPARE(box().west, 20.0);
    QCOMPARE(box().east, 30.0);
    QCOMPARE(box().south, 0.0);
    QCOMPARE(box().north, 5.0);
    QCOMPARE(document->undoText(), QStringLiteral("Rotate Overlay"));
    QVERIFY(window.undoKml());
    QCOMPARE(box().rotationDeg, 0.0);
    // Ctrl on a side drags it as without.
    view->dragHandle(6, ts::LonLat{33.0, 4.0}, Qt::ControlModifier);
    QCOMPARE(box().east, 33.0);
    QCOMPARE(box().rotationDeg, 0.0);
    QVERIFY(window.undoKml());
    {
      // The same with the mouse and keys: Ctrl held from the press on
      // the NE corner turns it as the pointer moves; Shift pressed on a
      // side mid-drag resizes about the centre at once, and still does
      // after it is let go; Escape ends a drag with nothing moved.
      view->setPose(ts::CameraPose{2.5, 25.0, 2.5e6, 0.0, 0.0});
      const ts::Camera& camera = view->controller().camera();
      const std::function<QPoint(double, double)> screenOf =
          [&camera](double lon, double lat) {
            const std::optional<ts::ScreenPoint> p =
                camera.projectGeodetic(lat, lon);
            return p ? QPoint(qRound(p->xPx), qRound(p->yPx)) : QPoint();
          };
      const std::function<void(QPoint, Qt::KeyboardModifiers)> moveTo =
          [view](QPoint to, Qt::KeyboardModifiers held) {
            QMouseEvent move(QEvent::MouseMove, QPointF(to),
                             QPointF(view->mapToGlobal(to)), Qt::NoButton,
                             Qt::LeftButton, held);
            QApplication::sendEvent(view, &move);
          };
      const QPoint corner = screenOf(30.0, 5.0);
      const QPoint north = screenOf(25.0, 9.0);
      QTest::mousePress(view, Qt::LeftButton, Qt::ControlModifier, corner);
      moveTo(north, Qt::ControlModifier);
      QVERIFY(view->hasGroundOverlayPreview());
      QVERIFY(std::abs(view->editHandles().at(2).at.lonDeg - 25.0) < 0.2);
      QTest::mouseRelease(view, Qt::LeftButton, Qt::ControlModifier, north);
      QVERIFY2(std::abs(box().rotationDeg - turnDeg) < 2.0,
               qPrintable(QString::number(box().rotationDeg)));
      QCOMPARE(box().east - box().west, 10.0);
      QCOMPARE(box().north - box().south, 5.0);
      QVERIFY(window.undoKml());
      const QPoint eastSide = screenOf(30.0, 2.5);
      const QPoint out = screenOf(33.0, 2.5);
      QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, eastSide);
      moveTo(out, Qt::NoModifier);
      QVERIFY(std::abs(view->editHandles().at(8).at.lonDeg - 20.0) < 1e-9);
      QTest::keyPress(view, Qt::Key_Shift);
      QVERIFY(std::abs(view->editHandles().at(8).at.lonDeg - 17.0) < 0.2);
      QTest::keyRelease(view, Qt::Key_Shift);
      moveTo(out, Qt::NoModifier);
      QVERIFY(std::abs(view->editHandles().at(8).at.lonDeg - 17.0) < 0.2);
      QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, out);
      QVERIFY(std::abs(box().west - 17.0) < 0.2);
      QVERIFY(std::abs(box().east - 33.0) < 0.2);
      QVERIFY(window.undoKml());
      QCOMPARE(box().west, 20.0);

      // Escape mid-drag: the handles go back, the preview goes, and
      // letting go changes nothing.
      QTest::mousePress(view, Qt::LeftButton, Qt::NoModifier, eastSide);
      moveTo(out, Qt::NoModifier);
      QVERIFY(view->hasGroundOverlayPreview());
      QVERIFY(std::abs(view->editHandles().at(6).at.lonDeg - 33.0) < 0.2);
      QTest::keyPress(view, Qt::Key_Escape);
      QVERIFY(!view->hasGroundOverlayPreview());
      QCOMPARE(view->editHandles().at(6).at.lonDeg, 30.0);
      QTest::mouseRelease(view, Qt::LeftButton, Qt::NoModifier, out);
      QCOMPARE(box().east, 30.0);
      QCOMPARE(box().west, 20.0);
    }
  }

  /**
   * The second half of kmlSaving(): a profile line and a region as KML,
   * saved into @p out (a function of its own to keep each one's stack
   * under MSVC /analyze's limit).
   */
  void kmlSavingShapes(ts::MainWindow& window, const QTemporaryDir& out)
  {
    // A profile line and a region.
    ts::ElevationProfile profile;
    for (int32_t i = 0; i < 3; ++i) {
      ts::ProfilePoint point;
      point.position = ts::GeoPoint{51.0 + i, 179.0 + i};
      profile.points.push_back(point);
    }
    const ts::KmlDocument line = ts::ElevationProfileDialog::toKml(profile);
    const ts::KmlGeometry path3 =
        line.root.children.front().geometry.value_or(ts::KmlGeometry{});
    QCOMPARE(path3.coordinates.size(), std::size_t{3});
    QCOMPARE(path3.coordinates.back().lonDeg, -179.0);
    QVERIFY(path3.tessellate);
    ts::OfflineRegion region;
    region.name = QStringLiteral("Wales");
    region.geometry = ts::RegionGeometry::rectangle(-5.0, 51.0, -3.0, 53.0);
    const ts::KmlDocument area = ts::OfflineRegionsDialog::regionKml(region);
    QCOMPARE(area.root.name, QStringLiteral("Wales"));
    const ts::KmlGeometry polygon =
        area.root.children.front().geometry.value_or(ts::KmlGeometry{});
    QCOMPARE(polygon.kind, ts::KmlGeometry::Kind::Polygon);
    QCOMPARE(polygon.coordinates.size(), std::size_t{5});
    QCOMPARE(polygon.coordinates.front(), polygon.coordinates.back());
    // Saved without a word when nothing is missing.
    const QString regionPath = out.filePath(QStringLiteral("wales.kml"));
    QVERIFY(ts::saveKmlTo(&window, area, regionPath, QStringLiteral("test")));
    QVERIFY(QFileInfo::exists(regionPath));
  }

  /** projectTree(), continued: data moved with folders, Save as Project. */
  void projectTreeData(ts::MainWindow* window,
                       const QPersistentModelIndex& folder,
                       const QString& parentDir)
  {
    ts::LayerTreeModel* model = window->layerModel();
    QString error;
    // A layer whose data is in the project moved into the folder: its file
    // moves, and the project is saved at once.
    const QDir project(window->projectStore()->projectDir());
    QImage image(4, 4, QImage::Format_RGB32);
    image.fill(Qt::red);
    QVERIFY(image.save(project.filePath(QStringLiteral("data/map.png"))));
    ts::LayerDefinition definition;
    definition.id = QStringLiteral("user:map");
    definition.type = ts::LayerType::Imagery;
    definition.name = QStringLiteral("Map");
    QJsonObject source;
    source.insert(QStringLiteral("kind"), QStringLiteral("solid"));
    source.insert(QStringLiteral("color"), QStringLiteral("#80ff0000"));
    source.insert(QStringLiteral("path"), QStringLiteral("data/map.png"));
    definition.source = source;
    const QPersistentModelIndex layer =
        model->addLayer(definition, model->projectRoot(), 1);
    QVERIFY(model->moveNode(layer, folder, 0));
    QVERIFY(QFileInfo::exists(
        project.filePath(QStringLiteral("data/New Folder/map.png"))));
    {
      // Closed before the project is saved again: Windows won't replace a
      // file that is open.
      QFile saved(window->projectPath());
      QVERIFY(saved.open(QIODevice::ReadOnly));
      QVERIFY(saved.readAll().contains("\"data/New Folder/map.png\""));
    }
    // The folder saved as a project of its own: what is in it and its
    // data; this project stays open.
    const QString folderId =
        model->data(folder, ts::LayerTreeModel::NodeIdRole).toString();
    QVERIFY2(window->saveFolderAsProject(folderId, parentDir,
                                         QStringLiteral("Folder only"), &error),
             qPrintable(error));
    const QString copyFile = QDir(parentDir).filePath(
        QStringLiteral("Folder only/Folder only.terrasoar"));
    const std::optional<ts::Project> copy = ts::loadProject(copyFile, &error);
    if (!copy) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(copy->layers.size(), 1);
    QVERIFY(QJsonDocument(copy->layers).toJson().contains("\"data/map.png\""));
    QVERIFY(QFileInfo::exists(QDir(QFileInfo(copyFile).absolutePath())
                                  .filePath(QStringLiteral("data/map.png"))));
    QCOMPARE(window->projectPath(),
             QDir(parentDir).filePath(QStringLiteral("Field/Field.terrasoar")));
    // Offered for folders only.
    QMenu* menu = window->findChild<ts::LayerTreeDock*>()->contextMenu(folder);
    QVERIFY(menu != nullptr && menu->findChild<QAction*>(QStringLiteral(
                                   "saveFolderAsProjectAction")) != nullptr);
    menu = window->findChild<ts::LayerTreeDock*>()->contextMenu(layer);
    if (menu == nullptr) {
      QFAIL("no menu");
    }
    QVERIFY(menu->findChild<QAction*>(
                QStringLiteral("saveFolderAsProjectAction")) == nullptr);
    // Add Folder there: above the layer, in the folder.
    QAction* addFolder =
        menu->findChild<QAction*>(QStringLiteral("addTreeFolderAction"));
    if (addFolder == nullptr) {
      QFAIL("no Add Folder");
    }
    addFolder->trigger();
    QCOMPARE(model->rowCount(folder), 2);
    QCOMPARE(model->data(model->index(0, 0, folder)).toString(),
             QStringLiteral("New Folder"));
  }

  /** kmlInProject(), continued: a document moved, removed; a new one. */
  void kmlInProjectMoves(ts::MainWindow* window, const QString& docId)
  {
    ts::LayerTreeModel* model = window->layerModel();
    const QDir project(window->projectStore()->projectDir());
    // Moved into a folder: its folder on disk goes too, and it is shown
    // from there.
    const QPersistentModelIndex folder =
        model->addCollection(QStringLiteral("Trips"), model->projectRoot(), 0);
    QVERIFY(model->moveNode(model->indexOfId(docId), folder, 0));
    QVERIFY(QFileInfo::exists(
        project.filePath(QStringLiteral("data/Trips/everything/doc.kml"))));
    QVERIFY(!QFileInfo::exists(
        project.filePath(QStringLiteral("data/everything"))));
    QCoreApplication::processEvents();
    const QModelIndex moved = model->indexOfId(docId);
    QCOMPARE(model->data(moved, ts::LayerTreeModel::DirRole).toString(),
             QStringLiteral("data/Trips/everything"));
    QVERIFY(childNamed(*model, moved, QStringLiteral("Shapes")).isValid());
    QVERIFY(fileBytes(window->projectPath())
                .contains("data/Trips/everything/doc.kml"));
    // A new document: in the project at once.
    window->findChild<ts::LayerTreeDock*>()->setCurrentIndex(QModelIndex());
    window->newKmlDocument();
    QVERIFY(QFileInfo::exists(
        project.filePath(QStringLiteral("data/Untitled/doc.kml"))));
    // Removed: its data goes to the trash.
    QModelIndex archive;
    for (int32_t row = 0; row < topCount(model); ++row) {
      if (model->data(topRow(model, row), ts::LayerTreeModel::DirRole)
              .toString() == QLatin1String("data/archive")) {
        archive = topRow(model, row);
      }
    }
    QVERIFY(archive.isValid());
    QVERIFY(model->removeNode(archive));
    QVERIFY(
        !QFileInfo::exists(project.filePath(QStringLiteral("data/archive"))));
    QVERIFY(!QDir(project.filePath(QStringLiteral(".trash"))).isEmpty());
  }

  // NOLINTNEXTLINE(readability-redundant-access-specifiers): Qt's slots marker
private slots:
  void initTestCase()
  {
    // Caches (WMS tiles, the catalogue) go to a test location, and the
    // catalogue isn't fetched from the internet.
    QStandardPaths::setTestModeEnabled(true);
    qputenv("TS_PROJECTS_DIR", m_projects.path().toUtf8());
    qputenv("TS_WMS_CATALOGUE_URL", QByteArray());
    qputenv("TS_XYZ_CATALOGUE_URL", QByteArray());
    qputenv("TS_WFS_CATALOGUE_URL", QByteArray());
    // No offline regions left over from an earlier run.
    QFile::remove(
        QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
            .filePath(QStringLiteral("wms/regions.json")));
    QVERIFY(m_basePack.isValid());
    ts::test::writeFixtureBasePack(m_basePack.path());
    qputenv("TS_BASEPACK_DIR", m_basePack.path().toUtf8());
  }

  void basePackStates()
  {
    // Installed and intact: graticule, shoreline and Blue Marble by
    // default (top to bottom), the terrain under them switched off, their
    // sources credited, "Ready" throughout.
    {
      ts::MainWindow window;
      QCOMPARE(window.basePackDirectory(), QDir::cleanPath(m_basePack.path()));
      const ts::LayerTreeModel* model = window.layerModel();
      QCOMPARE(topCount(model), 4);
      const QStringList expected = {QStringLiteral("builtin:graticule"),
                                    QStringLiteral("builtin:shoreline"),
                                    QStringLiteral("builtin:bluemarble"),
                                    QStringLiteral("builtin:terrain")};
      for (int32_t row = 0; row < 4; ++row) {
        QCOMPARE(model->layerDefinition(topRow(model, row)).id,
                 expected.at(row));
      }
      QCOMPARE(model->data(topRow(model, 3), Qt::CheckStateRole).toInt(),
               static_cast<int32_t>(Qt::Unchecked));
      ts::GlobeView* globe = globeOf(window);
      if (globe != nullptr) {
        QCOMPARE(globe->imageryLayerCount(), 1);
        QCOMPARE(globe->vectorLayerCount(), 2);
        QCOMPARE(globe->attributions(),
                 (QStringList{QStringLiteral("Fixture shoreline"),
                              QStringLiteral("Fixture imagery")}));
      }
      QSignalSpy verified(&window, &ts::MainWindow::basePackVerified);
      QVERIFY(window.basePackState() == ts::MainWindow::BasePackState::Ok ||
              verified.wait(10000));
      QVERIFY(window.basePackState() == ts::MainWindow::BasePackState::Ok);
      QCOMPARE(window.findChild<QLabel*>(QStringLiteral("statusLabel"))->text(),
               QStringLiteral("Ready"));
    }
    // Damaged: reported in the status bar, naming the file; still usable.
    {
      const QTemporaryDir damaged;
      ts::test::writeFixtureBasePack(damaged.path());
      QFile file(
          QDir(damaged.path()).filePath(QStringLiteral("bluemarble.sqlite")));
      QVERIFY(file.open(QIODevice::ReadWrite));
      file.seek(file.size() / 2);
      file.write("damage");
      file.close();
      qputenv("TS_BASEPACK_DIR", damaged.path().toUtf8());
      ts::MainWindow window;
      QSignalSpy verified(&window, &ts::MainWindow::basePackVerified);
      QVERIFY(verified.wait(10000));
      QVERIFY(window.basePackState() == ts::MainWindow::BasePackState::Damaged);
      const QString text =
          window.findChild<QLabel*>(QStringLiteral("statusLabel"))->text();
      QVERIFY2(text.contains(QLatin1String("damaged")) &&
                   text.contains(QLatin1String("bluemarble.sqlite")),
               qPrintable(text));
    }
    // Missing: the test imagery, and the status bar says why.
    {
      const QTemporaryDir empty;
      qputenv("TS_BASEPACK_DIR", empty.path().toUtf8());
      ts::MainWindow window;
      QVERIFY(window.basePackState() == ts::MainWindow::BasePackState::Missing);
      // The checkerboard under the graticule.
      QCOMPARE(topCount(window.layerModel()), 2);
      QCOMPARE(window.layerModel()
                   ->layerDefinition(topRow(window.layerModel(), 1))
                   .id,
               QStringLiteral("builtin:checkerboard"));
      QVERIFY(window.findChild<QLabel*>(QStringLiteral("statusLabel"))
                  ->text()
                  .contains(QLatin1String("not installed")));
    }
    qputenv("TS_BASEPACK_DIR", m_basePack.path().toUtf8());
  }

  void closeDuringBasePackCheck()
  {
    // Closing at once while the check runs: the thread stops and is joined.
    for (int32_t i = 0; i < 20; ++i) {
      const ts::MainWindow window;
    }
  }

  void opensAndClosesCleanly()
  {
    QPointer<ts::MainWindow> window = new ts::MainWindow;
    window->show();
    QVERIFY(QTest::qWaitForWindowExposed(window.data()));
    QVERIFY(window->close());
    QVERIFY(!window->isVisible());
    delete window.data();
    QVERIFY(window.isNull());
  }

  void quitActionCloses()
  {
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QAction* quit = window.findChild<QAction*>(QStringLiteral("quitAction"));
    if (!quit) {
      QFAIL("quit is missing");
    }
    quit->trigger();
    QVERIFY(!window.isVisible());
  }

  void englishTexts()
  {
    ts::MainWindow window;
    QCOMPARE(window.windowTitle(), QStringLiteral("Terra Soar"));
    QLabel* status = window.findChild<QLabel*>(QStringLiteral("statusLabel"));
    if (!status) {
      QFAIL("status is missing");
    }
    QCOMPARE(status->text(), QStringLiteral("Ready"));
    QMenu* file = window.findChild<QMenu*>(QStringLiteral("fileMenu"));
    if (!file) {
      QFAIL("file is missing");
    }
    QCOMPARE(file->title(), QStringLiteral("&File"));
    QAction* about = window.findChild<QAction*>(QStringLiteral("aboutAction"));
    QCOMPARE(about->text(), QStringLiteral("&About Terra Soar"));
  }

  void userGuideFromTheProgram()
  {
    // Help > User Guide (F1), above About, opens the guide at its contents.
    QFile::remove(ts::settingsFilePath());
    ts::MainWindow window;
    QAction* guide =
        window.findChild<QAction*>(QStringLiteral("userGuideAction"));
    QMenu* help = window.findChild<QMenu*>(QStringLiteral("helpMenu"));
    if (guide == nullptr || help == nullptr) {
      QFAIL("Help menu controls missing");
    }
    QCOMPARE(guide->text(), QStringLiteral("&User Guide"));
    QCOMPARE(guide->shortcut(), QKeySequence(QKeySequence::HelpContents));
    const QList<QAction*> actions = help->actions();
    QVERIFY(actions.indexOf(guide) < actions.indexOf(window.findChild<QAction*>(
                                         QStringLiteral("aboutAction"))));
    guide->trigger();
    ts::HelpWindow* guideWindow = window.findChild<ts::HelpWindow*>();
    if (guideWindow == nullptr) {
      QFAIL("guideWindow missing");
    }
    QVERIFY(guideWindow->isVisible());
    QVERIFY(guideWindow->isWindow());
    QCOMPARE(guideWindow->currentPage().fileName(),
             QStringLiteral("README.md"));
    guideWindow->close();

    // The About tab links to it; the link closes the (modal) About window
    // for the main window to open the guide.
    ts::AboutDialog about(&window, {});
    QLabel* label = about.findChild<QLabel*>(QStringLiteral("aboutLabel"));
    if (label == nullptr) {
      QFAIL("label missing");
    }
    QVERIFY(label->text().contains(ts::AboutDialog::userGuideLink()));
    QVERIFY(!about.userGuideRequested());
    emit label->linkActivated(ts::AboutDialog::userGuideLink());
    QVERIFY(about.userGuideRequested());
    QCOMPARE(about.result(), static_cast<int32_t>(QDialog::Accepted));

    // F1 in a dialog opens the guide at that dialog's section.
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    ts::AddWmsDialog wms(std::make_shared<ts::NetworkClient>(settings),
                         nullptr);
    ts::AddWmtsDialog wmts(std::make_shared<ts::NetworkClient>(settings),
                           nullptr);
    ts::AddXyzDialog xyz(std::make_shared<ts::NetworkClient>(settings),
                         nullptr);
    ts::AddWebTerrainDialog terrain(nullptr);
    ts::FeatureInfoWindow featureInfo(
        std::make_shared<ts::NetworkClient>(settings), nullptr);
    ts::AddWfsDialog wfsDialog(std::make_shared<ts::NetworkClient>(settings),
                               nullptr);
    const std::vector<std::pair<QDialog*, QString>> dialogs{
        {&featureInfo, ts::FeatureInfoWindow::helpTarget()},
        {&wfsDialog, ts::AddWfsDialog::helpTarget()},
        {&wms, ts::AddWmsDialog::helpTarget()},
        {&wmts, ts::AddWmtsDialog::helpTarget()},
        {&xyz, ts::AddXyzDialog::helpTarget()},
        {&terrain, ts::AddWebTerrainDialog::helpTarget()}};
    for (const std::pair<QDialog*, QString>& entry : dialogs) {
      QVERIFY2(helpKeyOpens(entry.first, entry.second),
               qPrintable(entry.second));
    }
  }

  void aboutDialog()
  {
    // Help > About: the version, the data in use with its sources and
    // licences, the third-party notices and the GPL, all built in.
    ts::MainWindow window;
    const std::vector<ts::AboutDataRow> data = window.aboutData();
    QVERIFY(!data.empty());
    bool elevation = false;
    for (const ts::AboutDataRow& row : data) {
      QCOMPARE(row.pack, QStringLiteral("Base pack"));
      elevation =
          elevation || row.attribution == QLatin1String("Fixture elevation");
    }
    QVERIFY(elevation);
    ts::AboutDialog dialog(&window, data);
    QLabel* label = dialog.findChild<QLabel*>(QStringLiteral("aboutLabel"));
    QTreeWidget* tree =
        dialog.findChild<QTreeWidget*>(QStringLiteral("aboutDataTree"));
    if (label == nullptr || tree == nullptr) {
      QFAIL("about dialog controls missing");
    }
    QVERIFY(label->text().contains(QStringLiteral(TS_VERSION_STRING)));
    QVERIFY(label->text().contains(ts::AboutDialog::homePage()));
    QCOMPARE(tree->topLevelItemCount(), static_cast<int32_t>(data.size()));
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      dialog.show();
      dialog.grab().save(QDir(shots).filePath(QStringLiteral("about.png")));
      dialog.findChild<QTabWidget*>(QStringLiteral("aboutTabs"))
          ->setCurrentIndex(1);
      dialog.grab().save(
          QDir(shots).filePath(QStringLiteral("about-data.png")));
    }
    // The notices and licence as shipped (the licence audit keeps the
    // notices complete: tools/checks/check_notices.py).
    QVERIFY(ts::AboutDialog::thirdPartyNotices().contains(
        QStringLiteral("GeographicLib")));
    QVERIFY(ts::AboutDialog::thirdPartyNotices().contains(
        QStringLiteral("uk_os_OSGM15_GB.tif")));
    QVERIFY(ts::AboutDialog::licenceText().contains(
        QStringLiteral("GNU GENERAL PUBLIC LICENSE")));

    ts::PseudoTranslator translator;
    QCoreApplication::installTranslator(&translator);
    {
      ts::AboutDialog pseudo(nullptr, data);
      QVERIFY(ts::PseudoTranslator::isPseudoTranslated(pseudo.windowTitle()));
      QLabel* text = pseudo.findChild<QLabel*>(QStringLiteral("aboutLabel"));
      QVERIFY(text != nullptr &&
              ts::PseudoTranslator::isPseudoTranslated(text->text()));
    }
    QCoreApplication::removeTranslator(&translator);
  }

  void pseudoLocaleAtCreation()
  {
    ts::PseudoTranslator translator;
    QCoreApplication::installTranslator(&translator);
    {
      ts::MainWindow window;
      verifyAllPseudo(window);
    }
    QCoreApplication::removeTranslator(&translator);
  }

  void pseudoLocaleAtRunTime()
  {
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::PseudoTranslator translator;
    QCoreApplication::installTranslator(&translator);
    QCoreApplication::processEvents();
    verifyAllPseudo(window);
    QCoreApplication::removeTranslator(&translator);
    QCoreApplication::processEvents();
    QCOMPARE(window.windowTitle(), QStringLiteral("Terra Soar"));
  }

  /** With 30% longer text, nothing is cut off. */
  void pseudoLocaleNoTruncation()
  {
    ts::PseudoTranslator translator;
    QCoreApplication::installTranslator(&translator);
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    const QList<QLabel*> labels = window.findChildren<QLabel*>();
    for (QLabel* label : labels) {
      if (!label->isVisible() || label->wordWrap()) {
        continue;
      }
      // With a buddy, '&' marks a shortcut and isn't shown.
      const QString shown = label->buddy() != nullptr
                                ? withoutMnemonic(label->text())
                                : label->text();
      const int32_t needed = label->fontMetrics().horizontalAdvance(shown);
      QVERIFY2(label->contentsRect().width() >= needed,
               qPrintable(QStringLiteral("%1 is %2 px wide, needs %3")
                              .arg(label->objectName())
                              .arg(label->contentsRect().width())
                              .arg(needed)));
    }

    QMenuBar* bar = window.menuBar();
    const QList<QAction*> barActions = bar->actions();
    for (QAction* action : barActions) {
      const QRect geometry = bar->actionGeometry(action);
      const int32_t needed =
          bar->fontMetrics().horizontalAdvance(withoutMnemonic(action->text()));
      QVERIFY2(geometry.width() >= needed && bar->rect().contains(geometry),
               qPrintable(action->text()));
      QMenu* menu = action->menu();
      if (menu == nullptr) {
        continue;
      }
      const QList<QAction*> items = menu->actions();
      for (QAction* item : items) {
        const int32_t itemNeeded = menu->fontMetrics().horizontalAdvance(
            withoutMnemonic(item->text()));
        QVERIFY2(menu->sizeHint().width() >= itemNeeded,
                 qPrintable(item->text()));
      }
    }
    QCoreApplication::removeTranslator(&translator);
  }

  // --- Globe view (needs OpenGL; skipped without it) ------------------------

  void globeViewOrFallback()
  {
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QVERIFY(globe == nullptr);
      QLabel* label = window.findChild<QLabel*>(QStringLiteral("noGlobeLabel"));
      if (label == nullptr) {
        QFAIL("no noGlobeLabel");
      }
      QVERIFY(label->text().contains(QStringLiteral("OpenGL 3.3")));
      return;
    }
    if (globe == nullptr) {
      QFAIL("no globe view although OpenGL is available");
    }
    QVERIFY(
        QTest::qWaitFor([&]() { return globe->framesRendered() > 0; }, 5000));
    QVERIFY2(globe->errorString().isEmpty(), qPrintable(globe->errorString()));
  }

  void dragPansAndWheelZooms()
  {
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    const QPointF centre(globe->width() / 2.0, globe->height() / 2.0);
    const ts::CameraPose before = globe->controller().camera().pose();
    sendMouse(globe, QEvent::MouseButtonPress, centre, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(globe, QEvent::MouseMove, centre + QPointF(-60.0, 0.0),
              Qt::NoButton, Qt::LeftButton);
    sendMouse(globe, QEvent::MouseButtonRelease, centre + QPointF(-60.0, 0.0),
              Qt::LeftButton, Qt::NoButton);
    // Dragging left moves the view east.
    QVERIFY(globe->controller().camera().pose().targetLonDeg >
            before.targetLonDeg + 1.0);

    const double rangeBefore = globe->controller().camera().pose().rangeM;
    QWheelEvent wheel(centre, QPointF(globe->mapToGlobal(centre.toPoint())),
                      QPoint(), QPoint(0, 240), Qt::NoButton, Qt::NoModifier,
                      Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(globe, &wheel);
    QVERIFY(globe->controller().camera().pose().rangeM < 0.7 * rangeBefore);
  }

  void statusBarShowsPointerAndEye()
  {
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    QLabel* pointer = window.findChild<QLabel*>(QStringLiteral("pointerLabel"));
    QLabel* eye = window.findChild<QLabel*>(QStringLiteral("eyeLabel"));
    if (pointer == nullptr || eye == nullptr) {
      QFAIL("status bar labels missing");
    }
    QCOMPARE(pointer->text(), QStringLiteral("Pointer not on the globe"));
    // The centre of the start view is 20° N, 10° E.
    sendMouse(globe, QEvent::MouseMove,
              QPointF(globe->width() / 2.0, globe->height() / 2.0),
              Qt::NoButton, Qt::NoButton);
    QVERIFY2(pointer->text().contains(QStringLiteral("° N")) &&
                 pointer->text().contains(QStringLiteral("° E")),
             qPrintable(pointer->text()));
    QVERIFY(QTest::qWaitFor(
        [&]() { return eye->text().startsWith(QStringLiteral("Eye height ")); },
        5000));
    QVERIFY2(eye->text().endsWith(QStringLiteral(" km")),
             qPrintable(eye->text()));
    sendMouse(globe, QEvent::MouseMove, QPointF(2.0, 2.0), Qt::NoButton,
              Qt::NoButton);
    QCOMPARE(pointer->text(), QStringLiteral("Pointer not on the globe"));
  }

  void attributionsToggle()
  {
    // View → Attributions, next to Scale Bar, is on by default and hides
    // and shows the credits in the corner of the view.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QAction* attributions =
        window.findChild<QAction*>(QStringLiteral("attributionsAction"));
    QAction* scaleBar =
        window.findChild<QAction*>(QStringLiteral("scaleBarAction"));
    QMenu* view = window.findChild<QMenu*>(QStringLiteral("viewMenu"));
    if (attributions == nullptr || scaleBar == nullptr || view == nullptr) {
      QFAIL("view actions missing");
    }
    const QList<QAction*> actions = view->actions();
    QCOMPARE(actions.indexOf(attributions), actions.indexOf(scaleBar) + 1);
    QVERIFY(attributions->isCheckable() && attributions->isChecked());
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    QVERIFY(globe->isAttributionsVisible());
    attributions->trigger();
    QVERIFY(!attributions->isChecked());
    QVERIFY(!globe->isAttributionsVisible());
    const int32_t frames = globe->framesRendered();
    QVERIFY(QTest::qWaitFor([&]() { return globe->framesRendered() > frames; },
                            5000));
    attributions->trigger();
    QVERIFY(globe->isAttributionsVisible());
  }

  void overlayAndResetView()
  {
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    QAction* overlay =
        window.findChild<QAction*>(QStringLiteral("debugOverlayAction"));
    QAction* reset =
        window.findChild<QAction*>(QStringLiteral("resetViewAction"));
    if (overlay == nullptr || reset == nullptr) {
      QFAIL("view actions missing");
    }
    QVERIFY(!globe->isDebugOverlayVisible());
    overlay->trigger();
    QVERIFY(globe->isDebugOverlayVisible());
    const int32_t frames = globe->framesRendered();
    QVERIFY(QTest::qWaitFor([&]() { return globe->framesRendered() > frames; },
                            5000));

    // Move away, then Reset View flies home.
    globe->flyTo(ts::CameraPose{-33.9, 151.2, 1.0e5, 30.0, 40.0}, 0.2);
    QVERIFY(QTest::qWaitFor(
        [&]() { return !globe->controller().isAnimating(); }, 5000));
    reset->trigger();
    QVERIFY(globe->controller().isAnimating());
    QVERIFY(QTest::qWaitFor(
        [&]() { return !globe->controller().isAnimating(); }, 10000));
    const ts::CameraPose home = ts::GlobeView::homePose();
    const ts::CameraPose& pose = globe->controller().camera().pose();
    QCOMPARE(pose.targetLatDeg, home.targetLatDeg);
    QCOMPARE(pose.targetLonDeg, home.targetLonDeg);
    QCOMPARE(pose.rangeM, home.rangeM);
  }

  void layerDock()
  {
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::LayerTreeModel* model = window.layerModel();
    QTreeView* view =
        window.findChild<QTreeView*>(QStringLiteral("layerTreeView"));
    QSlider* slider =
        window.findChild<QSlider*>(QStringLiteral("opacitySlider"));
    QPushButton* addCollection =
        window.findChild<QPushButton*>(QStringLiteral("addCollectionButton"));
    QPushButton* remove =
        window.findChild<QPushButton*>(QStringLiteral("removeLayerButton"));
    if (view == nullptr || slider == nullptr || addCollection == nullptr ||
        remove == nullptr) {
      QFAIL("layer dock widgets missing");
    }
    // A new project shows the graticule and shoreline over Blue Marble
    // (and the terrain, off), and the dock says vectors stay above imagery.
    QCOMPARE(topCount(model), 4);
    QVERIFY(!window.findChild<QLabel*>(QStringLiteral("layerOrderNote"))
                 ->text()
                 .isEmpty());
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      QCOMPARE(globe->imageryLayerCount(), 1);
      QCOMPARE(globe->vectorLayerCount(), 2);
    }
    // Hiding a layer takes it off the globe at once (the next frame), and
    // its attribution with it.
    const QModelIndex shoreline = topRow(model, 1);
    model->setData(shoreline, Qt::Unchecked, Qt::CheckStateRole);
    if (globe != nullptr) {
      QCOMPARE(globe->vectorLayerCount(), 1);
      QCOMPARE(globe->attributions(),
               QStringList{QStringLiteral("Fixture imagery")});
    }
    model->setData(shoreline, Qt::Checked, Qt::CheckStateRole);
    const QModelIndex layer = topRow(model, 2);
    model->setData(layer, Qt::Unchecked, Qt::CheckStateRole);
    if (globe != nullptr) {
      QCOMPARE(globe->imageryLayerCount(), 0);
    }
    model->setData(layer, Qt::Checked, Qt::CheckStateRole);
    // The slider sets the selected entry's opacity.
    view->setCurrentIndex(layer);
    slider->setValue(40);
    QCOMPARE(model->data(layer, ts::LayerTreeModel::OpacityRole).toDouble(),
             0.4);
    // A collection goes above the selected layer; remove takes it away.
    addCollection->click();
    QCOMPARE(topCount(model), 5);
    QVERIFY(model->data(topRow(model, 2), ts::LayerTreeModel::IsCollectionRole)
                .toBool());
    view->setCurrentIndex(topRow(model, 2));
    remove->click();
    QCOMPARE(topCount(model), 4);
  }

  void terrainLayer()
  {
    // The terrain comes off by default; ticking it shows it, the View menu
    // sets its exaggeration in the layer's style.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex terrain = topRow(model, topCount(model) - 1);
    QCOMPARE(model->layerDefinition(terrain).id,
             QStringLiteral("builtin:terrain"));
    QAction* triple =
        window.findChild<QAction*>(QStringLiteral("exaggeration30Action"));
    QAction* single =
        window.findChild<QAction*>(QStringLiteral("exaggeration10Action"));
    if (triple == nullptr || single == nullptr) {
      QFAIL("exaggeration actions missing");
    }
    QVERIFY(single->isChecked() && triple->isEnabled());
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      QVERIFY(!globe->terrainShown());
    }
    model->setData(terrain, Qt::Checked, Qt::CheckStateRole);
    if (globe != nullptr) {
      QVERIFY(globe->terrainShown());
      QVERIFY(
          globe->attributions().contains(QStringLiteral("Fixture elevation")));
    }
    triple->trigger();
    QCOMPARE(ts::terrainExaggeration(model->layerDefinition(terrain)), 3.0);
    QVERIFY(triple->isChecked() && !single->isChecked());
    // The map's hillshade, off by default, is kept in the style too.
    QAction* hillshade =
        window.findChild<QAction*>(QStringLiteral("hillshadeAction"));
    if (hillshade == nullptr) {
      QFAIL("hillshade action missing");
    }
    QVERIFY(hillshade->isEnabled() && !hillshade->isChecked());
    hillshade->trigger();
    QVERIFY(ts::terrainHillshade(model->layerDefinition(terrain)));
    QVERIFY(hillshade->isChecked());
    hillshade->trigger();
    QVERIFY(!ts::terrainHillshade(model->layerDefinition(terrain)));
    QVERIFY(!hillshade->isChecked());
    // Without an elevation layer the menu is off.
    const int32_t rows = topCount(model);
    QVERIFY(model->removeNode(terrain));
    QCOMPARE(topCount(model), rows - 1);
    QVERIFY(!triple->isEnabled() && !hillshade->isEnabled());
    if (globe != nullptr) {
      QVERIFY(!globe->terrainShown());
    }
  }

  void imageryFileLayer()
  {
    // A raster file becomes a visible imagery layer at the top; an RPF
    // A.TOC is named after the disc or folder it is on, as RPF's own
    // name says nothing.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(window.findChild<QAction*>(QStringLiteral("addImageryAction")));
    QVERIFY(window.findChild<QAction*>(QStringLiteral("addImageryFileAction")));
    ts::LayerTreeModel* model = window.layerModel();
    const int32_t rows = topCount(model);
    QString error;
    QVERIFY(window.addImageryLayer(
        QStringLiteral(TS_TEST_DATA_DIR "/rpf/zone2/RPF/A.TOC"), &error));
    QCOMPARE(topCount(model), rows + 1);
    const QModelIndex added = topRow(model, 0);
    const ts::LayerDefinition definition = model->layerDefinition(added);
    QCOMPARE(definition.type, ts::LayerType::Imagery);
    QCOMPARE(definition.name, QStringLiteral("zone2"));
    QCOMPARE(definition.source.value(QStringLiteral("kind")).toString(),
             QStringLiteral("file"));
    QCOMPARE(model->data(added, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Checked));
    // A file that can't be used: no layer, and why.
    QVERIFY(!window.addImageryLayer(
        QStringLiteral(TS_TEST_DATA_DIR "/sample.wkt"), &error));
    QVERIFY(error.contains(QLatin1String("sample.wkt")));
    QCOMPARE(topCount(model), rows + 1);
  }

  void elevationFileLayer()
  {
    // A DEM file becomes a visible elevation layer above the terrain, and
    // the status bar reads the height under the pointer.
    const QTemporaryDir directory;
    const QString dem = directory.filePath(QStringLiteral("hills.tif"));
    QVERIFY(ts::test::writeFixtureDem(dem, 1500.0F));
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(window.findChild<QAction*>(QStringLiteral("addElevationAction")));
    QVERIFY(
        window.findChild<QAction*>(QStringLiteral("addElevationFileAction")));
    QAction* ellipsoidal =
        window.findChild<QAction*>(QStringLiteral("ellipsoidalHeightsAction"));
    if (ellipsoidal == nullptr) {
      QFAIL("ellipsoidal heights action missing");
    }
    QVERIFY(!ellipsoidal->isChecked());

    ts::LayerTreeModel* model = window.layerModel();
    const int32_t rows = topCount(model);
    window.addElevationLayer(dem, QStringLiteral("ellipsoid"));
    QCOMPARE(topCount(model), rows + 1);
    // Above the terrain (at the bottom), so it takes priority.
    const QModelIndex added = topRow(model, rows - 1);
    const ts::LayerDefinition definition = model->layerDefinition(added);
    QCOMPARE(definition.type, ts::LayerType::Elevation);
    QCOMPARE(definition.name, QStringLiteral("hills"));
    QCOMPARE(definition.source.value(QStringLiteral("kind")).toString(),
             QStringLiteral("file"));
    QCOMPARE(model->data(added, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Checked));
    QCOMPARE(model->layerDefinition(topRow(model, rows)).id,
             QStringLiteral("builtin:terrain"));

    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      return;
    }
    QVERIFY(globe->terrainShown());
    QLabel* pointer = window.findChild<QLabel*>(QStringLiteral("pointerLabel"));
    if (!pointer) {
      QFAIL("pointer is missing");
    }
    // The start view's centre, 20° N 10° E, is on the DEM: 1500 m (the
    // fixture pack has no geoid, so sea level is the ellipsoid).
    const QString metres = QLocale().toString(1500) + QStringLiteral(" m");
    const QPointF centre(globe->width() / 2.0, globe->height() / 2.0);
    QVERIFY2(QTest::qWaitFor(
                 [&]() {
                   sendMouse(globe, QEvent::MouseMove, centre, Qt::NoButton,
                             Qt::NoButton);
                   return pointer->text().contains(metres);
                 },
                 20000),
             qPrintable(pointer->text()));
    QVERIFY(globe->pointerGround().has_value());
    ellipsoidal->trigger();
    QVERIFY2(pointer->text().contains(metres + QStringLiteral(" ellipsoidal")),
             qPrintable(pointer->text()));
  }

  void elevationProfile()
  {
    // Tools → Elevation Profile: draw a line, see the heights along it.
    const QTemporaryDir directory;
    const QString dem = directory.filePath(QStringLiteral("hills.tif"));
    QVERIFY(ts::test::writeFixtureDem(dem, 1500.0F));
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    QAction* action =
        window.findChild<QAction*>(QStringLiteral("profileAction"));
    if (action == nullptr) {
      QFAIL("profile action missing");
    }
    if (globe == nullptr) {
      QVERIFY(!action->isEnabled());
      QSKIP("No OpenGL view on this platform.");
    }
    QVERIFY(action->isEnabled());
    window.addElevationLayer(dem, QStringLiteral("ellipsoid"));

    // Drawing: click the points, Enter finishes.
    action->trigger();
    QPointer<ts::ElevationProfileDialog> dialog =
        window.findChild<ts::ElevationProfileDialog*>();
    QVERIFY(dialog && dialog->isVisible());
    QCOMPARE(globe->regionDrawing(), ts::GlobeView::RegionDrawing::Line);
    QSignalSpy drawn(globe, &ts::GlobeView::lineDrawn);
    const QPointF centre(globe->width() / 2.0, globe->height() / 2.0);
    for (const QPointF& at :
         {centre - QPointF(20.0, 0.0), centre + QPointF(20.0, 0.0)}) {
      sendMouse(globe, QEvent::MouseButtonPress, at, Qt::LeftButton,
                Qt::LeftButton);
      sendMouse(globe, QEvent::MouseButtonRelease, at, Qt::LeftButton,
                Qt::NoButton);
    }
    QTest::keyClick(globe, Qt::Key_Return);
    QCOMPARE(drawn.size(), 1);
    QCOMPARE(globe->regionDrawing(), ts::GlobeView::RegionDrawing::None);
    QCOMPARE(globe->profileLine().size(), std::size_t{2});

    // A line across the DEM (1500 m above the ellipsoid; the fixture pack
    // has no geoid, so sea level is the ellipsoid).
    window.profileLine({ts::LonLat{9.0, 19.0}, ts::LonLat{11.0, 21.0}});
    QVERIFY(QTest::qWaitFor(
        [&]() { return dialog->chart()->profile().has_value(); }, 20000));
    const std::optional<ts::ElevationProfile> shown =
        dialog->chart()->profile();
    if (!shown) {
      QFAIL("no profile");
    }
    const ts::ElevationProfile& profile = *shown;
    QCOMPARE(profile.points.size(),
             static_cast<std::size_t>(ts::MainWindow::profileSamples));
    QVERIFY(std::abs(profile.minimumM - 1500.0) < 0.5);
    QVERIFY(std::abs(profile.maximumM - 1500.0) < 0.5);
    QVERIFY(profile.lengthM > 300000.0 && profile.lengthM < 320000.0);
    QVERIFY2(dialog->summaryText().contains(QLocale().toString(1500)),
             qPrintable(dialog->summaryText()));
    const QByteArray csv = ts::ElevationProfileDialog::toCsv(profile);
    QVERIFY(csv.startsWith("distance_m,latitude,longitude,height_m,"));
    QCOMPARE(csv.count('\n'), ts::MainWindow::profileSamples + 1);
    QVERIFY(
        csv.split('\n').at(1).startsWith("0.0,19.0000000,9.0000000,1500.0"));

    // Pointing at the chart marks the point on the globe.
    QSignalSpy hovered(dialog.data(),
                       &ts::ElevationProfileDialog::pointHovered);
    ts::ElevationProfileChart* chart = dialog->chart();
    const std::optional<std::size_t> middle =
        chart->pointAt(chart->width() / 2.0);
    QVERIFY(middle && *middle > 100 && *middle < 400);
    sendMouse(chart, QEvent::MouseMove,
              QPointF(chart->width() / 2.0, chart->height() / 2.0),
              Qt::NoButton, Qt::NoButton);
    QVERIFY(!hovered.isEmpty());

    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      dialog->grab().save(
          QDir(shots).filePath(QStringLiteral("elevation-profile.png")));
    }

    // Closing the window takes the line off the globe.
    dialog->close();
    QVERIFY(QTest::qWaitFor([&]() { return dialog.isNull(); }, 5000));
    QVERIFY(globe->profileLine().empty());
  }

  void webTerrainDialog()
  {
    ts::AddWebTerrainDialog dialog(nullptr);
    QComboBox* presets =
        dialog.findChild<QComboBox*>(QStringLiteral("webTerrainPresetBox"));
    QLineEdit* address =
        dialog.findChild<QLineEdit*>(QStringLiteral("webTerrainAddressEdit"));
    QLabel* error =
        dialog.findChild<QLabel*>(QStringLiteral("webTerrainErrorLabel"));
    if (presets == nullptr || address == nullptr || error == nullptr) {
      QFAIL("dialog controls missing");
    }
    // A preset fills in the form.
    QVERIFY(presets->count() >= 2);
    presets->setCurrentIndex(1);
    emit presets->activated(1);
    QVERIFY(address->text().contains(QStringLiteral("{z}")));
    std::optional<ts::LayerDefinition> definition = dialog.buildDefinition();
    if (!definition) {
      QFAIL("the preset makes no layer");
    }
    QCOMPARE(definition->type, ts::LayerType::Elevation);
    QCOMPARE(definition->source.value(QStringLiteral("kind")).toString(),
             QStringLiteral("web"));
    QVERIFY(!definition->source.value(QStringLiteral("attribution"))
                 .toString()
                 .isEmpty());

    // Terrain-RGB tiles of one's own.
    dialog.setSource(
        ts::AddWebTerrainDialog::Kind::TerrainRgb,
        QStringLiteral("https://tiles.example/rgb/{z}/{x}/{y}.png"), 12,
        QStringLiteral("egm2008"), QString(), QStringLiteral("Example"));
    definition = dialog.buildDefinition();
    if (!definition) {
      QFAIL("no layer");
    }
    QCOMPARE(definition->name, QStringLiteral("tiles.example"));
    QCOMPARE(definition->source.value(QStringLiteral("encoding")).toString(),
             QStringLiteral("terrain-rgb"));
    QCOMPARE(definition->source.value(QStringLiteral("maximumZoom")).toInt(),
             12);
    QCOMPARE(
        definition->source.value(QStringLiteral("verticalDatum")).toString(),
        QStringLiteral("egm2008"));

    // An address without {z}, {x} and {y} is refused with a reason.
    dialog.setSource(ts::AddWebTerrainDialog::Kind::Terrarium,
                     QStringLiteral("https://tiles.example/terrain.png"), 12,
                     QStringLiteral("egm96"), QString(), QString());
    QVERIFY(!dialog.buildDefinition());
    QVERIFY(!error->isHidden() && !error->text().isEmpty());

    // A Cloud Optimized GeoTIFF is read through GDAL, where it can.
    dialog.setSource(ts::AddWebTerrainDialog::Kind::CloudGeoTiff,
                     QStringLiteral("https://data.example/dem/alps.tif"), 0,
                     QStringLiteral("ellipsoid"), QString(), QString());
    definition = dialog.buildDefinition();
    if (ts::AddWebTerrainDialog::canReadRemoteFiles()) {
      if (!definition) {
        QFAIL("no layer for a GeoTIFF");
      }
      QCOMPARE(definition->source.value(QStringLiteral("path")).toString(),
               QStringLiteral("/vsicurl/https://data.example/dem/alps.tif"));
      QCOMPARE(definition->name, QStringLiteral("alps.tif"));
    } else {
      QVERIFY(!definition);
    }

    // Everything in it is translatable.
    ts::PseudoTranslator translator;
    QCoreApplication::installTranslator(&translator);
    {
      ts::AddWebTerrainDialog pseudo(nullptr);
      verifyAllPseudo(pseudo);
    }
    QCoreApplication::removeTranslator(&translator);
  }

  void projectSaveAndOpen()
  {
    // A project is a folder; changes are saved as they are made, without
    // asking, and when the window closes.
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QString path;
    QJsonArray saved;
    {
      ts::MainWindow window;
      QString error;
      QVERIFY2(
          window.newProject(directory.path(), QStringLiteral("test"), &error),
          qPrintable(error));
      path = window.projectPath();
      QCOMPARE(path, directory.filePath(QStringLiteral("test/test.terrasoar")));
      QCOMPARE(window.windowTitle(), QStringLiteral("test"));
      QVERIFY(
          QFileInfo(directory.filePath(QStringLiteral("test/data"))).isDir());
      QVERIFY(!window.autosaver()->isPending());
      ts::LayerTreeModel* model = window.layerModel();
      const QModelIndex collection =
          model->addCollection(QStringLiteral("Overlays"));
      model->setData(collection, 0.5, ts::LayerTreeModel::OpacityRole);
      QVERIFY(window.autosaver()->isPending());
      const int64_t saves = window.autosaver()->saveCount();
      QVERIFY(QTest::qWaitFor(
          [&]() { return !window.autosaver()->isPending(); }, 5000));
      QCOMPARE(window.autosaver()->saveCount(), saves + 1);
      std::optional<ts::Project> onDisk = ts::loadProject(path, &error);
      if (!onDisk) {
        QFAIL(qPrintable(error));
      }
      QCOMPARE(onDisk->layers, model->toJson());
      saved = model->toJson();
      // The camera: saved when the window closes, if not before.
      ts::GlobeView* globe = globeOf(window);
      if (globe != nullptr) {
        globe->setPose(ts::CameraPose{51.5, -0.1, 2.0e5, 30.0, 40.0});
      }
    }
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.openProject(path, &error), qPrintable(error));
    QCOMPARE(window.layerModel()->toJson(), saved);
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      const ts::CameraPose& pose = globe->controller().camera().pose();
      QCOMPARE(pose.targetLatDeg, 51.5);
      QCOMPARE(pose.rangeM, 2.0e5);
    }
    // Opening it changes nothing, so nothing is waiting to be saved.
    QVERIFY(!window.autosaver()->isPending());
    // A damaged file leaves the project as it was.
    QDir(directory.path()).mkdir(QStringLiteral("broken"));
    QFile broken(directory.filePath(QStringLiteral("broken/broken.terrasoar")));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.write("{ not json");
    broken.close();
    QVERIFY(!window.openProject(broken.fileName(), &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(window.layerModel()->toJson(), saved);
    QCOMPARE(window.projectPath(), path);
  }

  void startupProject()
  {
    // The program starts in the project used last, else in "default"
    // (made the first time) in the projects folder.
    ts::openSettings()->remove(QStringLiteral("projects/last"));
    const QString defaultFile = ts::ProjectStore::defaultProjectFile();
    QDir(QFileInfo(defaultFile).absolutePath()).removeRecursively();
    QString message;
    {
      ts::MainWindow window;
      QVERIFY(window.projectStore() == nullptr);
      QVERIFY(window.openStartupProject(&message));
      QVERIFY2(message.isEmpty(), qPrintable(message));
      QCOMPARE(window.projectPath(), defaultFile);
      QCOMPARE(window.windowTitle(), QStringLiteral("default"));
      // The default project has the default layers.
      QVERIFY(topCount(window.layerModel()) >= 2);
      // Open Default Project is off in the default project.
      QAction* openDefault = window.findChild<QAction*>(
          QStringLiteral("openDefaultProjectAction"));
      if (openDefault == nullptr) {
        QFAIL("no Open Default Project");
      }
      QVERIFY(!openDefault->isEnabled());
      // Another project: remembered, and Open Default Project is on.
      QTemporaryDir dir;
      QString error;
      QVERIFY2(window.newProject(dir.path(), QStringLiteral("Survey"), &error),
               qPrintable(error));
      QVERIFY(openDefault->isEnabled());
      QCOMPARE(
          ts::openSettings()->value(QStringLiteral("projects/last")),
          QVariant(dir.filePath(QStringLiteral("Survey/Survey.terrasoar"))));
      {
        ts::MainWindow second;
        QVERIFY(second.openStartupProject(&message));
        // It is open here, so the second window gets the default one.
        QVERIFY2(message.contains(QStringLiteral("open in another program")),
                 qPrintable(message));
        QCOMPARE(second.projectPath(), defaultFile);
      }
      openDefault->trigger();
      QCOMPARE(window.projectPath(), defaultFile);
      QVERIFY(!openDefault->isEnabled());
      QVERIFY2(
          window.openProject(
              dir.filePath(QStringLiteral("Survey/Survey.terrasoar")), &error),
          qPrintable(error));
      window.closeProject();
      QVERIFY(window.projectStore() == nullptr);
      QCOMPARE(window.windowTitle(), QStringLiteral("Terra Soar"));
      // The project used last has gone: the default one, and why.
    }
    ts::MainWindow window;
    QVERIFY(window.openStartupProject(&message));
    QVERIFY(!message.isEmpty());
    QCOMPARE(window.projectPath(), defaultFile);
  }

  void projectsInsideProjects()
  {
    // A project can't be made inside another, nor a copy saved there.
    QTemporaryDir dir;
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.newProject(dir.path(), QStringLiteral("Outer"), &error),
             qPrintable(error));
    const QString inside = dir.filePath(QStringLiteral("Outer/data"));
    QVERIFY(!window.newProject(inside, QStringLiteral("Inner"), &error));
    QVERIFY2(error.contains(QStringLiteral("inside another project")),
             qPrintable(error));
    QVERIFY(!window.saveProjectCopy(inside, QStringLiteral("Inner"), &error));
    QVERIFY(
        !QFileInfo::exists(dir.filePath(QStringLiteral("Outer/data/Inner"))));
    QCOMPARE(window.projectPath(),
             dir.filePath(QStringLiteral("Outer/Outer.terrasoar")));
    // The dialog says so and won't accept it.
    ts::NewProjectDialog dialog(QStringLiteral("New Project"),
                                QStringLiteral("Inner"), inside, &window);
    QVERIFY(!dialog.okButton()->isEnabled());
    QVERIFY(
        dialog.problem().contains(QStringLiteral("inside another project")));
    dialog.locationBox()->setText(QDir::toNativeSeparators(dir.path()));
    QVERIFY2(dialog.okButton()->isEnabled(), qPrintable(dialog.problem()));
    dialog.nameBox()->setText(QStringLiteral("  "));
    QVERIFY(!dialog.okButton()->isEnabled());
    dialog.nameBox()->setText(QStringLiteral("Outer"));
    QVERIFY(dialog.problem().contains(QStringLiteral("isn't empty")));
    dialog.nameBox()->setText(QStringLiteral("New: one"));
    QVERIFY(dialog.okButton()->isEnabled());
    QCOMPARE(dialog.name(), QStringLiteral("New: one"));
    QCOMPARE(dialog.location(), QDir::cleanPath(dir.path()));
  }

  void projectTree()
  {
    QTemporaryDir dir;
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.newProject(dir.path(), QStringLiteral("Field"), &error),
             qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    const QPersistentModelIndex root = model->projectRoot();
    // The project's entry, named after it, holds everything.
    QCOMPARE(model->rowCount(), 1);
    QCOMPARE(model->data(root).toString(), QStringLiteral("Field"));
    QCOMPARE(window.windowTitle(), QStringLiteral("Field"));
    // Renamed there: the project's name, not its folder's.
    QVERIFY(model->setData(root, QStringLiteral("Field work")));
    QCOMPARE(window.windowTitle(), QStringLiteral("Field work"));
    model->setData(root, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY2(window.saveProject(&error), qPrintable(error));
    QCOMPARE(window.projectPath(),
             dir.filePath(QStringLiteral("Field/Field.terrasoar")));
    std::optional<ts::Project> saved =
        ts::loadProject(window.projectPath(), &error);
    if (!saved) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(saved->name, QStringLiteral("Field work"));
    QCOMPARE(saved->root.value(QStringLiteral("visible")).toBool(true), false);
    model->setData(root, Qt::Checked, Qt::CheckStateRole);
    // Add Folder: into the project; its entry can't be removed.
    QTreeView* view =
        window.findChild<QTreeView*>(QStringLiteral("layerTreeView"));
    QPushButton* addFolder =
        window.findChild<QPushButton*>(QStringLiteral("addCollectionButton"));
    QPushButton* remove =
        window.findChild<QPushButton*>(QStringLiteral("removeLayerButton"));
    if (view == nullptr || addFolder == nullptr || remove == nullptr) {
      QFAIL("layer dock widgets missing");
    }
    QVERIFY(addFolder->text().contains(QStringLiteral("Folder")));
    view->setCurrentIndex(root);
    QVERIFY(!remove->isEnabled());
    addFolder->click();
    const QPersistentModelIndex folder = topRow(model, 0);
    QCOMPARE(model->data(folder).toString(), QStringLiteral("New Folder"));
    QVERIFY(remove->isEnabled());
    projectTreeData(&window, folder, dir.path());
  }

  void kmlInProject()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // In a project, KML is copied in and edited there: the file opened
    // never changes.
    QTemporaryDir dir;
    const QString original =
        QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml");
    const QString picture =
        QStringLiteral(TS_TEST_DATA_DIR "/kml/images/overlay.png");
    const QByteArray originalBytes = fileBytes(original);
    const QDateTime originalTime = QFileInfo(original).lastModified();
    const QDateTime pictureTime = QFileInfo(picture).lastModified();
    QString error;
    QString projectFile;
    QString docId;
    {
      ts::MainWindow window;
      QVERIFY2(window.newProject(dir.path(), QStringLiteral("Kml"), &error),
               qPrintable(error));
      projectFile = window.projectPath();
      const QDir project(window.projectStore()->projectDir());
      ts::LayerTreeModel* model = window.layerModel();
      QVERIFY2(window.openFile(original, &error), qPrintable(error));
      const QPersistentModelIndex document = topRow(model, 0);
      docId = model->data(document, ts::LayerTreeModel::NodeIdRole).toString();
      QCOMPARE(model->data(document, ts::LayerTreeModel::DirRole).toString(),
               QStringLiteral("data/everything"));
      QCOMPARE(fileBytes(
                   project.filePath(QStringLiteral("data/everything/doc.kml"))),
               originalBytes);
      QVERIFY(QFileInfo::exists(project.filePath(
          QStringLiteral("data/everything/images/overlay.png"))));
      // A KMZ is unpacked.
      QVERIFY2(window.openFile(
                   QStringLiteral(TS_TEST_DATA_DIR "/kml/archive.kmz"), &error),
               qPrintable(error));
      QVERIFY(QFileInfo::exists(
          project.filePath(QStringLiteral("data/archive/doc.kml"))));
      QVERIFY(QFileInfo::exists(
          project.filePath(QStringLiteral("data/archive/files/icon.png"))));
      // Edited with no step of its own: renaming a place makes the copy
      // editable, and saving the project writes it.
      const QModelIndex shapes =
          childNamed(*model, topRow(model, 1), QStringLiteral("Shapes"));
      const QModelIndex point =
          childNamed(*model, shapes, QStringLiteral("A point"));
      const QString pointId =
          model->data(point, ts::LayerTreeModel::NodeIdRole).toString();
      if (window.kmlEntryFeature(pointId) == nullptr) {
        QFAIL("no feature");
      }
      ts::KmlFeature renamed = *window.kmlEntryFeature(pointId);
      renamed.name = QStringLiteral("Renamed point");
      QVERIFY(window.setKmlEntryFeature(pointId, renamed, std::nullopt));
      // Still the same entry, still where it was on disk.
      QCOMPARE(model->data(topRow(model, 1), ts::LayerTreeModel::NodeIdRole)
                   .toString(),
               docId);
      QVERIFY2(window.saveProject(&error), qPrintable(error));
      QVERIFY(
          fileBytes(project.filePath(QStringLiteral("data/everything/doc.kml")))
              .contains("Renamed point"));
      // Exported: a copy; the document stays the project's.
      const QString exported = dir.filePath(QStringLiteral("out.kml"));
      const QString key = window.ensureKmlEditable(docId);
      QVERIFY(window.saveKmlDocument(key, exported));
      QVERIFY(fileBytes(exported).contains("Renamed point"));
      QCOMPARE(window.kmlEditDocument(key)->filePath(),
               project.filePath(QStringLiteral("data/everything/doc.kml")));
      kmlInProjectMoves(&window, docId);
    }
    // The file opened is as it was.
    QCOMPARE(fileBytes(original), originalBytes);
    QCOMPARE(QFileInfo(original).lastModified(), originalTime);
    QCOMPARE(QFileInfo(picture).lastModified(), pictureTime);
    // Opened again, the project shows the edit.
    ts::MainWindow again;
    QVERIFY2(again.openProject(projectFile, &error), qPrintable(error));
    const QModelIndex document = again.layerModel()->indexOfId(docId);
    QVERIFY(document.isValid());
    const QModelIndex shapes =
        childNamed(*again.layerModel(), document, QStringLiteral("Shapes"));
    QVERIFY(
        childNamed(*again.layerModel(), shapes, QStringLiteral("Renamed point"))
            .isValid());
  }

  void dataIntoProject()
  {
    // Data added to a project is copied in, or linked, as the user says;
    // the file added never changes.
    QTemporaryDir dir;
    const QString original =
        QStringLiteral(TS_TEST_DATA_DIR "/../orbits/data/stations.tle");
    const QDateTime originalTime = QFileInfo(original).lastModified();
    QString error;
    QString projectFile;
    QString copiedId;
    {
      ts::MainWindow window;
      QVERIFY2(window.newProject(dir.path(), QStringLiteral("Data"), &error),
               qPrintable(error));
      projectFile = window.projectPath();
      const QDir project(window.projectStore()->projectDir());
      ts::LayerTreeModel* model = window.layerModel();
      std::optional<bool> answer = true;
      int64_t askedBytes = -1;
      window.setImportModeChooser([&](const QString&, int64_t bytes) {
        askedBytes = bytes;
        return answer;
      });
      // Copied: shown from the file meanwhile, then from the copy.
      QVERIFY2(window.addSatelliteFile(original, &error), qPrintable(error));
      QCOMPARE(askedBytes, QFileInfo(original).size());
      const QModelIndex copied = topRow(model, 0);
      copiedId = model->data(copied, ts::LayerTreeModel::NodeIdRole).toString();
      QVERIFY(waitForCopies(window));
      const QString inProject =
          project.filePath(QStringLiteral("data/stations.tle"));
      QCOMPARE(layerPathOf(*model, copiedId), inProject);
      QCOMPARE(fileBytes(inProject), fileBytes(original));
      // No longer said to be copying (old elements may make it offline).
      QVERIFY(
          model
              ->data(model->indexOfId(copiedId), ts::LayerTreeModel::StatusRole)
              .toInt() !=
          static_cast<int32_t>(ts::ProviderStatus::State::Busy));
      // Linked: where it is.
      answer = false;
      QVERIFY2(window.addSatelliteFile(original, &error), qPrintable(error));
      QCOMPARE(layerPathOf(
                   *model,
                   model->data(topRow(model, 0), ts::LayerTreeModel::NodeIdRole)
                       .toString()),
               QFileInfo(original).absoluteFilePath());
      // Cancelled: nothing added.
      answer = std::nullopt;
      const int32_t rows = topCount(model);
      window.addSatelliteFile(original, &error);
      QCOMPARE(topCount(model), rows);
      // Removed while copying: nothing stays in the project.
      answer = true;
      QVERIFY2(window.addSatelliteFile(original, &error), qPrintable(error));
      QVERIFY(model->removeNode(topRow(model, 0)));
      QVERIFY(waitForCopies(window));
      QVERIFY(!QFileInfo::exists(
          project.filePath(QStringLiteral("data/stations (2).tle"))));
      // The project file gives the copy relative to its folder.
      QVERIFY2(window.saveProject(&error), qPrintable(error));
      QVERIFY(fileBytes(projectFile).contains("\"data/stations.tle\""));
      QVERIFY(
          !fileBytes(projectFile)
               .contains(project.filePath(QStringLiteral("data")).toUtf8()));
    }
    QCOMPARE(QFileInfo(original).lastModified(), originalTime);
    // Opened again: the copy, where the project now is.
    ts::MainWindow again;
    QVERIFY2(again.openProject(projectFile, &error), qPrintable(error));
    QCOMPARE(layerPathOf(*again.layerModel(), copiedId),
             QDir(QFileInfo(projectFile).absolutePath())
                 .filePath(QStringLiteral("data/stations.tle")));
  }

  void kmlBetweenDocuments()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // A place dragged from one document into another moves there, with
    // its style; Ctrl copies it; Undo in either takes back both changes.
    QTemporaryDir dir;
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.newProject(dir.path(), QStringLiteral("Two"), &error),
             qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    const QString file = QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml");
    QVERIFY2(window.openFile(file, &error), qPrintable(error));
    window.findChild<ts::LayerTreeDock*>()->setCurrentIndex(QModelIndex());
    QVERIFY2(window.openFile(file, &error), qPrintable(error));
    // Two copies of the same file: rows 0 (b) and 1 (a).
    const QString bId =
        model->data(topRow(model, 0), ts::LayerTreeModel::NodeIdRole)
            .toString();
    const QString aId =
        model->data(topRow(model, 1), ts::LayerTreeModel::NodeIdRole)
            .toString();
    const std::function<QModelIndex(const QString&)> shapesOf =
        [&](const QString& rootId) {
          return childNamed(*model, model->indexOfId(rootId),
                            QStringLiteral("Shapes"));
        };
    const std::function<QModelIndex(const QString&)> pointIn =
        [&](const QString& rootId) {
          return childNamed(*model, shapesOf(rootId),
                            QStringLiteral("A point"));
        };
    // What, then where, as in a drag.
    // NOLINTBEGIN(bugprone-easily-swappable-parameters)
    const std::function<void(const QModelIndex&, const QModelIndex&,
                             Qt::DropAction)>
        drop = [&](const QModelIndex& what, const QModelIndex& into,
                   Qt::DropAction action) {
          const std::unique_ptr<QMimeData> data(model->mimeData({what}));
          QVERIFY(model->canDropMimeData(data.get(), action, 0, 0, into));
          model->dropMimeData(data.get(), action, 0, 0, into);
          QCoreApplication::processEvents();
        };
    // NOLINTEND(bugprone-easily-swappable-parameters)
    const int32_t shapesInB = model->rowCount(shapesOf(bId));
    // Moved: out of a, into b's root.
    drop(pointIn(aId), model->indexOfId(bId), Qt::MoveAction);
    QVERIFY(!pointIn(aId).isValid());
    QVERIFY(childNamed(*model, model->indexOfId(bId), QStringLiteral("A point"))
                .isValid());
    QCOMPARE(model->rowCount(shapesOf(bId)), shapesInB);
    // Undone in one: both back.
    QVERIFY(window.undoKml());
    QVERIFY(pointIn(aId).isValid());
    QVERIFY(
        !childNamed(*model, model->indexOfId(bId), QStringLiteral("A point"))
             .isValid());
    QVERIFY(window.redoKml());
    QVERIFY(!pointIn(aId).isValid());
    // Copied (Ctrl): b keeps it, a has it again.
    drop(childNamed(*model, model->indexOfId(bId), QStringLiteral("A point")),
         shapesOf(aId), Qt::CopyAction);
    QVERIFY(pointIn(aId).isValid());
    QVERIFY(childNamed(*model, model->indexOfId(bId), QStringLiteral("A point"))
                .isValid());
    // Both written when the project is saved.
    QVERIFY2(window.saveProject(&error), qPrintable(error));
    const QDir project(window.projectStore()->projectDir());
    QVERIFY(
        fileBytes(project.filePath(QStringLiteral("data/everything/doc.kml")))
            .contains("A point"));
    QVERIFY(fileBytes(
                project.filePath(QStringLiteral("data/everything (2)/doc.kml")))
                .contains("A point"));
    // Not into a folder outside KML.
    const QPersistentModelIndex folder =
        model->addCollection(QStringLiteral("Plain"), model->projectRoot(), 0);
    const std::unique_ptr<QMimeData> data(
        model->mimeData({QModelIndex(pointIn(aId))}));
    QVERIFY(!model->canDropMimeData(data.get(), Qt::MoveAction, 0, 0, folder));
  }

  void kmlStaysTogether()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // A KML document's entries are KML; nothing else goes in among them,
    // and what is added with KML selected goes above the document.
    ts::MainWindow window;
    QString error;
    QVERIFY2(
        window.openFile(QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"),
                        &error),
        qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    const QPersistentModelIndex document = topRow(model, 0);
    QCOMPARE(model->kmlKind(document), ts::LayerTreeModel::KmlKind::Document);
    const QPersistentModelIndex shapes = model->index(0, 0, document);
    QCOMPARE(model->kmlKind(shapes), ts::LayerTreeModel::KmlKind::Feature);
    QCOMPARE(model->kmlKind(topRow(model, 1)),
             ts::LayerTreeModel::KmlKind::None);
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QPushButton* addFolder =
        window.findChild<QPushButton*>(QStringLiteral("addCollectionButton"));
    if (dock == nullptr || addFolder == nullptr) {
      QFAIL("layer dock missing");
    }
    dock->setCurrentIndex(shapes);
    addFolder->click();
    QCOMPARE(model->data(topRow(model, 0)).toString(),
             QStringLiteral("New Folder"));
    QCOMPARE(model->kmlKind(topRow(model, 0)),
             ts::LayerTreeModel::KmlKind::None);
    QCOMPARE(QModelIndex(document), topRow(model, 1));
    // A second document opened with KML selected: beside, not inside.
    dock->setCurrentIndex(shapes);
    QVERIFY2(
        window.openFile(QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"),
                        &error),
        qPrintable(error));
    QCOMPARE(model->kmlKind(topRow(model, 1)),
             ts::LayerTreeModel::KmlKind::Document);
    QCOMPARE(QModelIndex(document), topRow(model, 2));
    // Saved and opened again, the marks stay.
    const QJsonArray layers = model->toJson();
    QCOMPARE(layers.at(2).toObject().value(QStringLiteral("kml")).toString(),
             QStringLiteral("document"));
  }

  void projectCopyAndRestore()
  {
    QTemporaryDir dir;
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.newProject(dir.path(), QStringLiteral("Work"), &error),
             qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    model->addCollection(QStringLiteral("First"));
    QVERIFY2(window.saveProject(&error), qPrintable(error));
    // The first save keeps a backup of it.
    const std::vector<ts::ProjectBackup> first =
        window.projectStore()->backups();
    QCOMPARE(first.size(), std::size_t{1});
    // A copy: a new project with the same layers; this one stays open.
    QVERIFY2(
        window.saveProjectCopy(dir.path(), QStringLiteral("Work copy"), &error),
        qPrintable(error));
    QCOMPARE(window.projectPath(),
             dir.filePath(QStringLiteral("Work/Work.terrasoar")));
    const std::optional<ts::Project> copy = ts::loadProject(
        dir.filePath(QStringLiteral("Work copy/Work copy.terrasoar")), &error);
    if (!copy) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(copy->name, QStringLiteral("Work copy"));
    QCOMPARE(copy->layers, model->toJson());
    // A change, then back to the earlier version.
    const QJsonArray before = model->toJson();
    model->addCollection(QStringLiteral("Second"));
    QVERIFY2(window.restoreProjectBackup(first.front().id, &error),
             qPrintable(error));
    QCOMPARE(model->toJson(), before);
    QVERIFY(!window.autosaver()->isPending());
    // The version replaced was kept, so the restore can be undone.
    QCOMPARE(window.projectStore()->backups().size(), std::size_t{2});
    QAction* restore =
        window.findChild<QAction*>(QStringLiteral("restoreProjectAction"));
    QAction* copyAction =
        window.findChild<QAction*>(QStringLiteral("saveProjectCopyAction"));
    QAction* newAction =
        window.findChild<QAction*>(QStringLiteral("newProjectAction"));
    QMenu* file = window.findChild<QMenu*>(QStringLiteral("fileMenu"));
    if (restore == nullptr || copyAction == nullptr || newAction == nullptr ||
        file == nullptr) {
      QFAIL("File menu actions missing");
    }
    QVERIFY(restore->isEnabled());
    QCOMPARE(newAction->text(), QStringLiteral("&New Project…"));
    // Save and Save As have gone: projects are saved as they change.
    QVERIFY(window.findChild<QAction*>(QStringLiteral("saveProjectAction")) ==
            nullptr);
    const QList<QAction*> actions = file->actions();
    QVERIFY(actions.indexOf(newAction) == 0);
    QVERIFY(actions.indexOf(copyAction) < actions.indexOf(restore));
  }

  void idleProjectSavesNothing()
  {
    // Nothing changes while the window sits there: nothing waits to be
    // saved, so no timer runs.
    QTemporaryDir dir;
    ts::MainWindow window;
    window.resize(640, 480);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QString error;
    QVERIFY2(window.newProject(dir.path(), QStringLiteral("Idle"), &error),
             qPrintable(error));
    // Once the window has settled (a slow software renderer, as on
    // Windows CI, can take a few seconds to lay out and draw its first
    // frames), nothing more is waiting: a change that kept coming back
    // would fail every round.
    bool idle = false;
    for (int32_t round = 0; round < 4 && !idle; ++round) {
      QTest::qWait(1500);
      window.autosaver()->flush();
      const int64_t saves = window.autosaver()->saveCount();
      QTest::qWait(1500);
      idle = !window.autosaver()->isPending() &&
             window.autosaver()->saveCount() == saves;
    }
    QVERIFY(idle);
  }

  void navigationControlsMenu()
  {
    // View → Navigation Controls is checkable, beside Scale Bar and
    // Attributions, on by default; off, the controls are gone and clicks
    // where they were reach the view. It and the corner are kept in the
    // settings.
    const std::unique_ptr<QSettings> settings = ts::openSettings();
    settings->remove(QStringLiteral("view/navigationControls"));
    settings->remove(QStringLiteral("view/navigationControlsCorner"));
    settings->sync();
    {
      ts::MainWindow window;
      window.show();
      QVERIFY(QTest::qWaitForWindowExposed(&window));
      QAction* action = window.findChild<QAction*>(
          QStringLiteral("navigationControlsAction"));
      if (action == nullptr) {
        QFAIL("no navigationControlsAction");
      }
      QVERIFY(action->isCheckable());
      QMenu* view = window.findChild<QMenu*>(QStringLiteral("viewMenu"));
      if (view == nullptr) {
        QFAIL("no view menu");
      }
      const QList<QAction*> items = view->actions();
      const int32_t attributions = static_cast<int32_t>(items.indexOf(
          window.findChild<QAction*>(QStringLiteral("attributionsAction"))));
      QVERIFY(attributions > 0);
      QCOMPARE(items.indexOf(action), attributions + 1);
      QCOMPARE(items.at(attributions - 1),
               window.findChild<QAction*>(QStringLiteral("scaleBarAction")));
      ts::GlobeView* globe = globeOf(window);
      if (globe == nullptr) {
        QVERIFY(!action->isEnabled());
        QSKIP("No OpenGL view on this platform.");
      }
      QVERIFY(action->isChecked());
      ts::NavigationOverlay* overlay = globe->navigationOverlay();
      QVERIFY(overlay->isVisible());
      QWidget* compass = overlay->control(QStringLiteral("navigationCompass"));
      const QPoint onCompass = compass->mapTo(globe, compass->rect().center());
      QCOMPARE(globe->childAt(onCompass), compass);
      // In the top right, clear of the edges.
      QVERIFY(overlay->geometry().right() < globe->width());
      QVERIFY(overlay->geometry().left() > globe->width() / 2);
      QVERIFY(overlay->geometry().top() > 0);
      // Off: nothing there but the view, on the globe and the map.
      action->setChecked(false);
      QVERIFY(!overlay->isVisible());
      QVERIFY(globe->childAt(onCompass) == nullptr);
      globe->setViewMode(ts::ViewMode::Map, false);
      QVERIFY(!overlay->isVisible());
      globe->setViewMode(ts::ViewMode::Globe, false);
      action->setChecked(true);
      QVERIFY(overlay->isVisible());
      // Another corner.
      QAction* bottomLeft = window.findChild<QAction*>(
          QStringLiteral("navigationCorner_bottom-left"));
      if (bottomLeft == nullptr) {
        QFAIL("no corner action");
      }
      bottomLeft->trigger();
      QCOMPARE(overlay->corner(), ts::OverlayCorner::BottomLeft);
      QVERIFY(overlay->geometry().left() < globe->width() / 2);
      QVERIFY(overlay->geometry().bottom() > globe->height() / 2);
      // Clear of the scale bar along the bottom.
      QVERIFY(overlay->geometry().bottom() <
              globe->height() - overlay->unitPx());
      action->setChecked(false);
    }
    {
      // Kept for the next start.
      ts::MainWindow window;
      window.show();
      QVERIFY(QTest::qWaitForWindowExposed(&window));
      QAction* action = window.findChild<QAction*>(
          QStringLiteral("navigationControlsAction"));
      QVERIFY(!action->isChecked());
      ts::GlobeView* globe = globeOf(window);
      QVERIFY(!globe->isNavigationControlsVisible());
      QCOMPARE(globe->navigationOverlay()->corner(),
               ts::OverlayCorner::BottomLeft);
    }
    settings->remove(QStringLiteral("view/navigationControls"));
    settings->remove(QStringLiteral("view/navigationControlsCorner"));
  }

  void navigationControlsMove()
  {
    // Each control moves the camera the expected way, by mouse, touch and
    // keyboard; holding keeps moving until released; the sliders follow
    // the camera; clicks on the controls never reach the view.
    ts::MainWindow window;
    window.resize(1200, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    ts::NavigationOverlay* overlay = globe->navigationOverlay();
    const ts::Camera& camera = globe->controller().camera();
    const ts::CameraPose start{40.0, 10.0, 2.0e6, 0.0, 0.0};
    globe->setPose(start);
    QSignalSpy clicks(globe, &ts::GlobeView::pointClicked);
    const std::function<QWidget*(const char*)> control =
        [overlay](const char* name) {
          QWidget* c = overlay->control(QLatin1String(name));
          if (c == nullptr) {
            qFatal("no control %s", name);
          }
          return c;
        };
    // Every check waits for its value: on a slow machine the click, the
    // flight and the frame that shows it can all come late.
    const std::function<bool(const std::function<bool()>&)> eventually =
        [](const std::function<bool()>& condition) {
          return QTest::qWaitFor(condition, 10000);
        };
    const std::function<void()> settle = [&]() {
      // A click's flight (0.35 s), however slowly the frames come.
      QTest::qWait(50);
      QVERIFY(QTest::qWaitFor(
          [&]() { return !globe->controller().isAnimating(); }, 10000));
    };
    // At least 6.3 mm across.
    const double leastPx = 6.3 * overlay->logicalDpiY() / 25.4;
    for (QWidget* c : overlay->controls()) {
      QVERIFY2(std::min(c->width(), c->height()) >= leastPx - 1.0,
               qPrintable(c->objectName()));
      QVERIFY2(!c->accessibleName().isEmpty(), qPrintable(c->objectName()));
      QVERIFY2(!c->toolTip().isEmpty(), qPrintable(c->objectName()));
    }
    QVERIFY(control("navigationTurnRight")
                ->toolTip()
                .contains(QLatin1String("(E)")));
    // A click on Up moves a quarter of the view north; Zoom In halves the
    // range; Turn Right turns 15°; Tilt Up tilts 10°.
    QTest::mouseClick(control("navigationPanUp"), Qt::LeftButton);
    settle();
    QVERIFY(eventually([&]() {
      return camera.pose().targetLatDeg > start.targetLatDeg + 1.0;
    }));
    QVERIFY(std::abs(camera.pose().targetLonDeg - start.targetLonDeg) < 0.01);
    globe->setPose(start);
    QTest::mouseClick(control("navigationZoomIn"), Qt::LeftButton);
    settle();
    QVERIFY(eventually([&]() {
      return std::abs(camera.pose().rangeM / start.rangeM - 0.5) < 1e-6;
    }));
    QTest::mouseClick(control("navigationZoomOut"), Qt::LeftButton);
    settle();
    QVERIFY(eventually([&]() {
      return std::abs(camera.pose().rangeM / start.rangeM - 1.0) < 1e-6;
    }));
    QTest::mouseClick(control("navigationTurnRight"), Qt::LeftButton);
    settle();
    QVERIFY(eventually(
        [&]() { return std::abs(camera.pose().headingDeg - 15.0) < 1e-6; }));
    QTest::mouseClick(control("navigationTiltUp"), Qt::LeftButton);
    settle();
    QVERIFY(eventually(
        [&]() { return std::abs(camera.pose().tiltDeg - 10.0) < 1e-6; }));
    // The compass's N turns back to north-up.
    {
      // "N" is drawn 0.36 of the compass's width from its centre, turned
      // by the heading.
      QWidget* dial = control("navigationCompass");
      const double a = -camera.pose().headingDeg * M_PI / 180.0;
      const double r = 0.36 * dial->width();
      const QPoint north =
          dial->rect().center() +
          QPoint(static_cast<int32_t>(std::lround(r * std::sin(a))),
                 static_cast<int32_t>(std::lround(-r * std::cos(a))));
      QTest::mouseClick(dial, Qt::LeftButton, Qt::NoModifier, north);
    }
    QVERIFY(QTest::qWaitFor([&]() { return camera.pose().headingDeg == 0.0; },
                            3000));
    // Dragging the ring turns the view.
    QWidget* compass = control("navigationCompass");
    const QPoint right(compass->width() - 4, compass->height() / 2);
    const QPoint bottom(compass->width() / 2, compass->height() - 4);
    // Events sent directly: Qt 5's QTest::mouseMove moves the real cursor.
    sendMouse(compass, QEvent::MouseButtonPress, right, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(compass, QEvent::MouseMove, bottom, Qt::NoButton, Qt::LeftButton);
    sendMouse(compass, QEvent::MouseButtonRelease, bottom, Qt::LeftButton,
              Qt::NoButton);
    QVERIFY(eventually(
        [&]() { return std::abs(camera.pose().headingDeg - 270.0) < 1.0; }));
    // Holding an arrow keeps moving until released, speeding up.
    globe->setPose(start);
    QWidget* east = control("navigationPanRight");
    QTest::mousePress(east, Qt::LeftButton);
    QTest::qWait(900);
    const double heldLon = camera.pose().targetLonDeg;
    QVERIFY(heldLon > start.targetLonDeg);
    QTest::qWait(300);
    QVERIFY(camera.pose().targetLonDeg > heldLon);
    QVERIFY(globe->controller().panSpeedFactor() > 1.0);
    QTest::mouseRelease(east, Qt::LeftButton);
    QTest::qWait(50);
    const double releasedLon = camera.pose().targetLonDeg;
    QTest::qWait(300);
    QCOMPARE(camera.pose().targetLonDeg, releasedLon);
    QCOMPARE(globe->controller().motion(), static_cast<uint32_t>(ts::NoMotion));
    // The zoom slider: near the top flies close in, and follows the
    // camera; the tilt arc: double click for straight down.
    globe->setPose(start);
    QWidget* slider = control("navigationZoomSlider");
    QTest::mouseClick(slider, Qt::LeftButton, Qt::NoModifier,
                      QPoint(slider->width() / 2, 2));
    settle();
    QVERIFY(eventually([&]() { return camera.pose().rangeM < 1.0e3; }));
    QVERIFY(eventually([&]() { return overlay->state().zoomFraction > 0.95; }));
    globe->setPose(start);
    QVERIFY(QTest::qWaitFor(
        [&]() { return overlay->state().zoomFraction < 0.6; }, 5000));
    QVERIFY(overlay->state().zoomText.contains(QLatin1String("km")));
    QWidget* arc = control("navigationTiltArc");
    QTest::mouseClick(arc, Qt::LeftButton, Qt::NoModifier,
                      QPoint(arc->width() - 2, arc->height() / 4));
    QVERIFY(eventually([&]() { return camera.pose().tiltDeg > 50.0; }));
    QTest::mouseDClick(arc, Qt::LeftButton);
    QVERIFY(eventually([&]() { return camera.pose().tiltDeg == 0.0; }));
    // Home: the start view.
    QTest::mouseClick(control("navigationHome"), Qt::LeftButton);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return std::abs(camera.pose().rangeM -
                          ts::GlobeView::homePose().rangeM) < 1.0;
        },
        6000));
    // Touch: a tap is a press and a release. The touch events go straight
    // to the control, which takes touch itself: QTest's touch reaches
    // widgets unreliably on Windows (as mouse events made of it, or not at
    // all with Qt 5), and Qt passes touch only to widgets that ask for it.
    globe->setPose(start);
    QWidget* zoomIn = control("navigationZoomIn");
    zoomIn->setAttribute(Qt::WA_AcceptTouchEvents, true);
    const QPoint middle = zoomIn->rect().center();
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    // Qt 6 leaves the device to us (Qt 5 registers it for good).
    const std::unique_ptr<QPointingDevice> touchDevice(
        QTest::createTouchDevice());
    const QPointF inWindow(zoomIn->mapTo(zoomIn->window(), middle));
    const QPointF onScreen(zoomIn->mapToGlobal(middle));
    for (const QEventPoint::State state :
         {QEventPoint::State::Pressed, QEventPoint::State::Released}) {
      const QEventPoint point(0, state, inWindow, onScreen);
      QTouchEvent event(state == QEventPoint::State::Pressed
                            ? QEvent::TouchBegin
                            : QEvent::TouchEnd,
                        touchDevice.get(), Qt::NoModifier, {point});
      QCoreApplication::sendEvent(zoomIn, &event);
    }
#else
    QTouchDevice* touch = QTest::createTouchDevice();
    for (const Qt::TouchPointState state :
         {Qt::TouchPointPressed, Qt::TouchPointReleased}) {
      QTouchEvent::TouchPoint point(0);
      point.setPos(QPointF(middle));
      point.setState(state);
      QTouchEvent event(state == Qt::TouchPointPressed ? QEvent::TouchBegin
                                                       : QEvent::TouchEnd,
                        touch, Qt::NoModifier, state, {point});
      QCoreApplication::sendEvent(zoomIn, &event);
    }
#endif
    // The tap's click may come a little later (Windows makes it of the
    // touch): wait for the zoom it asks for.
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return std::abs(camera.pose().rangeM / start.rangeM - 0.5) < 1e-6;
        },
        5000));
    // The keyboard: Enter on a focused control.
    globe->setPose(start);
    zoomIn->setFocus(Qt::TabFocusReason);
    QTest::keyClick(zoomIn, Qt::Key_Return);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return std::abs(camera.pose().rangeM / start.rangeM - 0.5) < 1e-6;
        },
        5000));
    // Tab from the view reaches the controls.
    window.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&window));
    globe->setFocus(Qt::OtherFocusReason);
    bool reached = false;
    for (int32_t i = 0; i < 40 && !reached; ++i) {
      QWidget* focused = QApplication::focusWidget();
      QTest::keyClick(focused != nullptr ? focused : globe, Qt::Key_Tab);
      reached = QApplication::focusWidget() != nullptr &&
                QApplication::focusWidget()->parentWidget() == overlay;
    }
    QVERIFY(reached);
    // The map: the same controls turn and tilt it, to the map's limit.
    globe->setViewMode(ts::ViewMode::Map, false);
    QTest::mouseClick(control("navigationTurnLeft"), Qt::LeftButton);
    settle();
    QVERIFY2(eventually([&]() {
               return std::abs(camera.pose().headingDeg - 345.0) < 1e-6;
             }),
             qPrintable(QString::number(camera.pose().headingDeg)));
    QTest::mouseClick(arc, Qt::LeftButton, Qt::NoModifier,
                      QPoint(arc->width() - 2, 2));
    QVERIFY(eventually([&]() {
      return camera.pose().tiltDeg == ts::Camera::maximumMapTiltDeg;
    }));
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return overlay->state().maximumTiltDeg ==
                 ts::Camera::maximumMapTiltDeg;
        },
        5000));
    // Nothing reached the view as a click on the globe.
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() +
                 100);
    QCOMPARE(clicks.count(), 0);
    // With the controls shown and nothing moving, the view stops drawing.
    QVERIFY(QTest::qWaitFor([&]() { return !globe->isLoadingTiles(); }, 20000));
    QVERIFY2(waitUntilQuiet(globe), "the view kept drawing");
    // Then quiet for a second: one late repaint is allowed (Windows CI
    // sometimes draws one), a view that keeps drawing draws many.
    const int32_t idle = globe->framesRendered();
    QTest::qWait(1000);
    const int32_t stray = globe->framesRendered() - idle;
    QVERIFY2(
        stray <= 1,
        qPrintable(QStringLiteral("%1 frames drawn while idle").arg(stray)));
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      window.grab().save(
          QDir(shots).filePath(QStringLiteral("navigation-map.png")));
    }
  }

  void navigationMoveUpDown()
  {
    // Space and C, and the Move up and Move down controls, raise and lower
    // the eye straight up and down; the two controls sit under the tilt
    // arc without covering another.
    ts::MainWindow window;
    window.resize(1200, 900);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    ts::NavigationOverlay* overlay = globe->navigationOverlay();
    QWidget* up = overlay->control(QStringLiteral("navigationMoveUp"));
    QWidget* down = overlay->control(QStringLiteral("navigationMoveDown"));
    if (up == nullptr || down == nullptr) {
      QFAIL("no Move up or Move down control");
    }
    QVERIFY(up->toolTip().contains(QLatin1String("(Space)")));
    QVERIFY(down->toolTip().contains(QLatin1String("(C)")));
    const std::vector<QWidget*> controls = overlay->controls();
    for (std::size_t i = 0; i < controls.size(); ++i) {
      QVERIFY2(overlay->rect().contains(controls[i]->geometry()),
               qPrintable(controls[i]->objectName()));
      for (std::size_t j = i + 1; j < controls.size(); ++j) {
        QVERIFY2(!controls[i]->geometry().intersects(controls[j]->geometry()),
                 qPrintable(controls[i]->objectName() + QLatin1Char(' ') +
                            controls[j]->objectName()));
      }
    }
    const ts::Camera& camera = globe->controller().camera();
    const ts::CameraPose start{40.0, 10.0, 2.0e6, 0.0, 0.0};
    globe->setPose(start);
    const std::function<bool(const std::function<bool()>&)> eventually =
        [](const std::function<bool()>& condition) {
          return QTest::qWaitFor(condition, 10000);
        };
    // A click: twice as high, then back.
    QTest::mouseClick(up, Qt::LeftButton);
    QVERIFY(eventually([&]() {
      return !globe->controller().isAnimating() &&
             std::abs(camera.pose().rangeM / start.rangeM - 2.0) < 1e-6;
    }));
    QTest::mouseClick(down, Qt::LeftButton);
    QVERIFY(eventually([&]() {
      return !globe->controller().isAnimating() &&
             std::abs(camera.pose().rangeM / start.rangeM - 1.0) < 1e-6;
    }));
    // Tilted, a click up moves the target ahead along the heading (north).
    const ts::CameraPose tilted{40.0, 10.0, 2.0e5, 0.0, 60.0};
    globe->setPose(tilted);
    QTest::mouseClick(up, Qt::LeftButton);
    QVERIFY(eventually([&]() {
      return !globe->controller().isAnimating() &&
             camera.pose().targetLatDeg > tilted.targetLatDeg + 1.0;
    }));
    QCOMPARE(camera.pose().tiltDeg, 60.0);
    // Space held: up; C held: down.
    globe->setPose(start);
    globe->setFocus();
    QTest::keyPress(globe, Qt::Key_Space);
    QVERIFY(eventually(
        [&]() { return camera.pose().rangeM > 1.2 * start.rangeM; }));
    QTest::keyRelease(globe, Qt::Key_Space);
    const double highM = camera.pose().rangeM;
    QTest::keyPress(globe, Qt::Key_C);
    QVERIFY(eventually([&]() { return camera.pose().rangeM < 0.8 * highM; }));
    QTest::keyRelease(globe, Qt::Key_C);
    QVERIFY(eventually([&]() { return !globe->controller().isAnimating(); }));
  }

  void navigationControlsContrast()
  {
    // On any background (white, black, grey, desert, cloud, a pale map,
    // and the pixels of a busy image) every control's symbol stands 3:1
    // against its halo, and its plate or edge 3:1 against the background,
    // normal, hovered, pressed and at the least opacity (WCAG 2.1 non-text
    // contrast). High contrast: opaque plates.
    QWidget view;
    view.resize(400, 600);
    ts::NavigationOverlay overlay(&view);
    std::vector<QColor> backgrounds = {
        QColor(255, 255, 255), QColor(0, 0, 0),       QColor(128, 128, 128),
        QColor(210, 180, 140), QColor(245, 245, 250), QColor(232, 226, 212),
        QColor(20, 40, 90),    QColor(90, 120, 60)};
    QImage busy(64, 64, QImage::Format_RGB32);
    for (int32_t y = 0; y < busy.height(); ++y) {
      for (int32_t x = 0; x < busy.width(); ++x) {
        busy.setPixelColor(x, y,
                           QColor((x * 37 + y * 11) % 256,
                                  (x * 13 + y * 29) % 256,
                                  (x * 7 + y * 53) % 256));
      }
    }
    for (int32_t i = 0; i < busy.width() * busy.height(); i += 7) {
      backgrounds.push_back(busy.pixelColor(i % 64, i / 64));
    }
    overlay.setHighContrast(false);
    // The states there can be: hover only with the pointer over the
    // controls; a press with it or (touch) without.
    const std::vector<std::array<bool, 3>> states = {
        {false, false, false}, {false, false, true}, {true, false, false},
        {true, true, false},   {true, true, true},   {true, false, true}};
    for (const std::array<bool, 3>& state : states) {
      overlay.setPointerOver(state[0]);
      const bool active = state[0];
      const bool hovered = state[1];
      const bool pressed = state[2];
      {
        {
          const ts::NavigationColours c = overlay.colours(hovered, pressed);
          for (const QColor& under : backgrounds) {
            const QColor halo = ts::navigationComposite(c.halo, under);
            const QColor plate = ts::navigationComposite(c.plate, under);
            const QColor edge = ts::navigationComposite(c.edge, under);
            QVERIFY2(ts::navigationContrastRatio(c.symbol, halo) >= 3.0,
                     qPrintable(under.name()));
            QVERIFY2(ts::navigationContrastRatio(c.accent, halo) >= 3.0,
                     qPrintable(under.name()));
            QVERIFY2(std::max(ts::navigationContrastRatio(plate, under),
                              ts::navigationContrastRatio(edge, under)) >= 3.0,
                     qPrintable(QStringLiteral("%1 %2 %3 %4")
                                    .arg(under.name())
                                    .arg(active)
                                    .arg(hovered)
                                    .arg(pressed)));
          }
        }
      }
    }
    QVERIFY(overlay.plateOpacity() < 1.0 || overlay.isActive());
    overlay.setHighContrast(true);
    QCOMPARE(overlay.plateOpacity(), 1.0);
    QCOMPARE(overlay.colours(false, false).plate.alpha(), 255);
    // Larger fonts, larger controls.
    QFont big = overlay.font();
    big.setPixelSize(40);
    overlay.setFont(big);
    QVERIFY(overlay.unitPx() >= 56);
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      for (const QColor& under : {QColor(Qt::white), QColor(Qt::black)}) {
        overlay.setFont(QFont());
        overlay.setHighContrast(false);
        QPixmap pixmap(overlay.size());
        pixmap.fill(under);
        overlay.render(&pixmap, QPoint(), QRegion(), QWidget::DrawChildren);
        pixmap.save(QDir(shots).filePath(
            QStringLiteral("navigation-%1.png").arg(under.name().mid(1))));
      }
    }
  }

  void mapViewToggle()
  {
    // View > 2D Map changes to the flat map and back, animated, keeping
    // the centre of the view; the map slides under a drag, never turns.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    QAction* mapView =
        window.findChild<QAction*>(QStringLiteral("mapViewAction"));
    if (mapView == nullptr) {
      QFAIL("no mapViewAction");
    }
    if (globe == nullptr) {
      QVERIFY(!mapView->isEnabled());
      QSKIP("No OpenGL view on this platform.");
    }
    QVERIFY(mapView->isEnabled() && !mapView->isChecked());
    QVERIFY(QTest::qWaitFor([&]() { return !globe->isLoadingTiles(); }, 20000));
    globe->setPose(ts::CameraPose{48.0, 11.0, 4.0e6, 40.0, 30.0});
    QCOMPARE(globe->viewMode(), ts::ViewMode::Globe);
    QSignalSpy modeChanges(globe, &ts::GlobeView::viewModeChanged);

    const int32_t framesBefore = globe->framesRendered();
    mapView->trigger();
    QVERIFY(mapView->isChecked());
    QCOMPARE(globe->viewMode(), ts::ViewMode::Map);
    QCOMPARE(modeChanges.size(), 1);
    QVERIFY(globe->controller().isMorphing());
    QVERIFY(QTest::qWaitFor([&]() { return !globe->controller().isMorphing(); },
                            10000));
    // Several frames of the change were drawn, not one jump.
    QVERIFY(globe->framesRendered() > framesBefore + 2);
    const ts::Camera& camera = globe->controller().camera();
    QCOMPARE(camera.morph(), 1.0);
    QCOMPARE(camera.pose().targetLatDeg, 48.0);
    QCOMPARE(camera.pose().targetLonDeg, 11.0);
    QCOMPARE(camera.pose().headingDeg, 0.0);
    QCOMPARE(camera.pose().tiltDeg, 0.0);

    // The pointer readout works on the map: the centre is where it was.
    QLabel* pointer = window.findChild<QLabel*>(QStringLiteral("pointerLabel"));
    if (!pointer) {
      QFAIL("pointer is missing");
    }
    const QPointF centre(globe->width() / 2.0, globe->height() / 2.0);
    sendMouse(globe, QEvent::MouseMove, centre, Qt::NoButton, Qt::NoButton);
    QVERIFY2(pointer->text().startsWith(QStringLiteral("48.0")),
             qPrintable(pointer->text()));

    // A left drag slides the map; a right drag turns it (Phase 20).
    sendMouse(globe, QEvent::MouseButtonPress, centre, Qt::LeftButton,
              Qt::LeftButton);
    sendMouse(globe, QEvent::MouseMove, centre + QPointF(-50.0, 0.0),
              Qt::NoButton, Qt::LeftButton);
    QTest::qWait(150); // held still: no inertia after the release
    sendMouse(globe, QEvent::MouseButtonRelease, centre + QPointF(-50.0, 0.0),
              Qt::LeftButton, Qt::NoButton);
    QVERIFY(camera.pose().targetLonDeg > 11.5);
    QCOMPARE(camera.pose().targetLatDeg, 48.0);
    sendMouse(globe, QEvent::MouseButtonPress, centre, Qt::RightButton,
              Qt::RightButton);
    sendMouse(globe, QEvent::MouseMove, centre + QPointF(80.0, 40.0),
              Qt::NoButton, Qt::RightButton);
    sendMouse(globe, QEvent::MouseButtonRelease, centre + QPointF(80.0, 40.0),
              Qt::RightButton, Qt::NoButton);
    QVERIFY(camera.pose().headingDeg > 5.0);
    ts::CameraPose northUp = camera.pose();
    northUp.headingDeg = 0.0;
    northUp.tiltDeg = 0.0;
    globe->setPose(northUp);

    // The scale bar is drawn, and the map goes idle like the globe.
    QVERIFY(QTest::qWaitFor([&]() { return !globe->isLoadingTiles(); }, 20000));
    QVERIFY2(waitUntilQuiet(globe), "the map kept drawing");
    QVERIFY2(globe->scaleBarText().contains(QStringLiteral("km")),
             qPrintable(globe->scaleBarText()));
    QCOMPARE(window.stateReport().value(QStringLiteral("view")).toString(),
             QStringLiteral("map"));
    QVERIFY(window.stateReport()
                .value(QStringLiteral("imagery_tiles_drawn"))
                .toInt() > 0);
    const int32_t idleFrames = globe->framesRendered();
    QTest::qWait(400);
    QCOMPARE(globe->framesRendered(), idleFrames);
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      globe->grabFramebuffer().save(
          QDir(shots).filePath(QStringLiteral("map-view.png")));
    }

    // Back to the globe.
    const double lonOnMap = camera.pose().targetLonDeg;
    mapView->trigger();
    QVERIFY(!mapView->isChecked());
    QCOMPARE(globe->viewMode(), ts::ViewMode::Globe);
    QVERIFY(QTest::qWaitFor(
        [&]() { return !globe->controller().isAnimating(); }, 10000));
    QCOMPARE(camera.morph(), 0.0);
    QCOMPARE(camera.pose().targetLonDeg, lonOnMap);
    QCOMPARE(modeChanges.size(), 2);
  }

  void projectionMenu()
  {
    // View > Map Projection lists the projections, one checked; choosing
    // another changes the map at once.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QMenu* menu = window.findChild<QMenu*>(QStringLiteral("projectionMenu"));
    if (menu == nullptr) {
      QFAIL("no projectionMenu");
    }
    QCOMPARE(menu->title(), QStringLiteral("Map &Projection"));
    const QList<QAction*> actions = menu->actions();
    // The projections, a separator and Projection Settings.
    QCOMPARE(actions.size(), 25);
    QCOMPARE(actions.at(0)->text(), QStringLiteral("Mercator"));
    QCOMPARE(actions.at(1)->text(), QStringLiteral("Web Mercator"));
    QCOMPARE(actions.at(2)->text(), QStringLiteral("Miller Cylindrical"));
    QCOMPARE(actions.at(3)->text(),
             QStringLiteral("Equidistant Cylindrical (Plate Carrée)"));
    QCOMPARE(actions.at(4)->text(), QStringLiteral("Gall Stereographic"));
    QCOMPARE(actions.at(5)->text(),
             QStringLiteral("Gall–Peters (Gall Orthographic)"));
    QCOMPARE(actions.at(6)->text(), QStringLiteral("Transverse Mercator"));
    QCOMPARE(actions.at(7)->text(),
             QStringLiteral("Universal Transverse Mercator (UTM)"));
    QCOMPARE(actions.at(8)->text(), QStringLiteral("Cassini–Soldner"));
    QCOMPARE(actions.at(9)->text(),
             QStringLiteral("UK National Grid (OSGB36)"));
    QCOMPARE(actions.at(10)->text(),
             QStringLiteral("Rotated Mercator (Oblique Mercator)"));
    QCOMPARE(actions.at(11)->text(), QStringLiteral("Lambert Conformal Conic"));
    QCOMPARE(actions.at(12)->text(), QStringLiteral("American Polyconic"));
    QCOMPARE(actions.at(13)->text(), QStringLiteral("Azimuthal Equidistant"));
    QCOMPARE(actions.at(14)->text(), QStringLiteral("Gnomonic"));
    QCOMPARE(actions.at(15)->text(),
             QStringLiteral("Polar Stereographic (North)"));
    QCOMPARE(actions.at(16)->text(),
             QStringLiteral("Polar Stereographic (South)"));
    QCOMPARE(actions.at(17)->text(), QStringLiteral("Robinson"));
    QCOMPARE(actions.at(18)->text(), QStringLiteral("Mollweide"));
    QCOMPARE(actions.at(19)->text(), QStringLiteral("Winkel Tripel"));
    QCOMPARE(actions.at(20)->text(), QStringLiteral("ARC Zones (RPF)"));
    QCOMPARE(actions.at(21)->text(),
             QStringLiteral("ARC North Polar Zone (RPF)"));
    QCOMPARE(actions.at(22)->text(),
             QStringLiteral("ARC South Polar Zone (RPF)"));
    QVERIFY(actions.at(23)->isSeparator());
    QCOMPARE(actions.at(24)->objectName(),
             QStringLiteral("projectionSettingsAction"));
    // Mercator has no settings.
    QVERIFY(!actions.at(24)->isEnabled());
    QVERIFY(actions.at(0)->isChecked());
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QVERIFY(!actions.at(2)->isEnabled());
      QSKIP("No OpenGL view on this platform.");
    }
    QCOMPARE(globe->mapProjection()->id(), QStringLiteral("mercator"));
    globe->setViewMode(ts::ViewMode::Map, false);
    QVERIFY(!globe->controller().isMorphing());
    QCOMPARE(globe->controller().camera().morph(), 1.0);
    // Mercator can't be centred at 88° N; Miller can.
    globe->setPose(ts::CameraPose{88.0, 0.0, 1.0e6, 0.0, 0.0});
    QVERIFY(globe->controller().camera().pose().targetLatDeg < 85.1);
    actions.at(2)->trigger();
    QCOMPARE(globe->mapProjection()->id(), QStringLiteral("miller"));
    QVERIFY(actions.at(2)->isChecked() && !actions.at(0)->isChecked());
    globe->setPose(ts::CameraPose{88.0, 0.0, 1.0e6, 0.0, 0.0});
    QCOMPARE(globe->controller().camera().pose().targetLatDeg, 88.0);
    QCOMPARE(
        window.stateReport().value(QStringLiteral("projection")).toString(),
        QStringLiteral("miller"));
    QVERIFY(QTest::qWaitFor([&]() { return !globe->isLoadingTiles(); }, 20000));
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      globe->setPose(ts::CameraPose{20.0, 10.0, 5.0e7, 0.0, 0.0});
      QVERIFY(
          QTest::qWaitFor([&]() { return !globe->isLoadingTiles(); }, 20000));
      QTest::qWait(300);
      globe->grabFramebuffer().save(
          QDir(shots).filePath(QStringLiteral("map-miller-world.png")));
    }
  }

  void nationalGridReadout()
  {
    // On the UK National Grid map the status bar gives the grid reference
    // beside the latitude and longitude; on the globe it doesn't.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    QAction* nationalGrid = window.findChild<QAction*>(
        QStringLiteral("projectionAction_uk-national-grid"));
    QAction* settings =
        window.findChild<QAction*>(QStringLiteral("projectionSettingsAction"));
    QLabel* pointer = window.findChild<QLabel*>(QStringLiteral("pointerLabel"));
    if (nationalGrid == nullptr || settings == nullptr || pointer == nullptr) {
      QFAIL("missing actions or labels");
    }
    nationalGrid->trigger();
    QCOMPARE(globe->mapProjection()->id(), QStringLiteral("uk-national-grid"));
    QVERIFY(!settings->isEnabled()); // nothing to set
    // Westminster, on the globe: no grid reference.
    globe->setPose(ts::CameraPose{51.5007, -0.1246, 2.0e4, 0.0, 0.0});
    const QPointF centre(globe->width() / 2.0, globe->height() / 2.0);
    sendMouse(globe, QEvent::MouseMove, centre, Qt::NoButton, Qt::NoButton);
    QVERIFY2(!pointer->text().contains(QStringLiteral("TQ")),
             qPrintable(pointer->text()));
    globe->setViewMode(ts::ViewMode::Map, false);
    globe->setPose(ts::CameraPose{51.5007, -0.1246, 2.0e4, 0.0, 0.0});
    sendMouse(globe, QEvent::MouseMove, centre + QPointF(1.0, 0.0),
              Qt::NoButton, Qt::NoButton);
    QVERIFY2(pointer->text().contains(QStringLiteral("TQ 30")),
             qPrintable(pointer->text()));
    QVERIFY2(pointer->text().startsWith(QStringLiteral("51.50")),
             qPrintable(pointer->text()));
  }

  void rotatedMercatorTwoPlaces()
  {
    // Rotated Mercator's settings: the centre line through two places
    // fills the centre and azimuth; the same place twice says why not.
    const ts::Projection* rotated =
        ts::projectionById(QStringLiteral("rotated-mercator"));
    if (!rotated) {
      QFAIL("rotated is missing");
    }
    ts::ProjectionSettingsDialog dialog(nullptr, rotated);
    QPushButton* use =
        dialog.findChild<QPushButton*>(QStringLiteral("projectionUsePoints"));
    QLabel* message =
        dialog.findChild<QLabel*>(QStringLiteral("projectionPointsMessage"));
    QDoubleSpinBox* azimuth = dialog.findChild<QDoubleSpinBox*>(
        QStringLiteral("projectionParameter_azimuth"));
    QDoubleSpinBox* centreLat = dialog.findChild<QDoubleSpinBox*>(
        QStringLiteral("projectionParameter_centreLatitude"));
    QDoubleSpinBox* secondLat =
        dialog.findChild<QDoubleSpinBox*>(QStringLiteral("projectionPoint2"));
    QDoubleSpinBox* secondLon =
        dialog.findChild<QDoubleSpinBox*>(QStringLiteral("projectionPoint3"));
    if (use == nullptr || message == nullptr || azimuth == nullptr ||
        centreLat == nullptr || secondLat == nullptr || secondLon == nullptr) {
      QFAIL("missing two-places controls");
    }
    // London to New York, the places it starts with.
    use->click();
    QVERIFY(std::abs(centreLat->value() - 52.24) < 0.01);
    QVERIFY(std::abs(azimuth->value() - 75.33) < 0.01);
    QVERIFY(message->text().isEmpty());
    const ts::Projection* chosen = dialog.projection();
    QCOMPARE(chosen->id(), QStringLiteral("rotated-mercator"));
    QVERIFY(chosen != rotated);
    // The same place twice.
    secondLat->setValue(51.4775);
    secondLon->setValue(-0.4614);
    use->click();
    QVERIFY(!message->text().isEmpty());
    QVERIFY(std::abs(azimuth->value() - 75.33) < 0.01); // unchanged
    // Other projections have no such group.
    ts::ProjectionSettingsDialog other(
        nullptr, ts::projectionById(QStringLiteral("transverse-mercator")));
    QVERIFY(other.findChild<QPushButton*>(
                QStringLiteral("projectionUsePoints")) == nullptr);
  }

  void azimuthalPolarPresets()
  {
    // Azimuthal Equidistant's polar presets set the centre on a pole.
    ts::ProjectionSettingsDialog dialog(
        nullptr,
        ts::projectionWith(QStringLiteral("azimuthal-equidistant"),
                           {{QStringLiteral("centreLatitude"), 30.0},
                            {QStringLiteral("centreLongitude"), 20.0}}));
    QPushButton* south =
        dialog.findChild<QPushButton*>(QStringLiteral("projectionSouthPole"));
    QDoubleSpinBox* lat = dialog.findChild<QDoubleSpinBox*>(
        QStringLiteral("projectionParameter_centreLatitude"));
    QDoubleSpinBox* lon = dialog.findChild<QDoubleSpinBox*>(
        QStringLiteral("projectionParameter_centreLongitude"));
    if (south == nullptr || lat == nullptr || lon == nullptr) {
      QFAIL("missing preset controls");
    }
    QCOMPARE(lat->value(), 30.0);
    south->click();
    QCOMPARE(lat->value(), -90.0);
    QCOMPARE(lon->value(), 0.0);
    QCOMPARE(dialog.projection()->parameterValues().at(
                 QStringLiteral("centreLatitude")),
             -90.0);
  }

  void projectionSettings()
  {
    // Equidistant Cylindrical's standard parallel: the settings action is
    // enabled for it, the dialog changes the map, choosing the same
    // projection again keeps the setting, and projects keep it.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    QAction* equidistant = window.findChild<QAction*>(
        QStringLiteral("projectionAction_equidistant-cylindrical"));
    QAction* settings =
        window.findChild<QAction*>(QStringLiteral("projectionSettingsAction"));
    if (equidistant == nullptr || settings == nullptr) {
      QFAIL("missing projection actions");
    }
    equidistant->trigger();
    QCOMPARE(globe->mapProjection()->id(),
             QStringLiteral("equidistant-cylindrical"));
    QVERIFY(settings->isEnabled());

    ts::ProjectionSettingsDialog dialog(&window, globe->mapProjection());
    QDoubleSpinBox* box = dialog.findChild<QDoubleSpinBox*>(
        QStringLiteral("projectionParameter_standardParallel"));
    QPushButton* defaults = dialog.findChild<QPushButton*>(
        QStringLiteral("projectionDefaultsButton"));
    if (box == nullptr || defaults == nullptr) {
      QFAIL("missing dialog controls");
    }
    QCOMPARE(box->value(), 0.0);
    QCOMPARE(box->maximum(), 85.0);
    QCOMPARE(dialog.projection(), globe->mapProjection());
    box->setValue(60.0);
    const ts::Projection* sixty = dialog.projection();
    QVERIFY(sixty != globe->mapProjection());
    defaults->click();
    QCOMPARE(box->value(), 0.0);
    box->setValue(60.0);
    globe->setMapProjection(dialog.projection());
    QCOMPARE(globe->mapProjection(), sixty);
    // Half as wide as Plate Carrée: cos 60° = 0.5.
    QVERIFY(std::abs(globe->mapProjection()->bounds().widthM() -
                     3.14159265358979323846 * 6378137.0) < 1e-3);
    equidistant->trigger();
    QCOMPARE(globe->mapProjection(), sixty);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString error;
    const QString path =
        saveAsProject(window, dir.path(), QStringLiteral("settings"), &error);
    QVERIFY2(!path.isEmpty(), qPrintable(error));
    QAction* mercator =
        window.findChild<QAction*>(QStringLiteral("projectionAction_mercator"));
    if (mercator == nullptr) {
      QFAIL("no Mercator action");
    }
    mercator->trigger();
    QVERIFY(!settings->isEnabled());
    QVERIFY2(window.openProject(path, &error), qPrintable(error));
    QCOMPARE(globe->mapProjection(), sixty);
    QVERIFY(settings->isEnabled());
  }

  // --- WMS
  // ---------------------------------------------------------------------

  void addWmsDialog()
  {
    // The whole dialog against the mock server: the current catalogue
    // arrives, the server's layers are listed, style and format follow the
    // layer, and Add makes the layer's definition.
    std::shared_ptr<ts::test::MockWmsBehaviour> behaviour =
        std::make_shared<ts::test::MockWmsBehaviour>();
    const ts::test::MockHttpServer::Handler wms =
        ts::test::mockWmsHandler(behaviour);
    ts::test::MockHttpServer server;
    const QUrl serviceUrl = server.url(QStringLiteral("/wms"));
    server.setHandler(
        [wms, serviceUrl](const ts::test::MockHttpRequest& request) {
          if (request.url.path() == QLatin1String("/catalogue.json")) {
            return ts::test::mockResponse(
                200,
                "{\"format\": \"terrasoar-wms-catalogue\", \"version\": 1, "
                "\"services\": [{\"title\": \"Mock service\", \"url\": \"" +
                    serviceUrl.toString().toUtf8() +
                    "\", \"description\": \"Circles and lines\", "
                    "\"attribution\": \"Mock Agency\", \"terms\": "
                    "\"https://example.invalid/terms\"}]}",
                "application/json");
          }
          return wms(request);
        });
    qputenv("TS_WMS_CATALOGUE_URL",
            server.url(QStringLiteral("/catalogue.json")).toString().toUtf8());
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(settings);
    ts::AddWmsDialog dialog(network, nullptr);
    qputenv("TS_WMS_CATALOGUE_URL", QByteArray());
    // Built in until the current catalogue arrives.
    QVERIFY(!dialog.catalogue().empty());
    QSignalSpy catalogueUpdated(&dialog, &ts::AddWmsDialog::catalogueUpdated);
    QVERIFY(catalogueUpdated.wait(5000));
    QCOMPARE(dialog.catalogue().size(), std::size_t{1});
    QComboBox* services =
        dialog.findChild<QComboBox*>(QStringLiteral("wmsServiceBox"));
    if (!services) {
      QFAIL("services is missing");
    }
    QCOMPARE(services->count(), 1);
    QCOMPARE(services->itemText(0), QStringLiteral("Mock service"));
    services->setCurrentIndex(0);
    // As if the user picked it (signals are public).
    emit services->activated(0);
    QCOMPARE(services->currentText(), serviceUrl.toString());
    QLabel* about = dialog.findChild<QLabel*>(QStringLiteral("wmsAboutLabel"));
    QVERIFY(about->text().contains(QStringLiteral("Mock Agency")));

    QSignalSpy loaded(&dialog, &ts::AddWmsDialog::capabilitiesLoaded);
    QPushButton* connectButton =
        dialog.findChild<QPushButton*>(QStringLiteral("wmsConnectButton"));
    connectButton->click();
    QVERIFY(dialog.isBusy());
    QVERIFY(loaded.wait(5000));
    QVERIFY(dialog.capabilities().has_value());
    QVERIFY2(dialog.statusText().contains(QStringLiteral("2 layer")),
             qPrintable(dialog.statusText()));
    QTreeWidget* tree =
        dialog.findChild<QTreeWidget*>(QStringLiteral("wmsLayerTree"));
    QCOMPARE(tree->topLevelItemCount(), 1);
    QCOMPARE(tree->topLevelItem(0)->childCount(), 2);
    QPushButton* add =
        dialog.findChild<QPushButton*>(QStringLiteral("wmsAddButton"));
    QVERIFY(!add->isEnabled()); // the group has no name
    QComboBox* styles =
        dialog.findChild<QComboBox*>(QStringLiteral("wmsStyleBox"));
    QComboBox* formats =
        dialog.findChild<QComboBox*>(QStringLiteral("wmsFormatBox"));
    QVERIFY(dialog.selectLayer(QStringLiteral("pattern")));
    QVERIFY(add->isEnabled());
    QCOMPARE(styles->count(), 2); // Default, Plain
    QCOMPARE(formats->currentText(), QStringLiteral("image/png"));
    QVERIFY(dialog.selectLayer(QStringLiteral("background")));
    QCOMPARE(formats->currentText(), QStringLiteral("image/jpeg")); // opaque
    QVERIFY(dialog.findChild<QLabel*>(QStringLiteral("wmsDetailsLabel"))
                ->text()
                .contains(QStringLiteral("EPSG:4326")));
    add->click();
    QCOMPARE(dialog.result(), static_cast<int32_t>(QDialog::Accepted));
    QVERIFY(dialog.layerDefinition().has_value());
    const ts::LayerDefinition definition =
        dialog.layerDefinition().value_or(ts::LayerDefinition{});
    QCOMPARE(definition.type, ts::LayerType::Imagery);
    QCOMPARE(definition.origin, ts::LayerOrigin::Catalogue);
    QCOMPARE(definition.name, QStringLiteral("Opaque background"));
    QString error;
    const std::optional<ts::WmsSource> source =
        ts::WmsSource::fromJson(definition.source, &error);
    if (!source) {
      QFAIL(qPrintable(error));
    }
    const ts::WmsSource added = source.value_or(ts::WmsSource{});
    QCOMPARE(added.layers, QStringList{QStringLiteral("background")});
    QCOMPARE(added.format, QStringLiteral("image/jpeg"));
    QVERIFY(!added.transparent);
    QCOMPARE(added.crs, QStringLiteral("EPSG:4326")); // all the mock offers
    QCOMPARE(added.url, serviceUrl);
    // The layer names no credit; the catalogue's is used.
    QCOMPARE(added.attribution, QStringLiteral("Mock Agency"));
  }

  void addWmtsDialog()
  {
    // The whole dialog against the mock WMTS: the current catalogue
    // arrives, the server's layers are listed, style, format, tile matrix
    // set and the Time dimension follow the layer, the catalogue's credit
    // is used, and Add makes the layer's definition.
    std::shared_ptr<ts::test::MockWmtsBehaviour> behaviour =
        std::make_shared<ts::test::MockWmtsBehaviour>();
    ts::test::MockHttpServer server;
    const QUrl capabilitiesUrl =
        server.url(QStringLiteral("/WMTSCapabilities.xml"));
    const ts::test::MockHttpServer::Handler wmts =
        ts::test::mockWmtsHandler(behaviour, server.url());
    server.setHandler(
        [wmts, capabilitiesUrl](const ts::test::MockHttpRequest& request) {
          if (request.url.path() == QLatin1String("/catalogue.json")) {
            return ts::test::mockResponse(
                200,
                "{\"format\": \"terrasoar-wmts-catalogue\", \"version\": "
                "1, \"services\": [{\"title\": \"Mock tiles\", \"url\": \"" +
                    capabilitiesUrl.toString().toUtf8() +
                    "\", \"description\": \"Circles and lines\", "
                    "\"attribution\": \"Mock Mapping Agency\", \"terms\": "
                    "\"https://example.invalid/terms\"}]}",
                "application/json");
          }
          return wmts(request);
        });
    qputenv("TS_WMTS_CATALOGUE_URL",
            server.url(QStringLiteral("/catalogue.json")).toString().toUtf8());
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(settings);
    ts::AddWmtsDialog dialog(network, nullptr);
    qputenv("TS_WMTS_CATALOGUE_URL", QByteArray());
    // Built in until the current catalogue arrives.
    QVERIFY(!dialog.catalogue().empty());
    QSignalSpy catalogueUpdated(&dialog, &ts::AddWmtsDialog::catalogueUpdated);
    QVERIFY(catalogueUpdated.wait(5000));
    QCOMPARE(dialog.catalogue().size(), std::size_t{1});
    QComboBox* services =
        dialog.findChild<QComboBox*>(QStringLiteral("wmtsServiceBox"));
    if (services == nullptr) {
      QFAIL("wmtsServiceBox missing");
    }
    QCOMPARE(services->itemText(0), QStringLiteral("Mock tiles"));
    services->setCurrentIndex(0);
    emit services->activated(0);
    QCOMPARE(services->currentText(), capabilitiesUrl.toString());
    QLabel* about = dialog.findChild<QLabel*>(QStringLiteral("wmtsAboutLabel"));
    if (about == nullptr) {
      QFAIL("wmtsAboutLabel missing");
    }
    QVERIFY(about->text().contains(QStringLiteral("Mock Mapping Agency")));

    QSignalSpy loaded(&dialog, &ts::AddWmtsDialog::capabilitiesLoaded);
    QPushButton* connectButton =
        dialog.findChild<QPushButton*>(QStringLiteral("wmtsConnectButton"));
    if (connectButton == nullptr) {
      QFAIL("wmtsConnectButton missing");
    }
    connectButton->click();
    QVERIFY(dialog.isBusy());
    QVERIFY(loaded.wait(5000));
    QVERIFY2(dialog.statusText().contains(QStringLiteral("1 layer")),
             qPrintable(dialog.statusText()));
    QVERIFY(dialog.selectLayer(QStringLiteral("pattern")));

    // The layer's choices.
    QComboBox* formats =
        dialog.findChild<QComboBox*>(QStringLiteral("wmtsFormatBox"));
    QComboBox* sets =
        dialog.findChild<QComboBox*>(QStringLiteral("wmtsSetBox"));
    QComboBox* time =
        dialog.findChild<QComboBox*>(QStringLiteral("wmtsDimension_Time"));
    if (formats == nullptr || sets == nullptr || time == nullptr) {
      QFAIL("choice boxes missing");
    }
    QCOMPARE(formats->currentText(), QStringLiteral("image/png"));
    QCOMPARE(formats->count(), 2);
    QCOMPARE(sets->count(), static_cast<int32_t>(ts::test::mockWmtsSetCount));
    // Geographic first: it needs no reprojection.
    QVERIFY(sets->currentData().toString() !=
            QLatin1String("GoogleMapsCompatible"));
    QCOMPARE(time->currentText(), QStringLiteral("2026-01-01"));
    QVERIFY2(dialog.detailsText().contains(
                 QStringLiteral("Credit: Mock Mapping Agency")),
             qPrintable(dialog.detailsText()));
    QVERIFY(dialog.detailsText().contains(QStringLiteral("Tests only")));

    // Another set and a typed date.
    sets->setCurrentIndex(
        sets->findData(QStringLiteral("GoogleMapsCompatible")));
    QVERIFY(dialog.setDimension(QStringLiteral("time"),
                                QStringLiteral("2026-02-01")));
    QVERIFY2(dialog.detailsText().contains(QStringLiteral("Web Mercator")),
             qPrintable(dialog.detailsText()));
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      dialog.show();
      dialog.grab().save(
          QDir(shots).filePath(QStringLiteral("add-wmts-dialog.png")));
    }
    QPushButton* add =
        dialog.findChild<QPushButton*>(QStringLiteral("wmtsAddButton"));
    if (add == nullptr) {
      QFAIL("wmtsAddButton missing");
    }
    QVERIFY(add->isEnabled());
    add->click();
    const std::optional<ts::LayerDefinition>& definition =
        dialog.layerDefinition();
    if (!definition) {
      QFAIL("no layer definition");
    }
    QCOMPARE(definition->type, ts::LayerType::Imagery);
    QCOMPARE(definition->name, QStringLiteral("Test pattern"));
    QString error;
    const std::optional<ts::WmtsSource> source =
        ts::WmtsSource::fromJson(definition->source, &error);
    if (!source) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(source->tileMatrixSet, QStringLiteral("GoogleMapsCompatible"));
    QCOMPARE(source->service, capabilitiesUrl);
    QCOMPARE(source->attribution, QStringLiteral("Mock Mapping Agency"));
    QCOMPARE(source->dimensions.size(), std::size_t{1});
    QCOMPARE(source->dimensions.front().second, QStringLiteral("2026-02-01"));

    // A KVP address works too: GetCapabilities is asked for.
    qputenv("TS_WMTS_CATALOGUE_URL", QByteArray());
    ts::AddWmtsDialog kvp(network, nullptr);
    QSignalSpy kvpLoaded(&kvp, &ts::AddWmtsDialog::capabilitiesLoaded);
    kvp.connectTo(server.url(QStringLiteral("/kvp")).toString());
    QVERIFY(kvpLoaded.wait(5000));
    QVERIFY(kvp.selectLayer(QStringLiteral("pattern")));

    // A WMS server is told apart, with a pointer to the right dialog.
    ts::test::MockHttpServer wmsServer(ts::test::mockWmsHandler(
        std::make_shared<ts::test::MockWmsBehaviour>()));
    ts::AddWmtsDialog wrong(network, nullptr);
    QSignalSpy failed(&wrong, &ts::AddWmtsDialog::connectionFailed);
    wrong.connectTo(wmsServer.url(QStringLiteral("/wms")).toString());
    QVERIFY(failed.wait(5000));
    QVERIFY2(wrong.statusText().contains(
                 QStringLiteral("Add Web Map Service (WMS) Layer")),
             qPrintable(wrong.statusText()));
  }

  void quickMapsOpenStreetMap()
  {
    // Quick Maps → OpenStreetMap adds the XYZ catalogue's entry at once,
    // as the Add XYZ Tile Layer dialog would with nothing changed.
    QFile::remove(ts::xyzCatalogueCachePath());
    ts::MainWindow window;
    QToolButton* button =
        window.findChild<QToolButton*>(QStringLiteral("quickMapsButton"));
    QAction* osm = window.findChild<QAction*>(
        QStringLiteral("quickMapOpenStreetMapAction"));
    if (button == nullptr || osm == nullptr) {
      QFAIL("Quick Maps controls missing");
    }
    QCOMPARE(button->text(), QStringLiteral("Quick Maps"));
    QVERIFY(button->menu()->actions().contains(osm));
    QCOMPARE(osm->text(), QStringLiteral("OpenStreetMap"));
    // The layer is added where the dialog's would be, and selected.
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    if (dock == nullptr) {
      QFAIL("no layer dock");
    }
    ts::LayerTreeModel* model = window.layerModel();
    osm->trigger();
    const ts::LayerDefinition added =
        model->layerDefinition(dock->currentIndex());
    QCOMPARE(added.name, QStringLiteral("OpenStreetMap"));
    QCOMPARE(added.origin, ts::LayerOrigin::Catalogue);
    QCOMPARE(added.type, ts::LayerType::Imagery);
    QVERIFY(added.id.startsWith(QStringLiteral("xyz:")));
    QCOMPARE(added.source.value(QStringLiteral("kind")).toString(),
             QStringLiteral("xyz"));
    QCOMPARE(added.source.value(QStringLiteral("template")).toString(),
             QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png"));
    QCOMPARE(added.source.value(QStringLiteral("maxZoom")).toInt(), 19);

    // OpenTopoMap keeps its subdomains for {s}.
    QAction* topo =
        window.findChild<QAction*>(QStringLiteral("quickMapOpenTopoMapAction"));
    if (topo == nullptr) {
      QFAIL("OpenTopoMap missing");
    }
    QCOMPARE(topo->text(), QStringLiteral("OpenTopoMap"));
    topo->trigger();
    const ts::LayerDefinition topoLayer =
        model->layerDefinition(dock->currentIndex());
    QCOMPARE(topoLayer.name, QStringLiteral("OpenTopoMap"));
    QCOMPARE(
        topoLayer.source.value(QStringLiteral("template")).toString(),
        QStringLiteral("https://{s}.tile.opentopomap.org/{z}/{x}/{y}.png"));
    QCOMPARE(topoLayer.source.value(QStringLiteral("subdomains")).toArray(),
             QJsonArray({QStringLiteral("a"), QStringLiteral("b"),
                         QStringLiteral("c")}));
    QCOMPARE(topoLayer.source.value(QStringLiteral("maxZoom")).toInt(), 17);
  }

  void addXyzDialog()
  {
    // The current catalogue arrives; choosing a service fills the fields;
    // a template the program can't use is explained and Add stays off;
    // Add makes the layer's definition.
    ts::test::MockHttpServer server;
    server.setHandler([](const ts::test::MockHttpRequest& request) {
      if (request.url.path() == QLatin1String("/catalogue.json")) {
        return ts::test::mockResponse(
            200,
            "{\"format\": \"terrasoar-xyz-catalogue\", \"version\": 1, "
            "\"services\": [{\"title\": \"Mock tiles\", \"template\": "
            "\"https://{s}.tiles.example.invalid/{z}/{x}/{y}.png\", "
            "\"subdomains\": [\"a\", \"b\"], \"maxZoom\": 12, "
            "\"description\": \"Circles and lines\", \"attribution\": "
            "\"Mock Mapping Agency\", \"terms\": "
            "\"https://example.invalid/terms\", \"allowBulkDownload\": "
            "false}]}",
            "application/json");
      }
      return ts::test::mockResponse(404, "Not Found", "text/plain");
    });
    // The copy an earlier run fetched would stand in for the built-in one.
    QFile::remove(ts::xyzCatalogueCachePath());
    qputenv("TS_XYZ_CATALOGUE_URL",
            server.url(QStringLiteral("/catalogue.json")).toString().toUtf8());
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    ts::AddXyzDialog dialog(std::make_shared<ts::NetworkClient>(settings),
                            nullptr);
    qputenv("TS_XYZ_CATALOGUE_URL", QByteArray());
    // Built in until the current one arrives.
    QVERIFY(dialog.catalogue().size() >= 4);
    QSignalSpy catalogueUpdated(&dialog, &ts::AddXyzDialog::catalogueUpdated);
    QVERIFY(catalogueUpdated.wait(5000));
    QCOMPARE(dialog.catalogue().size(), std::size_t{1});
    QPushButton* add =
        dialog.findChild<QPushButton*>(QStringLiteral("xyzAddButton"));
    QLineEdit* address =
        dialog.findChild<QLineEdit*>(QStringLiteral("xyzTemplateEdit"));
    QLineEdit* subdomains =
        dialog.findChild<QLineEdit*>(QStringLiteral("xyzSubdomainsEdit"));
    QLineEdit* name =
        dialog.findChild<QLineEdit*>(QStringLiteral("xyzNameEdit"));
    QCheckBox* tms = dialog.findChild<QCheckBox*>(QStringLiteral("xyzTmsBox"));
    QSpinBox* maximumZoom =
        dialog.findChild<QSpinBox*>(QStringLiteral("xyzMaximumZoomBox"));
    QLabel* about = dialog.findChild<QLabel*>(QStringLiteral("xyzAboutLabel"));
    if (add == nullptr || address == nullptr || subdomains == nullptr ||
        name == nullptr || tms == nullptr || maximumZoom == nullptr ||
        about == nullptr) {
      QFAIL("widgets missing");
    }
    QVERIFY(!add->isEnabled());

    QVERIFY(dialog.chooseService(0));
    QCOMPARE(name->text(), QStringLiteral("Mock tiles"));
    QCOMPARE(subdomains->text(), QStringLiteral("a, b"));
    QCOMPARE(maximumZoom->value(), 12);
    QVERIFY(about->text().contains(QStringLiteral("Circles and lines")));
    QVERIFY(about->text().contains(QStringLiteral("offline")));
    QVERIFY(add->isEnabled());

    // {s} without subdomains, then a variable it doesn't know.
    subdomains->clear();
    QVERIFY(!add->isEnabled());
    QVERIFY2(dialog.statusText().contains(QStringLiteral("{s}")),
             qPrintable(dialog.statusText()));
    address->setText(QStringLiteral(
        "https://tiles.example.invalid/{z}/{x}/{y}.png?k={key}"));
    QVERIFY(!add->isEnabled());
    QVERIFY(dialog.statusText().contains(QStringLiteral("{key}")));
    address->setText(
        QStringLiteral("https://tiles.example.invalid/{z}/{x}/{y}.jpg"));
    QVERIFY(add->isEnabled());
    QVERIFY(dialog.statusText().isEmpty());
    tms->setChecked(true);
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      dialog.show();
      dialog.grab().save(
          QDir(shots).filePath(QStringLiteral("add-xyz-dialog.png")));
    }
    add->click();
    const std::optional<ts::LayerDefinition>& definition =
        dialog.layerDefinition();
    if (!definition) {
      QFAIL("no layer definition");
    }
    QCOMPARE(definition->type, ts::LayerType::Imagery);
    QCOMPARE(definition->name, QStringLiteral("Mock tiles"));
    QString error;
    const std::optional<ts::XyzSource> source =
        ts::XyzSource::fromJson(definition->source, &error);
    if (!source) {
      QFAIL(qPrintable(error));
    }
    QVERIFY(source->tms);
    QVERIFY(source->subdomains.isEmpty());
    QCOMPARE(source->maximumZoom, 12);
    QCOMPARE(source->format, QStringLiteral("image/jpeg"));
    QCOMPARE(source->attribution, QStringLiteral("Mock Mapping Agency"));
    QCOMPARE(source->service.host(), QStringLiteral("tiles.example.invalid"));
  }

  void addWmsDialogErrors()
  {
    std::shared_ptr<ts::test::MockWmsBehaviour> behaviour =
        std::make_shared<ts::test::MockWmsBehaviour>();
    behaviour->refuse130 = true;
    ts::test::MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    settings.attempts = 1;
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(settings);
    ts::AddWmsDialog dialog(network, nullptr);
    QSignalSpy loaded(&dialog, &ts::AddWmsDialog::capabilitiesLoaded);
    QSignalSpy failed(&dialog, &ts::AddWmsDialog::connectionFailed);
    // A server that refuses 1.3.0 is asked again in 1.1.1.
    dialog.connectTo(server.url(QStringLiteral("/wms")).toString());
    QVERIFY(loaded.wait(5000));
    QVERIFY(dialog.capabilities().has_value());
    QCOMPARE(dialog.capabilities().value_or(ts::WmsCapabilities{}).version,
             QStringLiteral("1.1.1"));
    QCOMPARE(server.requestCount(), 2);
    // Not a web address.
    dialog.connectTo(QStringLiteral("ftp://example.invalid/wms"));
    QCOMPARE(failed.size(), 1);
    QVERIFY(dialog.statusText().contains(QStringLiteral("https://")));
    // Nobody listening.
    quint16 closedPort = 0;
    {
      QTcpServer probe;
      QVERIFY(probe.listen(QHostAddress::LocalHost, 0));
      closedPort = probe.serverPort();
    }
    dialog.connectTo(QStringLiteral("http://127.0.0.1:%1/wms").arg(closedPort));
    QVERIFY(failed.wait(5000));
    QVERIFY2(dialog.statusText().startsWith(QStringLiteral("Can't reach")),
             qPrintable(dialog.statusText()));
    QVERIFY(dialog.capabilities() == std::nullopt);
    // A web page instead of capabilities.
    behaviour->refuse130 = false;
    ts::test::MockHttpServer page([](const ts::test::MockHttpRequest&) {
      return ts::test::mockResponse(200, "<html><body>Welcome</body></html>",
                                    "text/html");
    });
    dialog.connectTo(page.url(QStringLiteral("/")).toString());
    QVERIFY(failed.wait(5000));
    QVERIFY2(dialog.statusText().contains(QStringLiteral("web page")),
             qPrintable(dialog.statusText()));
  }

  void wmsLayerStatusInTheDock()
  {
    // A WMS layer that can't be opened is marked at once; one whose server
    // can't be reached is marked offline once tiles were asked for.
    QTemporaryDir cache; // before the window, which keeps the cache open
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    settings.attempts = 1;
    ts::WmsProviderSettings wms;
    wms.cacheDirectory = cache.path();
    window.registry().setWmsNetwork(
        std::make_shared<ts::NetworkClient>(settings), wms);
    ts::LayerTreeModel* model = window.layerModel();

    ts::WmsSource broken;
    broken.url = QUrl(QStringLiteral("http://127.0.0.1:9/wms"));
    broken.layers = QStringList{QStringLiteral("x")};
    broken.styles = QStringList{QString()};
    QJsonObject badSource = broken.toJson();
    badSource.insert(QStringLiteral("crs"), QStringLiteral("EPSG:999999"));
    ts::LayerDefinition definition;
    definition.id = QStringLiteral("wms:test-broken");
    definition.origin = ts::LayerOrigin::Catalogue;
    definition.type = ts::LayerType::Imagery;
    definition.name = QStringLiteral("Broken");
    definition.source = badSource;
    const QModelIndex brokenIndex = model->addLayer(definition);
    QCOMPARE(model->data(brokenIndex, ts::LayerTreeModel::StatusRole).toInt(),
             static_cast<int32_t>(ts::ProviderStatus::State::Error));
    QVERIFY(model->data(brokenIndex, Qt::ToolTipRole)
                .toString()
                .contains(QStringLiteral("EPSG:999999")));
    QVERIFY(
        !model->data(brokenIndex, Qt::DecorationRole).value<QIcon>().isNull());

    // Nobody listening on port 9 here (the discard port).
    definition.id = QStringLiteral("wms:test-offline");
    definition.name = QStringLiteral("Unreachable");
    definition.source = broken.toJson();
    const QModelIndex offline = model->addLayer(definition);
    QCOMPARE(model->data(offline, ts::LayerTreeModel::StatusRole).toInt(),
             static_cast<int32_t>(ts::ProviderStatus::State::Ok));
    if (globeOf(window) == nullptr) {
      QSKIP("No OpenGL view: no tiles are asked for.");
    }
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return model->data(offline, ts::LayerTreeModel::StatusRole).toInt() ==
                 static_cast<int32_t>(ts::ProviderStatus::State::Offline);
        },
        15000));
    QVERIFY(model->data(offline, Qt::ToolTipRole)
                .toString()
                .contains(QStringLiteral("127.0.0.1")));
    // The view still goes idle: failed tiles aren't asked for every frame.
    QVERIFY(QTest::qWaitFor(
        [&]() { return !globeOf(window)->isLoadingTiles(); }, 20000));
    QVERIFY2(waitUntilQuiet(globeOf(window)), "the view kept drawing");
    // As in idleViewStopsDrawing: repaints the window system asks for are
    // not the view drawing by itself.
    const int32_t frames = globeOf(window)->framesRendered();
    IdleWitness witness(window, *globeOf(window));
    QTest::qWait(1000);
    const int32_t allowed = 2 + witness.activationChanges();
    QVERIFY2(globeOf(window)->framesRendered() <= frames + allowed,
             qPrintable(QStringLiteral("%1 frames drawn while idle (%2 "
                                       "allowed):\n%3")
                            .arg(globeOf(window)->framesRendered() - frames)
                            .arg(allowed)
                            .arg(witness.report())));
    // Removing the layer forgets its status.
    model->removeNode(offline);
  }

  void wmsLayerDrawsAndIsCredited()
  {
    std::shared_ptr<ts::test::MockWmsBehaviour> behaviour =
        std::make_shared<ts::test::MockWmsBehaviour>();
    ts::test::MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    // Before the window: its providers keep the disk cache open until it
    // goes, and Windows can't delete open files.
    QTemporaryDir cache;
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    ts::WmsProviderSettings wms;
    wms.cacheDirectory = cache.path();
    window.registry().setWmsNetwork(
        std::make_shared<ts::NetworkClient>(settings), wms);
    ts::WmsSource source;
    source.url = server.url(QStringLiteral("/wms"));
    source.layers = QStringList{QStringLiteral("pattern")};
    source.styles = QStringList{QString()};
    source.title = QStringLiteral("Test pattern");
    source.attribution = QStringLiteral("Mock Agency");
    ts::LayerDefinition definition;
    definition.id = QStringLiteral("wms:test-pattern");
    definition.origin = ts::LayerOrigin::Catalogue;
    definition.type = ts::LayerType::Imagery;
    definition.name = source.title;
    definition.source = source.toJson();
    window.layerModel()->addLayer(definition);
    const QJsonObject state = window.stateReport();
    QVERIFY(state.value(QStringLiteral("attributions"))
                .toArray()
                .contains(QStringLiteral("Mock Agency")));
    QVERIFY(state.value(QStringLiteral("layers"))
                .toArray()
                .contains(QStringLiteral("Test pattern")));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    QCOMPARE(globe->imageryLayerCount(), 2);
    QVERIFY(QTest::qWaitFor(
        [&]() { return ts::test::mockGetMapCount(server) > 0; }, 10000));
    QVERIFY(QTest::qWaitFor([&]() { return !globe->isLoadingTiles(); }, 20000));
    // Tiles went to the disk cache.
    QVERIFY(
        !QDir(cache.path()).entryList({QStringLiteral("*.sqlite")}).isEmpty());
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      QTest::qWait(300);
      globe->grabFramebuffer().save(
          QDir(shots).filePath(QStringLiteral("wms-layer.png")));
    }
  }

  void wmsTimeSlider()
  {
    // A WMS layer with TIME: the dialog makes it follow the clock; the
    // time slider appears; each slider position asks GetMap for its own
    // TIME (and the play button steps through them); a fixed time stays.
    std::shared_ptr<ts::test::MockWmsBehaviour> behaviour =
        std::make_shared<ts::test::MockWmsBehaviour>();
    behaviour->timeLayer = true;
    ts::test::MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    QTemporaryDir cache;
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    ts::WmsProviderSettings wms;
    wms.cacheDirectory = cache.path();
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(settings);
    window.registry().setWmsNetwork(network, wms);

    ts::AddWmsDialog dialog(network, nullptr);
    QSignalSpy loaded(&dialog, &ts::AddWmsDialog::capabilitiesLoaded);
    dialog.connectTo(server.url(QStringLiteral("/wms")).toString());
    QVERIFY(loaded.wait(5000));
    QVERIFY(dialog.selectLayer(QStringLiteral("clouds")));
    QVERIFY(dialog.timeModeBox() != nullptr);
    QVERIFY(dialog.timeModeBox()->isVisibleTo(&dialog));
    QCOMPARE(dialog.timeModeBox()->mode(), ts::LayerTime::Mode::Clock);
    const std::optional<ts::LayerTime> chosen = dialog.chosenTime();
    if (!chosen) {
      QFAIL("chosen is missing");
    }
    QCOMPARE(chosen->extent, QStringLiteral("2026-11-01/2026-11-05/P1D"));
    QComboBox* values =
        dialog.findChild<QComboBox*>(QStringLiteral("wmsTimeValueBox"));
    if (values == nullptr) {
      QFAIL("values is missing");
    }
    QVERIFY(!values->isEnabled());
    // A layer without TIME hides the choice.
    QVERIFY(dialog.selectLayer(QStringLiteral("pattern")));
    QVERIFY(!dialog.timeModeBox()->isVisibleTo(&dialog));
    QVERIFY(!dialog.chosenTime().has_value());
    QVERIFY(dialog.selectLayer(QStringLiteral("clouds")));
    QPushButton* add =
        dialog.findChild<QPushButton*>(QStringLiteral("wmsAddButton"));
    if (add == nullptr) {
      QFAIL("add is missing");
    }
    QVERIFY(add->isEnabled());
    add->click();
    const std::optional<ts::LayerDefinition> added = dialog.layerDefinition();
    if (!added) {
      QFAIL("no layer definition");
    }
    const ts::LayerDefinition& definition = *added;
    QVERIFY(definition.source.contains(QStringLiteral("time")));

    // Before the layer: no slider.
    QVERIFY(!window.timeBar()->isVisible());
    window.clock()->setTime(
        ts::parseIsoTime(QStringLiteral("2026-11-03T12:00Z"), QDateTime())
            .value_or(QDateTime()));
    window.layerModel()->addLayer(definition);
    QVERIFY(window.timeBar()->isVisible());
    QCOMPARE(window.timeBar()->extent().count(), int64_t{5});
    QCOMPARE(window.timeBar()->timeText(), QStringLiteral("2026-11-03"));
    QSlider* slider = window.timeBar()->slider();
    QCOMPARE(slider->maximum(), 4);
    QCOMPARE(slider->value(), 2);

    const std::function<QStringList()> requestedTimes = [&server]() {
      QStringList times;
      for (const ts::test::MockHttpRequest& request : server.requests()) {
        const QUrlQuery query(request.url);
        if (query.queryItemValue(QStringLiteral("REQUEST")) ==
            QLatin1String("GetMap")) {
          const QString time = query.queryItemValue(QStringLiteral("TIME"));
          if (!times.contains(time)) {
            times.append(time);
          }
        }
      }
      return times;
    };
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      QVERIFY(QTest::qWaitFor(
          [&]() {
            return requestedTimes().contains(QStringLiteral("2026-11-03"));
          },
          10000));
    }
    // Each slider position: its day, in the clock and in GetMap.
    for (int32_t position = 0; position <= slider->maximum(); ++position) {
      slider->setValue(position);
      const QString day = QStringLiteral("2026-11-0%1").arg(position + 1);
      QCOMPARE(window.timeBar()->timeText(), day);
      QCOMPARE(window.clock()->time(),
               ts::parseIsoTime(day, QDateTime()).value_or(QDateTime()));
      if (globe != nullptr) {
        QVERIFY2(QTest::qWaitFor(
                     [&]() { return requestedTimes().contains(day); }, 10000),
                 qPrintable(requestedTimes().join(QLatin1Char(' '))));
      }
    }
    // Every request asked for one of the layer's days (none for "now").
    for (const QString& time : requestedTimes()) {
      QVERIFY2(time.startsWith(QLatin1String("2026-11-0")), qPrintable(time));
    }
    // Back and forward; playing stops at the last day.
    QVERIFY(window.timeBar()->stepBack());
    QCOMPARE(window.timeBar()->timeText(), QStringLiteral("2026-11-04"));
    QVERIFY(window.timeBar()->stepForward());
    QVERIFY(!window.timeBar()->stepForward());
    window.timeBar()->setStepIntervalMs(20);
    window.timeBar()->play();
    QCOMPARE(window.timeBar()->timeText(), QStringLiteral("2026-11-01"));
    QVERIFY(window.timeBar()->isPlaying());
    QVERIFY(QTest::qWaitFor([&]() { return !window.timeBar()->isPlaying(); },
                            5000));
    QCOMPARE(window.timeBar()->timeText(), QStringLiteral("2026-11-05"));

    // The layer's Time menu fixes it at a day; the clock no longer moves it.
    const QModelIndex layer = topRow(window.layerModel(), 0);
    QMenu* menu = window.findChild<ts::LayerTreeDock*>()->timeMenu(layer);
    if (!menu) {
      QFAIL("menu is missing");
    }
    QAction* second = nullptr;
    for (QAction* action : menu->actions()) {
      if (action->text() == QLatin1String("2026-11-02")) {
        second = action;
      }
    }
    if (!second) {
      QFAIL("second is missing");
    }
    second->trigger();
    const std::optional<ts::LayerTime> fixed = ts::LayerTime::fromSource(
        window.layerModel()->layerDefinition(layer).source);
    if (!fixed) {
      QFAIL("fixed is missing");
    }
    QCOMPARE(fixed->mode, ts::LayerTime::Mode::Fixed);
    QCOMPARE(fixed->valueAt(window.clock()->time()),
             QStringLiteral("2026-11-02"));
    QVERIFY(!window.timeBar()->slider()->isEnabled());

    // Saved in the project.
    QTemporaryDir projects;
    QString error;
    const QString path =
        saveAsProject(window, projects.path(), QStringLiteral("time"), &error);
    QVERIFY2(!path.isEmpty(), qPrintable(error));
    ts::MainWindow reopened;
    QVERIFY2(reopened.openProject(path, &error), qPrintable(error));
    QCOMPARE(reopened.clock()->time(), window.clock()->time());
  }

  void addWfsDialogAndLayer()
  {
    // The dialog against the mock WFS: the current catalogue arrives, the
    // feature types are listed, Add makes a vector layer in the chosen
    // colour; on the globe near the grid its features are asked for by
    // tile, drawn, and listed by What Is Here where clicked.
    std::shared_ptr<ts::test::MockWmsBehaviour> behaviour =
        std::make_shared<ts::test::MockWmsBehaviour>();
    ts::test::MockHttpServer server;
    const QUrl address = server.url(QStringLiteral("/wfs"));
    const ts::test::MockHttpServer::Handler wfs =
        ts::test::mockWfsHandler(behaviour, address);
    server.setHandler([wfs, address](const ts::test::MockHttpRequest& request) {
      if (request.url.path() == QLatin1String("/catalogue.json")) {
        return ts::test::mockResponse(
            200,
            "{\"format\": \"terrasoar-wfs-catalogue\", \"version\": 1, "
            "\"services\": [{\"title\": \"Mock features\", \"url\": \"" +
                address.toString().toUtf8() +
                "\", \"description\": \"A grid\", \"attribution\": "
                "\"Mock Survey Office\", \"terms\": "
                "\"https://example.invalid/terms\"}]}",
            "application/json");
      }
      return wfs(request);
    });
    QFile::remove(ts::wfsCatalogueCachePath());
    qputenv("TS_WFS_CATALOGUE_URL",
            server.url(QStringLiteral("/catalogue.json")).toString().toUtf8());
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(settings);
    ts::AddWfsDialog dialog(network, nullptr);
    qputenv("TS_WFS_CATALOGUE_URL", QByteArray());
    QVERIFY(dialog.catalogue().size() >= 3); // built in
    QSignalSpy catalogueUpdated(&dialog, &ts::AddWfsDialog::catalogueUpdated);
    QVERIFY(catalogueUpdated.wait(5000));
    QCOMPARE(dialog.catalogue().size(), std::size_t{1});
    QSignalSpy loaded(&dialog, &ts::AddWfsDialog::capabilitiesLoaded);
    dialog.connectTo(address.toString());
    QVERIFY(loaded.wait(5000));
    QVERIFY2(dialog.statusText().contains(QStringLiteral("3 feature type")),
             qPrintable(dialog.statusText()));
    QVERIFY(!dialog.selectFeatureType(QStringLiteral("test:nothing")));
    QVERIFY(dialog.selectFeatureType(QStringLiteral("test:areas")));
    QVERIFY2(
        dialog.detailsText().contains(QStringLiteral("Mock Survey Office")),
        qPrintable(dialog.detailsText()));
    QVERIFY(dialog.detailsText().contains(QStringLiteral("application/json")));
    dialog.setColour(QColor(10, 200, 30));
    QPushButton* add =
        dialog.findChild<QPushButton*>(QStringLiteral("wfsAddButton"));
    if (add == nullptr) {
      QFAIL("add is missing");
    }
    QVERIFY(add->isEnabled());
    add->click();
    const std::optional<ts::LayerDefinition> added = dialog.layerDefinition();
    if (!added) {
      QFAIL("no layer definition");
    }
    const ts::LayerDefinition& definition = *added;
    QCOMPARE(definition.type, ts::LayerType::Vector);
    QCOMPARE(definition.source.value(QStringLiteral("kind")).toString(),
             QStringLiteral("wfs"));
    const ts::VectorStyle style = ts::VectorStyle::fromJson(definition.style);
    QCOMPARE(style.outline, QColor(10, 200, 30));
    QCOMPARE(style.fill.alpha(), 64);

    // In the window.
    QTemporaryDir cache;
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::WmsProviderSettings web;
    web.cacheDirectory = cache.path();
    window.registry().setWmsNetwork(network, web);
    window.layerModel()->addLayer(definition);
    QVERIFY(window.stateReport()
                .value(QStringLiteral("attributions"))
                .toArray()
                .contains(QStringLiteral("Mock Survey Office")));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    QCOMPARE(globe->vectorLayerCount(), 3);
    // Whole globe: the layer's minimum level isn't reached, nothing asked.
    QTest::qWait(300);
    QVERIFY(ts::test::mockWfsRequests(server).empty());
    globe->setPose(ts::CameraPose{-5.0, -5.0, 1.5e6, 0.0, 0.0});
    QVERIFY(QTest::qWaitFor(
        [&]() { return !ts::test::mockWfsRequests(server).empty(); }, 10000));
    QVERIFY(QTest::qWaitFor([&]() { return !globe->isLoadingTiles(); }, 20000));
    for (const ts::test::MockWfsRequest& request :
         ts::test::mockWfsRequests(server)) {
      QCOMPARE(request.type, QStringLiteral("test:areas"));
    }
    // What Is Here: the square under the point, from the features loaded.
    QCOMPARE(window.identifyAt(ts::LonLat{-5.5, -5.5}, 0.002), 1);
    ts::FeatureInfoWindow* results = window.featureInfoWindow();
    if (!results) {
      QFAIL("results is missing");
    }
    const QString text = results->resultsText();
    QVERIFY2(text.contains(QStringLiteral("cell -6 -6")), qPrintable(text));
    QVERIFY2(text.startsWith(QStringLiteral("Grid areas")), qPrintable(text));
    // Beside the square: nothing to show.
    QCOMPARE(window.identifyAt(ts::LonLat{-5.9, -5.9}, 0.002), 0);
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      globe->grabFramebuffer().save(
          QDir(shots).filePath(QStringLiteral("wfs-layer.png")));
      dialog.grab().save(
          QDir(shots).filePath(QStringLiteral("add-wfs-dialog.png")));
    }
  }

  void openKmlManyFolders()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // 10,000 placemarks in 400 folders, styled through a StyleMap, the
    // document switched off: listed one by one, quickly; while the file's
    // entry is there its document is kept (never read again because
    // nothing of it is drawn). Switched on, the entries are drawn as one
    // layer, each folder whose placemarks are all on one part of it.
    constexpr int32_t folders = 400;
    constexpr int32_t each = 25;
    QByteArray xml = QByteArrayLiteral(
        "<kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document>"
        "<name>Many</name><visibility>0</visibility>"
        "<Style id=\"sn\"><IconStyle><scale>1.2</scale></IconStyle></Style>"
        "<StyleMap id=\"m\"><Pair><key>normal</key><styleUrl>#sn</styleUrl>"
        "</Pair></StyleMap>");
    for (int32_t f = 0; f < folders; ++f) {
      xml += "<Folder><name>F" + QByteArray::number(f) + "</name>";
      for (int32_t p = 0; p < each; ++p) {
        xml += "<Placemark><name>P" + QByteArray::number(f) + '-' +
               QByteArray::number(p) +
               "</name><styleUrl>#m</styleUrl><Point><coordinates>" +
               QByteArray::number(-10.0 + 0.05 * p) + ',' +
               QByteArray::number(40.0 + 0.05 * f) +
               "</coordinates></Point></Placemark>";
      }
      xml += "</Folder>";
    }
    xml += "</Document></kml>";
    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    const QString path = directory.filePath(QStringLiteral("many.kml"));
    {
      QFile file(path);
      QVERIFY(file.open(QIODevice::WriteOnly));
      QCOMPARE(file.write(xml), static_cast<qint64>(xml.size()));
    }
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* view = window.globeView();
    if (view == nullptr) {
      QFAIL("no view");
    }
    QElapsedTimer timer;
    timer.start();
    QString error;
    QVERIFY2(window.openFile(path, &error), qPrintable(error));
    const int64_t openMs = timer.restart();
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex document = topRow(model, 0);
    QCOMPARE(model->data(document).toString(), QStringLiteral("Many"));
    QCOMPARE(model->rowCount(document), folders);
    QCOMPARE(model->rowCount(model->index(folders - 1, 0, document)), each);
    // Kept, though nothing draws it: there without its file.
    QVERIFY(QFile::remove(path));
    window.updateKmlRegions();
    QVERIFY(ts::sharedKmlDocument(path, nullptr) != nullptr);
    const std::function<std::vector<QJsonObject>()> kmlSources = [&window]() {
      std::vector<QJsonObject> sources;
      const QJsonArray& drawn = window.drawnVectorSources();
      // NOLINTNEXTLINE(modernize-loop-convert)
      for (int32_t i = 0; i < drawn.size(); ++i) {
        const QJsonObject source = drawn.at(i).toObject();
        if (source.value(QStringLiteral("kind")).toString() ==
            QLatin1String("kml")) {
          sources.push_back(source);
        }
      }
      return sources;
    };
    QVERIFY(kmlSources().empty());
    // On: one layer, a part per folder; every icon.
    timer.restart();
    model->setData(document, Qt::Checked, Qt::CheckStateRole);
    const int64_t onMs = timer.restart();
    std::vector<QJsonObject> drawn = kmlSources();
    QCOMPARE(drawn.size(), std::size_t{1});
    QCOMPARE(drawn.front().value(QStringLiteral("containers")).toArray().size(),
             folders);
    QCOMPARE(view->billboards().size(),
             static_cast<std::size_t>(folders * each));
    // One placemark off: its folder's others are drawn one by one.
    const QModelIndex folder = model->index(7, 0, document);
    model->setData(model->index(3, 0, folder), Qt::Unchecked,
                   Qt::CheckStateRole);
    const int64_t offMs = timer.elapsed();
    drawn = kmlSources();
    QCOMPARE(drawn.size(), std::size_t{1});
    QCOMPARE(drawn.front().value(QStringLiteral("containers")).toArray().size(),
             folders - 1 + each - 1);
    QCOMPARE(view->billboards().size(),
             static_cast<std::size_t>(folders * each - 1));
    qInfo("%s", qPrintable(QStringLiteral("10,000 placemarks in 400 folders: "
                                          "opened in %1 ms, on in %2 ms, one "
                                          "off in %3 ms")
                               .arg(openMs)
                               .arg(onMs)
                               .arg(offMs)));
    QVERIFY2(openMs < 10000, qPrintable(QString::number(openMs)));
    QVERIFY2(onMs < 10000, qPrintable(QString::number(onMs)));
    QVERIFY2(offMs < 10000, qPrintable(QString::number(offMs)));
    // A click on a placemark drawn as part of the one layer: its balloon.
    QCOMPARE(
        window.identifyAt(ts::LonLat{-10.0 + 0.05 * 2, 40.0 + 0.05 * 7}, 0.001),
        1);
    ts::BalloonWindow* balloon = window.balloonWindow();
    if (balloon == nullptr) {
      QFAIL("no balloon");
    }
    QVERIFY2(balloon->text().contains(QStringLiteral("P7-2")),
             qPrintable(balloon->text()));
    // The off one has none.
    balloon->hide();
    window.identifyAt(ts::LonLat{-10.0 + 0.05 * 3, 40.0 + 0.05 * 7}, 0.001);
    QVERIFY(!balloon->isVisible() ||
            !balloon->text().contains(QStringLiteral("P7-3")));
    model->removeNode(document);
    QVERIFY(QTest::qWaitFor(
        [&path]() { return ts::sharedKmlDocument(path, nullptr) == nullptr; },
        5000));
  }

  void openKml()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // A KML document in the layer tree: a collection per folder, each
    // placemark an entry (a vector layer) of its own, named after it,
    // visibility as written; a click
    // on a placemark shows its balloon; a folder can be flown to.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    const int32_t before = topCount(window.layerModel());
    QString error;
    QVERIFY(!window.openFile(
        QStringLiteral(TS_TEST_DATA_DIR "/kml/nothing.kml"), &error));
    QVERIFY(!error.isEmpty());
    QVERIFY2(
        window.openFile(QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"),
                        &error),
        qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    QCOMPARE(topCount(model), before + 1);
    const QModelIndex document = topRow(model, 0);
    QCOMPARE(model->data(document).toString(), QStringLiteral("Everything"));
    QVERIFY(
        model->data(document, ts::LayerTreeModel::IsCollectionRole).toBool());
    // Shapes, Times and places, two ground overlays, a screen overlay, a
    // network link and the document's own placemark.
    QCOMPARE(model->rowCount(document), 7);
    const QModelIndex shapes = model->index(0, 0, document);
    QCOMPARE(model->data(shapes).toString(), QStringLiteral("Shapes"));
    QCOMPARE(model->rowCount(shapes), 5);
    QStringList names;
    for (int32_t i = 0; i < model->rowCount(shapes); ++i) {
      names << model->data(model->index(i, 0, shapes)).toString();
    }
    QCOMPARE(names,
             QStringList({QStringLiteral("A point"), QStringLiteral("A line"),
                          QStringLiteral("A ring"),
                          QStringLiteral("A polygon with a hole"),
                          QStringLiteral("Two points and a line")}));
    const QModelIndex point = model->index(0, 0, shapes);
    QCOMPARE(model->data(point, ts::LayerTreeModel::LayerTypeRole).toInt(),
             static_cast<int32_t>(ts::LayerType::Vector));
    const QJsonObject pointSource = model->layerDefinition(point).source;
    QCOMPARE(pointSource.value(QStringLiteral("kind")).toString(),
             QStringLiteral("kml"));
    // The placemark itself is the layer's container: it draws that alone.
    QCOMPARE(pointSource.value(QStringLiteral("container")).toString(),
             QStringLiteral("0.0"));
    // A click on the point: its balloon.
    QCOMPARE(window.identifyAt(ts::LonLat{-1.8904, 52.4862}, 0.001), 1);
    ts::BalloonWindow* balloon = window.balloonWindow();
    if (balloon == nullptr) {
      QFAIL("no balloon");
    }
    QVERIFY(balloon->isVisible());
    QVERIFY2(balloon->text().contains(QStringLiteral("A point")),
             qPrintable(balloon->text()));
    QVERIFY(balloon->text().contains(QStringLiteral("Fly there")));
    // Nowhere near a placemark: nothing.
    QCOMPARE(window.identifyAt(ts::LonLat{100.0, -40.0}, 0.001), 0);
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QVERIFY(dock != nullptr);
    {
      // A click on an element on the map makes its entry current in the
      // tree, its folder opened; a ground overlay's too. A right click
      // offers its Properties.
      dock->view()->collapseAll();
      dock->setCurrentIndex(document);
      window.identifyAt(ts::LonLat{-1.8904, 52.4862}, 0.001);
      QCOMPARE(dock->currentIndex(), point);
      QVERIFY(dock->view()->isExpanded(shapes));
      window.identifyAt(ts::LonLat{1.0, 41.0}, 0.001);
      QCOMPARE(model->data(dock->currentIndex()).toString(),
               QStringLiteral("A quad"));
      dock->setCurrentIndex(document);
      const std::unique_ptr<QMenu> mapMenu =
          window.kmlMapMenu(ts::LonLat{-1.8904, 52.4862}, 0.001);
      if (!mapMenu) {
        QFAIL("no menu on the map");
      }
      QCOMPARE(dock->currentIndex(), point);
      const QAction* properties = mapMenu->findChild<QAction*>(
          QStringLiteral("kmlMapPropertiesAction"));
      QVERIFY(properties != nullptr && properties->isEnabled());
      QVERIFY(!window.kmlMapMenu(ts::LonLat{100.0, -40.0}, 0.001));
    }
    // Fly There on the Shapes folder.
    QMenu* menu = dock->contextMenu(shapes);
    if (menu == nullptr) {
      QFAIL("no context menu");
    }
    QAction* fly = menu->findChild<QAction*>(QStringLiteral("flyThereAction"));
    if (fly == nullptr) {
      QFAIL("no Fly There");
    }
    fly->trigger();
    // The point's icons and labels are drawn over the view where they
    // are in sight.
    ts::GlobeView* view = window.findChild<ts::GlobeView*>();
    QVERIFY(view != nullptr);
    // Double-clicking the folder flies there too (not renaming it).
    view->setPose(ts::CameraPose{0.0, 100.0, 2.0e7, 0.0, 0.0});
    dock->doubleClick(shapes);
    QVERIFY(QTest::qWaitFor([&]() {
      return std::abs(view->controller().camera().pose().targetLatDeg - 52.0) <
             2.0;
    }));
    QCOMPARE(model->data(shapes).toString(), QStringLiteral("Shapes"));
    view->setPose(ts::CameraPose{52.4862, -1.8904, 400000.0, 0.0, 0.0});
    QVERIFY(QTest::qWaitFor([&]() { return view->billboardsDrawn() >= 1; }));
    QVERIFY(view->labelsDrawn() >= 1);
    // Each label drawn once into an image, kept for the next frames.
    QVERIFY(view->labelImagesKept() >= view->labelsDrawn());
    // From the other side of the Earth they are hidden.
    view->setPose(ts::CameraPose{-52.0, 178.0, 400000.0, 0.0, 0.0});
    QVERIFY(QTest::qWaitFor([&]() { return view->billboardsDrawn() == 0; }));
    QCOMPARE(view->billboardsDrawn(), 0);
    // Switched off with their folder: none.
    view->setPose(ts::CameraPose{52.4862, -1.8904, 400000.0, 0.0, 0.0});
    model->setData(shapes, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY(QTest::qWaitFor([&]() { return view->billboardsDrawn() == 0; }));
    QCOMPARE(view->billboardsDrawn(), 0);
    model->setData(shapes, Qt::Checked, Qt::CheckStateRole);
    QVERIFY(QTest::qWaitFor([&]() { return view->billboardsDrawn() >= 1; }));
    // A KMZ, through the same door.
    QVERIFY2(window.openFile(
                 QStringLiteral(TS_TEST_DATA_DIR "/kml/archive.kmz"), &error),
             qPrintable(error));
    QCOMPARE(model->data(topRow(model, 0)).toString(),
             QStringLiteral("In an archive"));
    const QJsonObject state = window.stateReport();
    QVERIFY(state.value(QStringLiteral("layers"))
                .toArray()
                .contains(QStringLiteral("Pinned")));
  }

  void balloonColours()
  {
    // A balloon without a BalloonStyle follows the program's palette, so
    // it stays readable in dark mode; one with a style has its colours.
    const QPalette original = QApplication::palette();
    QPalette dark = original;
    dark.setColor(QPalette::Base, QColor(30, 30, 30));
    dark.setColor(QPalette::Text, QColor(230, 230, 230));
    QApplication::setPalette(dark);
    {
      ts::BalloonWindow balloon(nullptr);
      QTextBrowser* text = balloon.findChild<QTextBrowser*>();
      if (text == nullptr) {
        QApplication::setPalette(original);
        QFAIL("no balloon text");
      }
      balloon.showBalloon(QStringLiteral("P"), QStringLiteral("<p>Hi</p>"),
                          QColor(), QColor(), std::nullopt, QString());
      QCOMPARE(text->palette().color(QPalette::Base), QColor(30, 30, 30));
      QCOMPARE(text->palette().color(QPalette::Text), QColor(230, 230, 230));
      balloon.showBalloon(QStringLiteral("P"), QStringLiteral("<p>Hi</p>"),
                          QColor(255, 255, 200), QColor(0, 0, 80), std::nullopt,
                          QString());
      QCOMPARE(text->palette().color(QPalette::Base), QColor(255, 255, 200));
      QCOMPARE(text->palette().color(QPalette::Text), QColor(0, 0, 80));
      // Shown again without a style, it follows the program once more.
      balloon.showBalloon(QStringLiteral("P"), QStringLiteral("<p>Hi</p>"),
                          QColor(), QColor(), std::nullopt, QString());
      QCOMPARE(text->palette().color(QPalette::Base), QColor(30, 30, 30));
      QCOMPARE(text->palette().color(QPalette::Text), QColor(230, 230, 230));
    }
    QApplication::setPalette(original);
  }

  void errorTextColours()
  {
    // Error messages are a deep red on a light window and a lighter red on
    // a dark one, so they stay easy to read.
    QPalette light;
    light.setColor(QPalette::Window, QColor(240, 240, 240));
    QPalette dark;
    dark.setColor(QPalette::Window, QColor(45, 45, 45));
    QVERIFY(!ts::isDarkPalette(light) && ts::isDarkPalette(dark));
    QCOMPARE(ts::errorTextColor(light), QColor(0xc0, 0x39, 0x2b));
    const QColor onDark = ts::errorTextColor(dark);
    QVERIFY(onDark.lightness() > ts::errorTextColor(light).lightness());
    QVERIFY(ts::errorTextStyleSheet(dark).contains(onDark.name()));
    // Warnings likewise, in orange.
    QCOMPARE(ts::warningTextColor(light), QColor(0xc0, 0x60, 0x00));
    QVERIFY(ts::warningTextColor(dark).lightness() >
            ts::warningTextColor(light).lightness());
  }

  void kmlHeights()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // Shapes above the ground, with walls, drawn over the globe; flat on
    // the map.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QString error;
    QVERIFY2(window.openFile(
                 QStringLiteral(TS_TEST_DATA_DIR "/kml/heights.kml"), &error),
             qPrintable(error));
    ts::GlobeView* view = window.findChild<ts::GlobeView*>();
    QVERIFY(view != nullptr);
    view->setPose(ts::CameraPose{51.5, 0.5, 600000.0, 0.0, 50.0});
    QVERIFY(QTest::qWaitFor([&]() { return view->raisedShapesDrawn() == 2; }));
    QCOMPARE(view->raisedShapesDrawn(), 2);
    QVERIFY(QTest::qWaitFor([&]() { return view->billboardsDrawn() >= 1; }));
    view->setPose(ts::CameraPose{-51.5, 179.0, 600000.0, 0.0, 0.0});
    QVERIFY(QTest::qWaitFor([&]() { return view->raisedShapesDrawn() == 0; }));
    QCOMPARE(view->raisedShapesDrawn(), 0);
  }

  void kmlOpacity()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // A KML file's opacity in the tree, and its entries', reach all it
    // draws: icons and labels, screen overlays, shapes above the ground,
    // lines and areas, ground overlays.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QString error;
    QVERIFY2(
        window.openFile(QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"),
                        &error),
        qPrintable(error));
    QVERIFY2(window.openFile(
                 QStringLiteral(TS_TEST_DATA_DIR "/kml/heights.kml"), &error),
             qPrintable(error));
    ts::GlobeView* view = window.findChild<ts::GlobeView*>();
    QVERIFY(view != nullptr);
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex everything =
        kmlFileEntry(*model, QStringLiteral("everything.kml"));
    const QModelIndex heights =
        kmlFileEntry(*model, QStringLiteral("heights.kml"));
    QVERIFY(everything.isValid() && heights.isValid());
    QVERIFY(QTest::qWaitFor([&]() {
      return !view->billboards().empty() && !view->screenOverlays().empty();
    }));
    QVERIFY(paintedAt(*view, 1.0));
    // Both files' shapes: one in everything.kml, two in heights.kml.
    QVERIFY(QTest::qWaitFor(
        [&]() { return view->raisedShapes().size() == std::size_t{3}; }));
    const std::vector<ts::RaisedShapeDraw> before = view->raisedShapes();
    model->setData(everything, 0.4, ts::LayerTreeModel::OpacityRole);
    model->setData(heights, 0.5, ts::LayerTreeModel::OpacityRole);
    // Each file's things at its own opacity.
    std::size_t heightsIcons = 0;
    for (const ts::BillboardDraw& b : view->billboards()) {
      QVERIFY2(std::abs(b.opacity - 0.4) < 1e-9 ||
                   std::abs(b.opacity - 0.5) < 1e-9,
               qPrintable(QString::number(b.opacity)));
      heightsIcons += std::abs(b.opacity - 0.5) < 1e-9 ? 1U : 0U;
    }
    QVERIFY(heightsIcons < view->billboards().size());
    for (const ts::ScreenOverlayDraw& s : view->screenOverlays()) {
      QCOMPARE(s.opacity, 0.4);
    }
    const std::vector<ts::RaisedShapeDraw>& after = view->raisedShapes();
    QCOMPARE(after.size(), before.size());
    for (std::size_t i = 0; i < after.size(); ++i) {
      QVERIFY(alphaScaled(before[i].fill, after[i].fill));
      QVERIFY(alphaScaled(before[i].line, after[i].line));
      QVERIFY(before[i].fill.alpha() == 0 ||
              after[i].fill.alpha() < before[i].fill.alpha());
    }
    // Its lines and areas.
    bool faded = false;
    for (const ts::VectorLayerDraw& draw : view->vectorDraws()) {
      QVERIFY(draw.alpha <= 1.0);
      faded = faded || std::abs(draw.alpha - 0.4) < 1e-9;
    }
    QVERIFY(faded);
    // An entry inside multiplies in: the legend at half of the file's.
    const QModelIndex legend =
        childNamed(*model, everything, QStringLiteral("A legend"));
    QVERIFY(legend.isValid());
    model->setData(legend, 0.5, ts::LayerTreeModel::OpacityRole);
    QCOMPARE(view->screenOverlays().size(), std::size_t{1});
    QVERIFY(std::abs(view->screenOverlays().front().opacity - 0.2) < 1e-9);
    // Faded right out, the icons draw nothing.
    model->setData(everything, 0.0, ts::LayerTreeModel::OpacityRole);
    model->setData(heights, 0.0, ts::LayerTreeModel::OpacityRole);
    view->setPose(ts::CameraPose{51.5, 0.5, 600000.0, 0.0, 50.0});
    QVERIFY(QTest::qWaitFor([&]() { return view->billboardsDrawn() == 0; }));
    QCOMPARE(view->billboardsDrawn(), 0);
  }

  void kmlOverlays()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // Ground overlays as imagery layers; a screen overlay fixed to the view.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QString error;
    QVERIFY2(
        window.openFile(QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"),
                        &error),
        qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex document = topRow(model, 0);
    QStringList names;
    QModelIndex picture;
    QModelIndex legend;
    for (int32_t row = 0; row < model->rowCount(document); ++row) {
      const QModelIndex child = model->index(row, 0, document);
      names << model->data(child).toString();
      if (model->data(child).toString() == QLatin1String("A picture")) {
        picture = child;
      } else if (model->data(child).toString() == QLatin1String("A legend")) {
        legend = child;
      }
    }
    QVERIFY2(picture.isValid() && legend.isValid(),
             qPrintable(names.join(QStringLiteral(", "))));
    QCOMPARE(model->data(picture, ts::LayerTreeModel::LayerTypeRole).toInt(),
             static_cast<int32_t>(ts::LayerType::Imagery));
    QCOMPARE(model->layerDefinition(picture)
                 .source.value(QStringLiteral("kind"))
                 .toString(),
             QStringLiteral("kmloverlay"));
    ts::GlobeView* view = window.findChild<ts::GlobeView*>();
    QVERIFY(view != nullptr);
    QVERIFY(QTest::qWaitFor(
        [&]() { return view->screenOverlays().size() == std::size_t{1}; }));
    QCOMPARE(view->screenOverlays().size(), std::size_t{1});
    QCOMPARE(view->screenOverlays().front().image.size(), QSize(40, 20));
    view->setPose(ts::CameraPose{51.5, 0.0, 600000.0, 0.0, 0.0});
    // Off with its layer.
    model->setData(legend, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY(QTest::qWaitFor([&]() { return view->screenOverlays().empty(); }));
    // Fly There on a ground overlay frames its box.
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QVERIFY(dock != nullptr);
    QMenu* menu = dock->contextMenu(picture);
    QVERIFY(menu != nullptr && menu->findChild<QAction*>(QStringLiteral(
                                   "flyThereAction")) != nullptr);
  }

  void kmlLinksAndLists()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // NetworkLinks to local files (one waiting for its Region), a radio
    // folder, a folder listed as one entry.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* view = window.findChild<ts::GlobeView*>();
    QVERIFY(view != nullptr);
    view->setPose(ts::CameraPose{51.5, -0.1, 2.0e6, 0.0, 0.0});
    QString error;
    QVERIFY2(window.openFile(QStringLiteral(TS_TEST_DATA_DIR "/kml/links.kml"),
                             &error),
             qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex document = topRow(model, 0);
    QCOMPARE(model->rowCount(document), 4);
    const QModelIndex local = model->index(0, 0, document);
    const QModelIndex london = model->index(1, 0, document);
    const QModelIndex radio = model->index(2, 0, document);
    const QModelIndex hidden = model->index(3, 0, document);
    // The local link: heights.kml inside it.
    QVERIFY(QTest::qWaitFor([&]() { return model->rowCount(local) == 1; }));
    QCOMPARE(model->rowCount(local), 1);
    QCOMPARE(model->data(model->index(0, 0, local)).toString(),
             QStringLiteral("Heights"));
    // The Region-bound link: not until the view comes close.
    const QString londonId =
        model->data(london, ts::LayerTreeModel::NodeIdRole).toString();
    QVERIFY(!window.kmlLinks()->isLoaded(londonId));
    QCOMPARE(model->rowCount(london), 0);
    view->setPose(ts::CameraPose{51.5, -0.1, 40000.0, 0.0, 0.0});
    window.updateKmlRegions();
    QVERIFY(QTest::qWaitFor([&]() { return model->rowCount(london) == 1; }));
    QCOMPARE(model->rowCount(london), 1);
    QCOMPARE(model->data(model->index(0, 0, london)).toString(),
             QStringLiteral("In an archive"));
    QVERIFY(window.kmlHiddenNodes().isEmpty());
    // Away again: it (and what it brought) is left out.
    view->setPose(ts::CameraPose{51.5, -0.1, 2.0e6, 0.0, 0.0});
    window.updateKmlRegions();
    QVERIFY(window.kmlHiddenNodes().contains(londonId));
    // Refresh from the menu.
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QVERIFY(dock != nullptr);
    QMenu* menu = dock->contextMenu(local);
    QAction* refresh =
        menu != nullptr
            ? menu->findChild<QAction*>(QStringLiteral("refreshLinkAction"))
            : nullptr;
    if (refresh == nullptr) {
      QFAIL("no Refresh");
    }
    refresh->trigger();
    QVERIFY(QTest::qWaitFor([&]() { return model->rowCount(local) == 1; }));
    QCOMPARE(model->rowCount(local), 1);
    // The radio folder: one on at a time.
    const QModelIndex first = model->index(0, 0, radio);
    const QModelIndex second = model->index(1, 0, radio);
    QCOMPARE(model->data(first, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Checked));
    QCOMPARE(model->data(second, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Unchecked));
    model->setData(second, Qt::Checked, Qt::CheckStateRole);
    QCOMPARE(model->data(first, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Unchecked));
    // checkHideChildren: one layer with everything inside.
    QCOMPARE(model->rowCount(hidden), 1);
    QVERIFY(model->layerDefinition(model->index(0, 0, hidden))
                .source.value(QStringLiteral("deep"))
                .toBool());
  }

  void kmlWebLink()
  {
    // A link to the web: asked with the view and the client, its icons
    // relative to its address.
    ts::test::MockHttpServer server([](const ts::test::MockHttpRequest&) {
      return ts::test::mockResponse(
          200,
          QByteArrayLiteral(
              "<kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document>"
              "<name>From the web</name><Placemark><name>Remote</name>"
              "<Point><coordinates>3,4</coordinates></Point></Placemark>"
              "</Document></kml>"),
          QByteArrayLiteral("application/vnd.google-earth.kml+xml"));
    });
    QTemporaryDir folder;
    QVERIFY(folder.isValid());
    const QString path = folder.filePath(QStringLiteral("web.kml"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(QStringLiteral(
                   "<kml xmlns=\"http://www.opengis.net/kml/2.2\"><NetworkLink>"
                   "<name>Web</name><Link><href>%1</href>"
                   "<viewRefreshMode>onRequest</viewRefreshMode>"
                   "<httpQuery>client=[clientName]</httpQuery>"
                   "</Link></NetworkLink></kml>")
                   .arg(server.url(QStringLiteral("/data/live.kml"))
                            .toString()
                            .toHtmlEscaped())
                   .toUtf8());
    file.close();
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QString error;
    QVERIFY2(window.openFile(path, &error), qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex link = topRow(model, 0);
    QCOMPARE(model->data(link).toString(), QStringLiteral("Web"));
    QVERIFY(QTest::qWaitFor([&]() { return model->rowCount(link) == 1; }));
    QCOMPARE(model->rowCount(link), 1);
    QCOMPARE(model->data(model->index(0, 0, link)).toString(),
             QStringLiteral("From the web"));
    QVERIFY(server.requestCount() >= 1);
    const QString target =
        QString::fromLatin1(server.requests().front().target);
    QVERIFY2(target.contains(QLatin1String("BBOX=")), qPrintable(target));
    QVERIFY(target.contains(QLatin1String("client=TerraSoar")));
    // Offline (the server gone), a new window shows the copy from last
    // time and says so.
    {
      ts::MainWindow offline;
      offline.show();
      QVERIFY(QTest::qWaitForWindowExposed(&offline));
      server.setHandler([](const ts::test::MockHttpRequest&) {
        return ts::test::mockResponse(503, QByteArrayLiteral("down"));
      });
      QVERIFY2(offline.openFile(path, &error), qPrintable(error));
      const QModelIndex copied = topRow(offline.layerModel(), 0);
      QVERIFY(QTest::qWaitFor(
          [&]() { return offline.layerModel()->rowCount(copied) == 1; }));
      QCOMPARE(offline.layerModel()->rowCount(copied), 1);
      QCOMPARE(
          offline.layerModel()->data(offline.layerModel()->index(0, 0, copied)),
          QVariant(QStringLiteral("From the web")));
      QVERIFY(QTest::qWaitFor([&]() {
        return offline.statusBar()->currentMessage().contains(
            QLatin1String("last time"));
      }));
    }
    // A failure: told in the status bar, what was there stays.
    server.setHandler([](const ts::test::MockHttpRequest&) {
      return ts::test::mockResponse(500, QByteArrayLiteral("no"));
    });
    const QString id =
        model->data(link, ts::LayerTreeModel::NodeIdRole).toString();
    window.kmlLinks()->load(id, ts::KmlViewParameters{});
    QVERIFY(QTest::qWaitFor([&]() {
      return window.statusBar()->currentMessage().contains(
          QLatin1String("500"));
    }));
    QCOMPARE(model->rowCount(link), 1);
  }

  void kmlTime()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // Placemarks with times show at the clock's; a track's marker moves.
    // They are in a radio folder: one entry on at a time, so each is
    // switched on in turn.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QString error;
    QVERIFY2(
        window.openFile(QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"),
                        &error),
        qPrintable(error));
    ts::GlobeView* view = window.findChild<ts::GlobeView*>();
    QVERIFY(view != nullptr);
    const std::function<QStringList()> labels = [view]() {
      QStringList found;
      for (const ts::BillboardDraw& billboard : view->billboards()) {
        found << billboard.label;
      }
      return found;
    };
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex times = model->index(1, 0, topRow(model, 0));
    QCOMPARE(model->data(times).toString(), QStringLiteral("Times and places"));
    const std::function<void(int32_t)> switchOn = [&](int32_t row) {
      model->setData(model->index(row, 0, times), Qt::Checked,
                     Qt::CheckStateRole);
    };
    // Only the first is on as the file opens.
    QCOMPARE(model->data(model->index(0, 0, times), Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Checked));
    QCOMPARE(model->data(model->index(1, 0, times), Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Unchecked));
    view->setPose(ts::CameraPose{51.3, -0.3, 300000.0, 0.0, 0.0});
    switchOn(1);
    window.clock()->setTime(
        QDateTime(QDate(2026, 3, 1), QTime(12, 0), QTimeZone::utc()));
    QVERIFY(QTest::qWaitFor(
        [&]() { return labels().contains(QStringLiteral("Spanned")); }));
    // Switched on but outside its span: not shown.
    window.clock()->setTime(
        QDateTime(QDate(2026, 11, 20), QTime(10, 30), QTimeZone::utc()));
    QVERIFY(QTest::qWaitFor(
        [&]() { return !labels().contains(QStringLiteral("Spanned")); }));
    // On the track's day, half way along it: its marker.
    switchOn(2);
    QVERIFY(QTest::qWaitFor(
        [&]() { return labels().contains(QStringLiteral("Track")); }));
    QVERIFY(!labels().contains(QStringLiteral("Spanned")));
    double lon = 0.0;
    for (const ts::BillboardDraw& billboard : view->billboards()) {
      if (billboard.label == QLatin1String("Track")) {
        lon = billboard.lonDeg;
      }
    }
    QCOMPARE(lon, -0.75);
    // Later: the stamp. Its Region (a small box) wants it seen close up.
    switchOn(0);
    view->setPose(ts::CameraPose{51.5, 0.1, 30000.0, 0.0, 0.0});
    window.clock()->setTime(
        QDateTime(QDate(2026, 11, 21), QTime(0, 0), QTimeZone::utc()));
    QVERIFY(QTest::qWaitFor(
        [&]() { return labels().contains(QStringLiteral("Stamped")); }));
    QVERIFY(!labels().contains(QStringLiteral("Track")));
  }

  void kmlSaving()
  {
    // A KML entry saved as it was read; a folder alone; a profile line and
    // a region as KML.
    ts::MainWindow window;
    QString error;
    QVERIFY2(
        window.openFile(QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"),
                        &error),
        qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex document = topRow(model, 0);
    const QString documentId =
        model->data(document, ts::LayerTreeModel::NodeIdRole).toString();
    const std::optional<ts::KmlDocument> whole =
        window.kmlNodeDocument(documentId, &error);
    if (!whole) {
      QFAIL(qPrintable(error));
    }
    QFile file(QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    QVERIFY(QString::fromUtf8(ts::writeKml(*whole))
                .endsWith(QString::fromUtf8(file.readAll())
                              .section(QLatin1String("?>"), 1)));
    const QString shapesId =
        model
            ->data(model->index(0, 0, document), ts::LayerTreeModel::NodeIdRole)
            .toString();
    const std::optional<ts::KmlDocument> folder =
        window.kmlNodeDocument(shapesId, &error);
    QVERIFY(folder.has_value());
    QCOMPARE(folder.value_or(ts::KmlDocument{}).root.children.size(),
             std::size_t{1});
    QVERIFY(!window.kmlNodeDocument(QStringLiteral("nothing"), &error));
    // Saved to a file and read back.
    QTemporaryDir out;
    const QString path = out.filePath(QStringLiteral("shapes.kmz"));
    QVERIFY(ts::writeKmlFile(folder.value_or(ts::KmlDocument{}), path, &error));
    const std::optional<ts::KmlDocument> again = ts::readKmlFile(path, &error);
    QVERIFY2(again.has_value(), qPrintable(error));
    // The entry's menu offers it.
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QVERIFY(dock != nullptr);
    QMenu* menu = dock->contextMenu(model->index(0, 0, document));
    QVERIFY(menu != nullptr && menu->findChild<QAction*>(QStringLiteral(
                                   "exportKmlNodeAction")) != nullptr);
    kmlSavingShapes(window, out);
  }

  void kmlLargeFile()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // A large file is read off the GUI thread: the window keeps going
    // (timers fire) while it opens, and its placemarks show.
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("large.kml"));
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("<kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document>"
               "<name>Large</name>");
    for (int32_t i = 0; i < 100000; ++i) {
      const int32_t column = i % 3600;
      const int32_t row = i / 3600;
      file.write(QStringLiteral("<Placemark><name>P%1</name><Point>"
                                "<coordinates>%2,%3</coordinates></Point>"
                                "</Placemark>")
                     .arg(i)
                     .arg(-180.0 + 0.1 * column, 0, 'f', 1)
                     .arg(-60.0 + 0.1 * row, 0, 'f', 1)
                     .toUtf8());
    }
    file.write("</Document></kml>");
    file.close();
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    int32_t ticks = 0;
    QTimer ticker;
    ticker.setInterval(10);
    QObject::connect(&ticker, &QTimer::timeout, [&ticks]() { ++ticks; });
    ticker.start();
    QString error;
    QVERIFY2(window.openFile(path, &error), qPrintable(error));
    ticker.stop();
    QVERIFY2(ticks >= 5, qPrintable(QString::number(ticks)));
    QCOMPARE(window.layerModel()->data(topRow(window.layerModel(), 0)),
             QVariant(QStringLiteral("Large")));
    ts::GlobeView* view = window.findChild<ts::GlobeView*>();
    QVERIFY(view != nullptr);
    QVERIFY(QTest::qWaitFor(
        [&]() { return view->billboards().size() == std::size_t{100000}; }));
    QCOMPARE(view->billboards().size(), std::size_t{100000});
  }

  void collectionTickClicks()
  {
    // Clicking a collection's box in the Layers panel: a dash (some of it
    // on) turns everything in it on; ticked, everything off; a layer's
    // own box switches it alone and the collection shows a dash.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    if (dock == nullptr) {
      QFAIL("no layer dock");
    }
    QTreeView* view = dock->view();
    // Every row one line: the view works positions out instead of walking
    // the rows above (switching a file of 90,000 places took 20 s).
    QVERIFY(view->uniformRowHeights());
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex folder = model->addCollection(QStringLiteral("Folder"));
    for (int32_t i = 0; i < 3; ++i) {
      ts::LayerDefinition definition;
      definition.id = QStringLiteral("solid:%1").arg(i);
      definition.origin = ts::LayerOrigin::User;
      definition.type = ts::LayerType::Imagery;
      definition.name = QStringLiteral("Solid %1").arg(i);
      definition.source =
          QJsonObject{{QStringLiteral("kind"), QStringLiteral("solid")},
                      {QStringLiteral("color"), QStringLiteral("#40ff0000")},
                      {QStringLiteral("tileSize"), 64}};
      model->addLayer(definition, folder, i);
    }
    view->expand(folder);
    QCoreApplication::processEvents();
    const std::function<void(const QModelIndex&)> clickBox =
        [view](const QModelIndex& index) {
          QStyleOptionViewItem option;
          option.initFrom(view);
          option.rect = view->visualRect(index);
          option.features |= QStyleOptionViewItem::HasCheckIndicator;
          const QRect box = view->style()->subElementRect(
              QStyle::SE_ItemViewItemCheckIndicator, &option, view);
          QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier,
                            box.center());
        };
    const std::function<int32_t(const QModelIndex&)> state =
        [model](const QModelIndex& index) {
          return model->data(index, Qt::CheckStateRole).toInt();
        };
    const QModelIndex second = model->index(1, 0, folder);
    clickBox(second);
    QCOMPARE(state(second), static_cast<int32_t>(Qt::Unchecked));
    QCOMPARE(state(folder), static_cast<int32_t>(Qt::PartiallyChecked));
    // The dash: all on.
    clickBox(folder);
    QCOMPARE(state(folder), static_cast<int32_t>(Qt::Checked));
    for (int32_t i = 0; i < 3; ++i) {
      QCOMPARE(state(model->index(i, 0, folder)),
               static_cast<int32_t>(Qt::Checked));
    }
    // Ticked: all off.
    clickBox(folder);
    for (int32_t i = 0; i < 3; ++i) {
      QCOMPARE(state(model->index(i, 0, folder)),
               static_cast<int32_t>(Qt::Unchecked));
    }
    QCOMPARE(state(folder), static_cast<int32_t>(Qt::Unchecked));
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      clickBox(model->index(0, 0, folder));
      QCoreApplication::processEvents();
      dock->grab().save(
          QDir(shots).filePath(QStringLiteral("collection-dash.png")));
    }
  }

  void builtinVectorProperties()
  {
    // Properties… on the Graticule, Shoreline and Land: their line colour
    // and width, or their fill, chosen in a dialog; Cancel keeps the
    // style, Restore Defaults puts the built-in one back. Other entries
    // have no such action.
    ts::MainWindow window;
    ts::LayerTreeModel* model = window.layerModel();
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    if (dock == nullptr) {
      QFAIL("no layer dock");
    }
    for (const ts::LayerDefinition& definition :
         ts::builtinLayerDefinitions()) {
      if (definition.id == QLatin1String("builtin:land") ||
          definition.id == QLatin1String("builtin:shoreline")) {
        model->addLayer(definition);
      }
    }
    const std::function<QModelIndex(const QString&)> find =
        [model](const QString& id) {
          for (int32_t row = 0; row < topCount(model); ++row) {
            const QModelIndex index = topRow(model, row);
            if (model->layerDefinition(index).id == id) {
              return index;
            }
          }
          return QModelIndex();
        };
    const std::function<ts::VectorStyle(const QString&)> style =
        [&](const QString& id) {
          return ts::VectorStyle::fromJson(
              model->layerDefinition(find(id)).style);
        };
    // Properties… on @p id, @p edit doing what the user would.
    const std::function<bool(
        const QString&,
        const std::function<void(ts::VectorPropertiesDialog&)>&)>
        properties =
            [&](const QString& id,
                const std::function<void(ts::VectorPropertiesDialog&)>& edit) {
              return runVectorProperties(window, *dock, find(id), edit);
            };
    const QString graticule = QStringLiteral("builtin:graticule");
    const QString land = QStringLiteral("builtin:land");
    const QString shoreline = QStringLiteral("builtin:shoreline");

    // The Graticule: its lines.
    QVERIFY(properties(graticule, [](ts::VectorPropertiesDialog& dialog) {
      QVERIFY(!dialog.hasFillControls());
      QDoubleSpinBox* width = dialog.widthBox();
      if (!dialog.hasLineControls() || width == nullptr) {
        QFAIL("no line controls");
      }
      dialog.setLineColor(QColor(255, 0, 0));
      width->setValue(2.5);
      const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
      if (!shots.isEmpty()) {
        dialog.grab().save(
            QDir(shots).filePath(QStringLiteral("vector-properties.png")));
      }
      dialog.accept();
    }));
    QCOMPARE(style(graticule).outline, QColor(255, 0, 0));
    QCOMPARE(style(graticule).outlineWidthPx, 2.5);
    // Land: its fill; Cancel changes nothing.
    QVERIFY(properties(land, [](ts::VectorPropertiesDialog& dialog) {
      QVERIFY(dialog.hasFillControls());
      QVERIFY(!dialog.hasLineControls());
      dialog.setFillColor(QColor(0, 128, 0));
      dialog.reject();
    }));
    QCOMPARE(style(land).fill, QColor(0xc8, 0xb9, 0x8f));
    QVERIFY(properties(land, [](ts::VectorPropertiesDialog& dialog) {
      dialog.setFillColor(QColor(0, 128, 0, 200));
      dialog.accept();
    }));
    QCOMPARE(style(land).fill, QColor(0, 128, 0, 200));
    // Shoreline: lines; Restore Defaults puts back what was changed.
    QVERIFY(properties(shoreline, [](ts::VectorPropertiesDialog& dialog) {
      QVERIFY(dialog.hasLineControls());
      dialog.setLineColor(QColor(0, 0, 255));
      dialog.accept();
    }));
    QCOMPARE(style(shoreline).outline, QColor(0, 0, 255));
    QVERIFY(properties(graticule, [](ts::VectorPropertiesDialog& dialog) {
      dialog.restoreDefaults();
      dialog.accept();
    }));
    QCOMPARE(style(graticule).outline, QColor(0xdf, 0xe6, 0xf0, 0xb3));
    QCOMPARE(style(graticule).outlineWidthPx, 1.0);
    // The colours are kept in a project.
    const QJsonArray saved = model->toJson();
    ts::LayerTreeModel restored;
    QString error;
    QVERIFY2(restored.fromJson(saved, &error), qPrintable(error));
    bool found = false;
    for (int32_t row = 0; row < restored.rowCount(); ++row) {
      const ts::LayerDefinition definition =
          restored.layerDefinition(restored.index(row, 0));
      if (definition.id == land) {
        QCOMPARE(ts::VectorStyle::fromJson(definition.style).fill,
                 QColor(0, 128, 0, 200));
        found = true;
      }
    }
    QVERIFY(found);
    // An imagery layer has no such action.
    QModelIndex imagery;
    for (int32_t row = 0; row < topCount(model); ++row) {
      if (model->layerDefinition(topRow(model, row)).type ==
          ts::LayerType::Imagery) {
        imagery = topRow(model, row);
      }
    }
    QVERIFY(imagery.isValid());
    QMenu* menu = dock->contextMenu(imagery);
    QVERIFY(menu == nullptr || menu->findChild<QAction*>(QStringLiteral(
                                   "vectorPropertiesAction")) == nullptr);
  }

  void kmlItemEntries()
  {
    // Each placemark of a folder is an entry of its own, named after it
    // (or its kind), however many the folder has.
    // Properties… on an entry changes the element: a file opened as it is
    // becomes the editable copy, but only if something changes.
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("items.kml"));
    QString text = QStringLiteral(
        "<kml xmlns=\"http://www.opengis.net/kml/2.2\"><Document>"
        "<name>Items</name><Folder><name>Few</name>"
        "<Placemark><name>Alpha</name>"
        "<Point><coordinates>1,51</coordinates></Point></Placemark>"
        "<Placemark><LineString><coordinates>1,51 2,52</coordinates>"
        "</LineString></Placemark>"
        "<Placemark><visibility>0</visibility><Polygon><outerBoundaryIs>"
        "<LinearRing><coordinates>1,51 2,51 2,52 1,51</coordinates>"
        "</LinearRing></outerBoundaryIs></Polygon></Placemark>"
        "</Folder><Folder><name>Many</name>");
    for (int32_t i = 0; i < 501; ++i) {
      text += QStringLiteral("<Placemark><Point><coordinates>%1,10"
                             "</coordinates></Point></Placemark>")
                  .arg(i * 0.01);
    }
    text += QStringLiteral("</Folder></Document></kml>");
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(text.toUtf8());
    file.close();

    ts::MainWindow window;
    QString error;
    QVERIFY2(window.openFile(path, &error), qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    const QModelIndex document = topRow(model, 0);
    QCOMPARE(model->data(document).toString(), QStringLiteral("Items"));
    const QModelIndex few = model->index(0, 0, document);
    QCOMPARE(model->rowCount(few), 3);
    QCOMPARE(model->data(model->index(0, 0, few)).toString(),
             QStringLiteral("Alpha"));
    QCOMPARE(model->data(model->index(1, 0, few)).toString(),
             QStringLiteral("Path"));
    const QModelIndex polygon = model->index(2, 0, few);
    QCOMPARE(model->data(polygon).toString(), QStringLiteral("Polygon"));
    // Its visibility as written.
    QCOMPARE(model->data(polygon, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Unchecked));
    const QModelIndex many = model->index(1, 0, document);
    QCOMPARE(model->rowCount(many), 501);
    QCOMPARE(model->data(model->index(500, 0, many)).toString(),
             QStringLiteral("Placemark"));

    // Properties… for an element's entry, not for a folder's.
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    if (dock == nullptr) {
      QFAIL("no layer dock");
    }
    const QString alphaId =
        model->data(model->index(0, 0, few), ts::LayerTreeModel::NodeIdRole)
            .toString();
    QMenu* menu = dock->contextMenu(model->indexOfId(alphaId));
    QVERIFY(menu != nullptr && menu->findChild<QAction*>(QStringLiteral(
                                   "kmlEntryPropertiesAction")) != nullptr);
    menu = dock->contextMenu(few);
    QVERIFY(menu == nullptr || menu->findChild<QAction*>(QStringLiteral(
                                   "kmlEntryPropertiesAction")) == nullptr);

    // Nothing changed: the file stays as it was opened.
    const std::optional<ts::KmlDocument> read = ts::readKmlFile(path, &error);
    if (!read) {
      QFAIL(qPrintable(error));
    }
    const ts::KmlFeature* alpha =
        ts::kmlFeatureAt(*read, QStringLiteral("0.0"));
    if (alpha == nullptr) {
      QFAIL("no Alpha");
    }
    QVERIFY(!window.setKmlEntryFeature(alphaId, *alpha, std::nullopt));
    menu = dock->contextMenu(model->indexOfId(alphaId));
    // Editing needs no step of its own: there is no Edit This Document.
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("editKmlNodeAction")) ==
            nullptr);

    // A new name: the document becomes the editable copy, the entry is
    // renamed and the element selected; undo puts the name back.
    ts::KmlFeature renamed = *alpha;
    renamed.name = QStringLiteral("Beta");
    QVERIFY(window.setKmlEntryFeature(alphaId, renamed, std::nullopt));
    // The document's entries, made again from the editable copy.
    const QModelIndex edited = topRow(model, 0);
    const QModelIndex editedFew = model->index(0, 0, edited);
    QCOMPARE(model->data(model->index(0, 0, editedFew)).toString(),
             QStringLiteral("Beta"));
    QCOMPARE(window.selectedKmlFeature(),
             std::optional<QString>(QStringLiteral("0.0")));
    menu = dock->contextMenu(model->index(0, 0, editedFew));
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("editKmlNodeAction")) ==
            nullptr);
    QVERIFY(window.undoKml());
    QCOMPARE(
        model->data(model->index(0, 0, model->index(0, 0, edited))).toString(),
        QStringLiteral("Alpha"));

    // Choosing an element's entry in the tree selects the element.
    const QModelIndex path2 =
        model->index(1, 0, model->index(0, 0, topRow(model, 0)));
    dock->setCurrentIndex(path2);
    QCOMPARE(window.selectedKmlFeature(),
             std::optional<QString>(QStringLiteral("0.1")));
    // Switching an entry named for its kind off and on doesn't rename the
    // element to that name: no Rename to undo.
    model->setData(path2, Qt::Unchecked, Qt::CheckStateRole);
    model->setData(path2, Qt::Checked, Qt::CheckStateRole);
    QAction* undo = window.findChild<QAction*>(QStringLiteral("kmlUndoAction"));
    if (undo == nullptr) {
      QFAIL("no Undo");
    }
    QVERIFY2(!undo->text().contains(QStringLiteral("Rename")),
             qPrintable(undo->text()));
    QCOMPARE(model->data(path2).toString(), QStringLiteral("Path"));
  }

  void kmlEditing()
  {
    if (!ts::GlobeView::isOpenGlAvailable()) {
      QSKIP("No OpenGL view on this platform.");
    }
    // A document of one's own: drawn elements, dragged points, undo and
    // redo, properties, the clipboard, saving and projects.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* view = window.findChild<ts::GlobeView*>();
    QVERIFY(view != nullptr);
    ts::LayerTreeModel* model = window.layerModel();
    const QString key = window.newKmlDocument();
    QVERIFY(!key.isEmpty());
    QCOMPARE(model->data(topRow(model, 0)).toString(),
             QStringLiteral("Untitled"));
    ts::KmlEditDocument* document = window.kmlEditDocument(key);
    QVERIFY(document != nullptr);
    // A placemark: selected, its handle shown, drawn.
    QVERIFY(window.addKmlPlacemark(ts::LonLat{1.0, 2.0}));
    QCOMPARE(window.selectedKmlFeature().value_or(QString()),
             QStringLiteral("0"));
    QCOMPARE(view->editHandles().size(), std::size_t{1});
    QVERIFY(QTest::qWaitFor([&]() { return !view->billboards().empty(); }));
    // Dragging its handle moves it.
    view->dragHandle(0, ts::LonLat{3.0, 4.0});
    QCOMPARE(document->document()
                 .root.children.front()
                 .geometry.value_or(ts::KmlGeometry{})
                 .coordinates.front()
                 .lonDeg,
             3.0);
    // A path: dragging the middle of an edge adds a point; undo, redo.
    QVERIFY(window.addKmlPath({ts::LonLat{0.0, 0.0}, ts::LonLat{2.0, 0.0}}));
    QCOMPARE(view->editHandles().size(), std::size_t{3});
    const std::function<std::size_t()> pathPoints = [document]() {
      return document->document()
          .root.children.at(1)
          .geometry.value_or(ts::KmlGeometry{})
          .coordinates.size();
    };
    view->dragHandle(2, ts::LonLat{1.0, 1.0});
    QCOMPARE(pathPoints(), std::size_t{3});
    QVERIFY(window.undoKml());
    QCOMPARE(pathPoints(), std::size_t{2});
    QVERIFY(window.redoKml());
    QCOMPARE(pathPoints(), std::size_t{3});
    // Right-clicking a point deletes it; a path keeps two.
    emit view->handleDeleteRequested(1);
    QCOMPARE(pathPoints(), std::size_t{2});
    emit view->handleDeleteRequested(1);
    QCOMPARE(pathPoints(), std::size_t{2});
    // A polygon with a hole.
    QVERIFY(
        window.addKmlPolygon({ts::LonLat{10.0, 10.0}, ts::LonLat{14.0, 10.0},
                              ts::LonLat{14.0, 14.0}}));
    QVERIFY(window.addKmlHole({ts::LonLat{12.5, 10.5}, ts::LonLat{13.5, 10.5},
                               ts::LonLat{13.5, 11.5}}));
    QCOMPARE(document->document()
                 .root.children.at(2)
                 .geometry.value_or(ts::KmlGeometry{})
                 .inner.size(),
             std::size_t{1});

    // A folder; with it selected in the tree, new elements go in it.
    QVERIFY(window.addKmlFolder());
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QVERIFY(dock != nullptr);
    const QModelIndex root = topRow(model, 0);
    QModelIndex folder;
    for (int32_t i = 0; i < model->rowCount(root); ++i) {
      if (model->data(model->index(i, 0, root)).toString() ==
          QLatin1String("Folder")) {
        folder = model->index(i, 0, root);
      }
    }
    QVERIFY(folder.isValid());
    dock->setCurrentIndex(folder);
    QVERIFY(window.addKmlPlacemark(ts::LonLat{5.0, 5.0}));
    QCOMPARE(window.selectedKmlFeature().value_or(QString()),
             QStringLiteral("3.0"));
    treeAddFolderInKml(window, document, key);
    if (QTest::currentTestFailed()) {
      return;
    }
    // A ground overlay over a rectangle.
    QVERIFY(window.addKmlGroundOverlay(
        QStringLiteral(TS_TEST_DATA_DIR "/kml/images/overlay.png"),
        ts::RegionGeometry::rectangle(20.0, 0.0, 30.0, 5.0)));
    {
      // Dragging a corner (SW, SE, NE, NW) moves the two beside it with it
      // and previews the picture; nothing changes until it is let go.
      const std::size_t last = document->document().root.children.size() - 1;
      const std::function<ts::KmlLatLonBox()> box = [document, last]() {
        return document->document().root.children.at(last).latLonBox.value_or(
            ts::KmlLatLonBox{});
      };
      QCOMPARE(view->editHandles().size(), std::size_t{9});
      QVERIFY(view->editHandles().at(4).centre);
      emit view->handleDragged(0, ts::LonLat{18.0, -1.0}, Qt::NoModifier);
      QCOMPARE(view->editHandles().at(1).at.lonDeg, 30.0);
      QCOMPARE(view->editHandles().at(1).at.latDeg, -1.0);
      QCOMPARE(view->editHandles().at(3).at.lonDeg, 18.0);
      QCOMPARE(view->editHandles().at(3).at.latDeg, 5.0);
      QCOMPARE(view->editHandles().at(2).at.lonDeg, 30.0);
      QVERIFY(view->hasGroundOverlayPreview());
      QCOMPARE(box().west, 20.0);
      view->dragHandle(0, ts::LonLat{18.0, -1.0});
      QVERIFY(!view->hasGroundOverlayPreview());
      QCOMPARE(box().west, 18.0);
      QCOMPARE(box().south, -1.0);
      QVERIFY(window.undoKml());
      QCOMPARE(box().west, 20.0);
      // Its centre (the cross) moves it whole, the corners with it.
      emit view->handleDragged(4, ts::LonLat{26.0, 3.5}, Qt::NoModifier);
      QCOMPARE(view->editHandles().at(0).at.lonDeg, 21.0);
      QCOMPARE(view->editHandles().at(2).at.latDeg, 6.0);
      QVERIFY(view->hasGroundOverlayPreview());
      view->dragHandle(4, ts::LonLat{26.0, 3.5});
      QVERIFY(!view->hasGroundOverlayPreview());
      QCOMPARE(box().west, 21.0);
      QCOMPARE(box().east, 31.0);
      QCOMPARE(box().south, 1.0);
      QCOMPARE(box().north, 6.0);
      QVERIFY(window.undoKml());
      QCOMPARE(box().west, 20.0);
      overlayKeepsOpacity(window, view, model, root, box);
      if (QTest::currentTestFailed()) {
        return;
      }
      overlayHandleDrags(window, view, document, box);
      if (QTest::currentTestFailed()) {
        return;
      }
      // A click on it (or a right click) selects it, its entry current.
      window.selectKmlFeature(QString(), QString());
      window.identifyAt(ts::LonLat{25.0, 2.5}, 0.001);
      QCOMPARE(window.selectedKmlFeature().value_or(QString()),
               QString::number(last));
      QCOMPARE(model->data(dock->currentIndex()).toString(),
               QStringLiteral("overlay"));
      window.selectKmlFeature(QString(), QString());
      QVERIFY(window.kmlMapMenu(ts::LonLat{25.0, 2.5}, 0.001) != nullptr);
      QCOMPARE(window.selectedKmlFeature().value_or(QString()),
               QString::number(last));
    }
    // A Web Mercator picture: drawn in it, its CRS kept.
    QVERIFY(window.addKmlGroundOverlay(
        QStringLiteral(TS_TEST_DATA_DIR "/kml/images/overlay.png"),
        ts::RegionGeometry::rectangle(40.0, 0.0, 50.0, 30.0),
        QStringLiteral("EPSG:3857")));
    QCOMPARE(document->document().root.children.back().pictureCrs,
             QStringLiteral("EPSG:3857"));
    // Properties: a name, a time, data.
    ts::KmlFeature changed = document->document().root.children.front();
    changed.name = QStringLiteral("Home");
    changed.extendedData = {{QStringLiteral("rooms"), QStringLiteral("5")}};
    QVERIFY(
        window.setKmlFeature(key, QStringLiteral("0"), changed, std::nullopt));
    QCOMPARE(document->document().root.children.front().name,
             QStringLiteral("Home"));
    QAction* undo = window.findChild<QAction*>(QStringLiteral("kmlUndoAction"));
    QVERIFY(undo != nullptr);
    QVERIFY(window.kmlMenu()->actions().contains(undo));
    QCOMPARE(undo->text(), QStringLiteral("&Undo Change Properties"));
    // Copy and paste: a second Home; cut takes it away again.
    window.selectKmlFeature(key, QStringLiteral("0"));
    dock->setCurrentIndex(root);
    QVERIFY(window.copyKml());
    QVERIFY(window.pasteKml());
    std::size_t homes = 0;
    for (const ts::KmlFeature& feature : document->document().root.children) {
      homes += feature.name == QLatin1String("Home") ? 1U : 0U;
    }
    QCOMPARE(homes, std::size_t{2});
    QVERIFY(window.cutKml());
    QVERIFY(window.deleteKml() == false); // nothing selected now
    QVERIFY(QApplication::clipboard()->text().contains(QLatin1String("Home")));
    // Saved: the file has it all; nothing unsaved.
    QTemporaryDir folderOnDisk;
    const QString saved = folderOnDisk.filePath(QStringLiteral("mine.kmz"));
    QVERIFY(window.saveKmlDocument(key, saved));
    QVERIFY(!document->isModified());
    QString error;
    const std::optional<ts::KmlDocument> read = ts::readKmlFile(saved, &error);
    QVERIFY2(read.has_value(), qPrintable(error));
    const ts::KmlDocument& back = read.value_or(ts::KmlDocument{});
    QVERIFY(find(back.root, QStringLiteral("Home")) != nullptr);
    QVERIFY(
        ts::readKmlResource(back, QStringLiteral("files/overlay.png"), &error)
            .size() > 0);
    // The Web Mercator picture's copy in longitude and latitude, for other
    // programs.
    QVERIFY(ts::readKmlResource(
                back, QStringLiteral("files/overlay-lonlat.png"), &error)
                .size() > 0);
    // A project keeps it (with a change not yet saved: in the project).
    QVERIFY(window.addKmlFolder());
    // Nothing is asked: the project keeps the change, the file stays.
    const QString project =
        saveAsProject(window, folderOnDisk.path(), QStringLiteral("p"), &error);
    QVERIFY2(!project.isEmpty(), qPrintable(error));
    ts::MainWindow again;
    QVERIFY2(again.openProject(project, &error), qPrintable(error));
    const QModelIndex reopened = topRow(again.layerModel(), 0);
    QCOMPARE(again.layerModel()->data(reopened).toString(),
             QStringLiteral("Untitled"));
    QVERIFY(again.layerModel()->rowCount(reopened) >= 4);
    const QString reopenedKey = again.activeKmlDocument();
    QVERIFY(!reopenedKey.isEmpty());
    ts::KmlEditDocument* restored = again.kmlEditDocument(reopenedKey);
    QVERIFY(restored != nullptr);
    QCOMPARE(restored->filePath(), saved);
    QVERIFY(restored->isModified());
    QCOMPARE(restored->document().root.children.back().name,
             QStringLiteral("Folder"));
  }

  void pictureProjection()
  {
    // A ground overlay's picture's projection: Web Mercator, longitude and
    // latitude, or an EPSG code PROJ knows.
    ts::KmlFeature overlay;
    overlay.kind = ts::KmlFeature::Kind::GroundOverlay;
    overlay.name = QStringLiteral("Map");
    overlay.latLonBox = ts::KmlLatLonBox{10.0, 0.0, 10.0, 0.0, 0.0, {}};
    overlay.pictureCrs = QStringLiteral("EPSG:3857");
    const ts::KmlDocument kml;
    ts::KmlPropertiesDialog dialog(
        overlay, kml, []() { return ts::KmlView{}; }, nullptr);
    QRadioButton* webMercator =
        dialog.findChild<QRadioButton*>(QStringLiteral("pictureWebMercator"));
    QRadioButton* geographic =
        dialog.findChild<QRadioButton*>(QStringLiteral("pictureGeographic"));
    QLineEdit* code =
        dialog.findChild<QLineEdit*>(QStringLiteral("pictureCode"));
    QDialogButtonBox* buttons = dialog.findChild<QDialogButtonBox*>();
    if (webMercator == nullptr || geographic == nullptr || code == nullptr ||
        buttons == nullptr) {
      QFAIL("projection choice missing");
    }
    QVERIFY(webMercator->isChecked());
    geographic->setChecked(true);
    QVERIFY(dialog.feature().pictureCrs.isEmpty());
    code->setText(QStringLiteral("27700"));
    QCOMPARE(dialog.feature().pictureCrs, QStringLiteral("EPSG:27700"));
    QVERIFY(buttons->button(QDialogButtonBox::Ok)->isEnabled());
    code->setText(QStringLiteral("999999"));
    QVERIFY(!buttons->button(QDialogButtonBox::Ok)->isEnabled());
    // The question asked when one is added.
    ts::PictureProjectionDialog question(QStringLiteral("map.png"),
                                         QStringLiteral("EPSG:32631"), nullptr);
    QCOMPARE(question.crs(), QStringLiteral("EPSG:32631"));
  }

  void kmlPropertiesDialog()
  {
    // The dialog's fields become the element's properties; a shared style
    // is edited for all that use it.
    QString error;
    const std::optional<ts::KmlDocument> document = ts::readKmlFile(
        QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"), &error);
    QVERIFY2(document.has_value(), qPrintable(error));
    const ts::KmlDocument& kml = document.value_or(ts::KmlDocument{});
    const ts::KmlFeature* line = find(kml.root, QStringLiteral("A line"));
    QVERIFY(line != nullptr);
    ts::KmlView here;
    here.latDeg = 12.0;
    ts::KmlPropertiesDialog dialog(
        *line, kml, [here]() { return here; }, nullptr);
    dialog.findChild<QLineEdit*>(QStringLiteral("kmlName"))
        ->setText(QStringLiteral("Renamed"));
    dialog.findChild<QPlainTextEdit*>(QStringLiteral("kmlDescription"))
        ->setPlainText(QStringLiteral("<b>bold</b>"));
    QVERIFY(dialog.findChild<QTextBrowser*>(QStringLiteral("kmlPreview"))
                ->toHtml()
                .contains(QLatin1String("bold")));
    dialog.findChild<QPushButton*>(QStringLiteral("kmlSetView"))->click();
    dialog.findChild<QComboBox*>(QStringLiteral("kmlAltitudeMode"))
        ->setCurrentIndex(2);
    dialog.findChild<QDoubleSpinBox*>(QStringLiteral("kmlAltitude"))
        ->setValue(500.0);
    dialog.findChild<QCheckBox*>(QStringLiteral("kmlExtrude"))
        ->setChecked(true);
    dialog.findChild<QComboBox*>(QStringLiteral("kmlTimeKind"))
        ->setCurrentIndex(1);
    dialog.findChild<QPushButton*>(QStringLiteral("kmlAddField"))->click();
    // A colour button's text stands out on its fill in any theme.
    const QPushButton* lineColour =
        dialog.findChild<QPushButton*>(QStringLiteral("kmlLineColor"));
    if (lineColour == nullptr) {
      QFAIL("line colour button missing");
    }
    const bool lightFill = qGray(QColor(lineColour->text()).rgb()) >= 128;
    QVERIFY2(lineColour->styleSheet().contains(
                 lightFill ? QLatin1String("color: #000000")
                           : QLatin1String("color: #ffffff")),
             qPrintable(lineColour->styleSheet()));
    // Its own style: a wider line.
    dialog.findChild<QDoubleSpinBox*>(QStringLiteral("kmlLineWidth"))
        ->setValue(7.0);
    const ts::KmlFeature edited = dialog.feature();
    QCOMPARE(edited.name, QStringLiteral("Renamed"));
    QCOMPARE(edited.description, QStringLiteral("<b>bold</b>"));
    QCOMPARE(edited.view.value_or(ts::KmlView{}).latDeg, 12.0);
    const ts::KmlGeometry geometry =
        edited.geometry.value_or(ts::KmlGeometry{});
    QCOMPARE(geometry.altitudeMode, ts::KmlAltitudeMode::Absolute);
    QVERIFY(geometry.extrude);
    QCOMPARE(geometry.coordinates.back().altM, 500.0);
    QVERIFY(edited.time.has_value());
    QCOMPARE(edited.extendedData.size(), std::size_t{1});
    QCOMPARE(edited.style.value_or(ts::KmlStyle{})
                 .line.value_or(ts::KmlLineStyle{})
                 .width,
             7.0);
    QVERIFY(edited.styleUrl.isEmpty());
    QVERIFY(!dialog.sharedStyle());
    // A shared style instead: the element points at it; the style changes.
    QComboBox* style =
        dialog.findChild<QComboBox*>(QStringLiteral("kmlStyleChoice"));
    const int32_t red = style->findData(QStringLiteral("red"));
    QVERIFY(red > 0);
    style->setCurrentIndex(red);
    dialog.findChild<QDoubleSpinBox*>(QStringLiteral("kmlLineWidth"))
        ->setValue(9.0);
    QCOMPARE(dialog.feature().styleUrl, QStringLiteral("#red"));
    QVERIFY(!dialog.feature().style.has_value());
    const ts::KmlStyle shared = dialog.sharedStyle().value_or(ts::KmlStyle{});
    QCOMPARE(shared.id, QStringLiteral("red"));
    QCOMPARE(shared.line.value_or(ts::KmlLineStyle{}).width, 9.0);
    // Its icon is kept.
    QCOMPARE(shared.icon.value_or(ts::KmlIconStyle{}).href,
             QStringLiteral("icons/pin.png"));
  }

  void kmlEditingFiles()
  {
    // A file made editable: an edit changes only what it touches; a folder
    // dragged into another moves in the document.
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("everything.kml"));
    QVERIFY(QFile::copy(QStringLiteral(TS_TEST_DATA_DIR "/kml/everything.kml"),
                        path));
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.openFile(path, &error), qPrintable(error));
    ts::LayerTreeModel* model = window.layerModel();
    const QString rootId =
        model->data(topRow(model, 0), ts::LayerTreeModel::NodeIdRole)
            .toString();
    // Its menu offers editing; then it is editable.
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QVERIFY(dock != nullptr);
    QMenu* menu = dock->contextMenu(topRow(model, 0));
    QVERIFY(menu == nullptr || menu->findChild<QAction*>(QStringLiteral(
                                   "editKmlNodeAction")) == nullptr);
    const QString key = window.ensureKmlEditable(rootId);
    QVERIFY(!key.isEmpty());
    ts::KmlEditDocument* document = window.kmlEditDocument(key);
    QCOMPARE(document->filePath(), path);
    QCOMPARE(window.ensureKmlEditable(
                 model->data(topRow(model, 0), ts::LayerTreeModel::NodeIdRole)
                     .toString()),
             key);
    ts::KmlFeature point =
        document->document().root.children.front().children.front();
    point.name = QStringLiteral("Renamed");
    QVERIFY(
        window.setKmlFeature(key, QStringLiteral("0.0"), point, std::nullopt));
    QVERIFY(window.saveKmlDocument(key, path));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QString written = QString::fromUtf8(file.readAll());
    QVERIFY(written.contains(QLatin1String("<name>Renamed</name>")));
    QVERIFY(written.contains(QLatin1String("atom:author")));
    QVERIFY(written.contains(QLatin1String("<PhotoOverlay>")));
    // Shapes dragged into Times and places.
    const QModelIndex root = topRow(model, 0);
    QModelIndex shapes;
    QModelIndex times;
    for (int32_t i = 0; i < model->rowCount(root); ++i) {
      const QString name = model->data(model->index(i, 0, root)).toString();
      if (name == QLatin1String("Shapes")) {
        shapes = model->index(i, 0, root);
      } else if (name == QLatin1String("Times and places")) {
        times = model->index(i, 0, root);
      }
    }
    QVERIFY(shapes.isValid() && times.isValid());
    QVERIFY(model->moveNode(shapes, times, 0));
    QVERIFY(QTest::qWaitFor([&]() {
      return document->document().root.children.front().name ==
             QStringLiteral("Times and places");
    }));
    QCOMPARE(document->document().root.children.front().name,
             QStringLiteral("Times and places"));
    const ts::KmlFeature& moved =
        document->document().root.children.front().children.back();
    QCOMPARE(moved.name, QStringLiteral("Shapes"));
    QVERIFY(window.undoKml());
    QCOMPARE(document->document().root.children.front().name,
             QStringLiteral("Shapes"));
  }

  void wmsWhatIsHere()
  {
    // A click on the globe reports the point; asking a queryable WMS layer
    // there sends GetFeatureInfo for that point (the mock answers with
    // the point it was asked about) and lists the answer; layers that
    // can't be asked aren't; the action turns it off.
    std::shared_ptr<ts::test::MockWmsBehaviour> behaviour =
        std::make_shared<ts::test::MockWmsBehaviour>();
    behaviour->featureInfo = true;
    ts::test::MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    QTemporaryDir cache;
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    ts::WmsProviderSettings wms;
    wms.cacheDirectory = cache.path();
    std::shared_ptr<ts::NetworkClient> network =
        std::make_shared<ts::NetworkClient>(settings);
    window.registry().setWmsNetwork(network, wms);
    QString error;
    const std::optional<ts::WmsCapabilities> capabilities =
        ts::parseWmsCapabilities(ts::test::mockWmsCapabilities(
                                     QStringLiteral("1.3.0"),
                                     server.url(QStringLiteral("/wms")),
                                     QStringLiteral("EPSG:4326"), false, true),
                                 &error);
    if (!capabilities) {
      QFAIL(qPrintable(error));
    }
    // No layer to ask: nothing happens.
    QCOMPARE(window.identifyAt(ts::LonLat{-2.0, 51.0}, 0.01), 0);
    QVERIFY(window.featureInfoWindow() == nullptr);
    for (const QString& name :
         {QStringLiteral("background"), QStringLiteral("pattern")}) {
      const std::optional<ts::WmsSource> source = ts::wmsSourceFor(
          *capabilities, {name}, {QString()}, QString(), &error);
      if (!source) {
        QFAIL(qPrintable(error));
      }
      QCOMPARE(source->featureInfoUrl.isEmpty(),
               name == QLatin1String("background"));
      ts::LayerDefinition definition;
      definition.id = QStringLiteral("wms:") + name;
      definition.type = ts::LayerType::Imagery;
      definition.name = source->title;
      definition.source = source->toJson();
      window.layerModel()->addLayer(definition);
    }
    for (const QString& format :
         {QStringLiteral("application/json"), QStringLiteral("text/html"),
          QStringLiteral("text/plain")}) {
      // Asked about (-2.3, 51.4) at about 0.01° a pixel.
      QJsonObject source = window.layerModel()
                               ->layerDefinition(topRow(window.layerModel(), 0))
                               .source;
      QJsonObject info = source.value(QStringLiteral("featureInfo")).toObject();
      info.insert(QStringLiteral("format"), format);
      source.insert(QStringLiteral("featureInfo"), info);
      ts::LayerDefinition changed =
          window.layerModel()->layerDefinition(topRow(window.layerModel(), 0));
      changed.source = source;
      window.layerModel()->setLayerDefinition(topRow(window.layerModel(), 0),
                                              changed);
      QCOMPARE(window.identifyAt(ts::LonLat{-2.3, 51.4}, 0.01), 1);
      ts::FeatureInfoWindow* results = window.featureInfoWindow();
      if (results == nullptr) {
        QFAIL("results is missing");
      }
      QVERIFY(results->isVisible());
      QSignalSpy finished(results, &ts::FeatureInfoWindow::allAnswered);
      QVERIFY(results->pendingCount() == 0 || finished.wait(5000));
      const QString text = results->resultsText();
      QVERIFY2(text.startsWith(QLatin1String("Test pattern")),
               qPrintable(text));
      // The point asked about, to the pixel of the tile it was asked in.
      static const QRegularExpression lon(QStringLiteral("lon: (-?[0-9.]+)"));
      static const QRegularExpression lat(QStringLiteral("lat: (-?[0-9.]+)"));
      const double answeredLon = lon.match(text).captured(1).toDouble();
      const double answeredLat = lat.match(text).captured(1).toDouble();
      QVERIFY2(std::abs(answeredLon + 2.3) < 0.02 &&
                   std::abs(answeredLat - 51.4) < 0.02,
               qPrintable(format + QLatin1Char('\n') + text));
      QVERIFY(!text.contains(QLatin1String("Opaque background")));
    }
    // GetFeatureInfo asked for the queryable layer only.
    int32_t infoRequests = 0;
    for (const ts::test::MockHttpRequest& request : server.requests()) {
      const QUrlQuery query(request.url);
      if (query.queryItemValue(QStringLiteral("REQUEST")) ==
          QLatin1String("GetFeatureInfo")) {
        ++infoRequests;
        QCOMPARE(query.queryItemValue(QStringLiteral("QUERY_LAYERS")),
                 QStringLiteral("pattern"));
      }
    }
    QCOMPARE(infoRequests, 3);

    // Turned off: nothing is asked.
    QAction* action =
        window.findChild<QAction*>(QStringLiteral("featureInfoAction"));
    if (action == nullptr) {
      QFAIL("action is missing");
    }
    QVERIFY(action->isChecked());
    action->setChecked(false);
    QCOMPARE(window.identifyAt(ts::LonLat{-2.3, 51.4}, 0.01), 0);
    action->setChecked(true);

    // A click (not a drag) on the globe is reported once, with the point.
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      return;
    }
    QSignalSpy clicked(globe, &ts::GlobeView::pointClicked);
    const QPoint middle = globe->rect().center();
    QTest::mouseClick(globe, Qt::LeftButton, Qt::NoModifier, middle);
    QVERIFY(clicked.wait(3000));
    QCOMPARE(clicked.count(), 1);
    QVERIFY(clicked.at(0).at(1).toDouble() > 0.0);
    // A drag is not a click.
    QTest::mousePress(globe, Qt::LeftButton, Qt::NoModifier, middle);
    QMouseEvent move(QEvent::MouseMove, QPointF(middle + QPoint(40, 0)),
                     QPointF(globe->mapToGlobal(middle + QPoint(40, 0))),
                     Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(globe, &move);
    QTest::mouseRelease(globe, Qt::LeftButton, Qt::NoModifier,
                        middle + QPoint(40, 0));
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() +
                 200);
    QCOMPARE(clicked.count(), 1);
    // A right click is reported at once (for a menu), a right drag not.
    QSignalSpy rightClicked(globe, &ts::GlobeView::pointRightClicked);
    QTest::mouseClick(globe, Qt::RightButton, Qt::NoModifier, middle);
    QCOMPARE(rightClicked.count(), 1);
    QCOMPARE(clicked.count(), 1);
    QTest::mousePress(globe, Qt::RightButton, Qt::NoModifier, middle);
    QMouseEvent turn(QEvent::MouseMove, QPointF(middle + QPoint(40, 0)),
                     QPointF(globe->mapToGlobal(middle + QPoint(40, 0))),
                     Qt::NoButton, Qt::RightButton, Qt::NoModifier);
    QApplication::sendEvent(globe, &turn);
    QTest::mouseRelease(globe, Qt::RightButton, Qt::NoModifier,
                        middle + QPoint(40, 0));
    QCOMPARE(rightClicked.count(), 1);
  }

  void offlineRegionEndToEnd()
  {
    // A WMS layer's region set up in the dialog, estimated, downloaded
    // and listed; refused for a server whose terms forbid it; deleted.
    std::shared_ptr<ts::test::MockWmsBehaviour> behaviour =
        std::make_shared<ts::test::MockWmsBehaviour>();
    ts::test::MockHttpServer server(ts::test::mockWmsHandler(behaviour));
    QTemporaryDir cache;
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    ts::WmsProviderSettings wms;
    wms.cacheDirectory = cache.path();
    window.registry().setWmsNetwork(
        std::make_shared<ts::NetworkClient>(settings), wms);
    ts::OfflineRegionManager& regions = window.offlineRegions();
    regions.setCatalogue([]() { return std::vector<ts::WmsCatalogueEntry>{}; });

    // No WMS layer yet: nothing to keep (a message box says so).
    QTimer::singleShot(0, &window, [&]() {
      for (QWidget* widget : QApplication::topLevelWidgets()) {
        if (QMessageBox* box = qobject_cast<QMessageBox*>(widget)) {
          box->accept();
        }
      }
    });
    QVERIFY(window.newOfflineRegion() == nullptr);

    ts::WmsSource source;
    source.url = server.url(QStringLiteral("/wms"));
    source.layers = QStringList{QStringLiteral("pattern")};
    source.styles = QStringList{QString()};
    source.title = QStringLiteral("Test pattern");
    source.maximumLevel = 12;
    ts::LayerDefinition definition;
    definition.id = QStringLiteral("wms:test-pattern");
    definition.origin = ts::LayerOrigin::Catalogue;
    definition.type = ts::LayerType::Imagery;
    definition.name = source.title;
    definition.source = source.toJson();
    window.layerModel()->addLayer(definition);

    QPointer<ts::NewRegionDialog> dialog = window.newOfflineRegion();
    QVERIFY(dialog);
    QVERIFY(dialog->isVisible());
    const ts::RegionGeometry uk =
        ts::RegionGeometry::rectangle(-10.0, 49.0, 2.0, 61.0);
    dialog->setArea(uk);
    dialog->setLevels(0, 6);
    QCOMPARE(dialog->tileCount(),
             ts::countRegionTiles(uk, 0, 6, std::nullopt).total());
    // Not in the catalogue: a warning, but allowed.
    QLabel* terms =
        dialog->findChild<QLabel*>(QStringLiteral("regionTermsLabel"));
    QVERIFY(terms->isVisibleTo(dialog));
    QVERIFY(terms->text().contains(QStringLiteral("terms of use")));
    QVERIFY(QTest::qWaitFor([&]() { return dialog->estimate().has_value(); },
                            20000));
    QVERIFY(dialog->estimate().value_or(ts::RegionEstimate{}).sampledTiles > 0);
    QVERIFY(dialog->findChild<QLabel*>(QStringLiteral("regionSizeLabel"))
                ->text()
                .contains(QStringLiteral("about")));
    if (ts::GlobeView* globe = globeOf(window)) {
      QCOMPARE(globe->regionOutlines().size(), std::size_t{1});
    }
    QVERIFY(dialog->canDownload());
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      dialog->grab().save(
          QDir(shots).filePath(QStringLiteral("new-region-dialog.png")));
    }
    dialog->findChild<QPushButton*>(QStringLiteral("regionDownloadButton"))
        ->click();
    QVERIFY(QTest::qWaitFor([&]() { return dialog.isNull(); }, 5000));
    QCOMPARE(regions.regions().size(), std::size_t{1});
    const int64_t id = regions.regions().front().id;
    ts::OfflineRegionsDialog* list =
        window.findChild<ts::OfflineRegionsDialog*>();
    QVERIFY(list && list->isVisible());
    QCOMPARE(list->selectedRegion(), id);
    QVERIFY(QTest::qWaitFor([&]() { return !regions.progress(id); }, 60000));
    const ts::OfflineRegion* region = regions.region(id);
    QVERIFY(region->complete);
    QCOMPARE(region->failedTiles, int64_t{0});
    QCOMPARE(region->tiles,
             ts::countRegionTiles(uk, 0, 6, std::nullopt).total());
    QVERIFY(region->bytes > 0);
    QVERIFY(list->list()->topLevelItem(0)->text(5).startsWith(
        QStringLiteral("Ready offline")));
    if (!shots.isEmpty()) {
      list->grab().save(
          QDir(shots).filePath(QStringLiteral("offline-regions-dialog.png")));
    }
    std::shared_ptr<ts::RegionTileSource> provider =
        regions.providerFor(source.toJson(), nullptr);
    QCOMPARE(provider->diskCache()->regionUsage(id).tiles, region->tiles);

    // A server whose terms forbid bulk downloads: refused in the dialog.
    regions.setCatalogue([&]() {
      ts::WmsCatalogueEntry entry;
      entry.title = QStringLiteral("Mock");
      entry.url = server.url(QStringLiteral("/wms"));
      entry.termsUrl = QUrl(QStringLiteral("https://example.org/terms"));
      entry.allowBulkDownload = false;
      return std::vector<ts::WmsCatalogueEntry>{entry};
    });
    dialog = window.newOfflineRegion();
    QVERIFY(dialog);
    dialog->setArea(uk);
    QVERIFY(!dialog->canDownload());
    QVERIFY(dialog->findChild<QLabel*>(QStringLiteral("regionTermsLabel"))
                ->text()
                .contains(QStringLiteral("don't allow")));
    // Too many tiles: refused too.
    regions.setCatalogue([]() { return std::vector<ts::WmsCatalogueEntry>{}; });
    dialog->setArea(ts::RegionGeometry::rectangle(-180.0, -60.0, 180.0, 60.0));
    dialog->setLevels(0, 12);
    QVERIFY(dialog->tileCount() > ts::NewRegionDialog::maximumTiles);
    QVERIFY(!dialog->canDownload());
    // A country from the base pack, by name: the area and the region's
    // name follow it.
    QComboBox* countries =
        dialog->findChild<QComboBox*>(QStringLiteral("regionCountryBox"));
    QVERIFY(countries && countries->isVisibleTo(dialog));
    QCOMPARE(countries->count(), 2);
    QCOMPARE(countries->itemText(0), QStringLiteral("Fixture Atoll"));
    QVERIFY(!dialog->chooseCountry(QStringLiteral("XXX")));
    QVERIFY(dialog->chooseCountry(QStringLiteral("FIX")));
    QCOMPARE(dialog->areaCountry(), QStringLiteral("Fixture Island"));
    QCOMPARE(dialog->region().name, QStringLiteral("Fixture Island"));
    QCOMPARE(countries->currentText(), QStringLiteral("Fixture Island"));
    const ts::RegionGeometry island =
        dialog->area().value_or(ts::RegionGeometry());
    QVERIFY(island.contains(45.0, 15.0));
    QVERIFY(!island.contains(45.0, 25.0));
    dialog->setLevels(0, 6);
    QCOMPARE(dialog->tileCount(),
             ts::countRegionTiles(island, 0, 6, std::nullopt).total());
    QVERIFY(dialog->findChild<QLabel*>(QStringLiteral("regionAreaLabel"))
                ->text()
                .startsWith(QStringLiteral("Fixture Island")));
    // Across the antimeridian, in one piece.
    QVERIFY(dialog->chooseCountry(QStringLiteral("ATL")));
    QCOMPARE(dialog->region().name, QStringLiteral("Fixture Atoll"));
    const ts::RegionGeometry atoll =
        dialog->area().value_or(ts::RegionGeometry());
    QVERIFY(atoll.contains(-7.0, 179.5));
    QVERIFY(atoll.contains(-7.0, -179.5));
    // Another way of choosing the area forgets the country, not the name.
    dialog->setArea(uk);
    QVERIFY(dialog->areaCountry().isEmpty());
    QCOMPARE(countries->currentIndex(), -1);
    QCOMPARE(dialog->region().name, QStringLiteral("Fixture Atoll"));
    dialog->reject();

    // Deleting unpins its tiles.
    regions.remove(id);
    QVERIFY(regions.regions().empty());
    QCOMPARE(provider->diskCache()->regionUsage(id).tiles, int64_t{0});
    QCOMPARE(list->list()->topLevelItemCount(), 0);
  }

  void dataPacksEndToEnd()
  {
    // A pack replacing Blue Marble, listed from the index, installed (the
    // globe credits it), updated and removed (the base pack's is back).
    const QTemporaryDir packsDirectory;
    qputenv("TS_PACKS_DIR", packsDirectory.path().toUtf8());
    const QTemporaryDir full;
    ts::test::writeFixtureBasePack(full.path(), QColor(200, 100, 50));
    QFile tilesFile(
        QDir(full.path()).filePath(QStringLiteral("bluemarble.sqlite")));
    QVERIFY(tilesFile.open(QIODevice::ReadOnly));
    const QByteArray tiles = tilesFile.readAll();
    const QString id = QStringLiteral("bluemarble-full");
    ts::test::MockHttpServer server;
    const ts::test::RemotePack v1 =
        ts::test::remotePack(server, id, QStringLiteral("1"), tiles);
    const ts::test::RemotePack v2 =
        ts::test::remotePack(server, id, QStringLiteral("2"), tiles);
    ts::test::Served files = v1.files;
    files.insert(v2.files.cbegin(), v2.files.cend());
    const std::function<void(const ts::PackIndexEntry&)> serveIndexOf =
        [&server, &files](const ts::PackIndexEntry& entry) {
          files[QStringLiteral("/index.json")] =
              QJsonDocument(QJsonObject{{QStringLiteral("format"), 1},
                                        {QStringLiteral("packs"),
                                         QJsonArray{entry.toJson()}}})
                  .toJson();
          server.setHandler(
              [served = files](const ts::test::MockHttpRequest& request) {
                return ts::test::serve(served, request, true);
              });
        };
    serveIndexOf(v1.entry);

    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    window.registry().setWmsNetwork(
        std::make_shared<ts::NetworkClient>(settings),
        ts::WmsProviderSettings());
    ts::PackManager& packs = window.packs();
    packs.setIndexUrl(server.url(QStringLiteral("/index.json")));
    packs.setAllowLocalHttp(true);
    QVERIFY(packs.installed().empty());

    ts::PackManagerDialog* dialog = window.showDataPacks();
    QVERIFY(QTest::qWaitFor(
        [&]() { return dialog->list()->topLevelItemCount() == 1; }, 10000));
    dialog->selectPack(id);
    QCOMPARE(dialog->row(id).state, QStringLiteral("Not installed"));
    QCOMPARE(dialog->list()->topLevelItem(0)->text(0),
             QStringLiteral("Test pack"));
    QPushButton* action =
        dialog->findChild<QPushButton*>(QStringLiteral("packActionButton"));
    QPushButton* remove =
        dialog->findChild<QPushButton*>(QStringLiteral("packRemoveButton"));
    QCOMPARE(withoutMnemonic(action->text()), QStringLiteral("Install"));
    QVERIFY(!remove->isEnabled());

    action->click();
    QVERIFY(QTest::qWaitFor([&]() { return packs.installed().size() == 1; },
                            20000));
    QCOMPARE(dialog->row(id).state, QStringLiteral("Installed"));
    QVERIFY(remove->isEnabled());
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      QVERIFY(
          globe->attributions().contains(QStringLiteral("Full attribution")));
    }

    // The index lists version 2: an update.
    serveIndexOf(v2.entry);
    dialog->findChild<QPushButton*>(QStringLiteral("packRefreshButton"))
        ->click();
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return dialog->row(id).action ==
                 ts::PackManagerDialog::Action::Update;
        },
        10000));
    QCOMPARE(withoutMnemonic(action->text()), QStringLiteral("Update"));
    action->click();
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return !packs.installed().empty() &&
                 packs.installed().front().manifest.version ==
                     QStringLiteral("2");
        },
        20000));

    // Removing it (after the question) brings the base pack's back.
    QTimer::singleShot(0, &window, [&]() {
      for (QWidget* widget : QApplication::topLevelWidgets()) {
        if (QMessageBox* box = qobject_cast<QMessageBox*>(widget)) {
          box->button(QMessageBox::Yes)->click();
        }
      }
    });
    remove->click();
    QVERIFY(packs.installed().empty());
    QCOMPARE(dialog->row(id).state, QStringLiteral("Not installed"));
    QDirIterator left(packsDirectory.path(), QDir::Files | QDir::Hidden,
                      QDirIterator::Subdirectories);
    QVERIFY2(!left.hasNext(),
             qPrintable(left.hasNext() ? left.next() : QString()));
    if (globe != nullptr) {
      QVERIFY(
          globe->attributions().contains(QStringLiteral("Fixture imagery")));
    }
    qunsetenv("TS_PACKS_DIR");
  }

  void vmap0PackLayers()
  {
    // An installed pack offering layers (as the VMAP0 packs do): listed in
    // Add Layer under Data Packs, added together as a collection; its
    // points named on the globe and its features shown by What Is Here.
    const QTemporaryDir packsDirectory;
    qputenv("TS_PACKS_DIR", packsDirectory.path().toUtf8());
    const QDir pack(packsDirectory.filePath(QStringLiteral("vmap0-test")));
    QVERIFY(pack.mkpath(QStringLiteral(".")));
    {
      ts::GeoPackageFeatureWriter writer(
          pack.filePath(QStringLiteral("vmap0-test.gpkg")), false);
      ts::FeatureTableSpec places;
      places.name = QStringLiteral("places_4");
      places.geometry = ts::FeatureTableSpec::Geometry::Points;
      places.storageLevel = 4;
      places.minLevel = 4;
      places.attributes = {QStringLiteral("feature_id")};
      places.textAttributes = {QStringLiteral("feature"),
                               QStringLiteral("name")};
      ts::FeatureTableSpec roads = places;
      roads.name = QStringLiteral("roads_4");
      roads.geometry = ts::FeatureTableSpec::Geometry::Lines;
      QVERIFY(writer.addTable(places));
      QVERIFY(writer.addTable(roads));
      // Level 4 tile (4, 15, 7): 11.25° W–0°, 33.75°–45° N.
      const ts::TileKey tile =
          ts::TileKey::containing(4, ts::Geodetic{40.0, -4.0, 0.0});
      QByteArray point;
      QDataStream pointStream(&point, QIODevice::WriteOnly);
      pointStream.setByteOrder(QDataStream::LittleEndian);
      pointStream << quint8(1) << quint32(1) << -4.0 << 40.0;
      QVERIFY(writer.putFeature(
          places.name, tile, point, {std::optional<int64_t>(1)},
          {QStringLiteral("Settlement"), QStringLiteral("Alphaville")}));
      QByteArray line;
      QDataStream lineStream(&line, QIODevice::WriteOnly);
      lineStream.setByteOrder(QDataStream::LittleEndian);
      lineStream << quint8(1) << quint32(2) << quint32(2) << -6.0 << 39.0
                 << -2.0 << 41.0;
      QVERIFY(writer.putFeature(roads.name, tile, line,
                                {std::optional<int64_t>(2)},
                                {QStringLiteral("Road"), QString()}));
      QVERIFY2(writer.finish(), qPrintable(writer.errorString()));
    }
    ts::PackManifest manifest;
    manifest.id = QStringLiteral("vmap0-test");
    manifest.version = QStringLiteral("1");
    manifest.name = QStringLiteral("VMAP0 test");
    ts::PackFile file;
    file.path = QStringLiteral("vmap0-test.gpkg");
    file.sizeBytes = QFileInfo(pack.filePath(file.path)).size();
    const std::atomic<bool> notCancelled{false};
    file.sha256 = ts::fileSha256(pack.filePath(file.path), notCancelled);
    manifest.files.push_back(file);
    ts::PackDataset dataset;
    dataset.id = QStringLiteral("vmap0-test");
    dataset.kind = ts::PackDataset::Kind::Features;
    dataset.file = file.path;
    dataset.name = QStringLiteral("VMAP0 test");
    dataset.attribution = QStringLiteral("Vector Map Level 0 (VMAP0), NGA");
    manifest.datasets.push_back(dataset);
    const std::function<QJsonObject(const QString&, const QString&,
                                    const QString&, const QJsonObject&)>
        layer = [](const QString& id, const QString& name, const QString& table,
                   const QJsonObject& style) {
          return QJsonObject{
              {QStringLiteral("id"),
               QString(QStringLiteral("pack:vmap0-test:") + id)},
              {QStringLiteral("origin"), QStringLiteral("catalogue")},
              {QStringLiteral("type"), QStringLiteral("vector")},
              {QStringLiteral("name"), name},
              {QStringLiteral("source"),
               QJsonObject{
                   {QStringLiteral("kind"), QStringLiteral("basepack")},
                   {QStringLiteral("dataset"), QStringLiteral("vmap0-test")},
                   {QStringLiteral("tables"), QJsonArray{table}}}},
              {QStringLiteral("style"), style}};
        };
    manifest.layers = QJsonArray{
        layer(QStringLiteral("roads"), QStringLiteral("Test Roads"),
              QStringLiteral("roads"),
              QJsonObject{
                  {QStringLiteral("outline"), QStringLiteral("#ff0000ff")},
                  {QStringLiteral("outlineWidthPx"), 2.0}}),
        layer(QStringLiteral("places"), QStringLiteral("Test Places"),
              QStringLiteral("places"),
              QJsonObject{
                  {QStringLiteral("outline"), QStringLiteral("#ffffffff")},
                  {QStringLiteral("pointSizePx"), 6.0},
                  {QStringLiteral("labels"), QStringLiteral("name")}})};
    QFile manifestFile(pack.filePath(ts::PackManifest::fileName()));
    QVERIFY(manifestFile.open(QIODevice::WriteOnly));
    manifestFile.write(QJsonDocument(manifest.toJson()).toJson());
    manifestFile.close();

    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QMenu* packs = window.findChild<QMenu*>(QStringLiteral("addPackLayerMenu"));
    if (packs == nullptr) {
      QFAIL("no Data Packs menu");
    }
    const QList<QAction*> packMenus = packs->actions();
    QCOMPARE(packMenus.size(), 1);
    QMenu* menu = packMenus.front()->menu();
    if (menu == nullptr) {
      QFAIL("the pack's entry has no menu");
    }
    QCOMPARE(withoutMnemonic(menu->title()), QStringLiteral("VMAP0 test"));
    QStringList names;
    for (QAction* action : menu->actions()) {
      names.append(withoutMnemonic(action->text()));
    }
    QCOMPARE(names, (QStringList{QStringLiteral("All Layers"), QString(),
                                 QStringLiteral("Test Roads"),
                                 QStringLiteral("Test Places")}));
    ts::LayerTreeModel* model = window.layerModel();
    const int32_t before = topCount(model);
    const QList<QAction*> menuActions = menu->actions();
    menuActions.front()->trigger();
    QCOMPARE(topCount(model), before + 1);
    const QModelIndex collection = topRow(model, 0);
    QVERIFY(
        model->data(collection, ts::LayerTreeModel::IsCollectionRole).toBool());
    QCOMPARE(model->data(collection, Qt::DisplayRole).toString(),
             QStringLiteral("VMAP0 test"));
    QCOMPARE(model->rowCount(collection), 2);
    // The places on top, as the pack lists them bottom first.
    QCOMPARE(
        model->data(model->index(0, 0, collection), Qt::DisplayRole).toString(),
        QStringLiteral("Test Places"));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      qunsetenv("TS_PACKS_DIR");
      QSKIP("No OpenGL view on this platform.");
    }
    QVERIFY(globe->attributions().contains(
        QStringLiteral("Vector Map Level 0 (VMAP0), NGA")));
    globe->setPose(ts::CameraPose{40.0, -4.0, 4.0e5, 0.0, 0.0});
    QVERIFY(QTest::qWaitFor([&]() { return !globe->isLoadingTiles(); }, 20000));
    // The place's name as a label.
    QVERIFY(QTest::qWaitFor(
        [&]() {
          const std::vector<ts::BillboardDraw>& billboards =
              globe->billboards();
          return std::any_of(billboards.begin(), billboards.end(),
                             [](const ts::BillboardDraw& billboard) {
                               return billboard.label ==
                                      QStringLiteral("Alphaville");
                             });
        },
        10000));
    // What Is Here: the place, with its attributes but not the table's.
    QAction* info =
        window.findChild<QAction*>(QStringLiteral("featureInfoAction"));
    info->setChecked(true);
    QVERIFY(window.identifyAt(ts::LonLat{-4.0, 40.0}, 0.01) >= 1);
    ts::FeatureInfoWindow* results = window.featureInfoWindow();
    if (!results) {
      QFAIL("results is missing");
    }
    const QString text = results->resultsText();
    QVERIFY2(text.contains(QStringLiteral("Alphaville")), qPrintable(text));
    QVERIFY2(text.contains(QStringLiteral("Settlement")), qPrintable(text));
    QVERIFY2(!text.contains(QStringLiteral("places_4")), qPrintable(text));
    // Hiding the collection takes the labels away.
    model->setData(collection, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          const std::vector<ts::BillboardDraw>& billboards =
              globe->billboards();
          return std::none_of(billboards.begin(), billboards.end(),
                              [](const ts::BillboardDraw& billboard) {
                                return billboard.label ==
                                       QStringLiteral("Alphaville");
                              });
        },
        10000));
    qunsetenv("TS_PACKS_DIR");
  }

  void drawRegionOnTheGlobe()
  {
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    QVERIFY(
        QTest::qWaitFor([&]() { return globe->framesRendered() > 0; }, 5000));
    QSignalSpy drawn(globe, &ts::GlobeView::regionDrawn);
    QSignalSpy cancelled(globe, &ts::GlobeView::regionDrawingCancelled);
    const QPointF centre(globe->width() / 2.0, globe->height() / 2.0);

    // A rectangle: drag from one corner to the other; the camera stays.
    const ts::CameraPose before = globe->controller().camera().pose();
    globe->startRegionDrawing(ts::GlobeView::RegionDrawing::Rectangle);
    sendMouse(globe, QEvent::MouseButtonPress, centre - QPointF(60, 40),
              Qt::LeftButton, Qt::LeftButton);
    sendMouse(globe, QEvent::MouseMove, centre, Qt::NoButton, Qt::LeftButton);
    sendMouse(globe, QEvent::MouseButtonRelease, centre + QPointF(60, 40),
              Qt::LeftButton, Qt::NoButton);
    QCOMPARE(drawn.count(), 1);
    const ts::RegionGeometry rectangle =
        drawn.at(0).at(0).value<ts::RegionGeometry>();
    QCOMPARE(rectangle.kind(), ts::RegionGeometry::Kind::Rectangle);
    const std::optional<ts::Geodetic> picked =
        globe->controller().camera().pickGeodetic(centre.x(), centre.y());
    QVERIFY(picked);
    const ts::Geodetic middle = picked.value_or(ts::Geodetic{});
    QVERIFY(rectangle.contains(middle.latDeg, middle.lonDeg));
    QCOMPARE(globe->controller().camera().pose().targetLonDeg,
             before.targetLonDeg);
    QCOMPARE(globe->regionDrawing(), ts::GlobeView::RegionDrawing::None);

    // A polygon: three clicks, then a double-click on the fourth corner.
    globe->startRegionDrawing(ts::GlobeView::RegionDrawing::Polygon);
    const std::vector<QPointF> corners{
        centre + QPointF(-50, -50), centre + QPointF(50, -50),
        centre + QPointF(60, 50), centre + QPointF(-40, 40)};
    for (const QPointF corner : corners) {
      sendMouse(globe, QEvent::MouseButtonPress, corner, Qt::LeftButton,
                Qt::LeftButton);
      sendMouse(globe, QEvent::MouseButtonRelease, corner, Qt::LeftButton,
                Qt::NoButton);
    }
    sendMouse(globe, QEvent::MouseButtonDblClick, corners.back(),
              Qt::LeftButton, Qt::LeftButton);
    QCOMPARE(drawn.count(), 2);
    const ts::RegionGeometry polygon =
        drawn.at(1).at(0).value<ts::RegionGeometry>();
    QCOMPARE(polygon.kind(), ts::RegionGeometry::Kind::Polygon);
    QCOMPARE(polygon.vertices().size(), std::size_t{4});
    QVERIFY(polygon.contains(middle.latDeg, middle.lonDeg));

    // Esc cancels.
    globe->startRegionDrawing(ts::GlobeView::RegionDrawing::Polygon);
    QTest::keyClick(globe, Qt::Key_Escape);
    QCOMPARE(cancelled.count(), 1);
    QCOMPARE(globe->regionDrawing(), ts::GlobeView::RegionDrawing::None);

    // The visible area holds the centre of the view.
    const std::optional<ts::RegionGeometry> visible = globe->visibleArea();
    QVERIFY(visible);
    QVERIFY(visible.value_or(ts::RegionGeometry())
                .contains(middle.latDeg, middle.lonDeg));
    const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
    if (!shots.isEmpty()) {
      globe->setRegionOutlines({rectangle, polygon});
      globe->startRegionDrawing(ts::GlobeView::RegionDrawing::Polygon);
      QTest::qWait(300);
      globe->grabFramebuffer().save(
          QDir(shots).filePath(QStringLiteral("region-outlines.png")));
    }
  }

  void idleViewStopsDrawing()
  {
    // Render on demand: once nothing moves, no more frames are drawn.
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QSKIP("No OpenGL view on this platform.");
    }
    QVERIFY(
        QTest::qWaitFor([&]() { return globe->framesRendered() > 0; }, 5000));
    // The checkerboard imagery loads first; frames keep coming until then.
    QVERIFY(QTest::qWaitFor([&]() { return !globe->isLoadingTiles(); }, 20000));
    // The base pack check ends in a status bar change, which may redraw the
    // view once more (slow on Windows runners); wait for it first.
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return window.basePackState() !=
                 ts::MainWindow::BasePackState::Checking;
        },
        20000));
    QVERIFY2(waitUntilQuiet(globe), "the view kept drawing");
    // Drawing continuously would be dozens of frames a second. Repaints the
    // window system asks for are not that: a late one or two (exposing the
    // window again, a status bar change resizing it), and one each time
    // the window is activated or deactivated (on Windows runners focus has
    // been seen to go back and forth every 50-250 ms, a frame each time).
    const int32_t frames = globe->framesRendered();
    IdleWitness witness(window, *globe);
    QTest::qWait(1000);
    const int32_t allowed = 2 + witness.activationChanges();
    QVERIFY2(globe->framesRendered() <= frames + allowed,
             qPrintable(QStringLiteral("%1 frames drawn while idle (%2 "
                                       "allowed):\n%3")
                            .arg(globe->framesRendered() - frames)
                            .arg(allowed)
                            .arg(witness.report())));
  }

  void aircraftFromRecording()
  {
    // A readsb JSON recording opened as a layer: the clock goes to its
    // start, paused; its three made-up flights are drawn there with their
    // callsigns and trails, move with the clock and go when it passes the
    // end; the time slider spans it.
    const QString path =
        QStringLiteral(TS_TEST_DATA_DIR "/../adsb/data/flights-aircraft.jsonl");
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.openFile(path, &error), qPrintable(error));
    const QModelIndex layer = topRow(window.layerModel(), 0);
    QCOMPARE(layer.data().toString(), QStringLiteral("flights-aircraft"));
    ts::AircraftLayers* aircraft = window.aircraft();
    QVERIFY(QTest::qWaitFor([&]() { return aircraft->drawn().size() == 3; },
                            10000));
    const QDateTime start(QDate(2026, 11, 20), QTime(12, 0), QTimeZone::utc());
    QCOMPARE(window.clock()->time(), start);
    QVERIFY(!window.clock()->isRunning());
    QVERIFY(std::any_of(aircraft->labels().begin(), aircraft->labels().end(),
                        [](const ts::BillboardDraw& label) {
                          return label.label == QLatin1String("TSO101");
                        }));
    // One trail a flight, the third broken at its gap.
    QCOMPARE(aircraft->trails().size(), std::size_t{4});
    QVERIFY(std::all_of(aircraft->trails().begin(), aircraft->trails().end(),
                        [](const ts::SpaceLine& line) { return line.timed; }));
    QVERIFY(window.timeBar()->isEnabled());
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      QCOMPARE(globe->aircraftMarkers().size(), std::size_t{3});
      QCOMPARE(globe->aircraftLabels().size(), std::size_t{3});
      QCOMPARE(globe->spaceLines(1).size(), std::size_t{4});
    }
    // The clock moves them; trails aren't rebuilt for it.
    const double lonBefore = aircraft->drawn().front().at.lonDeg;
    QSignalSpy trails(aircraft, &ts::AircraftLayers::trailsChanged);
    window.clock()->step(60.0);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return !aircraft->drawn().empty() &&
                 aircraft->drawn().front().at.lonDeg > lonBefore + 0.1;
        },
        5000));
    QVERIFY(trails.isEmpty());
    if (globe != nullptr) {
      QVERIFY(std::fabs(aircraft->timeS() - 1795176060.0) < 1e-6);
    }
    // Past the end (and stale): none.
    window.clock()->setTime(start.addSecs(600));
    QVERIFY(QTest::qWaitFor([&]() { return aircraft->drawn().empty(); }, 5000));
    // Its menu.
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QMenu* menu = dock->contextMenu(layer);
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("aircraftListAction")));
    QAction* toStart =
        menu->findChild<QAction*>(QStringLiteral("aircraftStartAction"));
    QVERIFY(toStart);
    toStart->trigger();
    QCOMPARE(window.clock()->time(), start);
  }

  void aircraftDetailsListAndExport()
  {
    // Raw timed messages as a layer: an aircraft selected shows its
    // details and can be followed and exported; the list filters, hides
    // and gives one its own trail; the properties filter by callsign.
    ts::MainWindow window;
    ts::AircraftSource source;
    source.path =
        QStringLiteral(TS_TEST_DATA_DIR "/../adsb/data/flights-timed.txt");
    const QString nodeId =
        window.addAircraftLayer(ts::ImportAdsbDialog::definitionFor(
            source.toJson(), QStringLiteral("Flights")));
    ts::AircraftLayers* aircraft = window.aircraft();
    QVERIFY(QTest::qWaitFor([&]() { return aircraft->drawn().size() == 3; },
                            10000));
    window.clock()->setTime(
        QDateTime(QDate(2026, 11, 20), QTime(12, 2), QTimeZone::utc()));
    QVERIFY(
        QTest::qWaitFor([&]() { return aircraft->drawn().size() == 3; }, 5000));
    window.selectAircraft(nodeId, 0xABC002U);
    ts::AircraftInfoWindow* info = window.aircraftInfoWindow();
    if (info == nullptr) {
      QFAIL("no details window");
    }
    QVERIFY(info->isVisible());
    QCOMPARE(info->fieldText(QStringLiteral("callsign")),
             QStringLiteral("TSO202"));
    QCOMPARE(info->fieldText(QStringLiteral("address")),
             QStringLiteral("ABC002"));
    QVERIFY(info->fieldText(QStringLiteral("baroAltitude"))
                .contains(QStringLiteral("37")));
    // Follow: the view's centre goes to it.
    window.setFollowingAircraft(true);
    QVERIFY(window.isFollowingAircraft());
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      const ts::CameraPose pose = globe->controller().camera().pose();
      QVERIFY(std::fabs(pose.targetLatDeg + 16.5) < 0.2);
    }
    // Export.
    QTemporaryDir dir;
    QString error;
    for (const char* name : {"t.kml", "t.gpx", "t.csv"}) {
      const QString path = dir.filePath(QLatin1String(name));
      QVERIFY2(window.exportAircraftTrack(nodeId, 0xABC002U, path, &error),
               qPrintable(error));
      QFile file(path);
      QVERIFY(file.open(QIODevice::ReadOnly));
      const QByteArray data = file.readAll();
      QVERIFY(data.contains("TSO202") || data.contains("ABC002"));
    }
    QVERIFY(!window.exportAircraftTrack(
        nodeId, 0x123456U, dir.filePath(QStringLiteral("x.kml")), &error));
    // Deselected: no longer followed.
    window.selectAircraft(QString(), std::nullopt);
    QVERIFY(!window.isFollowingAircraft());

    // The list.
    ts::AircraftListDialog* list = window.showAircraftList(nodeId);
    if (list == nullptr) {
      QFAIL("no aircraft list");
    }
    QCOMPARE(list->rowCount(), 3);
    list->setFilter(QStringLiteral("tso3"));
    QCOMPARE(list->rowCount(), 1);
    list->setFilter(QString());
    QTreeWidget* rows = list->findChild<QTreeWidget*>();
    QTreeWidgetItem* first = rows->topLevelItem(0);
    first->setCheckState(0, Qt::Unchecked);
    QVERIFY(
        QTest::qWaitFor([&]() { return aircraft->drawn().size() == 2; }, 5000));
    // Hidden: its trail goes too (four in all, the third flight's broken
    // in two).
    QVERIFY(aircraft->trails().size() < 4);
    first->setCheckState(0, Qt::Checked);
    QVERIFY(
        QTest::qWaitFor([&]() { return aircraft->drawn().size() == 3; }, 5000));
    // Properties: only callsigns with "202".
    const QModelIndex index = window.layerModel()->indexOfId(nodeId);
    ts::LayerDefinition definition =
        window.layerModel()->layerDefinition(index);
    ts::AircraftStyle style = ts::AircraftStyle::fromJson(definition.style);
    style.callsignFilter = QStringLiteral("202");
    style.trail.mode = ts::TrailMode::All;
    definition.style = style.toJson();
    window.layerModel()->setLayerDefinition(index, definition);
    QVERIFY(
        QTest::qWaitFor([&]() { return aircraft->drawn().size() == 1; }, 5000));
    QCOMPARE(aircraft->drawn().front().info.callsign, QStringLiteral("TSO202"));
    QCOMPARE(aircraft->trails().size(), std::size_t{1});
    QVERIFY(std::isinf(aircraft->trails().front().shownS));
  }

  void aircraftFromReceiver()
  {
    // A mock receiver sending SBS: a live layer shows its aircraft at the
    // real time and records them; when it goes away the layer says so.
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTemporaryDir dir;
    ts::MainWindow window;
    ts::ReceiverDialog dialog(&window);
    dialog.setReceiver(ts::ReceiverProtocol::Sbs, QStringLiteral("127.0.0.1"),
                       server.serverPort());
    dialog.findChild<QLineEdit*>(QStringLiteral("receiverRecord"))
        ->setText(dir.filePath(QStringLiteral("live.sbs")));
    dialog.accept();
    QCOMPARE(dialog.result(), static_cast<int32_t>(QDialog::Accepted));
    const QString nodeId = window.addAircraftLayer(dialog.layerDefinition());
    QVERIFY(server.waitForNewConnection(5000));
    QTcpSocket* client = server.nextPendingConnection();
    const QDateTime now = QDateTime::currentDateTime();
    const QString date = now.toString(QStringLiteral("yyyy/MM/dd"));
    const QString time = now.toString(QStringLiteral("HH:mm:ss.zzz"));
    QByteArray lines;
    for (int32_t i = 0; i < 5; ++i) {
      lines += QStringLiteral("MSG,3,1,1,4840D6,1,%1,%2,%1,%2,,35000,,,"
                              "%3,4.50000,,,0,0,0,0\r\n")
                   .arg(date, time)
                   .arg(52.0 + 0.01 * i, 0, 'f', 5)
                   .toLatin1();
    }
    lines += QStringLiteral("MSG,1,1,1,4840D6,1,%1,%2,%1,%2,KLM1023,,,,,,,,0,"
                            "0,0,0\r\n")
                 .arg(date, time)
                 .toLatin1();
    client->write(lines);
    client->flush();
    ts::AircraftLayers* aircraft = window.aircraft();
    QVERIFY(window.clock()->isRealTime());
    QVERIFY(QTest::qWaitFor([&]() { return aircraft->drawn().size() == 1; },
                            10000));
    QCOMPARE(aircraft->drawn().front().track->address, 0x4840D6U);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return aircraft->drawn().front().info.callsign ==
                 QLatin1String("KLM1023");
        },
        5000));
    QVERIFY(window.clock()->isTicking());
    // Recorded.
    QFile recording(dir.filePath(QStringLiteral("live.sbs")));
    QVERIFY(recording.open(QIODevice::ReadOnly));
    QVERIFY(recording.readAll().contains("4840D6"));
    // Gone: the layer is marked.
    server.close();
    client->disconnectFromHost();
    const QModelIndex index = window.layerModel()->indexOfId(nodeId);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return window.layerModel()
              ->data(index, ts::LayerTreeModel::StatusRole)
              .isValid();
        },
        5000));
    // Its menu offers connecting again.
    QMenu* menu = window.findChild<ts::LayerTreeDock*>()->contextMenu(index);
    QVERIFY(
        menu->findChild<QAction*>(QStringLiteral("aircraftReconnectAction")));
  }

  void aircraftInProject()
  {
    // An aircraft layer is saved in a project and opened from it.
    QTemporaryDir dir;
    QString path;
    ts::AircraftSource source;
    source.path =
        QStringLiteral(TS_TEST_DATA_DIR "/../adsb/data/trace_full_abc001.json");
    {
      ts::MainWindow window;
      ts::LayerDefinition definition = ts::ImportAdsbDialog::definitionFor(
          source.toJson(), QStringLiteral("Trace"));
      ts::AircraftStyle style;
      style.dropLines = true;
      definition.style = style.toJson();
      window.addAircraftLayer(definition);
      QString error;
      path =
          saveAsProject(window, dir.path(), QStringLiteral("aircraft"), &error);
      QVERIFY2(!path.isEmpty(), qPrintable(error));
    }
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.openProject(path, &error), qPrintable(error));
    ts::AircraftLayers* aircraft = window.aircraft();
    QVERIFY(QTest::qWaitFor([&]() { return aircraft->drawn().size() == 1; },
                            10000));
    QVERIFY(!aircraft->dropLines().empty());
    QCOMPARE(aircraft->drawn().front().info.registration,
             QStringLiteral("G-TSOA"));
  }

  void shipsFromRecording()
  {
    // An NMEA log with tag blocks opened as a layer: the clock goes to its
    // start; its eight stations are drawn with names, coloured by type;
    // trails, course vectors when asked for, the list, details, follow
    // and export.
    const QString path =
        QStringLiteral(TS_TEST_DATA_DIR "/../ais/data/harbour-tagged.nmea");
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.openFile(path, &error), qPrintable(error));
    const QModelIndex layer = topRow(window.layerModel(), 0);
    const QString nodeId =
        layer.data(ts::LayerTreeModel::NodeIdRole).toString();
    QCOMPARE(layer.data().toString(), QStringLiteral("harbour-tagged"));
    ts::VesselLayers* vessels = window.vessels();
    // At the start only the first stations have reported.
    QVERIFY(
        QTest::qWaitFor([&]() { return !vessels->drawn().empty(); }, 10000));
    QCOMPARE(window.clock()->time(),
             QDateTime(QDate(2026, 11, 20), QTime(12, 0), QTimeZone::utc()));
    window.clock()->setTime(
        QDateTime(QDate(2026, 11, 20), QTime(12, 5), QTimeZone::utc()));
    QVERIFY(
        QTest::qWaitFor([&]() { return vessels->drawn().size() == 8; }, 5000));
    QVERIFY(std::any_of(vessels->labels().begin(), vessels->labels().end(),
                        [](const ts::BillboardDraw& label) {
                          return label.label == QLatin1String("TSO CARGO ONE");
                        }));
    QVERIFY(!vessels->trails().empty());
    QVERIFY(vessels->courseVectors().empty());
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      QCOMPARE(globe->vesselMarkers().size(), std::size_t{8});
    }
    // Course vectors, by type colour off, a name filter.
    const QModelIndex index = window.layerModel()->indexOfId(nodeId);
    ts::LayerDefinition definition =
        window.layerModel()->layerDefinition(index);
    ts::VesselStyle style = ts::VesselStyle::fromJson(definition.style);
    style.courseVectorMinutes = 6.0;
    definition.style = style.toJson();
    window.layerModel()->setLayerDefinition(index, definition);
    QVERIFY(QTest::qWaitFor([&]() { return !vessels->courseVectors().empty(); },
                            5000));
    style.nameFilter = QStringLiteral("tug");
    definition.style = style.toJson();
    window.layerModel()->setLayerDefinition(index, definition);
    QVERIFY(
        QTest::qWaitFor([&]() { return vessels->drawn().size() == 1; }, 5000));
    QCOMPARE(vessels->drawn().front().info.name, QStringLiteral("TSO TUG"));
    style.nameFilter.clear();
    definition.style = style.toJson();
    window.layerModel()->setLayerDefinition(index, definition);
    // Details, follow and export of the cargo ship.
    window.selectVessel(nodeId, 235000001U);
    ts::VesselInfoWindow* info = window.vesselInfoWindow();
    if (info == nullptr) {
      QFAIL("no details window");
    }
    QCOMPARE(info->fieldText(QStringLiteral("name")),
             QStringLiteral("TSO CARGO ONE"));
    QCOMPARE(info->fieldText(QStringLiteral("imo")), QStringLiteral("9000001"));
    QCOMPARE(info->fieldText(QStringLiteral("destination")),
             QStringLiteral("SOUTHAMPTON"));
    QVERIFY(info->fieldText(QStringLiteral("dimensions"))
                .startsWith(QStringLiteral("200")));
    window.setFollowingVessel(true);
    QVERIFY(window.isFollowingVessel());
    QTemporaryDir dir;
    for (const char* name : {"s.kml", "s.gpx", "s.csv"}) {
      QVERIFY2(window.exportVesselTrack(nodeId, 235000001U,
                                        dir.filePath(QLatin1String(name)),
                                        &error),
               qPrintable(error));
    }
    QFile csv(dir.filePath(QStringLiteral("s.csv")));
    QVERIFY(csv.open(QIODevice::ReadOnly));
    QVERIFY(csv.readAll().contains("TSO CARGO ONE"));
    window.selectVessel(QString(), std::nullopt);
    QVERIFY(!window.isFollowingVessel());
    // The list.
    ts::VesselListDialog* list = window.showVesselList(nodeId);
    if (list == nullptr) {
      QFAIL("no ship list");
    }
    QCOMPARE(list->rowCount(), 8);
    list->setFilter(QStringLiteral("SOUTHAMPTON"));
    QCOMPARE(list->rowCount(), 4);
    // The menu.
    QMenu* menu = window.findChild<ts::LayerTreeDock*>()->contextMenu(index);
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("vesselListAction")));
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("vesselStartAction")));
  }

  void shipsFromReceiverAndProject()
  {
    // A mock AIS receiver over TCP: the live layer shows its ship; saved
    // in a project and opened again, the layer comes back.
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QTemporaryDir dir;
    QString project;
    {
      ts::MainWindow window;
      ts::AisSourceDialog dialog(&window);
      dialog.setReceiver(false, QStringLiteral("127.0.0.1"),
                         server.serverPort());
      dialog.accept();
      const QString nodeId = window.addVesselLayer(dialog.layerDefinition());
      QVERIFY(server.waitForNewConnection(5000));
      QTcpSocket* client = server.nextPendingConnection();
      client->write("!AIVDM,1,1,,B,15M67FC000G?ufbE`FepT@3n00Sa,0*5C\r\n");
      client->flush();
      ts::VesselLayers* vessels = window.vessels();
      QVERIFY(QTest::qWaitFor([&]() { return vessels->drawn().size() == 1; },
                              10000));
      QCOMPARE(vessels->drawn().front().track->mmsi, 366053209U);
      // Gone: marked.
      server.close();
      client->disconnectFromHost();
      const QModelIndex index = window.layerModel()->indexOfId(nodeId);
      QVERIFY(QTest::qWaitFor(
          [&]() {
            return window.layerModel()
                ->data(index, ts::LayerTreeModel::StatusRole)
                .isValid();
          },
          5000));
      // A feed layer: credited.
      ts::AisSourceDialog feeds(&window);
      feeds.setFeed(QStringLiteral("digitraffic"));
      feeds.accept();
      const ts::LayerDefinition feed = feeds.layerDefinition();
      QCOMPARE(feed.source.value(QStringLiteral("attribution")).toString(),
               QStringLiteral("Fintraffic / digitraffic.fi"));
      QString error;
      project =
          saveAsProject(window, dir.path(), QStringLiteral("ships"), &error);
      QVERIFY2(!project.isEmpty(), qPrintable(error));
    }
    ts::MainWindow window;
    QString error;
    QVERIFY2(window.openProject(project, &error), qPrintable(error));
    const QModelIndex layer = topRow(window.layerModel(), 0);
    QVERIFY(ts::VesselSource::isVessels(
        window.layerModel()->layerDefinition(layer).source));
  }

  void satellitesFromFile()
  {
    // A TLE file opened as a layer: its satellites drawn as markers with
    // their names, moving with the clock, which ticks while they show;
    // the selected one's tracks; the list of them, filtered and shown.
    const QString path =
        QStringLiteral(TS_TEST_DATA_DIR "/../orbits/data/stations.tle");
    ts::MainWindow window;
    QVERIFY(!window.clock()->isTicking());
    // Near the elements' epoch (20 November 2026): later than 14 days
    // after it they are old, and their labels say so.
    window.clock()->setTime(
        QDateTime(QDate(2026, 11, 20), QTime(5, 0), QTimeZone::utc()));
    QString error;
    QVERIFY2(window.openFile(path, &error), qPrintable(error));
    const QModelIndex layer = topRow(window.layerModel(), 0);
    QCOMPARE(layer.data().toString(), QStringLiteral("stations"));
    const QString nodeId =
        layer.data(ts::LayerTreeModel::NodeIdRole).toString();
    ts::SatelliteLayers* satellites = window.satellites();
    QVERIFY(QTest::qWaitFor([&]() { return satellites->drawn().size() == 13; },
                            10000));
    QVERIFY(window.clock()->isTicking());
    QCOMPARE(satellites->markers().size(), std::size_t{13});
    // 13 satellites: more than 20 would hide the tracks of all but one.
    QVERIFY(satellites->lines().size() >= 26);
    QVERIFY(std::any_of(satellites->labels().begin(),
                        satellites->labels().end(),
                        [](const ts::BillboardDraw& label) {
                          return label.label == QLatin1String("ISS (ZARYA)");
                        }));
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      QCOMPARE(globe->markers().size(), std::size_t{13});
      QCOMPARE(globe->satelliteLabels().size(), std::size_t{13});
    }
    // The clock moves them.
    QVERIFY(QTest::qWaitFor([&]() { return !satellites->isBusy(); }, 10000));
    const ts::Vec3 before = satellites->drawn().front().state.positionEcefM;
    window.clock()->step(60.0);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return !satellites->isBusy() &&
                 ts::distance(satellites->drawn().front().state.positionEcefM,
                              before) > 100e3;
        },
        10000));
    // Paused, nothing moves with it, so it doesn't tick.
    QVERIFY(!window.clock()->isRunning());

    // The list: 13, filtered by name and number, Show Only These.
    ts::SatelliteListDialog* list = window.showSatelliteList(nodeId);
    if (list == nullptr) {
      QFAIL("no satellite list");
    }
    QCOMPARE(list->rows(), 13);
    list->setFilter(QStringLiteral("iss"));
    QVERIFY(list->visibleRows() >= 2);
    list->setFilter(QStringLiteral("25544"));
    QCOMPARE(list->visibleRows(), 1);
    list->showOnlyFiltered();
    QVERIFY(QTest::qWaitFor([&]() { return satellites->drawn().size() == 1; },
                            10000));
    const ts::SatelliteStyle style = ts::SatelliteStyle::fromJson(
        window.layerModel()->layerDefinition(layer).style);
    QVERIFY(style.isShown(25544));
    QVERIFY(!style.isShown(48274));
    QVERIFY(list->setShown(48274, true));
    QVERIFY(QTest::qWaitFor([&]() { return satellites->drawn().size() == 2; },
                            10000));
    list->setAllShown(true);
    QVERIFY(QTest::qWaitFor([&]() { return satellites->drawn().size() == 13; },
                            10000));
    // Hidden with the layer: nothing drawn, no ticking.
    window.layerModel()->setData(layer, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY(
        QTest::qWaitFor([&]() { return satellites->drawn().empty(); }, 10000));
    QVERIFY(!window.clock()->isTicking());
    // A file that isn't element sets is refused.
    QTemporaryDir dir;
    const QString junk = dir.filePath(QStringLiteral("junk.tle"));
    QFile file(junk);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("not an element set\n");
    file.close();
    QVERIFY(!window.openFile(junk, &error));
    QVERIFY(!error.isEmpty());
  }

  void satelliteDetailsAndTracks()
  {
    // Selecting a satellite (clicking its marker): its details, its
    // tracks drawn whatever the count; the footprint when asked for.
    ts::MainWindow window;
    ts::SatelliteSource source;
    source.origin = ts::SatelliteSource::Origin::File;
    source.path =
        QStringLiteral(TS_TEST_DATA_DIR "/../orbits/data/gps-ops.tle");
    ts::LayerDefinition definition = ts::AddSatellitesDialog::definitionFor(
        source.toJson(), QStringLiteral("GPS"));
    const QString nodeId = window.addSatelliteLayer(definition);
    ts::SatelliteLayers* satellites = window.satellites();
    QVERIFY(QTest::qWaitFor([&]() { return satellites->drawn().size() > 20; },
                            10000));
    // More than 20 shown: no tracks until one is selected.
    window.clock()->setTime(
        QDateTime(QDate(2026, 11, 20), QTime(6, 0), QTimeZone::utc()));
    QVERIFY(QTest::qWaitFor([&]() { return !satellites->isBusy(); }, 10000));
    QVERIFY(satellites->lines().empty());
    const int32_t number =
        satellites->drawn().front().sgp4->elements().catalogueNumber;
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr && globe->viewMode() == ts::ViewMode::Globe) {
      // Its marker clicked, where the view shows it.
      QVERIFY(QTest::qWaitFor([&]() { return globe->markers().size() > 20; },
                              10000));
      globe->setPose(ts::CameraPose{0.0, 0.0, 6.0e7, 0.0, 0.0});
      QCoreApplication::processEvents();
      int32_t shown = -1;
      std::optional<QPointF> at;
      for (std::size_t i = 0; i < globe->markers().size() && !at; ++i) {
        at = globe->markerOnScreen(globe->markers()[i]);
        shown = static_cast<int32_t>(i);
      }
      if (!at) {
        QFAIL("no marker on screen");
      }
      QCOMPARE(globe->markerAt(*at), shown);
      QSignalSpy clicked(globe, &ts::GlobeView::markerClicked);
      QTest::mouseClick(globe, Qt::LeftButton, Qt::NoModifier, at->toPoint());
      QVERIFY(clicked.wait(3000));
      QVERIFY(QTest::qWaitFor(
          [&]() { return satellites->selectedSatellite() >= 0; }, 3000));
    }
    window.selectSatellite(nodeId, number);
    ts::SatelliteInfoWindow* info = window.satelliteInfoWindow();
    if (info == nullptr) {
      QFAIL("no details window");
    }
    QVERIFY(info->isVisible());
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return !satellites->isBusy() && info->catalogueNumber() == number;
        },
        10000));
    QVERIFY(satellites->lines().size() == 2);
    const QString text = info->text();
    QVERIFY2(text.contains(QString::number(number)), qPrintable(text));
    QVERIFY(text.contains(QLatin1String("km/s")));
    QVERIFY(text.contains(QLatin1String("Point at the ground")));
    // A place on the ground: its next pass (GPS rises everywhere daily).
    info->setObserver(ts::Geodetic{51.5, 0.0, 0.0});
    QVERIFY(info->pass().has_value());
    QVERIFY2(info->text().contains(QLatin1String("Rises")) ||
                 info->text().contains(QLatin1String("Always")),
             qPrintable(info->text()));
    // Footprints of the selected one; ground tracks.
    const QModelIndex index = window.layerModel()->indexOfId(nodeId);
    ts::SatelliteStyle style = ts::SatelliteStyle::fromJson(
        window.layerModel()->layerDefinition(index).style);
    style.footprints = ts::FootprintMode::Selected;
    style.groundTrack = true;
    definition = window.layerModel()->layerDefinition(index);
    definition.style = style.toJson();
    window.layerModel()->setLayerDefinition(index, definition);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return !satellites->isBusy() && satellites->lines().size() == 5;
        },
        10000));
    QVERIFY(std::any_of(satellites->lines().begin(), satellites->lines().end(),
                        [](const ts::SpaceLine& line) { return line.closed; }));
    // Old elements: years later, all are marked.
    window.clock()->setTime(
        QDateTime(QDate(2030, 1, 1), QTime(0, 0), QTimeZone::utc()));
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return !satellites->isBusy() && !satellites->drawn().empty() &&
                 satellites->drawn().front().old;
        },
        10000));
    QVERIFY(info->text().contains(QLatin1String("Older than")));
    // Deselecting: no tracks again.
    window.selectSatellite(QString(), -1);
    QVERIFY(QTest::qWaitFor(
        [&]() { return !satellites->isBusy() && satellites->lines().empty(); },
        10000));
    QVERIFY(!info->isVisible());
  }

  void satellitesFromCelestrak()
  {
    // A CelesTrak group from a mock server: downloaded once, kept, used
    // again without asking; refreshed on request; offline the kept one.
    const QByteArray body = [] {
      QFile file(
          QStringLiteral(TS_TEST_DATA_DIR "/../orbits/data/stations.json"));
      return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }();
    std::atomic<bool> down{false};
    ts::test::MockHttpServer server(
        [&body, &down](const ts::test::MockHttpRequest&) {
          ts::test::MockHttpResponse response;
          if (down.load()) {
            response.status = 503;
            return response;
          }
          response.headers = {{"Content-Type", "application/json"}};
          response.body = body;
          return response;
        });
    ts::NetworkSettings settings;
    settings.proxy = QNetworkProxy(QNetworkProxy::NoProxy);
    settings.attempts = 1;
    QTemporaryDir cache;
    ts::WmsProviderSettings wms;
    wms.cacheDirectory = cache.path();
    ts::MainWindow window;
    window.registry().setWmsNetwork(
        std::make_shared<ts::NetworkClient>(settings), wms);
    // The dialog's choice, at the mock's address.
    qputenv("TS_CELESTRAK_URL",
            server.url(QStringLiteral("/NORAD/elements/gp.php"))
                .toString()
                .toUtf8());
    ts::AddSatellitesDialog dialog(&window);
    dialog.chooseGroup(QStringLiteral("stations"));
    dialog.accept();
    qputenv("TS_CELESTRAK_URL", QByteArray());
    const std::optional<ts::LayerDefinition>& chosen = dialog.layerDefinition();
    if (!chosen) {
      QFAIL(qPrintable(dialog.message()));
    }
    QCOMPARE(chosen->name, QStringLiteral("Space stations"));
    const std::optional<ts::SatelliteSource> source =
        ts::SatelliteSource::fromJson(chosen->source);
    if (!source) {
      QFAIL("not a satellite source");
    }
    QCOMPARE(source->group, QStringLiteral("stations"));
    QCOMPARE(source->url.host(), QStringLiteral("127.0.0.1"));
    const QString nodeId = window.addSatelliteLayer(*chosen);
    ts::SatelliteLayers* satellites = window.satellites();
    QVERIFY(QTest::qWaitFor([&]() { return satellites->drawn().size() == 17; },
                            10000));
    QCOMPARE(server.requestCount(), 1);
    QVERIFY(server.requests().front().url.query().contains(
        QLatin1String("GROUP=stations")));
    // Credited while shown, and in the About window.
    if (globeOf(window) != nullptr) {
      QVERIFY(globeOf(window)->attributions().contains(
          QStringLiteral("Orbital elements: CelesTrak")));
    }
    const std::vector<ts::AboutDataRow> about = window.aboutData();
    QVERIFY(std::any_of(
        about.begin(), about.end(), [](const ts::AboutDataRow& row) {
          return row.attribution.contains(QLatin1String("CelesTrak"));
        }));
    // Refresh: asked again at once.
    window.refreshSatellites(nodeId);
    QVERIFY(
        QTest::qWaitFor([&]() { return server.requestCount() == 2; }, 10000));
    QVERIFY(QTest::qWaitFor([&]() { return !satellites->isBusy(); }, 10000));
    // The server failing: the kept download, the layer marked offline.
    down = true;
    window.refreshSatellites(nodeId);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          const std::shared_ptr<const ts::SatelliteSet> set =
              satellites->set(chosen->source);
          return set && set->origin == ts::ElementOrigin::StaleCache;
        },
        10000));
    QCOMPARE(satellites->set(chosen->source)->satellites.size(),
             std::size_t{17});
    const QModelIndex index = window.layerModel()->indexOfId(nodeId);
    QCOMPARE(index.data(ts::LayerTreeModel::StatusRole).toInt(),
             static_cast<int32_t>(ts::ProviderStatus::State::Offline));
  }

  void addSatellitesDialog()
  {
    // Text pasted in: read before the dialog closes; nonsense refused.
    ts::AddSatellitesDialog dialog(nullptr);
    dialog.chooseText(QStringLiteral("nonsense"));
    dialog.accept();
    QVERIFY(!dialog.layerDefinition());
    QVERIFY(!dialog.message().isEmpty());
    QFile file(QStringLiteral(TS_TEST_DATA_DIR "/../orbits/data/stations.tle"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QStringList lines =
        QString::fromLatin1(file.readAll()).split(QLatin1Char('\n'));
    dialog.chooseText(lines.mid(0, 3).join(QLatin1Char('\n')));
    dialog.accept();
    const std::optional<ts::LayerDefinition>& one = dialog.layerDefinition();
    if (!one) {
      QFAIL(qPrintable(dialog.message()));
    }
    // One satellite: the layer takes its name.
    QCOMPARE(one->name, QStringLiteral("ISS (ZARYA)"));
    QCOMPARE(one->type, ts::LayerType::Vector);
    ts::AddSatellitesDialog files(nullptr);
    files.chooseFile(QStringLiteral("/nowhere/at/all.tle"));
    files.accept();
    QVERIFY(!files.layerDefinition());
    QVERIFY(!files.message().isEmpty());
    ts::AddSatellitesDialog groups(nullptr);
    groups.accept();
    QVERIFY(!groups.layerDefinition());
  }

  void clockIconsFollowPalette()
  {
    // The clock's step, play and pause icons are drawn in the button text
    // colour: dark on a light theme, light on a dark one.
    const QPalette original = QApplication::palette();
    ts::ProgramClock clock;
    ts::ClockWidget widget(&clock, nullptr);
    const std::vector<QAction*> actions{widget.stepBackAction(),
                                        widget.playAction(),
                                        widget.stepForwardAction()};
    const std::vector<std::pair<QColor, bool>> themes{
        {QColor(20, 20, 20), false}, {QColor(235, 235, 235), true}};
    for (const std::pair<QColor, bool>& theme : themes) {
      QPalette palette = original;
      palette.setColor(QPalette::ButtonText, theme.first);
      QApplication::setPalette(palette);
      QCoreApplication::processEvents();
      // Both play and pause, so the icon set on each toggle is checked.
      for (int32_t toggle = 0; toggle < 2; ++toggle) {
        for (const QAction* action : actions) {
          const int32_t light = iconLightness(*action);
          const bool ok =
              light >= 0 && (theme.second ? light > 180 : light < 80);
          if (!ok) {
            QApplication::setPalette(original);
            QFAIL(
                qPrintable(QStringLiteral("%1 icon lightness %2 on a %3 theme")
                               .arg(action->objectName())
                               .arg(light)
                               .arg(theme.second ? QStringLiteral("dark")
                                                 : QStringLiteral("light"))));
          }
        }
        widget.playAction()->trigger();
      }
    }
    QApplication::setPalette(original);
  }

  void clockWidgetAndProjects()
  {
    // The status bar's clock: real time at first; play, pause, steps,
    // speeds; saved in projects with the satellite layers.
    ts::MainWindow window;
    ts::ClockWidget* widget = window.clockWidget();
    if (widget == nullptr) {
      QFAIL("no clock widget");
    }
    ts::ProgramClock* clock = window.clock();
    QVERIFY(clock->isRealTime());
    QCOMPARE(widget->rateText(), QStringLiteral("Real time"));
    // In real time to the minute (an idle program repaints once a minute).
    const QString minute =
        clock->time().toString(QStringLiteral("yyyy-MM-dd HH:mm")) +
        QStringLiteral(" UTC");
    QVERIFY2(widget->timeText() == minute ||
                 widget->timeText() < minute, // the minute may just have turned
             qPrintable(widget->timeText()));
    QCOMPARE(widget->timeText().size(), minute.size());
    widget->playAction()->trigger();
    QVERIFY(!clock->isRunning());
    const QDateTime paused = clock->time();
    widget->setStepSeconds(3600.0);
    widget->stepForwardAction()->trigger();
    QCOMPARE(clock->time(), paused.addSecs(3600));
    QCOMPARE(widget->timeText(),
             clock->time().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) +
                 QStringLiteral(" UTC"));
    widget->stepBackAction()->trigger();
    QCOMPARE(clock->time(), paused);
    widget->fasterAction()->trigger();
    QCOMPARE(clock->rate(), 2.0);
    QCOMPARE(widget->rateText(), ts::ClockWidget::rateLabel(2.0));
    widget->slowerAction()->trigger();
    widget->slowerAction()->trigger();
    QCOMPARE(clock->rate(), 0.5);
    clock->setRate(3600.0);
    widget->playAction()->trigger();
    QVERIFY(clock->isRunning());
    QVERIFY(QTest::qWaitFor(
        [&]() { return clock->time() > paused.addSecs(60); }, 5000));
    // In Tools > Clock.
    QMenu* menu = window.findChild<QMenu*>(QStringLiteral("clockMenu"));
    QMenu* tools = window.findChild<QMenu*>(QStringLiteral("toolsMenu"));
    if (menu == nullptr || tools == nullptr) {
      QFAIL("no clock menu");
    }
    QVERIFY(tools->actions().contains(menu->menuAction()));
    QVERIFY(menu->actions().contains(widget->jumpAction()));

    // Saved with a satellite layer; reopened running at the rate.
    ts::SatelliteSource source;
    source.origin = ts::SatelliteSource::Origin::Text;
    QFile file(QStringLiteral(TS_TEST_DATA_DIR "/../orbits/data/stations.tle"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    source.text = QString::fromLatin1(file.readAll());
    window.addSatelliteLayer(ts::AddSatellitesDialog::definitionFor(
        source.toJson(), QStringLiteral("Pasted")));
    QTemporaryDir dir;
    QString error;
    const QString path =
        saveAsProject(window, dir.path(), QStringLiteral("sat"), &error);
    QVERIFY2(!path.isEmpty(), qPrintable(error));
    ts::MainWindow reopened;
    QVERIFY2(reopened.openProject(path, &error), qPrintable(error));
    QVERIFY(reopened.clock()->isRunning());
    QCOMPARE(reopened.clock()->rate(), 3600.0);
    QVERIFY(!reopened.clock()->isRealTime());
    QVERIFY(QTest::qWaitFor(
        [&]() { return reopened.satellites()->drawn().size() == 13; }, 10000));
    // Saved in real time: reopened in real time.
    clock->setRealTime();
    const QString realTimePath =
        saveAsProject(window, dir.path(), QStringLiteral("sat2"), &error);
    QVERIFY2(!realTimePath.isEmpty(), qPrintable(error));
    ts::MainWindow realTime;
    realTime.clock()->setTime(paused);
    QVERIFY2(realTime.openProject(realTimePath, &error), qPrintable(error));
    QVERIFY(realTime.clock()->isRealTime());
  }

  void clockMenusChosenByMouse()
  {
    // Speeds and steps chosen in the speed button's menu with the mouse,
    // as a user does: the menus stay usable (choosing a step once rebuilt
    // the menus from within the chosen action, which crashed).
    ts::MainWindow window;
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ts::ClockWidget* widget = window.clockWidget();
    QToolButton* rate =
        widget->findChild<QToolButton*>(QStringLiteral("clockRate"));
    if (rate == nullptr || rate->menu() == nullptr) {
      QFAIL("no speed menu");
    }
    QMenu* menu = rate->menu();
    // By what they set (their data): seconds, or a speed.
    const std::function<QAction*(QMenu*, double)> find =
        [](QMenu* in, double value) -> QAction* {
      for (QAction* action : in->actions()) {
        if (action->data().isValid() && action->data().toDouble() == value) {
          return action;
        }
      }
      return nullptr;
    };
    const std::function<void(QMenu*, QAction*)> click = [](QMenu* in,
                                                           QAction* action) {
      in->popup(QPoint(100, 100));
      QVERIFY(QTest::qWaitForWindowExposed(in));
      QTest::mouseClick(in, Qt::LeftButton, Qt::NoModifier,
                        in->actionGeometry(action).center());
      QCoreApplication::processEvents();
    };
    for (int32_t round = 0; round < 3; ++round) {
      QMenu* steps = nullptr;
      for (QAction* action : menu->actions()) {
        if (action->menu() != nullptr) {
          steps = action->menu();
        }
      }
      if (steps == nullptr) {
        QFAIL("no step menu");
      }
      QAction* hour = find(steps, 3600.0);
      if (hour == nullptr) {
        QFAIL("no step of an hour");
      }
      click(steps, hour);
      QCOMPARE(widget->stepSeconds(), 3600.0);
      QVERIFY(hour->isChecked());
      QAction* sixty = find(menu, 60.0);
      if (sixty == nullptr) {
        QFAIL("no speed of 60");
      }
      click(menu, sixty);
      QCOMPARE(window.clock()->rate(), 60.0);
      QAction* minute = find(steps, 60.0);
      if (minute == nullptr) {
        QFAIL("no step of a minute");
      }
      click(steps, minute);
      QCOMPARE(widget->stepSeconds(), 60.0);
      QTest::qWait(50);
    }
  }

  void layerMenuOpenedAgain()
  {
    // A layer's menu opened again and again (right-clicks on a satellite
    // layer, whose menu has actions of its own): the last menu's actions
    // were deleted twice, and the second, deferred deletion reached freed
    // memory in the event loop.
    ts::MainWindow window;
    const QString path =
        QStringLiteral(TS_TEST_DATA_DIR "/../orbits/data/stations.tle");
    QString error;
    QVERIFY2(window.openFile(path, &error), qPrintable(error));
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QVERIFY(dock != nullptr);
    const QModelIndex layer = topRow(window.layerModel(), 0);
    for (int32_t i = 0; i < 5; ++i) {
      QMenu* menu = dock->contextMenu(layer);
      if (menu == nullptr) {
        QFAIL("no menu");
      }
      QAction* list =
          menu->findChild<QAction*>(QStringLiteral("satelliteListAction"));
      if (list == nullptr) {
        QFAIL("no Satellites… action");
      }
      QVERIFY(menu->actions().contains(list));
      QCOMPARE(
          menu->findChildren<QAction*>(QStringLiteral("satelliteListAction"))
              .size(),
          1);
      // Deferred deletions are delivered between clicks.
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      QCoreApplication::processEvents();
    }
  }
  void saveImage()
  {
    // File → Save Image: the globe or map as drawn, at the screen's
    // resolution, to a PNG; not the navigation controls over it.
    ts::MainWindow window;
    window.resize(1000, 700);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QMenu* file = window.findChild<QMenu*>(QStringLiteral("fileMenu"));
    if (file == nullptr) {
      QFAIL("no File menu");
    }
    QAction* action = nullptr;
    for (QAction* entry : file->actions()) {
      if (entry->objectName() == QLatin1String("saveImageAction")) {
        action = entry;
      }
    }
    if (action == nullptr) {
      QFAIL("no Save Image in the File menu");
    }
    ts::GlobeView* globe = globeOf(window);
    if (globe == nullptr) {
      QVERIFY(!action->isEnabled());
      QString error;
      QVERIFY(!window.saveImage(QStringLiteral("unused.png"), &error));
      QVERIFY(!error.isEmpty());
      return;
    }
    QVERIFY(action->isEnabled());
    globe->setPose(ts::CameraPose{20.0, 10.0, 2.0e7, 0.0, 0.0});
    QVERIFY(QTest::qWaitFor(
        [&]() { return !globe->controller().isAnimating(); }, 10000));
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("view.png"));
    QString error;
    QVERIFY2(window.saveImage(path, &error), qPrintable(error));
    QImage saved(path);
    QVERIFY(!saved.isNull());
    QCOMPARE(saved.size(), globe->size() * globe->devicePixelRatioF());
    QVERIFY(!saved.hasAlphaChannel());
    // The globe is in it (many colours, the middle not the sky's), and the
    // top-right corner, where the navigation controls are, shows the sky:
    // the controls aren't in it.
    const QImage rgb = saved.convertToFormat(QImage::Format_RGB32);
    std::set<QRgb> colours;
    for (int32_t y = 0; y < rgb.height(); y += 4) {
      for (int32_t x = 0; x < rgb.width(); x += 4) {
        colours.insert(rgb.pixel(x, y));
      }
    }
    QVERIFY(colours.size() > 20);
    const QRgb sky = rgb.pixel(2, 2);
    QVERIFY(rgb.pixel(rgb.width() / 2, rgb.height() / 2) != sky);
    QWidget* compass = globe->navigationOverlay()->control(
        QStringLiteral("navigationCompass"));
    if (compass == nullptr) {
      QFAIL("no compass");
    }
    const QPoint compassCentre =
        compass->mapTo(globe, compass->rect().center()) *
        globe->devicePixelRatioF();
    QCOMPARE(rgb.pixel(compassCentre), sky);
    // A folder that isn't there: a message, nothing saved.
    QVERIFY(!window.saveImage(dir.filePath(QStringLiteral("none/view.png")),
                              &error));
    QVERIFY(error.contains(QLatin1String("view.png")));
  }

  void dayAndNightLayer()
  {
    // The Day and Night layer: offered in Add Layer, drawn as the night
    // side with the Sun where the program's clock puts it, following the
    // clock; its Properties set how dark the night is.
    ts::MainWindow window;
    ts::LayerTreeModel* model = window.layerModel();
    std::optional<ts::LayerDefinition> builtin;
    for (const ts::LayerDefinition& definition :
         ts::builtinLayerDefinitions()) {
      if (definition.id == QLatin1String("builtin:night")) {
        builtin = definition;
      }
    }
    if (!builtin) {
      QFAIL("no Day and Night layer");
    }
    QCOMPARE(builtin->name, QStringLiteral("Day and Night"));
    QCOMPARE(ts::nightSideOpacity(*builtin), 0.6);
    const QModelIndex index = model->addLayer(*builtin);
    const QString nodeId =
        model->data(index, ts::LayerTreeModel::NodeIdRole).toString();
    // Its menu has Properties… (its own, not the line and fill dialog).
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    QMenu* menu = dock->contextMenu(model->indexOfId(nodeId));
    if (menu == nullptr) {
      QFAIL("no menu");
    }
    QVERIFY(menu->findChild<QAction*>(QStringLiteral("nightPropertiesAction")));
    QVERIFY(
        !menu->findChild<QAction*>(QStringLiteral("vectorPropertiesAction")));
    ts::GlobeView* globe = globeOf(window);
    if (globe != nullptr) {
      // Shown, the clock ticks for it (without a view nothing is drawn, so
      // nothing needs the ticks).
      QVERIFY(
          QTest::qWaitFor([&]() { return window.clock()->isTicking(); }, 5000));
      const std::vector<ts::VectorLayerDraw>& draws = globe->vectorDraws();
      QVERIFY(std::any_of(
          draws.begin(), draws.end(), [](const ts::VectorLayerDraw& draw) {
            return draw.kind == ts::VectorLayerDraw::Kind::Night &&
                   draw.nightOpacity == 0.6;
          }));
      // The Sun where the clock puts it, and where it moves it.
      for (const QDateTime& time :
           {QDateTime(QDate(2026, 6, 21), QTime(12, 0), QTimeZone::utc()),
            QDateTime(QDate(2026, 12, 21), QTime(0, 0), QTimeZone::utc())}) {
        window.clock()->setTime(time);
        const ts::Vec3 expected =
            ts::sunPosition(ts::JulianDate::fromDateTime(time)).directionEcef;
        QVERIFY(QTest::qWaitFor(
            [&]() {
              return ts::length(globe->sunDirection() - expected) < 1e-6;
            },
            5000));
      }
    }
    // A darker night, as the Properties dialog sets it.
    ts::LayerDefinition definition = model->layerDefinition(index);
    definition.style.insert(QStringLiteral("nightOpacity"), 0.85);
    model->setLayerDefinition(index, definition);
    if (globe != nullptr) {
      QVERIFY(QTest::qWaitFor(
          [&]() {
            const std::vector<ts::VectorLayerDraw>& draws =
                globe->vectorDraws();
            return std::any_of(
                draws.begin(), draws.end(),
                [](const ts::VectorLayerDraw& draw) {
                  return draw.kind == ts::VectorLayerDraw::Kind::Night &&
                         std::abs(draw.nightOpacity - 0.85) < 1e-9;
                });
          },
          5000));
    }
    // Hidden, the clock no longer ticks for it.
    model->setData(index, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY(
        QTest::qWaitFor([&]() { return !window.clock()->isTicking(); }, 5000));
    // The dialog: the opacity in per cent, Restore Defaults back to 60 %.
    ts::NightPropertiesDialog dialog(0.85, QStringLiteral("Day and Night"),
                                     nullptr);
    QSpinBox* opacity =
        dialog.findChild<QSpinBox*>(QStringLiteral("nightOpacity"));
    if (opacity == nullptr) {
      QFAIL("no opacity box");
    }
    QCOMPARE(opacity->value(), 85);
    opacity->setValue(30);
    QCOMPARE(dialog.opacity(), 0.3);
    QDialogButtonBox* buttons = dialog.findChild<QDialogButtonBox*>();
    if (buttons == nullptr) {
      QFAIL("no buttons");
    }
    buttons->button(QDialogButtonBox::RestoreDefaults)->click();
    QCOMPARE(dialog.opacity(), 0.6);
  }

  void tileLayerProperties()
  {
    // An imagery layer's menu has Properties…: its name and opacity can be
    // changed there, and where its tiles come from is shown.
    ts::MainWindow window;
    ts::LayerTreeModel* model = window.layerModel();
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    if (dock == nullptr) {
      QFAIL("no layer dock");
    }
    ts::XyzSource xyz;
    xyz.urlTemplate = QStringLiteral("https://tiles.invalid/{z}/{x}/{y}.png");
    xyz.title = QStringLiteral("Test tiles");
    xyz.attribution = QStringLiteral("Test credit");
    xyz.maximumZoom = 17;
    ts::LayerDefinition definition;
    definition.id = QStringLiteral("xyz:test-tiles");
    definition.origin = ts::LayerOrigin::Catalogue;
    definition.type = ts::LayerType::Imagery;
    definition.name = xyz.title;
    definition.source = xyz.toJson();
    const QString nodeId =
        model->data(model->addLayer(definition), ts::LayerTreeModel::NodeIdRole)
            .toString();
    const std::function<bool(
        const std::function<void(ts::TilePropertiesDialog&)>&)>
        properties =
            [&](const std::function<void(ts::TilePropertiesDialog&)>& edit) {
              QMenu* menu = dock->contextMenu(model->indexOfId(nodeId));
              QAction* action =
                  menu == nullptr ? nullptr
                                  : menu->findChild<QAction*>(
                                        QStringLiteral("tilePropertiesAction"));
              if (action == nullptr) {
                return false;
              }
              QTimer::singleShot(0, &window, [&edit]() {
                for (QWidget* widget : QApplication::topLevelWidgets()) {
                  if (ts::TilePropertiesDialog* dialog =
                          qobject_cast<ts::TilePropertiesDialog*>(widget)) {
                    edit(*dialog);
                  }
                }
              });
              action->trigger();
              return true;
            };
    // What it shows; Cancel changes nothing.
    QVERIFY(properties([](ts::TilePropertiesDialog& dialog) {
      QCOMPARE(dialog.nameBox()->text(), QStringLiteral("Test tiles"));
      QCOMPARE(dialog.opacityBox()->value(), 100);
      QCOMPARE(dialog.sourceValue(QStringLiteral("type")),
               QStringLiteral("XYZ tile service"));
      QCOMPARE(dialog.sourceValue(QStringLiteral("address")),
               QStringLiteral("https://tiles.invalid/{z}/{x}/{y}.png"));
      QCOMPARE(dialog.sourceValue(QStringLiteral("zoom")),
               QStringLiteral("0 to 17"));
      QCOMPARE(dialog.sourceValue(QStringLiteral("credit")),
               QStringLiteral("Test credit"));
      QVERIFY(dialog.sourceValue(QStringLiteral("file")).isEmpty());
      dialog.nameBox()->setText(QStringLiteral("Changed"));
      dialog.reject();
    }));
    QModelIndex index = model->indexOfId(nodeId);
    QCOMPARE(model->data(index).toString(), QStringLiteral("Test tiles"));
    // OK keeps the new name and opacity; an empty name keeps the old one.
    QVERIFY(properties([](ts::TilePropertiesDialog& dialog) {
      dialog.nameBox()->setText(QStringLiteral("  My tiles "));
      dialog.opacityBox()->setValue(40);
      const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
      if (!shots.isEmpty()) {
        dialog.grab().save(
            QDir(shots).filePath(QStringLiteral("tile-properties.png")));
      }
      dialog.accept();
    }));
    index = model->indexOfId(nodeId);
    QCOMPARE(model->data(index).toString(), QStringLiteral("My tiles"));
    QCOMPARE(model->data(index, ts::LayerTreeModel::OpacityRole).toDouble(),
             0.4);
    QVERIFY(properties([](ts::TilePropertiesDialog& dialog) {
      dialog.nameBox()->clear();
      dialog.accept();
    }));
    QCOMPARE(model->data(model->indexOfId(nodeId)).toString(),
             QStringLiteral("My tiles"));
    // Built-in imagery and terrain have it too; vector layers and
    // collections do not.
    for (int32_t row = 0; row < topCount(model); ++row) {
      const QModelIndex other = topRow(model, row);
      QMenu* menu = dock->contextMenu(other);
      const bool offered =
          menu != nullptr &&
          menu->findChild<QAction*>(QStringLiteral("tilePropertiesAction")) !=
              nullptr;
      const ts::LayerType type = model->layerDefinition(other).type;
      const bool tiles =
          !model->data(other, ts::LayerTreeModel::IsCollectionRole).toBool() &&
          (type == ts::LayerType::Imagery || type == ts::LayerType::Elevation);
      QCOMPARE(offered, tiles);
    }
    // A pack layer and a file say where they come from.
    ts::LayerDefinition pack = definition;
    pack.source =
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("basepack")},
                    {QStringLiteral("dataset"), QStringLiteral("bluemarble")}};
    ts::TilePropertiesDialog packDialog(
        ts::TileProperties{QStringLiteral("P"), 1.0, pack, QString(),
                           QStringLiteral("Broken")},
        nullptr);
    QCOMPARE(packDialog.sourceValue(QStringLiteral("type")),
             QStringLiteral("Data pack"));
    QCOMPARE(packDialog.sourceValue(QStringLiteral("dataset")),
             QStringLiteral("bluemarble"));
    QCOMPARE(packDialog.sourceValue(QStringLiteral("status")),
             QStringLiteral("Broken"));
    QVERIFY(packDialog.sourceValue(QStringLiteral("credit")).isEmpty());
    QVERIFY(packDialog.opacityBox()->isVisibleTo(&packDialog));
  }

  void terrainLayerProperties()
  {
    // A terrain layer's Properties…: its name, and where its heights come
    // from; no opacity (terrain is not faded).
    ts::MainWindow window;
    ts::LayerTreeModel* model = window.layerModel();
    ts::LayerTreeDock* dock = window.findChild<ts::LayerTreeDock*>();
    if (dock == nullptr) {
      QFAIL("no layer dock");
    }
    ts::WebTerrainSource web;
    web.urlTemplate = QStringLiteral("https://heights.invalid/{z}/{x}/{y}.png");
    web.encoding = ts::TerrainEncoding::TerrainRgb;
    web.maximumZoom = 14;
    web.verticalDatum = QStringLiteral("ellipsoid");
    ts::LayerDefinition definition;
    definition.id = QStringLiteral("web:test-heights");
    definition.type = ts::LayerType::Elevation;
    definition.name = QStringLiteral("Test heights");
    definition.source = web.toJson();
    const QString nodeId =
        model->data(model->addLayer(definition), ts::LayerTreeModel::NodeIdRole)
            .toString();
    QMenu* menu = dock->contextMenu(model->indexOfId(nodeId));
    QAction* action =
        menu == nullptr
            ? nullptr
            : menu->findChild<QAction*>(QStringLiteral("tilePropertiesAction"));
    if (action == nullptr) {
      QFAIL("no Properties…");
    }
    QTimer::singleShot(0, &window, []() {
      for (QWidget* widget : QApplication::topLevelWidgets()) {
        if (ts::TilePropertiesDialog* dialog =
                qobject_cast<ts::TilePropertiesDialog*>(widget)) {
          QVERIFY(!dialog->opacityBox()->isVisibleTo(dialog));
          QCOMPARE(dialog->sourceValue(QStringLiteral("type")),
                   QStringLiteral("Web terrain tiles"));
          QCOMPARE(dialog->sourceValue(QStringLiteral("address")),
                   QStringLiteral("https://heights.invalid/{z}/{x}/{y}.png"));
          QCOMPARE(dialog->sourceValue(QStringLiteral("encoding")),
                   QStringLiteral("Terrain-RGB"));
          QCOMPARE(dialog->sourceValue(QStringLiteral("zoom")),
                   QStringLiteral("0 to 14"));
          QCOMPARE(dialog->sourceValue(QStringLiteral("datum")),
                   QStringLiteral("WGS 84 ellipsoid"));
          QVERIFY(dialog->sourceValue(QStringLiteral("format")).isEmpty());
          dialog->nameBox()->setText(QStringLiteral("My heights"));
          const QString shots = qEnvironmentVariable("TS_UI_SCREENSHOTS");
          if (!shots.isEmpty()) {
            dialog->grab().save(
                QDir(shots).filePath(QStringLiteral("terrain-properties.png")));
          }
          dialog->accept();
        }
      }
    });
    action->trigger();
    const QModelIndex index = model->indexOfId(nodeId);
    QCOMPARE(model->data(index).toString(), QStringLiteral("My heights"));
    QCOMPARE(model->data(index, ts::LayerTreeModel::OpacityRole).toDouble(),
             1.0);
    // An elevation file and the built-in terrain.
    ts::LayerDefinition file = definition;
    file.source =
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("file")},
                    {QStringLiteral("path"), QStringLiteral("/data/dem.tif")},
                    {QStringLiteral("verticalDatum"), QStringLiteral("egm96")}};
    ts::TilePropertiesDialog fileDialog(ts::TileProperties{QStringLiteral("F"),
                                                           1.0, file, QString(),
                                                           QString()},
                                        nullptr);
    QCOMPARE(fileDialog.sourceValue(QStringLiteral("type")),
             QStringLiteral("Elevation file"));
    QCOMPARE(fileDialog.sourceValue(QStringLiteral("file")),
             QDir::toNativeSeparators(QStringLiteral("/data/dem.tif")));
    QCOMPARE(fileDialog.sourceValue(QStringLiteral("datum")),
             QStringLiteral("Sea level, EGM96"));
    for (const ts::LayerDefinition& builtin : ts::builtinLayerDefinitions()) {
      if (builtin.type != ts::LayerType::Elevation) {
        continue;
      }
      ts::TilePropertiesDialog builtinDialog(
          ts::TileProperties{builtin.name, 1.0, builtin, QString(), QString()},
          nullptr);
      QCOMPARE(builtinDialog.sourceValue(QStringLiteral("type")),
               QStringLiteral("Data pack"));
      QCOMPARE(builtinDialog.sourceValue(QStringLiteral("dataset")),
               QStringLiteral("elevation"));
    }
  }

  void trackLabelTextSize()
  {
    // Satellite, ship and aircraft layers each have a text size for their
    // labels, beside the marker size: the Properties dialogs show and set
    // it, and the labels drawn follow it.
    {
      ts::SatelliteStyle style;
      style.labelScale = 1.5;
      ts::SatellitePropertiesDialog dialog(style, QStringLiteral("S"), nullptr);
      QSpinBox* size = dialog.findChild<QSpinBox*>(QStringLiteral("labelSize"));
      if (size == nullptr) {
        QFAIL("no satellite text size");
      }
      QCOMPARE(size->value(), 150);
      size->setValue(200);
      QCOMPARE(dialog.style().labelScale, 2.0);
    }
    {
      ts::VesselStyle style;
      style.labelScale = 0.5;
      ts::VesselPropertiesDialog dialog(style, QStringLiteral("V"), nullptr,
                                        nullptr);
      QSpinBox* size = dialog.findChild<QSpinBox*>(QStringLiteral("labelSize"));
      if (size == nullptr) {
        QFAIL("no ship text size");
      }
      QCOMPARE(size->value(), 50);
      size->setValue(120);
      QCOMPARE(dialog.style().labelScale, 1.2);
    }
    {
      ts::AircraftStyle style;
      ts::AircraftPropertiesDialog dialog(style, QStringLiteral("A"), nullptr,
                                          nullptr);
      QSpinBox* size = dialog.findChild<QSpinBox*>(QStringLiteral("labelSize"));
      if (size == nullptr) {
        QFAIL("no aircraft text size");
      }
      QCOMPARE(size->value(), 100);
      size->setValue(300);
      QCOMPARE(dialog.style().labelScale, 3.0);
    }
    // The labels drawn: aircraft at 0.85 of the normal text by default,
    // twice that at 200 %.
    ts::MainWindow window;
    QString error;
    QVERIFY2(
        window.openFile(QStringLiteral(TS_TEST_DATA_DIR
                                       "/../adsb/data/flights-aircraft.jsonl"),
                        &error),
        qPrintable(error));
    ts::AircraftLayers* aircraft = window.aircraft();
    QVERIFY(QTest::qWaitFor([&]() { return aircraft->labels().size() == 3; },
                            10000));
    QCOMPARE(aircraft->labels().front().labelScale, 0.85);
    const QModelIndex index = topRow(window.layerModel(), 0);
    ts::LayerDefinition definition =
        window.layerModel()->layerDefinition(index);
    ts::AircraftStyle style = ts::AircraftStyle::fromJson(definition.style);
    style.labelScale = 2.0;
    definition.style = style.toJson();
    window.layerModel()->setLayerDefinition(index, definition);
    QVERIFY(QTest::qWaitFor(
        [&]() {
          return aircraft->labels().size() == 3 &&
                 std::all_of(aircraft->labels().begin(),
                             aircraft->labels().end(),
                             [](const ts::BillboardDraw& label) {
                               return std::abs(label.labelScale - 1.7) < 1e-9;
                             });
        },
        5000));
  }

  void labelImageWhole()
  {
    // A label's text is copied whole, antialiased by the raster engine:
    // the OpenGL engine drew it as a path, losing pixels from thin strokes.
    QFont font = QApplication::font();
    font.setPointSizeF(16.0); // large enough for wholly covered pixels
    const QString text = QStringLiteral("Il1 10,825 ft");
    const QColor colour(255, 230, 120);
    const ts::LabelImage label = ts::renderLabelImage(text, font, colour, 1.0);
    QVERIFY(!label.image.isNull());
    QCOMPARE(label.image.devicePixelRatio(), 1.0);
    // The same text drawn plainly by the raster engine, at the same place.
    QImage plain(label.image.size(), QImage::Format_Alpha8);
    plain.fill(0);
    {
      QPainter painter(&plain);
      painter.setFont(font);
      painter.setPen(Qt::black);
      painter.drawText(label.origin, text);
    }
    int32_t solid = 0;
    int32_t haloed = 0;
    for (int32_t y = 0; y < plain.height(); ++y) {
      for (int32_t x = 0; x < plain.width(); ++x) {
        const int32_t coverage = plain.constScanLine(y)[x];
        const QColor got = QColor::fromRgba(label.image.pixel(x, y));
        if (coverage == 255) {
          // Every pixel the text covers is the label's colour.
          ++solid;
          QVERIFY2(got.alpha() == 255 && std::abs(got.red() - 255) <= 2 &&
                       std::abs(got.green() - 230) <= 2 &&
                       std::abs(got.blue() - 120) <= 2,
                   qPrintable(QStringLiteral("(%1, %2)").arg(x).arg(y)));
        } else if (coverage == 0 && got.alpha() > 0) {
          // Around it, the dark halo.
          ++haloed;
          QVERIFY(got.red() < 40 && got.green() < 40 && got.blue() < 40);
        }
      }
    }
    QVERIFY(solid > 20);
    QVERIFY(haloed > solid);
    // Next to each covered pixel, the halo is solid.
    for (int32_t y = 1; y + 1 < plain.height(); ++y) {
      for (int32_t x = 1; x + 1 < plain.width(); ++x) {
        if (plain.constScanLine(y)[x] == 255) {
          QVERIFY(qAlpha(label.image.pixel(x - 1, y)) >= 160);
          QVERIFY(qAlpha(label.image.pixel(x + 1, y)) >= 160);
        }
      }
    }
    // Clear of the edges: nothing drawn in the outer pixels.
    for (int32_t y = 0; y < label.image.height(); ++y) {
      QCOMPARE(qAlpha(label.image.pixel(0, y)), 0);
      QCOMPARE(qAlpha(label.image.pixel(label.image.width() - 1, y)), 0);
    }
    // A transparent colour: no text and no halo.
    const ts::LabelImage clear =
        ts::renderLabelImage(text, font, QColor(255, 255, 255, 0), 1.0);
    for (int32_t y = 0; y < clear.image.height(); ++y) {
      for (int32_t x = 0; x < clear.image.width(); ++x) {
        QCOMPARE(qAlpha(clear.image.pixel(x, y)), 0);
      }
    }
    // For a high-density screen: twice the pixels, the same logical size,
    // the origin on whole device pixels.
    const ts::LabelImage sharp = ts::renderLabelImage(text, font, colour, 2.0);
    QCOMPARE(sharp.image.devicePixelRatio(), 2.0);
    QVERIFY(std::abs(sharp.image.width() - 2 * label.image.width()) <= 4);
    QCOMPARE(sharp.origin.x() * 2.0, std::round(sharp.origin.x() * 2.0));
    QCOMPARE(sharp.origin.y() * 2.0, std::round(sharp.origin.y() * 2.0));
  }

  void labelImageCache()
  {
    ts::LabelImageCache cache;
    const QFont font = QApplication::font();
    const QColor white(255, 255, 255);
    const qint64 first =
        cache.image(QStringLiteral("BAW1"), font, white, 1.0).image.cacheKey();
    // The same label again: the image kept.
    QCOMPARE(
        cache.image(QStringLiteral("BAW1"), font, white, 1.0).image.cacheKey(),
        first);
    QCOMPARE(cache.size(), 1);
    // Any change makes another: text, colour, size or pixel ratio.
    cache.image(QStringLiteral("BAW2"), font, white, 1.0);
    cache.image(QStringLiteral("BAW1"), font, QColor(255, 0, 0), 1.0);
    QFont larger = font;
    larger.setPointSizeF(font.pointSizeF() * 2.0);
    cache.image(QStringLiteral("BAW1"), larger, white, 1.0);
    cache.image(QStringLiteral("BAW1"), font, white, 2.0);
    QCOMPARE(cache.size(), 5);
    // One label still drawn each frame; the rest dropped after a while.
    for (uint64_t frame = 0; frame < ts::LabelImageCache::keepFrames + 64;
         ++frame) {
      cache.endFrame();
      cache.image(QStringLiteral("BAW1"), font, white, 1.0);
    }
    QCOMPARE(cache.size(), 1);
    QCOMPARE(
        cache.image(QStringLiteral("BAW1"), font, white, 1.0).image.cacheKey(),
        first);
    // Past the most kept, the unused go at the next frame.
    for (int32_t i = 0; i <= ts::LabelImageCache::mostImages; ++i) {
      cache.image(QString::number(i), font, white, 1.0);
    }
    cache.endFrame();
    cache.endFrame();
    QCOMPARE(cache.size(), 0);
  }
};

QTEST_MAIN(TestMainWindow)
#include "tst_mainwindow.moc"
