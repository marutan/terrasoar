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
#include "vectorpropertiesdialog.h"

#include <array>
#include <utility>

#include <QColorDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>

namespace ts
{

// The style and the default style: told apart by name at every caller.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
VectorPropertiesDialog::VectorPropertiesDialog(const VectorStyle& style,
                                               const VectorStyle& defaults,
                                               QString name, QWidget* parent)
    : QDialog(parent), m_original(style), m_defaults(defaults),
      m_name(std::move(name)), m_fill(style.fill), m_line(style.outline)
{
  setObjectName(QStringLiteral("vectorPropertiesDialog"));
  QFormLayout* form = new QFormLayout;
  // What the layer draws by default is what can be changed: a fill
  // (Land), lines (Shoreline, the Graticule).
  if (defaults.hasFill()) {
    m_fillLabel = new QLabel(this);
    m_fillButton = new QPushButton(this);
    m_fillButton->setObjectName(QStringLiteral("vectorFillColor"));
    connect(m_fillButton, &QPushButton::clicked, this,
            [this]() { chooseColor(m_fill, tr("Fill Colour of %1")); });
    form->addRow(m_fillLabel, m_fillButton);
  }
  if (defaults.hasOutline()) {
    m_lineLabel = new QLabel(this);
    m_lineButton = new QPushButton(this);
    m_lineButton->setObjectName(QStringLiteral("vectorLineColor"));
    connect(m_lineButton, &QPushButton::clicked, this,
            [this]() { chooseColor(m_line, tr("Line Colour of %1")); });
    form->addRow(m_lineLabel, m_lineButton);
    m_widthLabel = new QLabel(this);
    m_width = new QDoubleSpinBox(this);
    m_width->setObjectName(QStringLiteral("vectorLineWidth"));
    m_width->setRange(0.5, 10.0);
    m_width->setDecimals(1);
    m_width->setSingleStep(0.1);
    m_width->setValue(style.outlineWidthPx);
    form->addRow(m_widthLabel, m_width);
  }
  QDialogButtonBox* buttons =
      new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel |
                               QDialogButtonBox::RestoreDefaults,
                           this);
  m_restore = buttons->button(QDialogButtonBox::RestoreDefaults);
  connect(m_restore, &QPushButton::clicked, this,
          &VectorPropertiesDialog::restoreDefaults);
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  QVBoxLayout* layout = new QVBoxLayout(this);
  layout->addLayout(form);
  layout->addWidget(buttons);
  showColors();
  retranslateUi();
}

VectorPropertiesDialog::~VectorPropertiesDialog() = default;

VectorStyle VectorPropertiesDialog::style() const
{
  VectorStyle style = m_original;
  if (m_fillButton != nullptr) {
    style.fill = m_fill;
  }
  if (m_lineButton != nullptr) {
    style.outline = m_line;
    style.outlineWidthPx = m_width->value();
  }
  return style;
}

void VectorPropertiesDialog::setFillColor(const QColor& color)
{
  m_fill = color;
  showColors();
}

void VectorPropertiesDialog::setLineColor(const QColor& color)
{
  m_line = color;
  showColors();
}

void VectorPropertiesDialog::restoreDefaults()
{
  m_fill = m_defaults.fill;
  m_line = m_defaults.outline;
  if (m_width != nullptr) {
    m_width->setValue(m_defaults.outlineWidthPx);
  }
  showColors();
}

void VectorPropertiesDialog::chooseColor(QColor& color, const QString& title)
{
  const QColor chosen = QColorDialog::getColor(color, this, title.arg(m_name),
                                               QColorDialog::ShowAlphaChannel);
  if (chosen.isValid()) {
    color = chosen;
    showColors();
  }
}

void VectorPropertiesDialog::showColors()
{
  const std::array<std::pair<QPushButton*, QColor>, 2> swatches = {
      {{m_fillButton, m_fill}, {m_lineButton, m_line}}};
  for (const std::pair<QPushButton*, QColor>& swatch : swatches) {
    if (swatch.first == nullptr) {
      continue;
    }
    QPixmap pixmap(32, 16);
    pixmap.fill(swatch.second);
    swatch.first->setIcon(QIcon(pixmap));
    swatch.first->setText(swatch.second.name(QColor::HexArgb));
  }
}

void VectorPropertiesDialog::changeEvent(QEvent* event)
{
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
  QDialog::changeEvent(event);
}

void VectorPropertiesDialog::retranslateUi()
{
  setWindowTitle(tr("Properties of %1").arg(m_name));
  if (m_fillLabel != nullptr) {
    m_fillLabel->setText(tr("&Fill colour:"));
    m_fillLabel->setBuddy(m_fillButton);
  }
  if (m_lineLabel != nullptr) {
    m_lineLabel->setText(tr("&Line colour:"));
    m_lineLabel->setBuddy(m_lineButton);
    m_widthLabel->setText(tr("Line &width:"));
    m_widthLabel->setBuddy(m_width);
    m_width->setSuffix(tr(" px"));
  }
}

} // namespace ts
