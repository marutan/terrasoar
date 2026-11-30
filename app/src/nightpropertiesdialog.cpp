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
#include "nightpropertiesdialog.h"

#include <cmath>
#include <cstdint>
#include <utility>

#include <QDialogButtonBox>
#include <QEvent>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace ts
{

NightPropertiesDialog::NightPropertiesDialog(double opacity, QString name,
                                             QWidget* parent)
    : QDialog(parent), m_name(std::move(name)),
      m_opacityLabel(new QLabel(this)), m_opacity(new QSpinBox(this)),
      m_note(new QLabel(this))
{
  setObjectName(QStringLiteral("nightPropertiesDialog"));
  m_opacity->setObjectName(QStringLiteral("nightOpacity"));
  m_opacity->setRange(0, 100);
  m_opacity->setSingleStep(5);
  m_opacity->setValue(static_cast<int32_t>(std::lround(opacity * 100.0)));
  m_note->setWordWrap(true);
  QFormLayout* form = new QFormLayout;
  form->addRow(m_opacityLabel, m_opacity);
  QDialogButtonBox* buttons =
      new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel |
                               QDialogButtonBox::RestoreDefaults,
                           this);
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(buttons->button(QDialogButtonBox::RestoreDefaults),
          &QPushButton::clicked, this, [this]() {
            m_opacity->setValue(
                static_cast<int32_t>(std::lround(defaultOpacity * 100.0)));
          });
  QVBoxLayout* layout = new QVBoxLayout(this);
  layout->addLayout(form);
  layout->addWidget(m_note);
  layout->addWidget(buttons);
  retranslateUi();
}

NightPropertiesDialog::~NightPropertiesDialog() = default;

double NightPropertiesDialog::opacity() const
{
  return m_opacity->value() / 100.0;
}

void NightPropertiesDialog::changeEvent(QEvent* event)
{
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
  QDialog::changeEvent(event);
}

void NightPropertiesDialog::retranslateUi()
{
  setWindowTitle(tr("Properties of %1").arg(m_name));
  m_opacityLabel->setText(tr("&Night side opacity:"));
  m_opacityLabel->setBuddy(m_opacity);
  m_opacity->setSuffix(tr(" %"));
  m_opacity->setToolTip(
      tr("How dark the night is: 0 % leaves it as by day, 100 % makes it "
         "black"));
  m_note->setText(
      tr("The night side follows the program's clock. It darkens from "
         "sunset, through twilight, to this opacity where the Sun is 12° "
         "below the horizon."));
}

} // namespace ts
