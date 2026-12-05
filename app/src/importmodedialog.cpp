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

#include "importmodedialog.h"

#include <utility>

#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QLabel>
#include <QLocale>
#include <QRadioButton>
#include <QVBoxLayout>

namespace ts
{

ImportModeDialog::ImportModeDialog(QString path, int64_t bytes, QWidget* parent)
    : QDialog(parent), m_path(std::move(path)), m_bytes(bytes),
      m_question(new QLabel(this)), m_copy(new QRadioButton(this)),
      m_link(new QRadioButton(this))
{
  setObjectName(QStringLiteral("importModeDialog"));
  m_copy->setObjectName(QStringLiteral("importCopy"));
  m_link->setObjectName(QStringLiteral("importLink"));
  m_question->setWordWrap(true);
  QDialogButtonBox* buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  QVBoxLayout* layout = new QVBoxLayout(this);
  layout->addWidget(m_question);
  layout->addWidget(m_copy);
  layout->addWidget(m_link);
  layout->addWidget(buttons);
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  setCopy(bytes <= linkAboveBytes);
  retranslateUi();
}

ImportModeDialog::~ImportModeDialog() = default;

bool ImportModeDialog::copy() const
{
  return m_copy->isChecked();
}

void ImportModeDialog::setCopy(bool copy)
{
  (copy ? m_copy : m_link)->setChecked(true);
}

void ImportModeDialog::changeEvent(QEvent* event)
{
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
  QDialog::changeEvent(event);
}

void ImportModeDialog::retranslateUi()
{
  setWindowTitle(tr("Add to the Project"));
  m_question->setText(
      tr("How does %1 (%2) become part of the project?")
          .arg(QDir::toNativeSeparators(QFileInfo(m_path).fileName()),
               QLocale().formattedDataSize(m_bytes)));
  m_copy->setText(tr("&Copy it into the project: the project keeps it, "
                     "whatever happens to the file"));
  m_link->setText(tr("&Link to it where it is: nothing is copied, and the "
                     "project needs the file to stay there"));
}

} // namespace ts
