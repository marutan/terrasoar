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
#include "tilepropertiesdialog.h"

#include <cmath>
#include <cstdint>
#include <utility>

#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFormLayout>
#include <QGroupBox>
#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QSpinBox>
#include <QStringList>
#include <QVBoxLayout>

namespace ts
{

namespace
{

/** The strings of the JSON array @p value, joined by commas. */
QString joined(const QJsonValue& value)
{
  QStringList parts;
  const QJsonArray array = value.toArray();
  // An index loop: QJsonArray's iterator yields QJsonValueConstRef on
  // Qt 6 and QJsonValue on Qt 5, so no range-for spelling suits both
  // (clang-tidy wants no conversion, clazy a reference).
  // NOLINTNEXTLINE(modernize-loop-convert)
  for (int32_t i = 0; i < array.size(); ++i) {
    const QString part = array.at(i).toString();
    if (!part.isEmpty()) {
      parts.append(part);
    }
  }
  return parts.join(QStringLiteral(", "));
}

/** The member @p key of @p source as text. */
QString text(const QJsonObject& source, const char* key)
{
  return source.value(QLatin1String(key)).toString();
}

} // namespace

TilePropertiesDialog::TilePropertiesDialog(TileProperties properties,
                                           QWidget* parent)
    : QDialog(parent), m_properties(std::move(properties)),
      m_nameLabel(new QLabel(this)), m_name(new QLineEdit(this)),
      m_opacityLabel(new QLabel(this)), m_opacity(new QSpinBox(this)),
      m_sourceBox(new QGroupBox(this)), m_sourceForm(new QFormLayout)
{
  setObjectName(QStringLiteral("tilePropertiesDialog"));
  m_name->setObjectName(QStringLiteral("tileLayerName"));
  m_name->setText(m_properties.name);
  m_opacity->setObjectName(QStringLiteral("tileLayerOpacity"));
  m_opacity->setRange(0, 100);
  m_opacity->setSingleStep(5);
  m_opacity->setValue(
      static_cast<int32_t>(std::lround(m_properties.opacity * 100.0)));
  m_sourceBox->setObjectName(QStringLiteral("tileSourceBox"));
  m_sourceBox->setLayout(m_sourceForm);
  QFormLayout* form = new QFormLayout;
  form->addRow(m_nameLabel, m_name);
  // Terrain is not faded: it has no opacity of its own.
  if (isElevation()) {
    m_opacityLabel->hide();
    m_opacity->hide();
  } else {
    form->addRow(m_opacityLabel, m_opacity);
  }
  QDialogButtonBox* buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  QVBoxLayout* layout = new QVBoxLayout(this);
  layout->addLayout(form);
  layout->addWidget(m_sourceBox);
  layout->addWidget(buttons);
  retranslateUi();
  resize(qMax(sizeHint().width(), 480), sizeHint().height());
}

TilePropertiesDialog::~TilePropertiesDialog() = default;

QString TilePropertiesDialog::name() const
{
  const QString typed = m_name->text().trimmed();
  return typed.isEmpty() ? m_properties.name : typed;
}

double TilePropertiesDialog::opacity() const
{
  return m_opacity->value() / 100.0;
}

QString TilePropertiesDialog::sourceValue(const QString& key) const
{
  const QLineEdit* value =
      m_sourceBox->findChild<QLineEdit*>(QStringLiteral("tileSource_") + key);
  return value == nullptr ? QString() : value->text();
}

void TilePropertiesDialog::changeEvent(QEvent* event)
{
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
  QDialog::changeEvent(event);
}

void TilePropertiesDialog::retranslateUi()
{
  setWindowTitle(tr("Properties of %1").arg(m_properties.name));
  m_nameLabel->setText(tr("&Name:"));
  m_nameLabel->setBuddy(m_name);
  m_name->setToolTip(tr("The layer's name in the layer list"));
  m_opacityLabel->setText(tr("&Opacity:"));
  m_opacityLabel->setBuddy(m_opacity);
  m_opacity->setSuffix(tr(" %"));
  m_opacity->setToolTip(
      tr("How much the layer covers what is below it: 0 % hides it, "
         "100 % covers it"));
  m_sourceBox->setTitle(tr("Source"));
  fillSource();
}

// The key names the box (for tests), the label and value are shown: each
// call passes a literal key and a tr() label, which are hard to swap.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
void TilePropertiesDialog::addSourceRow(const QString& key,
                                        const QString& label,
                                        const QString& value)
{
  if (value.isEmpty()) {
    return;
  }
  // Read-only boxes: long addresses scroll, and can be copied.
  QLineEdit* box = new QLineEdit(value, m_sourceBox);
  box->setObjectName(QStringLiteral("tileSource_") + key);
  box->setReadOnly(true);
  box->setCursorPosition(0);
  m_sourceForm->addRow(label, box);
}

bool TilePropertiesDialog::isElevation() const
{
  return m_properties.definition.type == LayerType::Elevation;
}

QString TilePropertiesDialog::datumText(const QString& datum)
{
  if (datum == QLatin1String("egm2008")) {
    return tr("Sea level, EGM2008");
  }
  if (datum == QLatin1String("egm96")) {
    return tr("Sea level, EGM96");
  }
  if (datum == QLatin1String("ellipsoid")) {
    return tr("WGS 84 ellipsoid");
  }
  return datum.isEmpty() ? QString() : tr("Sea level, %1").arg(datum);
}

void TilePropertiesDialog::fillElevationSource()
{
  const QJsonObject& source = m_properties.definition.source;
  const QString kind = text(source, "kind");
  const QString type = tr("Type:");
  const QString heights = tr("Heights from:");
  if (kind == QLatin1String("web")) {
    addSourceRow(QStringLiteral("type"), type, tr("Web terrain tiles"));
    addSourceRow(QStringLiteral("address"), tr("Address:"),
                 text(source, "url"));
    addSourceRow(QStringLiteral("encoding"), tr("Encoding:"),
                 text(source, "encoding") == QLatin1String("terrain-rgb")
                     ? tr("Terrain-RGB")
                     : tr("Terrarium"));
    addSourceRow(
        QStringLiteral("zoom"), tr("Zoom levels:"),
        tr("%1 to %2")
            .arg(QLocale().toString(0),
                 QLocale().toString(
                     source.value(QStringLiteral("maximumZoom")).toInt())));
    addSourceRow(QStringLiteral("datum"), heights,
                 datumText(text(source, "verticalDatum")));
  } else if (kind == QLatin1String("file")) {
    addSourceRow(QStringLiteral("type"), type, tr("Elevation file"));
    addSourceRow(QStringLiteral("file"), tr("File:"),
                 QDir::toNativeSeparators(text(source, "path")));
    addSourceRow(QStringLiteral("datum"), heights,
                 datumText(text(source, "verticalDatum")));
  } else {
    addSourceRow(QStringLiteral("type"), type, tr("Data pack"));
    addSourceRow(QStringLiteral("dataset"), tr("Dataset:"),
                 text(source, "dataset"));
  }
}

void TilePropertiesDialog::fillSource()
{
  while (m_sourceForm->rowCount() > 0) {
    m_sourceForm->removeRow(0);
  }
  if (isElevation()) {
    fillElevationSource();
  } else {
    fillImagerySource();
  }
  addSourceRow(QStringLiteral("credit"), tr("Credit:"),
               m_properties.attribution);
  addSourceRow(QStringLiteral("status"), tr("Problem:"), m_properties.status);
  m_sourceBox->setVisible(m_sourceForm->rowCount() > 0);
}

void TilePropertiesDialog::fillImagerySource()
{
  const QJsonObject& source = m_properties.definition.source;
  const QString kind = text(source, "kind");
  const QString type = tr("Type:");
  const QString address = tr("Address:");
  const QString format = tr("Format:");
  const QString projection = tr("Projection:");
  if (kind == QLatin1String("wms")) {
    addSourceRow(QStringLiteral("type"), type, tr("WMS service"));
    addSourceRow(QStringLiteral("address"), address, text(source, "url"));
    addSourceRow(QStringLiteral("layer"), tr("Layers:"),
                 joined(source.value(QStringLiteral("layers"))));
    addSourceRow(QStringLiteral("format"), format, text(source, "format"));
    addSourceRow(QStringLiteral("projection"), projection, text(source, "crs"));
  } else if (kind == QLatin1String("wmts")) {
    addSourceRow(QStringLiteral("type"), type, tr("WMTS service"));
    const QString url = text(source, "url");
    addSourceRow(QStringLiteral("address"), address,
                 url.isEmpty() ? text(source, "template") : url);
    addSourceRow(QStringLiteral("layer"), tr("Layer:"), text(source, "layer"));
    addSourceRow(QStringLiteral("format"), format, text(source, "format"));
    addSourceRow(QStringLiteral("projection"), projection, text(source, "crs"));
  } else if (kind == QLatin1String("xyz")) {
    const bool tms = source.value(QStringLiteral("tms")).toBool();
    addSourceRow(QStringLiteral("type"), type,
                 tms ? tr("TMS tile service") : tr("XYZ tile service"));
    addSourceRow(QStringLiteral("address"), address, text(source, "template"));
    addSourceRow(
        QStringLiteral("zoom"), tr("Zoom levels:"),
        tr("%1 to %2")
            .arg(QLocale().toString(
                     source.value(QStringLiteral("minZoom")).toInt()),
                 QLocale().toString(
                     source.value(QStringLiteral("maxZoom")).toInt(19))));
    addSourceRow(QStringLiteral("format"), format, text(source, "format"));
  } else if (kind == QLatin1String("file") ||
             kind == QLatin1String("kmloverlay")) {
    addSourceRow(QStringLiteral("type"), type,
                 kind == QLatin1String("file") ? tr("Imagery file")
                                               : tr("KML ground overlay"));
    addSourceRow(QStringLiteral("file"), tr("File:"),
                 QDir::toNativeSeparators(text(source, "path")));
  } else if (kind == QLatin1String("basepack")) {
    addSourceRow(QStringLiteral("type"), type, tr("Data pack"));
    addSourceRow(QStringLiteral("dataset"), tr("Dataset:"),
                 text(source, "dataset"));
  } else if (kind == QLatin1String("solid")) {
    addSourceRow(QStringLiteral("type"), type, tr("Solid colour"));
    addSourceRow(QStringLiteral("colour"), tr("Colour:"),
                 text(source, "color"));
  } else if (kind == QLatin1String("checkerboard")) {
    addSourceRow(QStringLiteral("type"), type, tr("Test pattern"));
  } else {
    addSourceRow(QStringLiteral("type"), type, kind);
  }
}

} // namespace ts
