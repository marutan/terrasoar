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

#include "layertreedock.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QEvent>
#include <QFont>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <QTreeView>
#include <QUuid>
#include <QVBoxLayout>

#include "dashcheckstyle.h"
#include "ts/layers/layertreemodel.h"

namespace ts
{

namespace
{

/** Space between a KML document's name and its tag, in pixels. */
constexpr int32_t kmlTagGap = 6;

bool isKmlDocument(const QModelIndex& index)
{
  return index.data(LayerTreeModel::KmlKindRole).toInt() ==
         static_cast<int32_t>(LayerTreeModel::KmlKind::Document);
}

/** A map pin: what marks a KML document's entry. */
QIcon kmlIcon()
{
  QIcon icon;
  for (const int32_t size : {16, 32}) {
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(size / 16.0, size / 16.0);
    QPainterPath pin;
    pin.moveTo(8.0, 15.0);
    pin.cubicTo(4.0, 10.0, 3.0, 8.0, 3.0, 6.0);
    pin.arcTo(3.0, 1.0, 10.0, 10.0, 180.0, -180.0);
    pin.cubicTo(13.0, 8.0, 12.0, 10.0, 8.0, 15.0);
    painter.setPen(QPen(QColor(120, 30, 20), 1.0));
    painter.setBrush(QColor(215, 60, 45));
    painter.drawPath(pin);
    painter.setPen(Qt::NoPen);
    painter.setBrush(Qt::white);
    painter.drawEllipse(QPointF(8.0, 6.0), 2.0, 2.0);
    painter.end();
    icon.addPixmap(pixmap);
  }
  return icon;
}

/**
 * Draws the tree's entries; a KML document's with a pin and a greyed
 * "KML" after its name (not part of the name). It has no signals or
 * slots, and its text is the dock's, so it needs no Q_OBJECT.
 */
class LayerItemDelegate // clazy:exclude=missing-qobject-macro
    : public QStyledItemDelegate
{
public:
  explicit LayerItemDelegate(QObject* parent)
      : QStyledItemDelegate(parent), m_icon(kmlIcon())
  {
  }

  void paint(QPainter* painter, const QStyleOptionViewItem& option,
             const QModelIndex& index) const override
  {
    QStyledItemDelegate::paint(painter, option, index);
    if (!isKmlDocument(index)) {
      return;
    }
    QStyleOptionViewItem item(option);
    initStyleOption(&item, index);
    const QStyle* style =
        item.widget != nullptr ? item.widget->style() : QApplication::style();
    const QRect text =
        style->subElementRect(QStyle::SE_ItemViewItemText, &item, item.widget);
    const int32_t used = std::min(
        text.width(), item.fontMetrics.horizontalAdvance(item.text) + 2);
    QRect tag = text;
    tag.setLeft(text.left() + used + kmlTagGap);
    painter->save();
    painter->setClipRect(option.rect);
    painter->setPen(item.palette.color(QPalette::Disabled, QPalette::Text));
    painter->drawText(tag, Qt::AlignVCenter | Qt::AlignLeft, tagText());
    painter->restore();
  }

  QSize sizeHint(const QStyleOptionViewItem& option,
                 const QModelIndex& index) const override
  {
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    if (isKmlDocument(index)) {
      size.rwidth() +=
          kmlTagGap + option.fontMetrics.horizontalAdvance(tagText());
    }
    return size;
  }

protected:
  void initStyleOption(QStyleOptionViewItem* option,
                       const QModelIndex& index) const override
  {
    QStyledItemDelegate::initStyleOption(option, index);
    if (!isKmlDocument(index)) {
      return;
    }
    if (option->icon.isNull()) {
      option->icon = m_icon;
      option->features |= QStyleOptionViewItem::HasDecoration;
    }
    // Room for the tag: a long name is cut short before it.
    const QStyle* style = option->widget != nullptr ? option->widget->style()
                                                    : QApplication::style();
    const int32_t room = style
                             ->subElementRect(QStyle::SE_ItemViewItemText,
                                              option, option->widget)
                             .width() -
                         kmlTagGap -
                         option->fontMetrics.horizontalAdvance(tagText());
    if (option->fontMetrics.horizontalAdvance(option->text) > room) {
      option->text = option->fontMetrics.elidedText(
          option->text, Qt::ElideRight, std::max(room, 0));
    }
  }

private:
  static QString tagText() { return LayerTreeDock::tr("KML"); }

  QIcon m_icon;
};

} // namespace

LayerTreeDock::LayerTreeDock(LayerTreeModel* model, QWidget* parent)
    : QDockWidget(parent), m_model(model)
{
  setObjectName(QStringLiteral("layerTreeDock"));
  QWidget* content = new QWidget(this);
  QVBoxLayout* layout = new QVBoxLayout(content);

  m_view = new QTreeView(content);
  m_view->setObjectName(QStringLiteral("layerTreeView"));
  // Owned by the dock, so it outlives the view.
  m_view->setStyle(new DashCheckStyle(this));
  m_view->setModel(m_model);
  m_view->setItemDelegate(new LayerItemDelegate(m_view));
  m_view->setHeaderHidden(true);
  // Every row is one line: positions are worked out, not measured row by
  // row (a file of 90,000 places switched took 20 seconds without it).
  m_view->setUniformRowHeights(true);
  // Drag and drop within the tree (Ctrl copies KML features into another
  // document; the model refuses other copies).
  m_view->setDragDropMode(QAbstractItemView::DragDrop);
  m_view->setDefaultDropAction(Qt::MoveAction);
  m_view->setSelectionMode(QAbstractItemView::SingleSelection);
  m_view->setEditTriggers(QAbstractItemView::DoubleClicked |
                          QAbstractItemView::EditKeyPressed);
  m_view->expandAll();
  m_view->setContextMenuPolicy(Qt::CustomContextMenu);
  connect(m_view, &QTreeView::customContextMenuRequested, this,
          [this](QPoint position) {
            QMenu* menu = contextMenu(m_view->indexAt(position));
            if (menu != nullptr) {
              menu->popup(m_view->viewport()->mapToGlobal(position));
            }
          });
  m_view->viewport()->installEventFilter(this);
  layout->addWidget(m_view, 1);

  // The drawing rule the tree order can't show: vectors over imagery.
  m_orderNote = new QLabel(content);
  m_orderNote->setObjectName(QStringLiteral("layerOrderNote"));
  m_orderNote->setWordWrap(true);
  QFont noteFont = m_orderNote->font();
  noteFont.setPointSizeF(noteFont.pointSizeF() * 0.9);
  m_orderNote->setFont(noteFont);
  layout->addWidget(m_orderNote);

  QHBoxLayout* buttons = new QHBoxLayout;
  m_addLayerButton = new QToolButton(content);
  m_addLayerButton->setObjectName(QStringLiteral("addLayerButton"));
  m_addLayerButton->setPopupMode(QToolButton::InstantPopup);
  m_addLayerMenu = new QMenu(content);
  m_addLayerMenu->setObjectName(QStringLiteral("addLayerMenu"));
  m_addLayerButton->setMenu(m_addLayerMenu);
  m_addCollectionButton = new QPushButton(content);
  m_addCollectionButton->setObjectName(QStringLiteral("addCollectionButton"));
  m_removeButton = new QPushButton(content);
  m_removeButton->setObjectName(QStringLiteral("removeLayerButton"));
  buttons->addWidget(m_addLayerButton);
  buttons->addWidget(m_addCollectionButton);
  buttons->addWidget(m_removeButton);
  buttons->addStretch(1);
  layout->addLayout(buttons);

  QHBoxLayout* opacity = new QHBoxLayout;
  m_opacityLabel = new QLabel(content);
  m_opacityLabel->setObjectName(QStringLiteral("opacityLabel"));
  m_opacitySlider = new QSlider(Qt::Horizontal, content);
  m_opacitySlider->setObjectName(QStringLiteral("opacitySlider"));
  m_opacitySlider->setRange(0, 100);
  m_opacityLabel->setBuddy(m_opacitySlider);
  m_opacityValue = new QLabel(content);
  m_opacityValue->setObjectName(QStringLiteral("opacityValue"));
  opacity->addWidget(m_opacityLabel);
  opacity->addWidget(m_opacitySlider, 1);
  opacity->addWidget(m_opacityValue);
  layout->addLayout(opacity);

  m_compositeBox = new QCheckBox(content);
  m_compositeBox->setObjectName(QStringLiteral("compositeAsGroupBox"));
  layout->addWidget(m_compositeBox);
  setWidget(content);

  connect(m_addCollectionButton, &QPushButton::clicked, this,
          &LayerTreeDock::addCollection);
  connect(m_removeButton, &QPushButton::clicked, this,
          &LayerTreeDock::removeCurrent);
  connect(m_opacitySlider, &QSlider::valueChanged, this,
          &LayerTreeDock::setOpacityPercent);
  connect(m_compositeBox, &QCheckBox::toggled, this,
          &LayerTreeDock::setCompositeAsGroup);
  connect(m_view->selectionModel(), &QItemSelectionModel::currentChanged, this,
          &LayerTreeDock::updateControls);
  connect(m_model, &QAbstractItemModel::dataChanged, this,
          &LayerTreeDock::updateControls);
  connect(m_model, &QAbstractItemModel::modelReset, this, [this]() {
    m_view->expandAll();
    updateControls();
  });
  connect(m_model, &QAbstractItemModel::rowsInserted, this,
          [this](const QModelIndex& inserted) { m_view->expand(inserted); });

  retranslateUi();
  updateControls();
}

LayerTreeDock::~LayerTreeDock() = default;

void LayerTreeDock::changeEvent(QEvent* event)
{
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
  QDockWidget::changeEvent(event);
}

void LayerTreeDock::retranslateUi()
{
  setWindowTitle(tr("Layers"));
  m_addLayerButton->setText(tr("Add &Layer"));
  m_addLayerMenu->setTitle(tr("Add Layer"));
  m_orderNote->setText(tr("Vector layers (shorelines, graticule) are always "
                          "drawn above imagery, in their order in the tree."));
  m_addCollectionButton->setText(tr("Add &Folder"));
  m_removeButton->setText(tr("&Remove"));
  m_opacityLabel->setText(tr("&Opacity:"));
  m_compositeBox->setText(tr("Composite as &group"));
  m_compositeBox->setToolTip(
      m_compositingAvailable
          ? tr("Draw the collection's layers together and fade them as one "
               "image. Costs an extra full-screen pass.")
          : tr("Not available with software rendering: the collection's "
               "opacity multiplies into its layers instead."));
  rebuildAddLayerMenu();
  updateControls();
}

void LayerTreeDock::rebuildAddLayerMenu()
{
  m_addLayerMenu->clear();
  for (const LayerDefinition& definition : builtinLayerDefinitions()) {
    QAction* action = m_addLayerMenu->addAction(definition.name);
    connect(action, &QAction::triggered, this,
            [this, definition]() { addLayer(definition); });
  }
  m_addLayerMenu->addSeparator();
  QAction* wms = m_addLayerMenu->addAction(tr("Web Map Service (WMS) Layer…"));
  wms->setObjectName(QStringLiteral("addWmsLayerAction"));
  connect(wms, &QAction::triggered, this, &LayerTreeDock::addWmsLayerRequested);
  QAction* wmts =
      m_addLayerMenu->addAction(tr("Web Map Tile Service (WMTS) Layer…"));
  wmts->setObjectName(QStringLiteral("addWmtsLayerAction"));
  connect(wmts, &QAction::triggered, this,
          &LayerTreeDock::addWmtsLayerRequested);
  QAction* wfs =
      m_addLayerMenu->addAction(tr("Web Feature Service (WFS) Layer…"));
  wfs->setObjectName(QStringLiteral("addWfsLayerAction"));
  connect(wfs, &QAction::triggered, this, &LayerTreeDock::addWfsLayerRequested);
  QAction* xyz = m_addLayerMenu->addAction(tr("XYZ Tile Layer…"));
  xyz->setObjectName(QStringLiteral("addXyzLayerAction"));
  connect(xyz, &QAction::triggered, this, &LayerTreeDock::addXyzLayerRequested);
  QAction* imagery = m_addLayerMenu->addAction(tr("Imagery File…"));
  imagery->setObjectName(QStringLiteral("addImageryFileAction"));
  connect(imagery, &QAction::triggered, this,
          &LayerTreeDock::addImageryFileRequested);
  QAction* elevation = m_addLayerMenu->addAction(tr("Elevation File…"));
  elevation->setObjectName(QStringLiteral("addElevationFileAction"));
  connect(elevation, &QAction::triggered, this,
          &LayerTreeDock::addElevationFileRequested);
  QAction* webTerrain = m_addLayerMenu->addAction(tr("Web Terrain…"));
  webTerrain->setObjectName(QStringLiteral("addWebTerrainLayerAction"));
  connect(webTerrain, &QAction::triggered, this,
          &LayerTreeDock::addWebTerrainRequested);
  QAction* solid = m_addLayerMenu->addAction(tr("Solid Colour…"));
  solid->setObjectName(QStringLiteral("addSolidColourAction"));
  connect(solid, &QAction::triggered, this, &LayerTreeDock::addSolidColorLayer);
  if (m_packLayers.empty()) {
    return;
  }
  m_addLayerMenu->addSeparator();
  QMenu* packs = m_addLayerMenu->addMenu(tr("Data Packs"));
  packs->setObjectName(QStringLiteral("addPackLayerMenu"));
  for (const PackLayers& pack : m_packLayers) {
    QMenu* menu = packs->addMenu(pack.name);
    QAction* all = menu->addAction(tr("All Layers"));
    connect(all, &QAction::triggered, this,
            [this, pack]() { addPackCollection(pack); });
    menu->addSeparator();
    for (const LayerDefinition& definition : pack.layers) {
      QAction* action = menu->addAction(definition.name);
      connect(action, &QAction::triggered, this,
              [this, definition]() { addLayer(definition); });
    }
  }
}

void LayerTreeDock::setPackLayers(std::vector<PackLayers> packs)
{
  // The packs change rarely; the menu isn't rebuilt (and closed, if open)
  // for nothing.
  const bool same = std::equal(
      packs.begin(), packs.end(), m_packLayers.begin(), m_packLayers.end(),
      [](const PackLayers& a, const PackLayers& b) {
        return a.name == b.name && a.layers == b.layers;
      });
  if (same) {
    return;
  }
  m_packLayers = std::move(packs);
  rebuildAddLayerMenu();
}

void LayerTreeDock::addPackCollection(const PackLayers& pack)
{
  QModelIndex parent;
  int32_t row = 0;
  m_model->insertionPoint(m_view->currentIndex(), &parent, &row);
  const QModelIndex collection = m_model->addCollection(pack.name, parent, row);
  // The pack lists its layers bottom first, like the tree's draw order.
  for (const LayerDefinition& definition : pack.layers) {
    m_model->addLayer(definition, collection, 0);
  }
  m_view->expand(collection);
  m_view->setCurrentIndex(collection);
}

void LayerTreeDock::setGroupCompositingAvailable(bool available)
{
  m_compositingAvailable = available;
  retranslateUi();
}

void LayerTreeDock::updateControls()
{
  const QModelIndex current = m_view->currentIndex();
  const bool selected = current.isValid();
  // The project's entry stays.
  m_removeButton->setEnabled(
      selected &&
      !m_model->data(current, LayerTreeModel::IsProjectRootRole).toBool());
  m_opacitySlider->setEnabled(selected);
  const double opacity =
      selected ? m_model->data(current, LayerTreeModel::OpacityRole).toDouble()
               : 1.0;
  const int32_t percent = static_cast<int32_t>(std::lround(opacity * 100.0));
  {
    const QSignalBlocker blocker(m_opacitySlider);
    m_opacitySlider->setValue(percent);
  }
  m_opacityValue->setText(tr("%1 %").arg(QLocale().toString(percent)));
  const bool collection =
      selected &&
      m_model->data(current, LayerTreeModel::IsCollectionRole).toBool();
  m_compositeBox->setEnabled(collection);
  {
    const QSignalBlocker blocker(m_compositeBox);
    m_compositeBox->setChecked(
        collection &&
        m_model->data(current, LayerTreeModel::CompositeAsGroupRole).toBool());
  }
}

void LayerTreeDock::addLayer(const LayerDefinition& definition)
{
  QModelIndex parent;
  int32_t row = 0;
  m_model->insertionPoint(m_view->currentIndex(), &parent, &row);
  const QModelIndex added = m_model->addLayer(definition, parent, row);
  m_view->setCurrentIndex(added);
}

void LayerTreeDock::addSolidColorLayer()
{
  const QColor color = QColorDialog::getColor(QColor(255, 255, 255, 128), this,
                                              tr("Layer Colour"),
                                              QColorDialog::ShowAlphaChannel);
  if (!color.isValid()) {
    return;
  }
  LayerDefinition definition;
  definition.id = QStringLiteral("user:solid-") +
                  QUuid::createUuid().toString(QUuid::WithoutBraces);
  definition.origin = LayerOrigin::User;
  definition.type = LayerType::Imagery;
  definition.name = tr("Colour %1").arg(color.name(QColor::HexArgb));
  QJsonObject source;
  source.insert(QStringLiteral("kind"), QStringLiteral("solid"));
  source.insert(QStringLiteral("color"), color.name(QColor::HexArgb));
  source.insert(QStringLiteral("tileSize"), 64);
  definition.source = source;
  addLayer(definition);
}

void LayerTreeDock::addCollection()
{
  QModelIndex parent;
  int32_t row = 0;
  m_model->insertionPoint(m_view->currentIndex(), &parent, &row);
  const QModelIndex added =
      m_model->addCollection(tr("New Folder"), parent, row);
  m_view->setCurrentIndex(added);
  m_view->edit(added);
}

void LayerTreeDock::removeCurrent()
{
  m_model->removeNode(m_view->currentIndex());
  updateControls();
}

void LayerTreeDock::setOpacityPercent(int32_t percent)
{
  const QModelIndex current = m_view->currentIndex();
  if (current.isValid()) {
    m_model->setData(current, percent / 100.0, LayerTreeModel::OpacityRole);
  }
}

void LayerTreeDock::setCompositeAsGroup(bool composite)
{
  const QModelIndex current = m_view->currentIndex();
  if (current.isValid()) {
    m_model->setData(current, composite, LayerTreeModel::CompositeAsGroupRole);
  }
}

void LayerTreeDock::setTimeLookup(
    std::function<std::optional<LayerTime>(const QJsonObject&)> lookup)
{
  m_timeLookup = std::move(lookup);
}

void LayerTreeDock::setNodeActions(
    std::function<std::vector<QAction*>(const QModelIndex&, QObject*)> actions)
{
  m_nodeActions = std::move(actions);
}

void LayerTreeDock::setDoubleClickAction(
    std::function<bool(const QModelIndex&)> action)
{
  m_doubleClick = std::move(action);
}

void LayerTreeDock::setAddFolderAction(
    std::function<bool(const QModelIndex&)> action)
{
  m_addFolder = std::move(action);
}

QModelIndex LayerTreeDock::currentIndex() const
{
  return m_view->currentIndex();
}

void LayerTreeDock::setCurrentIndex(const QModelIndex& index)
{
  m_view->setCurrentIndex(index);
}

void LayerTreeDock::doubleClick(const QModelIndex& index)
{
  if (!m_doubleClick || !m_doubleClick(index)) {
    m_view->edit(index);
  }
}

bool LayerTreeDock::eventFilter(QObject* watched, QEvent* event)
{
  if (watched == m_view->viewport() &&
      event->type() == QEvent::MouseButtonDblClick && m_doubleClick) {
    const QMouseEvent* mouse = dynamic_cast<QMouseEvent*>(event);
    const QModelIndex index =
        mouse != nullptr ? m_view->indexAt(mouse->pos()) : QModelIndex();
    if (index.isValid() && m_doubleClick(index)) {
      return true; // done: not renamed
    }
  }
  return QDockWidget::eventFilter(watched, event);
}

QMenu* LayerTreeDock::contextMenu(const QModelIndex& index)
{
  if (!index.isValid()) {
    return nullptr;
  }
  if (m_contextMenu == nullptr) {
    m_contextMenu = new QMenu(this);
    m_contextMenu->setObjectName(QStringLiteral("layerContextMenu"));
  }
  // Actions made for the last menu go with it. clear() deletes those the
  // menu owns (their parent), so only what is left is deleted here:
  // deleting them again crashed in the event loop.
  m_contextMenu->clear();
  for (const QPointer<QAction>& old : m_contextActions) {
    if (old) {
      old->deleteLater();
    }
  }
  m_contextActions.clear();
  if (m_nodeActions) {
    for (QAction* action : m_nodeActions(index, m_contextMenu)) {
      m_contextActions.emplace_back(action);
      m_contextMenu->addAction(action);
    }
  }
  QMenu* time = timeMenu(index);
  if (time != nullptr) {
    m_contextMenu->addMenu(time);
  }
  // A folder where Add Folder would put one with this entry selected.
  if (!m_contextMenu->isEmpty()) {
    m_contextMenu->addSeparator();
  }
  QAction* addFolder = new QAction(tr("Add Folder"), m_contextMenu);
  addFolder->setObjectName(QStringLiteral("addTreeFolderAction"));
  m_contextActions.emplace_back(addFolder);
  const QPersistentModelIndex at(index);
  connect(addFolder, &QAction::triggered, this, [this, at]() {
    if (at.isValid()) {
      m_view->setCurrentIndex(at);
      if (m_addFolder && m_addFolder(at)) {
        return; // added where the entry is (in its KML document)
      }
    }
    addCollection();
  });
  m_contextMenu->addAction(addFolder);
  return m_contextMenu;
}

QMenu* LayerTreeDock::timeMenu(const QModelIndex& index)
{
  if (!index.isValid()) {
    return nullptr;
  }
  const LayerDefinition definition = m_model->layerDefinition(index);
  std::optional<LayerTime> time = LayerTime::fromSource(definition.source);
  if (!time && m_timeLookup) {
    time = m_timeLookup(definition.source);
  }
  if (!time || time->times().isEmpty()) {
    return nullptr;
  }
  const LayerTime current = *time;
  if (m_timeMenu == nullptr) {
    m_timeMenu = new QMenu(this);
    m_timeMenu->setObjectName(QStringLiteral("layerTimeMenu"));
  }
  m_timeMenu->clear();
  for (QActionGroup* old : m_timeMenu->findChildren<QActionGroup*>()) {
    delete old;
  }
  m_timeMenu->setTitle(tr("Time"));
  const QPersistentModelIndex layer(index);
  const std::function<void(const LayerTime&)> choose =
      [this, layer](const LayerTime& chosen) {
        if (!layer.isValid()) {
          return;
        }
        LayerDefinition changed = m_model->layerDefinition(layer);
        changed.source.insert(QStringLiteral("time"), chosen.toJson());
        m_model->setLayerDefinition(layer, changed);
      };
  QActionGroup* group = new QActionGroup(m_timeMenu);
  const std::function<QAction*(const QString&, LayerTime::Mode, const QString&)>
      add =
          [&](const QString& text, LayerTime::Mode mode, const QString& value) {
            QAction* action = m_timeMenu->addAction(text);
            action->setCheckable(true);
            action->setActionGroup(group);
            action->setChecked(
                current.mode == mode &&
                (mode != LayerTime::Mode::Fixed || current.value == value));
            LayerTime chosen = current;
            chosen.mode = mode;
            chosen.value = value;
            connect(action, &QAction::triggered, this,
                    [choose, chosen]() { choose(chosen); });
            return action;
          };
  add(tr("Follow the program's clock"), LayerTime::Mode::Clock, QString())
      ->setObjectName(QStringLiteral("timeFollowClockAction"));
  const TimeExtent extent = current.times();
  if (LayerTime::isMonthly(extent)) {
    add(tr("The clock's month, any year"), LayerTime::Mode::MonthOfYear,
        QString())
        ->setObjectName(QStringLiteral("timeMonthAction"));
  }
  m_timeMenu->addSeparator();
  // Its latest times (at most 24), latest first.
  for (const QDateTime& latest : extent.latest(24)) {
    const QString value = extent.format(latest);
    add(value, LayerTime::Mode::Fixed, value);
  }
  return m_timeMenu;
}

} // namespace ts
