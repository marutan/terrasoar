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
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>

#include <QAbstractItemModelTester>
#include <QColor>
#include <QDir>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMimeData>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include "concurrency.h"
#include "fixturepack.h"
#include "ts/elevation/compositeelevationprovider.h"
#include "ts/globe/layerstackdraws.h"
#include "ts/layers/layerdefinition.h"
#include "ts/layers/layertreemodel.h"
#include "ts/layers/projectfile.h"
#include "ts/packs/packmanifest.h"
#include "ts/providers/providerregistry.h"
#include "ts/providers/tileprovider.h"
#include "ts/vector/vectorstyle.h"

namespace
{

// A test helper; every call names both strings literally.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
ts::LayerDefinition imagery(const QString& id, const QString& color)
{
  ts::LayerDefinition definition;
  definition.id = id;
  definition.origin = ts::LayerOrigin::User;
  definition.type = ts::LayerType::Imagery;
  definition.name = id;
  QJsonObject source;
  source.insert(QStringLiteral("kind"), QStringLiteral("solid"));
  source.insert(QStringLiteral("color"), color);
  definition.source = source;
  return definition;
}

ts::LayerDefinition vector(const QString& id)
{
  ts::LayerDefinition definition = imagery(id, QStringLiteral("#ff000000"));
  definition.type = ts::LayerType::Vector;
  QJsonObject source;
  source.insert(QStringLiteral("kind"), QStringLiteral("test-vectors"));
  definition.source = source;
  return definition;
}

QString nameAt(const ts::LayerTreeModel& model, int32_t row,
               const QModelIndex& parent = QModelIndex())
{
  return model.data(model.index(row, 0, parent)).toString();
}

QStringList imageryNames(const ts::LayerStack& stack)
{
  QStringList names;
  for (const ts::ImageryStackEntry& entry : stack.imagery) {
    names << entry.definition.name;
  }
  return names;
}

QString dataPath(const char* name)
{
  return QDir(QStringLiteral(TS_TEST_DATA_DIR)).filePath(QLatin1String(name));
}

} // namespace

/** Unit tests for ts/layers: the layer tree, stack, definitions, projects. */
class TestLayers : public QObject
{
  Q_OBJECT

private slots:
  void modelIsConsistent()
  {
    // QAbstractItemModelTester checks every signal and index while the
    // tree is built, edited, moved and reset.
    ts::LayerTreeModel model;
    QAbstractItemModelTester tester(
        &model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const QModelIndex base = model.addCollection(QStringLiteral("Base"));
    model.addLayer(imagery(QStringLiteral("a"), QStringLiteral("#ff0000")),
                   base);
    model.addLayer(imagery(QStringLiteral("b"), QStringLiteral("#00ff00")),
                   base, 1);
    const QModelIndex overlays =
        model.addCollection(QStringLiteral("Overlays"));
    model.addLayer(imagery(QStringLiteral("c"), QStringLiteral("#0000ff")),
                   overlays);
    model.setData(overlays, 0.5, ts::LayerTreeModel::OpacityRole);
    model.setData(overlays, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY(model.moveNode(model.index(0, 0, base), overlays, 1));
    QVERIFY(model.removeNode(model.index(0, 0)));
    const QJsonArray json = model.toJson();
    QString error;
    QVERIFY(model.fromJson(json, &error));
    model.clear();
    QCOMPARE(model.rowCount(), 0);
  }

  void insertOrderAndRoles()
  {
    ts::LayerTreeModel model;
    model.addLayer(
        imagery(QStringLiteral("bottom"), QStringLiteral("#ff0000")));
    model.addLayer(imagery(QStringLiteral("top"), QStringLiteral("#00ff00")));
    // Row 0 is the top of the drawing order.
    QCOMPARE(nameAt(model, 0), QStringLiteral("top"));
    QCOMPARE(nameAt(model, 1), QStringLiteral("bottom"));
    const QModelIndex top = model.index(0, 0);
    QCOMPARE(model.data(top, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Checked));
    QCOMPARE(model.data(top, ts::LayerTreeModel::LayerTypeRole).toInt(),
             static_cast<int32_t>(ts::LayerType::Imagery));
    QVERIFY(!model.data(top, ts::LayerTreeModel::IsCollectionRole).toBool());
    QVERIFY(model.setData(top, QStringLiteral("renamed")));
    QCOMPARE(nameAt(model, 0), QStringLiteral("renamed"));
    QVERIFY(model.setData(top, 1.7, ts::LayerTreeModel::OpacityRole));
    QCOMPARE(model.data(top, ts::LayerTreeModel::OpacityRole).toDouble(), 1.0);
    // Only collections can composite.
    QVERIFY(
        !model.setData(top, true, ts::LayerTreeModel::CompositeAsGroupRole));
    QVERIFY(model.flags(QModelIndex()).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(!model.flags(top).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(model.flags(top).testFlag(Qt::ItemIsUserCheckable));
  }

  void effectiveOpacityAndVisibility()
  {
    // Effective opacity is the product of the ancestors'; visibility needs
    // every ancestor visible.
    ts::LayerTreeModel model;
    const QModelIndex outer = model.addCollection(QStringLiteral("outer"));
    const QModelIndex inner =
        model.addCollection(QStringLiteral("inner"), outer);
    const QModelIndex layer = model.addLayer(
        imagery(QStringLiteral("x"), QStringLiteral("#ff0000")), inner);
    model.setData(outer, 0.5, ts::LayerTreeModel::OpacityRole);
    model.setData(inner, 0.8, ts::LayerTreeModel::OpacityRole);
    model.setData(layer, 0.5, ts::LayerTreeModel::OpacityRole);
    QCOMPARE(
        model.data(layer, ts::LayerTreeModel::EffectiveOpacityRole).toDouble(),
        0.2);
    QVERIFY(
        model.data(layer, ts::LayerTreeModel::EffectivelyVisibleRole).toBool());
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    model.setData(outer, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY(!model.data(layer, ts::LayerTreeModel::EffectivelyVisibleRole)
                 .toBool());
    // The descendants are reported changed too (their effective values).
    QVERIFY(changed.count() >= 3);
    QVERIFY(model.layerStack().imagery.empty());
  }

  void moveBetweenCollections()
  {
    ts::LayerTreeModel model;
    const QModelIndex a = model.addCollection(QStringLiteral("A"));
    const QModelIndex b = model.addCollection(QStringLiteral("B"), {}, 1);
    model.addLayer(imagery(QStringLiteral("one"), QStringLiteral("#ff0000")),
                   a);
    model.addLayer(imagery(QStringLiteral("two"), QStringLiteral("#00ff00")), a,
                   1);
    // Move "one" into B, then back to the bottom of A.
    QVERIFY(model.moveNode(model.index(0, 0, a), b, 0));
    QCOMPARE(model.rowCount(a), 1);
    QCOMPARE(nameAt(model, 0, b), QStringLiteral("one"));
    QVERIFY(model.moveNode(model.index(0, 0, b), a, 5));
    QCOMPARE(nameAt(model, 1, a), QStringLiteral("one"));
    // Within one collection, down and up.
    QVERIFY(model.moveNode(model.index(0, 0, a), a, 1));
    QCOMPARE(nameAt(model, 0, a), QStringLiteral("one"));
    // A collection can't go into itself or below itself.
    QVERIFY(!model.moveNode(a, a, 0));
    const QModelIndex nested = model.addCollection(QStringLiteral("C"), a);
    QVERIFY(!model.moveNode(a, nested, 0));
    // Nor can anything go into a layer.
    QVERIFY(!model.moveNode(nested, model.index(1, 0, a), 0));
  }

  void dragAndDrop()
  {
    ts::LayerTreeModel model;
    QAbstractItemModelTester tester(
        &model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const QModelIndex group = model.addCollection(QStringLiteral("group"));
    model.addLayer(imagery(QStringLiteral("x"), QStringLiteral("#ff0000")), {},
                   1);
    model.addLayer(imagery(QStringLiteral("y"), QStringLiteral("#00ff00")), {},
                   2);
    // Drag "y" (row 2) onto the collection: it goes to the collection's top.
    std::unique_ptr<QMimeData> data(model.mimeData({model.index(2, 0)}));
    QVERIFY(data->hasFormat(QLatin1String(ts::LayerTreeModel::mimeType)));
    // Returns false so the view doesn't delete the source rows itself.
    QVERIFY(!model.dropMimeData(data.get(), Qt::MoveAction, -1, 0, group));
    QCOMPARE(model.rowCount(), 2);
    QCOMPARE(nameAt(model, 0, model.index(0, 0)), QStringLiteral("y"));
    // Drag "x" (row 1) to the top of the root, between rows.
    data.reset(model.mimeData({model.index(1, 0)}));
    model.dropMimeData(data.get(), Qt::MoveAction, 0, 0, QModelIndex());
    QCOMPARE(nameAt(model, 0), QStringLiteral("x"));
    // A copy drop is refused.
    QVERIFY(!model.dropMimeData(data.get(), Qt::CopyAction, 0, 0, {}));
    QCOMPARE(model.supportedDropActions(), Qt::MoveAction | Qt::CopyAction);
  }

  void projectRoot()
  {
    ts::LayerTreeModel model;
    QAbstractItemModelTester tester(
        &model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model.addLayer(imagery(QStringLiteral("a"), QStringLiteral("#ff0000")));
    model.setProjectRoot(QStringLiteral("Survey"));
    // One top entry, holding what was there.
    QCOMPARE(model.rowCount(), 1);
    const QModelIndex root = model.projectRoot();
    QCOMPARE(root, model.index(0, 0));
    QCOMPARE(model.data(root).toString(), QStringLiteral("Survey"));
    QVERIFY(model.data(root, ts::LayerTreeModel::IsProjectRootRole).toBool());
    QCOMPARE(nameAt(model, 0, root), QStringLiteral("a"));
    // What is added or moved to the top goes into it.
    model.addLayer(imagery(QStringLiteral("b"), QStringLiteral("#00ff00")));
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(nameAt(model, 0, root), QStringLiteral("b"));
    const QModelIndex folder =
        model.addCollection(QStringLiteral("folder"), QModelIndex(), 2);
    QVERIFY(model.moveNode(model.index(0, 0, root), folder, 0));
    QVERIFY(model.moveNode(model.index(0, 0, folder), QModelIndex(), 0));
    QCOMPARE(model.rowCount(), 1);
    // It can't be removed, moved, dragged, or have anything beside it.
    QVERIFY(!model.removeNode(root));
    QVERIFY(!model.moveNode(root, folder, 0));
    QVERIFY(!model.flags(root).testFlag(Qt::ItemIsDragEnabled));
    QVERIFY(model.flags(root).testFlag(Qt::ItemIsDropEnabled));
    QVERIFY(!model.flags(QModelIndex()).testFlag(Qt::ItemIsDropEnabled));
    std::unique_ptr<QMimeData> data(model.mimeData({model.index(0, 0, root)}));
    QVERIFY(!model.canDropMimeData(data.get(), Qt::MoveAction, 1, 0, {}));
    QVERIFY(model.canDropMimeData(data.get(), Qt::MoveAction, 0, 0, root));
    // Renamed: never to nothing.
    QVERIFY(model.setData(root, QStringLiteral("Survey 2")));
    QVERIFY(!model.setData(root, QStringLiteral("  ")));
    QCOMPARE(model.data(root).toString(), QStringLiteral("Survey 2"));
    // The JSON is of what is in it; read back, it stays.
    const QJsonArray json = model.toJson();
    QCOMPARE(json.size(), 3);
    QString error;
    QVERIFY2(model.fromJson(json, &error), qPrintable(error));
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.rowCount(model.projectRoot()), 3);
    QCOMPARE(model.toJson(), json);
    // Its own state, for Project::root: nothing for the defaults.
    QVERIFY(model.projectRootState().isEmpty());
    QJsonObject state;
    state.insert(QStringLiteral("visible"), false);
    state.insert(QStringLiteral("opacity"), 0.5);
    state.insert(QStringLiteral("compositeAsGroup"), true);
    model.setProjectRootState(state);
    QCOMPARE(model.projectRootState(), state);
    QCOMPARE(model.data(model.projectRoot(), Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Unchecked));
    QVERIFY(model.layerStack().imagery.empty());
    // Cleared: the entry stays.
    model.clear();
    QCOMPARE(model.rowCount(), 1);
    QCOMPARE(model.rowCount(model.projectRoot()), 0);
  }

  void kmlRules()
  {
    ts::LayerTreeModel model;
    QAbstractItemModelTester tester(
        &model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    model.setProjectRoot(QStringLiteral("Project"));
    const QModelIndex root = model.projectRoot();
    const QPersistentModelIndex folder =
        model.addCollection(QStringLiteral("folder"));
    const QPersistentModelIndex layer = model.addLayer(
        imagery(QStringLiteral("a"), QStringLiteral("#ff0000")), root, 1);
    // Two documents: a's with a folder, b's.
    const QPersistentModelIndex a =
        model.addCollection(QStringLiteral("a.kml"), root, 2);
    const QPersistentModelIndex aFolder =
        model.addCollection(QStringLiteral("places"), a);
    model.setKmlDocument(a);
    const QPersistentModelIndex b =
        model.addCollection(QStringLiteral("b.kml"), root, 3);
    model.setKmlDocument(b);
    QCOMPARE(model.kmlKind(a), ts::LayerTreeModel::KmlKind::Document);
    QCOMPARE(model.kmlKind(aFolder), ts::LayerTreeModel::KmlKind::Feature);
    QCOMPARE(model.kmlKind(folder), ts::LayerTreeModel::KmlKind::None);
    // Added inside KML later: KML too.
    const QPersistentModelIndex place = model.addLayer(
        vector(QStringLiteral("place")), QModelIndex(aFolder), 0);
    QCOMPARE(model.kmlKind(place), ts::LayerTreeModel::KmlKind::Feature);
    QCOMPARE(model.kmlDocument(place), QModelIndex(a));
    QCOMPARE(model.data(place, ts::LayerTreeModel::KmlKindRole).toInt(),
             static_cast<int32_t>(ts::LayerTreeModel::KmlKind::Feature));
    QVERIFY(!model.kmlDocument(layer).isValid());
    const std::function<bool(const QPersistentModelIndex&,
                             const QPersistentModelIndex&)>
        canDrop = [&model](const QPersistentModelIndex& what,
                           const QPersistentModelIndex& into) {
          const std::unique_ptr<QMimeData> data(
              model.mimeData({QModelIndex(what)}));
          return model.canDropMimeData(data.get(), Qt::MoveAction, 0, 0, into);
        };
    // Not KML: never into KML.
    QVERIFY(!canDrop(layer, a));
    QVERIFY(!canDrop(layer, aFolder));
    QVERIFY(canDrop(layer, folder));
    // A document: anywhere not KML.
    QVERIFY(canDrop(b, folder));
    QVERIFY(!canDrop(b, a));
    // Inside a document: within it, or into another one as a transfer
    // the window makes (moved or copied); never out of KML.
    QVERIFY(canDrop(place, a));
    QVERIFY(canDrop(place, b));
    QVERIFY(!canDrop(place, folder));
    {
      QSignalSpy transfers(&model, &ts::LayerTreeModel::kmlTransferRequested);
      const std::unique_ptr<QMimeData> placeData(
          model.mimeData({QModelIndex(place)}));
      QVERIFY(model.canDropMimeData(placeData.get(), Qt::CopyAction, 0, 0, b));
      QVERIFY(!model.dropMimeData(placeData.get(), Qt::CopyAction, 0, 0, b));
      QCOMPARE(transfers.size(), 1);
      QCOMPARE(transfers.at(0).at(3).toBool(), true);
      // Nothing moved in the tree: the window changes the documents.
      QCOMPARE(model.kmlDocument(place), QModelIndex(a));
      // Copies of anything else are refused.
      const std::unique_ptr<QMimeData> layerData(
          model.mimeData({QModelIndex(layer)}));
      QVERIFY(!model.canDropMimeData(layerData.get(), Qt::CopyAction, 0, 0,
                                     folder));
    }
    // A drop refused moves nothing.
    const std::unique_ptr<QMimeData> data(model.mimeData({QModelIndex(layer)}));
    model.dropMimeData(data.get(), Qt::MoveAction, 0, 0, a);
    QCOMPARE(QModelIndex(layer).parent(), root);
    // Saved and read back.
    const QJsonArray json = model.toJson();
    QString error;
    QVERIFY2(model.fromJson(json, &error), qPrintable(error));
    QCOMPARE(model.toJson(), json);
    const QModelIndex readA = model.index(2, 0, model.projectRoot());
    QCOMPARE(model.kmlKind(readA), ts::LayerTreeModel::KmlKind::Document);
    QCOMPARE(model.kmlKind(model.index(0, 0, readA)),
             ts::LayerTreeModel::KmlKind::Feature);
  }

  void insertionPoints()
  {
    ts::LayerTreeModel model;
    model.setProjectRoot(QStringLiteral("Project"));
    const QModelIndex root = model.projectRoot();
    const QPersistentModelIndex folder =
        model.addCollection(QStringLiteral("folder"));
    const QPersistentModelIndex document =
        model.addCollection(QStringLiteral("doc.kml"), folder);
    const QPersistentModelIndex inside =
        model.addCollection(QStringLiteral("inside"), document);
    model.setKmlDocument(document);
    const QPersistentModelIndex layer = model.addLayer(
        imagery(QStringLiteral("a"), QStringLiteral("#ff0000")), folder, 1);
    QModelIndex parent;
    int32_t row = -1;
    // Nothing selected: the top of the project.
    model.insertionPoint(QModelIndex(), &parent, &row);
    QCOMPARE(parent, root);
    QCOMPARE(row, 0);
    // A folder: its top. A layer: above it.
    model.insertionPoint(folder, &parent, &row);
    QCOMPARE(parent, QModelIndex(folder));
    QCOMPARE(row, 0);
    model.insertionPoint(layer, &parent, &row);
    QCOMPARE(parent, QModelIndex(folder));
    QCOMPARE(row, 1);
    // KML, the document or inside it: above the document.
    model.insertionPoint(inside, &parent, &row);
    QCOMPARE(parent, QModelIndex(folder));
    QCOMPARE(row, 0);
    model.insertionPoint(document, &parent, &row);
    QCOMPARE(parent, QModelIndex(folder));
    QCOMPARE(row, 0);
  }

  void folderDirs()
  {
    ts::LayerTreeModel model;
    const QModelIndex folder = model.addCollection(QStringLiteral("Survey"));
    QVERIFY(
        model.data(folder, ts::LayerTreeModel::DirRole).toString().isEmpty());
    QVERIFY(model.setData(folder, QStringLiteral("data/Survey"),
                          ts::LayerTreeModel::DirRole));
    QSignalSpy renamed(&model, &ts::LayerTreeModel::renamed);
    QVERIFY(model.setData(folder, QStringLiteral("Survey 2023")));
    QCOMPARE(renamed.size(), 1);
    QCOMPARE(renamed.at(0).at(1).toString(), QStringLiteral("Survey"));
    // The same name again isn't a rename.
    QVERIFY(model.setData(folder, QStringLiteral("Survey 2023")));
    QCOMPARE(renamed.size(), 1);
    const QJsonArray json = model.toJson();
    QCOMPARE(json.at(0).toObject().value(QStringLiteral("dir")).toString(),
             QStringLiteral("data/Survey"));
    ts::LayerTreeModel read;
    QString error;
    QVERIFY2(read.fromJson(json, &error), qPrintable(error));
    QCOMPARE(
        read.data(read.index(0, 0), ts::LayerTreeModel::DirRole).toString(),
        QStringLiteral("data/Survey"));
  }

  void stackOrderAndGroups()
  {
    ts::LayerTreeModel model;
    // Tree (top first): vec, overlay group {top, middle}, bottom.
    model.addLayer(
        imagery(QStringLiteral("bottom"), QStringLiteral("#ff0000")));
    const QModelIndex group = model.addCollection(QStringLiteral("overlay"));
    model.addLayer(imagery(QStringLiteral("middle"), QStringLiteral("#00ff00")),
                   group);
    model.addLayer(imagery(QStringLiteral("top"), QStringLiteral("#0000ff")),
                   group);
    model.addLayer(vector(QStringLiteral("vec")));
    model.setData(group, 0.5, ts::LayerTreeModel::OpacityRole);
    model.setData(model.index(0, 0, group), 0.8,
                  ts::LayerTreeModel::OpacityRole);

    // Multiply (default): bottom to top, alphas multiplied, no groups.
    ts::LayerStack stack = model.layerStack();
    QCOMPARE(imageryNames(stack),
             (QStringList{QStringLiteral("bottom"), QStringLiteral("middle"),
                          QStringLiteral("top")}));
    QVERIFY(stack.groups.empty());
    QCOMPARE(stack.imagery[2].alpha, 0.4);
    QCOMPARE(stack.imagery[1].alpha, 0.5);

    // Composite: members at their own alpha, the group fades.
    model.setData(group, true, ts::LayerTreeModel::CompositeAsGroupRole);
    stack = model.layerStack();
    QCOMPARE(static_cast<int32_t>(stack.groups.size()), 1);
    QCOMPARE(stack.groups[0].alpha, 0.5);
    QCOMPARE(stack.imagery[0].group, -1);
    QCOMPARE(stack.imagery[1].group, 0);
    QCOMPARE(stack.imagery[2].group, 0);
    QCOMPARE(stack.imagery[2].alpha, 0.8);
    QCOMPARE(stack.imagery[1].alpha, 1.0);

    // Vectors come after all imagery whatever the tree order: move the
    // vector layer to the very bottom of the tree.
    QVERIFY(model.moveNode(model.index(0, 0), QModelIndex(), 2));
    QCOMPARE(nameAt(model, 2), QStringLiteral("vec"));
    stack = model.layerStack();
    QCOMPARE(static_cast<int32_t>(stack.vectors.size()), 1);
    QCOMPARE(stack.vectors[0].definition.name, QStringLiteral("vec"));
    QCOMPARE(static_cast<int32_t>(stack.imagery.size()), 3);
  }

  void nestedGroupsMultiply()
  {
    // Only the outermost composite group composites; inside it, nested
    // groups multiply. An empty group is dropped.
    ts::LayerTreeModel model;
    const QModelIndex outer = model.addCollection(QStringLiteral("outer"));
    const QModelIndex inner =
        model.addCollection(QStringLiteral("inner"), outer);
    model.addLayer(imagery(QStringLiteral("x"), QStringLiteral("#ff0000")),
                   inner);
    model.addCollection(QStringLiteral("empty"));
    model.setData(outer, true, ts::LayerTreeModel::CompositeAsGroupRole);
    model.setData(inner, true, ts::LayerTreeModel::CompositeAsGroupRole);
    model.setData(inner, 0.5, ts::LayerTreeModel::OpacityRole);
    model.setData(model.index(0, 0), true,
                  ts::LayerTreeModel::CompositeAsGroupRole);
    const ts::LayerStack stack = model.layerStack();
    QCOMPARE(static_cast<int32_t>(stack.groups.size()), 1);
    QCOMPARE(stack.imagery[0].alpha, 0.5);
    QCOMPARE(stack.imagery[0].group, 0);
  }

  void stackChangesAreSignalled()
  {
    ts::LayerTreeModel model;
    QSignalSpy spy(&model, &ts::LayerTreeModel::layerStackChanged);
    const QModelIndex layer =
        model.addLayer(imagery(QStringLiteral("x"), QStringLiteral("#ff0000")));
    model.setData(layer, 0.3, ts::LayerTreeModel::OpacityRole);
    model.setData(layer, Qt::Unchecked, Qt::CheckStateRole);
    model.addCollection(QStringLiteral("c"));
    model.moveNode(model.index(1, 0), QModelIndex(), 0);
    model.removeNode(model.index(0, 0));
    QVERIFY(spy.count() >= 6);
  }

  void stackChangesBatched()
  {
    // Within a batch (nested too) the stack changes once, at its end;
    // a batch that changed nothing says nothing.
    ts::LayerTreeModel model;
    QSignalSpy spy(&model, &ts::LayerTreeModel::layerStackChanged);
    {
      const ts::LayerTreeModel::StackChangeBatch outer(model);
      const QModelIndex collection = model.addCollection(QStringLiteral("c"));
      {
        const ts::LayerTreeModel::StackChangeBatch inner(model);
        for (int32_t i = 0; i < 10; ++i) {
          model.addLayer(imagery(QString::number(i), QStringLiteral("#ff0000")),
                         collection, i);
        }
        model.setData(model.index(3, 0, collection), Qt::Unchecked,
                      Qt::CheckStateRole);
      }
      QCOMPARE(spy.count(), 0);
      QCOMPARE(model.rowCount(collection), 10);
    }
    QCOMPARE(spy.count(), 1);
    QCOMPARE(model.layerStack().imagery.size(), std::size_t{9});
    {
      const ts::LayerTreeModel::StackChangeBatch quiet(model);
    }
    QCOMPARE(spy.count(), 1);
    model.removeNode(model.index(0, 0));
    QCOMPARE(spy.count(), 2);
  }

  void collectionTicksFollowChildren()
  {
    // A collection's box: ticked when everything in it is, empty when
    // nothing is, a dash for a mixture. Ticking or unticking it does the
    // same to everything below; a dash clicked turns it all on.
    ts::LayerTreeModel model;
    const QAbstractItemModelTester tester(
        &model, QAbstractItemModelTester::FailureReportingMode::QtTest);
    const QModelIndex top = model.addCollection(QStringLiteral("top"));
    const QModelIndex inner = model.addCollection(QStringLiteral("inner"), top);
    const QModelIndex a = model.addLayer(
        imagery(QStringLiteral("a"), QStringLiteral("#ff0000")), inner, 0);
    const QModelIndex b = model.addLayer(
        imagery(QStringLiteral("b"), QStringLiteral("#00ff00")), inner, 1);
    const QModelIndex c = model.addLayer(
        imagery(QStringLiteral("c"), QStringLiteral("#0000ff")), top, 1);
    const std::function<int32_t(const QModelIndex&)> state =
        [&model](const QModelIndex& index) {
          return model.data(index, Qt::CheckStateRole).toInt();
        };
    QCOMPARE(state(top), static_cast<int32_t>(Qt::Checked));
    // One layer off: a dash on each collection above it.
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    model.setData(a, Qt::Unchecked, Qt::CheckStateRole);
    QCOMPARE(state(inner), static_cast<int32_t>(Qt::PartiallyChecked));
    QCOMPARE(state(top), static_cast<int32_t>(Qt::PartiallyChecked));
    const std::function<bool(const QModelIndex&)> told =
        [&changed](const QModelIndex& index) {
          return std::any_of(changed.begin(), changed.end(),
                             [&index](const QList<QVariant>& call) {
                               return call.at(0).toModelIndex() == index;
                             });
        };
    QVERIFY(told(inner));
    QVERIFY(told(top));
    // What is ticked is drawn; the collection doesn't hide it.
    QCOMPARE(model.layerStack().imagery.size(), std::size_t{2});
    // The other one off too: the inner collection empty, the top a dash.
    model.setData(b, Qt::Unchecked, Qt::CheckStateRole);
    QCOMPARE(state(inner), static_cast<int32_t>(Qt::Unchecked));
    QCOMPARE(state(top), static_cast<int32_t>(Qt::PartiallyChecked));
    QVERIFY(!model.data(inner, ts::LayerTreeModel::EffectivelyVisibleRole)
                 .toBool());
    // The dash clicked (the view sends Checked): everything on.
    model.setData(top, Qt::Checked, Qt::CheckStateRole);
    for (const QModelIndex& index : {top, inner, a, b, c}) {
      QCOMPARE(state(index), static_cast<int32_t>(Qt::Checked));
    }
    QCOMPARE(model.layerStack().imagery.size(), std::size_t{3});
    // Unticked: everything below off.
    model.setData(top, Qt::Unchecked, Qt::CheckStateRole);
    for (const QModelIndex& index : {top, inner, a, b, c}) {
      QCOMPARE(state(index), static_cast<int32_t>(Qt::Unchecked));
    }
    QVERIFY(model.layerStack().imagery.empty());
    // A layer added into a collection that is all off is off too.
    const QModelIndex d = model.addLayer(
        imagery(QStringLiteral("d"), QStringLiteral("#ffffff")), inner, 2);
    QCOMPARE(state(d), static_cast<int32_t>(Qt::Unchecked));
    // A layer ticked on its own: the collections above get a dash.
    model.setData(d, Qt::Checked, Qt::CheckStateRole);
    QCOMPARE(state(inner), static_cast<int32_t>(Qt::PartiallyChecked));
    QCOMPARE(state(top), static_cast<int32_t>(Qt::PartiallyChecked));
    // Moving it out leaves the inner collection all off again.
    QVERIFY(model.moveNode(d, QModelIndex(), 0));
    QCOMPARE(state(model.index(1, 0, model.index(1, 0))),
             static_cast<int32_t>(Qt::Unchecked));
    QCOMPARE(state(model.index(1, 0)), static_cast<int32_t>(Qt::Unchecked));
    QCOMPARE(state(model.index(0, 0)), static_cast<int32_t>(Qt::Checked));
  }

  void collectionTicksRemoveAndEmpty()
  {
    // Removing the off child of a mixture leaves all on; a collection
    // emptied keeps the state it had, and one emptied and filled again
    // in an all-off state (a NetworkLink refreshed) stays off.
    ts::LayerTreeModel model;
    const QModelIndex folder = model.addCollection(QStringLiteral("f"));
    model.addLayer(imagery(QStringLiteral("x"), QStringLiteral("#ff0000")),
                   folder, 0);
    const QModelIndex y = model.addLayer(
        imagery(QStringLiteral("y"), QStringLiteral("#00ff00")), folder, 1);
    model.setData(y, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY(model.removeNode(model.index(1, 0, folder)));
    QCOMPARE(model.data(folder, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Checked));
    model.setData(folder, Qt::Unchecked, Qt::CheckStateRole);
    QVERIFY(model.removeNode(model.index(0, 0, folder)));
    QCOMPARE(model.rowCount(folder), 0);
    QCOMPARE(model.data(folder, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Unchecked));
    model.addLayer(imagery(QStringLiteral("z"), QStringLiteral("#0000ff")),
                   folder, 0);
    QCOMPARE(model.data(model.index(0, 0, folder), Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Unchecked));
    // Ticking the empty-then-filled collection switches its layer on.
    model.setData(folder, Qt::Checked, Qt::CheckStateRole);
    QCOMPARE(model.layerStack().imagery.size(), std::size_t{1});
  }

  void collectionTicksInProjects()
  {
    // A mixture is saved and read back as it was; a project from before,
    // with a collection off and its layers on, opens with them off (as it
    // was drawn).
    ts::LayerTreeModel model;
    const QModelIndex folder = model.addCollection(QStringLiteral("f"));
    model.addLayer(imagery(QStringLiteral("x"), QStringLiteral("#ff0000")),
                   folder, 0);
    const QModelIndex y = model.addLayer(
        imagery(QStringLiteral("y"), QStringLiteral("#00ff00")), folder, 1);
    model.setData(y, Qt::Unchecked, Qt::CheckStateRole);
    ts::LayerTreeModel copy;
    QString error;
    QVERIFY2(copy.fromJson(model.toJson(), &error), qPrintable(error));
    QCOMPARE(copy.data(copy.index(0, 0), Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::PartiallyChecked));
    QCOMPARE(copy.layerStack().imagery.size(), std::size_t{1});
    QJsonArray old = model.toJson();
    QJsonObject collection = old.at(0).toObject();
    collection.insert(QStringLiteral("visible"), false);
    QJsonArray children =
        collection.value(QStringLiteral("children")).toArray();
    QJsonObject child = children.at(1).toObject();
    child.insert(QStringLiteral("visible"), true);
    children.replace(1, child);
    collection.insert(QStringLiteral("children"), children);
    old.replace(0, collection);
    QVERIFY2(copy.fromJson(old, &error), qPrintable(error));
    QCOMPARE(copy.data(copy.index(0, 0), Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Unchecked));
    QCOMPARE(copy.data(copy.index(1, 0, copy.index(0, 0)), Qt::CheckStateRole)
                 .toInt(),
             static_cast<int32_t>(Qt::Unchecked));
    QVERIFY(copy.layerStack().imagery.empty());
  }

  void collectionTicksManyChildren()
  {
    // 100,000 layers in one collection: added, and one switched, quickly.
    ts::LayerTreeModel model;
    const QModelIndex folder = model.addCollection(QStringLiteral("f"));
    QElapsedTimer timer;
    timer.start();
    {
      const ts::LayerTreeModel::StackChangeBatch batch(model);
      for (int32_t i = 0; i < 100000; ++i) {
        model.addLayer(imagery(QString::number(i), QStringLiteral("#ff0000")),
                       folder, i);
      }
    }
    const QModelIndex last = model.index(99999, 0, folder);
    for (int32_t i = 0; i < 1000; ++i) {
      model.setData(last, i % 2 == 0 ? Qt::Unchecked : Qt::Checked,
                    Qt::CheckStateRole);
    }
    const int64_t ms = timer.elapsed();
    QCOMPARE(model.data(folder, Qt::CheckStateRole).toInt(),
             static_cast<int32_t>(Qt::Checked));
    QVERIFY2(ms < 20000, qPrintable(QString::number(ms)));
  }

  // --- JSON and projects
  // --------------------------------------------------------

  void jsonRoundTrip()
  {
    ts::LayerTreeModel model;
    const QModelIndex group = model.addCollection(QStringLiteral("group"));
    model.setData(group, true, ts::LayerTreeModel::CompositeAsGroupRole);
    model.setData(group, 0.25, ts::LayerTreeModel::OpacityRole);
    model.addLayer(imagery(QStringLiteral("x"), QStringLiteral("#ff0000")),
                   group);
    model.addLayer(vector(QStringLiteral("v")));
    model.setData(model.index(0, 0), Qt::Unchecked, Qt::CheckStateRole);
    const QJsonArray json = model.toJson();
    ts::LayerTreeModel copy;
    QString error;
    QVERIFY2(copy.fromJson(json, &error), qPrintable(error));
    QCOMPARE(copy.toJson(), json);
    // Ids survive, so references to entries stay valid.
    QVERIFY(
        copy.indexOfId(
                model.data(group, ts::LayerTreeModel::NodeIdRole).toString())
            .isValid());
  }

  void badJsonIsRefused()
  {
    ts::LayerTreeModel model;
    model.addLayer(imagery(QStringLiteral("keep"), QStringLiteral("#ff0000")));
    const QJsonArray before = model.toJson();
    QJsonObject unknown;
    unknown.insert(QStringLiteral("kind"), QStringLiteral("spaceship"));
    QString error;
    QVERIFY(!model.fromJson(QJsonArray{unknown}, &error));
    QVERIFY(!error.isEmpty());
    QJsonObject noSource;
    noSource.insert(QStringLiteral("kind"), QStringLiteral("layer"));
    noSource.insert(
        QStringLiteral("definition"),
        QJsonObject{{QStringLiteral("id"), QStringLiteral("x")},
                    {QStringLiteral("type"), QStringLiteral("imagery")},
                    {QStringLiteral("origin"), QStringLiteral("user")}});
    QVERIFY(!model.fromJson(QJsonArray{noSource}, &error));
    QCOMPARE(model.toJson(), before);
  }

  void layerStatus()
  {
    // A layer's source status shows as an icon and tooltip; it is neither
    // saved nor a change of the stack.
    ts::LayerTreeModel model;
    // Icons named after files that don't exist: enough to tell them
    // apart (no images without a GUI application).
    const QIcon offlineIcon(QStringLiteral(":/test/offline.png"));
    const QIcon errorIcon(QStringLiteral(":/test/error.png"));
    model.setStatusIcons(offlineIcon, errorIcon);
    const QModelIndex layer = model.addLayer(
        imagery(QStringLiteral("w"), QStringLiteral("#ff0000ff")));
    const QString id =
        model.data(layer, ts::LayerTreeModel::NodeIdRole).toString();
    QCOMPARE(model.data(layer, ts::LayerTreeModel::StatusRole).toInt(),
             static_cast<int32_t>(ts::ProviderStatus::State::Ok));
    QVERIFY(model.data(layer, Qt::DecorationRole).isNull());
    QVERIFY(model.data(layer, Qt::ToolTipRole).isNull());
    const QJsonArray before = model.toJson();
    QSignalSpy changed(&model, &QAbstractItemModel::dataChanged);
    QSignalSpy stack(&model, &ts::LayerTreeModel::layerStackChanged);
    model.setLayerStatus(id,
                         ts::ProviderStatus{ts::ProviderStatus::State::Offline,
                                            QStringLiteral("Can't reach it")});
    QCOMPARE(changed.size(), 1);
    QCOMPARE(model.data(layer, ts::LayerTreeModel::StatusRole).toInt(),
             static_cast<int32_t>(ts::ProviderStatus::State::Offline));
    QCOMPARE(model.data(layer, Qt::ToolTipRole).toString(),
             QStringLiteral("Can't reach it"));
    QCOMPARE(
        model.data(layer, ts::LayerTreeModel::StatusMessageRole).toString(),
        QStringLiteral("Can't reach it"));
    QCOMPARE(model.data(layer, Qt::DecorationRole).value<QIcon>().cacheKey(),
             offlineIcon.cacheKey());
    // The same again changes nothing.
    model.setLayerStatus(id,
                         ts::ProviderStatus{ts::ProviderStatus::State::Offline,
                                            QStringLiteral("Can't reach it")});
    QCOMPARE(changed.size(), 1);
    model.setLayerStatus(id,
                         ts::ProviderStatus{ts::ProviderStatus::State::Error,
                                            QStringLiteral("Bad")});
    QCOMPARE(model.data(layer, Qt::DecorationRole).value<QIcon>().cacheKey(),
             errorIcon.cacheKey());
    // Ok again: no icon, no tooltip.
    model.setLayerStatus(id, ts::ProviderStatus{});
    QCOMPARE(changed.size(), 3);
    QVERIFY(model.data(layer, Qt::DecorationRole).isNull());
    QCOMPARE(stack.size(), 0);
    QCOMPARE(model.toJson(), before);
    // Unknown ids are ignored.
    model.setLayerStatus(
        QStringLiteral("nothing"),
        ts::ProviderStatus{ts::ProviderStatus::State::Error, {}});
    QCOMPARE(changed.size(), 3);
  }

  void projectRoundTripIsIdentical()
  {
    ts::LayerTreeModel model;
    const QModelIndex group = model.addCollection(QStringLiteral("Overlays"));
    model.addLayer(imagery(QStringLiteral("x"), QStringLiteral("#80ff0000")),
                   group);
    model.addLayer(ts::builtinLayerDefinitions().front());
    ts::Project project;
    project.camera = ts::CameraPose{51.5, -0.1, 12345.5, 30.0, 45.0};
    project.mapView = true;
    project.projection = QStringLiteral("miller");
    project.layers = model.toJson();
    QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("p.terrasoar"));
    QString error;
    QVERIFY2(ts::saveProject(path, project, &error), qPrintable(error));
    const std::optional<ts::Project> loaded = ts::loadProject(path, &error);
    if (!loaded) {
      QFAIL(qPrintable(error));
    }
    // Save → load → save gives the same bytes.
    QCOMPARE(ts::projectToJson(*loaded), ts::projectToJson(project));
    ts::LayerTreeModel reloaded;
    QVERIFY(reloaded.fromJson(loaded->layers, &error));
    QCOMPARE(reloaded.toJson(), model.toJson());
    QCOMPARE(loaded->camera.rangeM, 12345.5);
    QVERIFY(loaded->mapView);
    QCOMPARE(loaded->projection, QStringLiteral("miller"));
    // A new project is the globe, with Mercator ready for the map.
    QVERIFY(!ts::Project().mapView);
    QCOMPARE(ts::Project().projection, QStringLiteral("mercator"));
    QVERIFY(ts::projectToJson(ts::Project()).contains("\"mode\": \"globe\""));
  }

  void projectProjectionParameters()
  {
    // A projection's settings are an optional member of the view: kept
    // when there are any, absent (so older files' bytes are unchanged)
    // when not; values that aren't numbers are ignored.
    ts::Project project;
    project.projection = QStringLiteral("equidistant-cylindrical");
    QVERIFY(!ts::projectToJson(project).contains("projectionParameters"));
    project.projectionParameters[QStringLiteral("standardParallel")] = 37.5;
    const QByteArray json = ts::projectToJson(project);
    QVERIFY(json.contains("\"projectionParameters\""));
    QString error;
    const std::optional<ts::Project> loaded = ts::projectFromJson(json, &error);
    if (!loaded) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(
        loaded->projectionParameters.at(QStringLiteral("standardParallel")),
        37.5);
    QCOMPARE(ts::projectToJson(*loaded), json);
    QByteArray odd = json;
    odd.replace("37.5", "\"north\"");
    const std::optional<ts::Project> oddLoaded =
        ts::projectFromJson(odd, &error);
    if (!oddLoaded) {
      QFAIL(qPrintable(error));
    }
    QVERIFY(oddLoaded->projectionParameters.empty());
  }

  void projectTime()
  {
    // The clock's time is an optional member of the view: absent without
    // one (older files' bytes unchanged), kept to the millisecond in UTC.
    ts::Project project;
    QVERIFY(!ts::projectToJson(project).contains("\"time\""));
    project.time = QDateTime::fromMSecsSinceEpoch(int64_t{1089072000123})
                       .toUTC(); // 2004-07-06T00:00:00.123Z
    const QByteArray json = ts::projectToJson(project);
    QVERIFY2(json.contains("\"time\": \"2004-07-06T00:00:00.123Z\""),
             json.constData());
    QString error;
    const std::optional<ts::Project> loaded = ts::projectFromJson(json, &error);
    if (!loaded) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(loaded->time, project.time);
    QCOMPARE(ts::projectToJson(*loaded), json);
    QByteArray odd = json;
    odd.replace("2004-07-06T00:00:00.123Z", "next Tuesday");
    const std::optional<ts::Project> oddLoaded =
        ts::projectFromJson(odd, &error);
    if (!oddLoaded) {
      QFAIL("oddLoaded is missing");
    }
    QVERIFY(!oddLoaded->time.isValid());
  }

  void projectClock()
  {
    // How the clock ran: an optional member of the view, left out (and
    // nothing when read) for files without it.
    ts::Project project;
    QVERIFY(!ts::projectToJson(project).contains("\"clock\""));
    QString error;
    std::optional<ts::Project> loaded =
        ts::projectFromJson(ts::projectToJson(project), &error);
    if (!loaded) {
      QFAIL(qPrintable(error));
    }
    QVERIFY(!loaded->clock);
    project.clock = ts::ClockState{false, true, 3600.0};
    const QByteArray json = ts::projectToJson(project);
    QVERIFY2(json.contains("\"clock\""), json.constData());
    loaded = ts::projectFromJson(json, &error);
    if (!loaded || !loaded->clock) {
      QFAIL("clock not read back");
    }
    QCOMPARE(*loaded->clock, *project.clock);
    QCOMPARE(ts::projectToJson(*loaded), json);
    project.clock = ts::ClockState{true, true, 1.0};
    loaded = ts::projectFromJson(ts::projectToJson(project), &error);
    if (!loaded || !loaded->clock) {
      QFAIL("real-time clock not read back");
    }
    QVERIFY(loaded->clock->realTime);
    // A rate of 0 isn't one: 1 instead.
    QByteArray zero = ts::projectToJson(project);
    zero.replace("\"rate\": 1", "\"rate\": 0");
    loaded = ts::projectFromJson(zero, &error);
    if (!loaded || !loaded->clock) {
      QFAIL("zero-rate clock not read");
    }
    QCOMPARE(loaded->clock->rate, 1.0);
  }

  void projectVersions()
  {
    // Version 3 projects load; the single-file projects of versions 1 and
    // 2 (absolute paths, no data of their own) are refused.
    QCOMPARE(ts::projectFormatVersion, 3);
    QString error;
    const std::optional<ts::Project> v3 =
        ts::loadProject(dataPath("projects/v3-map/v3-map.terrasoar"), &error);
    if (!v3) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(v3->name, QStringLiteral("Map test"));
    QVERIFY(v3->mapView);
    QCOMPARE(v3->projection, QStringLiteral("miller"));
    QCOMPARE(v3->camera.targetLatDeg, 48.0);
    ts::LayerTreeModel model;
    QVERIFY2(model.fromJson(v3->layers, &error), qPrintable(error));
    QCOMPARE(model.rowCount(), 2);
    QVERIFY(!model.layerStack().imagery.empty());
    for (const char* old :
         {"projects/v1-basic.terrasoar", "projects/v2-map.terrasoar"}) {
      error.clear();
      QVERIFY(!ts::loadProject(dataPath(old), &error));
      QVERIFY2(error.contains(QStringLiteral("0.0.9")), qPrintable(error));
    }
    // A view that is missing or damaged falls back to the globe.
    const std::optional<ts::Project> noView = ts::projectFromJson(
        "{\"format\": \"terrasoar-project\", \"version\": 3, "
        "\"view\": 7}",
        &error);
    if (!noView) {
      QFAIL(qPrintable(error));
    }
    QVERIFY(!noView->mapView);
    QCOMPARE(noView->projection, QStringLiteral("mercator"));
    QVERIFY(noView->name.isEmpty());
    // The name and the project entry's state round-trip.
    ts::Project named;
    named.name = QStringLiteral("Survey \u00e9t\u00e9");
    named.root.insert(QStringLiteral("visible"), false);
    named.root.insert(QStringLiteral("opacity"), 0.5);
    const std::optional<ts::Project> back =
        ts::projectFromJson(ts::projectToJson(named), &error);
    if (!back) {
      QFAIL(qPrintable(error));
    }
    QCOMPARE(back->name, named.name);
    QCOMPARE(back->root, named.root);
    // A newer format, or something that isn't a project, is refused.
    QJsonObject newer;
    newer.insert(QStringLiteral("format"), QStringLiteral("terrasoar-project"));
    newer.insert(QStringLiteral("version"), ts::projectFormatVersion + 1);
    QVERIFY(!ts::projectFromJson(QJsonDocument(newer).toJson(), &error));
    QVERIFY(error.contains(QStringLiteral("newer")));
    QVERIFY(!ts::projectFromJson("{\"format\": \"something else\"}", &error));
    QVERIFY(!ts::projectFromJson("[1, 2", &error));
    QVERIFY(!ts::loadProject(dataPath("projects/missing.terrasoar"), &error));
  }

  // --- Definitions and providers
  // -----------------------------------------------

  void definitions()
  {
    const std::vector<ts::LayerDefinition> builtin =
        ts::builtinLayerDefinitions();
    QVERIFY(builtin.size() >= 2);
    for (const ts::LayerDefinition& definition : builtin) {
      QCOMPARE(definition.origin, ts::LayerOrigin::Builtin);
      QString error;
      const std::optional<ts::LayerDefinition> back =
          ts::LayerDefinition::fromJson(definition.toJson(), &error);
      if (!back) {
        QFAIL(qPrintable(error));
      }
      QCOMPARE(back.value_or(ts::LayerDefinition()), definition);
      const QString kind =
          definition.source.value(QStringLiteral("kind")).toString();
      ts::ProviderRegistry registry;
      if (definition.type == ts::LayerType::Vector) {
        // Vector layers have a style; a pack source needs the pack.
        QVERIFY(!definition.style.isEmpty());
        if (kind == QLatin1String("night")) {
          // Day and Night: the night side's opacity, not lines or a fill.
          QVERIFY(definition.style.contains(QStringLiteral("nightOpacity")));
        } else {
          QVERIFY(ts::VectorStyle::fromJson(definition.style).hasOutline() ||
                  ts::VectorStyle::fromJson(definition.style).hasFill());
        }
        if (kind == QLatin1String("basepack")) {
          QVERIFY(!registry.features(definition.source, &error));
          QVERIFY(error.contains(QLatin1String("base pack")));
        }
      } else if (kind == QLatin1String("basepack")) {
        QVERIFY(!registry.imagery(definition.source, &error));
        QVERIFY(error.contains(QLatin1String("base pack")));
      } else {
        QVERIFY(ts::createImageryProvider(definition.source, &error));
      }
    }
    QString error;
    QVERIFY(!ts::createImageryProvider(
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("nope")}}, &error));
    QVERIFY(!error.isEmpty());
    QCOMPARE(ts::layerTypeName(ts::LayerType::Vector),
             QStringLiteral("vector"));
    QCOMPARE(ts::layerOriginName(ts::LayerOrigin::Catalogue),
             QStringLiteral("catalogue"));
  }

  void vectorStyles()
  {
    // #rrggbbaa with alpha last; missing members keep their defaults.
    const ts::VectorStyle style = ts::VectorStyle::fromJson(
        QJsonObject{{QStringLiteral("fill"), QStringLiteral("#10203040")},
                    {QStringLiteral("outline"), QStringLiteral("#ff8000")},
                    {QStringLiteral("outlineWidthPx"), 2.5}});
    QCOMPARE(style.fill, QColor(0x10, 0x20, 0x30, 0x40));
    QCOMPARE(style.outline, QColor(255, 128, 0));
    QCOMPARE(style.outlineWidthPx, 2.5);
    QCOMPARE(ts::VectorStyle::fromJson(style.toJson()).fill, style.fill);
    QCOMPARE(ts::colorToRgbaHex(style.fill), QStringLiteral("#10203040"));
    QVERIFY(!ts::colorFromRgbaHex(QStringLiteral("red")).isValid());
    QVERIFY(!ts::colorFromRgbaHex(QStringLiteral("#12345")).isValid());
    const ts::VectorStyle empty = ts::VectorStyle::fromJson(QJsonObject());
    QVERIFY(!empty.hasFill() && !empty.hasOutline());
    const std::array<float, 4> rgba =
        ts::premultipliedRgba(QColor(255, 0, 0, 128), 0.5);
    QVERIFY(std::abs(rgba[0] - 0.251F) < 0.002F);
    QVERIFY(std::abs(rgba[3] - 0.251F) < 0.002F);

    // A definition keeps its style through JSON (project files).
    ts::LayerDefinition definition;
    definition.id = QStringLiteral("user:roads");
    definition.type = ts::LayerType::Vector;
    definition.source =
        QJsonObject{{QStringLiteral("kind"), QStringLiteral("basepack")}};
    definition.style = style.toJson();
    QString error;
    const std::optional<ts::LayerDefinition> back =
        ts::LayerDefinition::fromJson(definition.toJson(), &error);
    if (!back) {
      QFAIL("back is missing");
    }
    QCOMPARE(back.value_or(ts::LayerDefinition()), definition);
  }

  void vectorDraws()
  {
    // The stack's vector layers become graticule and feature draws, in
    // order, with their styles and opacities; attributions follow what is
    // drawn, top first.
    const QTemporaryDir dir;
    const ts::PackManifest manifest =
        ts::test::writeFixtureBasePack(dir.path());
    ts::ProviderRegistry registry;
    registry.setBasePack(dir.path(), manifest);
    ts::LayerTreeModel model;
    // Top to bottom: graticule, shoreline, Blue Marble.
    for (const QString& id : {QStringLiteral("builtin:graticule"),
                              QStringLiteral("builtin:shoreline"),
                              QStringLiteral("builtin:bluemarble")}) {
      for (const ts::LayerDefinition& definition :
           ts::builtinLayerDefinitions()) {
        if (definition.id == id) {
          model.addLayer(definition, QModelIndex(), model.rowCount());
        }
      }
    }
    model.setData(model.index(1, 0), 0.5, ts::LayerTreeModel::OpacityRole);
    ts::LayerStack stack = model.layerStack();
    QStringList errors;
    const std::vector<ts::VectorLayerDraw> draws =
        ts::vectorDrawsForStack(stack, registry, &errors);
    QVERIFY(errors.isEmpty());
    QCOMPARE(draws.size(), std::size_t{2});
    // Bottom first: the shoreline, then the graticule.
    QVERIFY(draws[0].kind == ts::VectorLayerDraw::Kind::Features);
    QVERIFY(draws[0].provider != nullptr);
    QCOMPARE(draws[0].alpha, 0.5);
    QVERIFY(draws[0].style.hasOutline());
    QVERIFY(draws[1].kind == ts::VectorLayerDraw::Kind::Graticule);
    QCOMPARE(ts::attributionsForStack(stack, registry),
             (QStringList{QStringLiteral("Fixture shoreline"),
                          QStringLiteral("Fixture imagery")}));
    // The same source twice shares one feature provider.
    QCOMPARE(registry.features(stack.vectors[0].definition.source, nullptr),
             draws[0].provider);
    // Without the pack the feature layer is left out, with a reason.
    ts::ProviderRegistry empty;
    errors.clear();
    QCOMPARE(ts::vectorDrawsForStack(stack, empty, &errors).size(),
             std::size_t{1});
    QCOMPARE(errors.size(), 1);
    QVERIFY(ts::attributionsForStack(stack, empty).isEmpty());
  }

  void registryBasePack()
  {
    // Base pack sources resolve through the pack the registry was given.
    const QTemporaryDir dir;
    const ts::PackManifest manifest =
        ts::test::writeFixtureBasePack(dir.path(), QColor(1, 2, 3));
    const QJsonObject source{
        {QStringLiteral("kind"), QStringLiteral("basepack")},
        {QStringLiteral("dataset"), QStringLiteral("bluemarble")}};
    ts::ProviderRegistry registry;
    QString error;
    QVERIFY(!registry.imagery(source, &error));
    registry.setBasePack(dir.path(), manifest);
    QCOMPARE(registry.basePackDirectory(), dir.path());
    const std::shared_ptr<ts::ImageryProvider> provider =
        registry.imagery(source, &error);
    QVERIFY2(provider, qPrintable(error));
    QCOMPARE(provider->maximumLevel(), 1);
    const std::atomic<bool> notCancelled{false};
    QCOMPARE(QColor(provider->loadImage(ts::TileKey{1, 2, 1}, notCancelled)
                        .pixel(3, 3)),
             QColor(1, 2, 3));
    QCOMPARE(registry.imagery(source, &error), provider);
    // An unknown dataset, and no pack at all.
    QJsonObject other = source;
    other.insert(QStringLiteral("dataset"), QStringLiteral("nothing"));
    QVERIFY(!registry.imagery(other, &error));
    registry.setBasePack(QString(), ts::PackManifest());
    QVERIFY(!registry.imagery(source, &error));
  }

  void registrySharesProviders()
  {
    // Two entries for the same source get one provider (and so one loader
    // and cache in the renderer); a different source gets another.
    ts::ProviderRegistry registry;
    const ts::LayerDefinition a =
        imagery(QStringLiteral("a"), QStringLiteral("#ff0000"));
    const ts::LayerDefinition b =
        imagery(QStringLiteral("b"), QStringLiteral("#ff0000"));
    const ts::LayerDefinition c =
        imagery(QStringLiteral("c"), QStringLiteral("#00ff00"));
    QString error;
    std::shared_ptr<ts::ImageryProvider> first =
        registry.imagery(a.source, &error);
    std::shared_ptr<ts::ImageryProvider> second =
        registry.imagery(b.source, &error);
    std::shared_ptr<ts::ImageryProvider> third =
        registry.imagery(c.source, &error);
    QVERIFY(first && second && third);
    QCOMPARE(first.get(), second.get());
    QVERIFY(first.get() != third.get());
    QCOMPARE(registry.liveImageryProviders(), 2);
    first.reset();
    second.reset();
    QCOMPARE(registry.liveImageryProviders(), 1);
  }

  void concurrentSharedRegistry()
  {
    // Thread-safe: many threads asking for the same sources get one
    // provider per source.
    ts::ProviderRegistry registry;
    const QJsonObject source =
        imagery(QStringLiteral("a"), QStringLiteral("#ff0000")).source;
    std::shared_ptr<ts::ImageryProvider> expected =
        registry.imagery(source, nullptr);
    const int32_t failures = ts::test::runConcurrently(
        ts::test::concurrentThreadCount,
        [&registry, &source, &expected](int32_t) {
          for (int32_t i = 0; i < 200; ++i) {
            if (registry.imagery(source, nullptr) != expected) {
              return false;
            }
          }
          return true;
        });
    QCOMPARE(failures, 0);
  }

  void elevationInTheStack()
  {
    // Elevation layers are in the stack hidden or not; the topmost visible
    // one is the terrain, else the topmost keeps its heights loaded.
    ts::LayerTreeModel model;
    ts::LayerDefinition terrain;
    for (const ts::LayerDefinition& definition :
         ts::builtinLayerDefinitions()) {
      if (definition.id == QLatin1String("builtin:terrain")) {
        terrain = definition;
      }
    }
    QCOMPARE(terrain.type, ts::LayerType::Elevation);
    QCOMPARE(ts::terrainExaggeration(terrain), 1.0);
    const QModelIndex lower = model.addLayer(terrain);
    ts::LayerDefinition steep = terrain;
    steep.id = QStringLiteral("user:steep");
    steep.style.insert(QStringLiteral("exaggeration"), 3.0);
    const QModelIndex collection =
        model.addCollection(QStringLiteral("Hidden"));
    model.addLayer(steep, collection);
    model.setData(collection, Qt::Unchecked, Qt::CheckStateRole);

    ts::LayerStack stack = model.layerStack();
    QCOMPARE(stack.elevation.size(), std::size_t{2});
    QVERIFY(stack.elevation[0].visible);  // the lower, checked
    QVERIFY(!stack.elevation[1].visible); // in a hidden collection
    QCOMPARE(stack.elevation[1].definition.id, QStringLiteral("user:steep"));
    QVERIFY(stack.imagery.empty() && stack.vectors.empty());

    // Without a base pack nothing can be opened: an error only for the
    // visible one.
    ts::ProviderRegistry registry;
    QStringList errors;
    ts::ElevationDraw draw =
        ts::elevationDrawForStack(stack, registry, &errors);
    QVERIFY(!draw.provider);
    QCOMPARE(errors.size(), 1);
    model.setData(lower, Qt::Unchecked, Qt::CheckStateRole);
    stack = model.layerStack();
    QVERIFY(!stack.elevation[0].visible);
    errors.clear();
    draw = ts::elevationDrawForStack(stack, registry, &errors);
    QVERIFY(errors.isEmpty());
    QVERIFY(!draw.visible);

    // Exaggeration from the style, held to 0.1–20.
    QCOMPARE(ts::terrainExaggeration(steep), 3.0);
    steep.style.insert(QStringLiteral("exaggeration"), 500.0);
    QCOMPARE(ts::terrainExaggeration(steep), 20.0);
    steep.style.insert(QStringLiteral("exaggeration"), QStringLiteral("x"));
    QCOMPARE(ts::terrainExaggeration(steep), 1.0);

    // The map's hillshade: off unless the style asks for it.
    QVERIFY(!ts::terrainHillshade(steep));
    steep.style.insert(QStringLiteral("hillshade"), true);
    QVERIFY(ts::terrainHillshade(steep));
    steep.style.insert(QStringLiteral("hillshade"), false);
    QVERIFY(!ts::terrainHillshade(steep));
  }

  void elevationSourcesInPriority()
  {
    // Visible elevation layers combine, the upper over the lower; the
    // exaggeration is the topmost one's.
    const QTemporaryDir dir;
    const ts::PackManifest manifest =
        ts::test::writeFixtureBasePack(dir.path());
    const QString dem = dir.filePath(QStringLiteral("dem.tif"));
    QVERIFY(ts::test::writeFixtureDem(dem, 1500.0F));
    ts::ProviderRegistry registry;
    registry.setBasePack(dir.path(), manifest);

    ts::LayerTreeModel model;
    ts::LayerDefinition terrain;
    for (const ts::LayerDefinition& definition :
         ts::builtinLayerDefinitions()) {
      if (definition.id == QLatin1String("builtin:terrain")) {
        terrain = definition;
      }
    }
    model.addLayer(terrain);
    ts::LayerDefinition file;
    file.id = QStringLiteral("user:dem");
    file.type = ts::LayerType::Elevation;
    file.name = QStringLiteral("dem");
    file.source = QJsonObject{
        {QStringLiteral("kind"), QStringLiteral("file")},
        {QStringLiteral("path"), dem},
        {QStringLiteral("verticalDatum"), QStringLiteral("ellipsoid")}};
    file.style = QJsonObject{{QStringLiteral("exaggeration"), 2.0}};
    const QModelIndex upper = model.addLayer(file, QModelIndex(), 0);

    QStringList errors;
    ts::ElevationDraw draw =
        ts::elevationDrawForStack(model.layerStack(), registry, &errors);
    QVERIFY2(errors.isEmpty(), qPrintable(errors.join(QLatin1Char(' '))));
    QVERIFY(draw.visible);
    QCOMPARE(draw.exaggeration, 2.0);
    QVERIFY(!draw.hillshade);
    const ts::CompositeElevationProvider* composite =
        dynamic_cast<const ts::CompositeElevationProvider*>(
            draw.provider.get());
    if (composite == nullptr) {
      QFAIL("not a composite");
    }
    QCOMPARE(composite->sources().size(), std::size_t{2});
    QVERIFY(composite->sources()[0]->id().startsWith(
        QStringLiteral("gdalheights:")));
    // The same layers, the same provider (the renderer keeps its heights).
    QCOMPARE(ts::elevationDrawForStack(model.layerStack(), registry, &errors)
                 .provider,
             draw.provider);
    // The DEM's heights where it has them, the base pack's elsewhere.
    const std::atomic<bool> notCancelled{false};
    const std::optional<ts::HeightTile> inside = draw.provider->loadHeights(
        ts::TileKey::containing(6, ts::Geodetic{20.0, 10.0, 0.0}),
        notCancelled);
    const std::optional<ts::HeightTile> outside = draw.provider->loadHeights(
        ts::TileKey::containing(6, ts::Geodetic{-40.0, 100.0, 0.0}),
        notCancelled);
    if (!inside || !outside) {
      QFAIL("no heights");
    }
    QCOMPARE(inside->heightsM[inside->heightsM.size() / 2], 1500.0F);
    QCOMPARE(outside->heightsM[outside->heightsM.size() / 2], 500.0F);

    // Hiding the DEM leaves the base pack's terrain alone, at 1×.
    model.setData(upper, Qt::Unchecked, Qt::CheckStateRole);
    draw = ts::elevationDrawForStack(model.layerStack(), registry, &errors);
    composite = dynamic_cast<const ts::CompositeElevationProvider*>(
        draw.provider.get());
    QVERIFY(composite != nullptr && composite->sources().size() == 1);
    QCOMPARE(draw.exaggeration, 1.0);

    // A DEM that can't be opened is said, and left out.
    model.setData(upper, Qt::Checked, Qt::CheckStateRole);
    file.source.insert(QStringLiteral("path"),
                       dir.filePath(QStringLiteral("gone.tif")));
    model.setLayerDefinition(upper, file);
    errors.clear();
    draw = ts::elevationDrawForStack(model.layerStack(), registry, &errors);
    QCOMPARE(errors.size(), 1);
    QVERIFY(draw.provider && draw.visible);
  }

  void benchmarkLayerStack()
  {
    ts::LayerTreeModel model;
    for (int32_t i = 0; i < 10; ++i) {
      const QModelIndex group =
          model.addCollection(QStringLiteral("group %1").arg(i));
      for (int32_t j = 0; j < 10; ++j) {
        model.addLayer(imagery(QStringLiteral("l%1-%2").arg(i).arg(j),
                               QStringLiteral("#ff0000")),
                       group);
      }
    }
    QBENCHMARK
    {
      model.layerStack();
    }
  }
};

QTEST_GUILESS_MAIN(TestLayers)
#include "tst_layers.moc"
