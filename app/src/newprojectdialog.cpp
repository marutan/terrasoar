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

#include "newprojectdialog.h"

#include <utility>

#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "ts/project/projectstore.h"

namespace ts
{

// The title, then what the boxes start with, as named.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
NewProjectDialog::NewProjectDialog(QString title, const QString& name,
                                   const QString& location, QWidget* parent)
    : QDialog(parent), m_title(std::move(title)), m_nameLabel(new QLabel(this)),
      m_name(new QLineEdit(name, this)), m_locationLabel(new QLabel(this)),
      m_location(new QLineEdit(QDir::toNativeSeparators(location), this)),
      m_browse(new QPushButton(this)), m_result(new QLabel(this)),
      m_buttons(new QDialogButtonBox(
          QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this))
{
  setObjectName(QStringLiteral("newProjectDialog"));
  m_name->setObjectName(QStringLiteral("projectName"));
  m_location->setObjectName(QStringLiteral("projectLocation"));
  m_browse->setObjectName(QStringLiteral("projectBrowse"));
  m_result->setObjectName(QStringLiteral("projectFolder"));
  m_result->setWordWrap(true);
  m_result->setTextInteractionFlags(Qt::TextSelectableByMouse);
  m_nameLabel->setBuddy(m_name);
  m_locationLabel->setBuddy(m_location);
  m_name->setMinimumWidth(fontMetrics().averageCharWidth() * 40);
  QGridLayout* grid = new QGridLayout;
  grid->addWidget(m_nameLabel, 0, 0);
  grid->addWidget(m_name, 0, 1, 1, 2);
  grid->addWidget(m_locationLabel, 1, 0);
  grid->addWidget(m_location, 1, 1);
  grid->addWidget(m_browse, 1, 2);
  QVBoxLayout* layout = new QVBoxLayout(this);
  layout->addLayout(grid);
  layout->addWidget(m_result);
  layout->addWidget(m_buttons);
  connect(m_buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(m_buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(m_name, &QLineEdit::textChanged, this, &NewProjectDialog::check);
  connect(m_location, &QLineEdit::textChanged, this, &NewProjectDialog::check);
  connect(m_browse, &QPushButton::clicked, this, &NewProjectDialog::browse);
  retranslateUi();
  m_name->selectAll();
  m_name->setFocus();
}

NewProjectDialog::~NewProjectDialog() = default;

QString NewProjectDialog::name() const
{
  return m_name->text().trimmed();
}

QString NewProjectDialog::location() const
{
  return QDir::cleanPath(
      QDir::fromNativeSeparators(m_location->text().trimmed()));
}

QPushButton* NewProjectDialog::okButton() const
{
  return m_buttons->button(QDialogButtonBox::Ok);
}

void NewProjectDialog::changeEvent(QEvent* event)
{
  if (event->type() == QEvent::LanguageChange) {
    retranslateUi();
  }
  QDialog::changeEvent(event);
}

void NewProjectDialog::retranslateUi()
{
  setWindowTitle(m_title);
  m_nameLabel->setText(tr("&Name:"));
  m_locationLabel->setText(tr("&Location:"));
  m_browse->setText(tr("&Browse…"));
  check();
}

void NewProjectDialog::check()
{
  m_problem.clear();
  const QString folder =
      QDir(location()).filePath(ProjectStore::diskName(name()));
  if (name().isEmpty()) {
    m_problem = tr("Type a name for the project.");
  } else if (location().isEmpty() || !QDir::isAbsolutePath(location())) {
    m_problem = tr("Choose the folder the project goes in.");
  } else if (!ProjectStore::containingProject(location()).isEmpty()) {
    m_problem = tr("That folder is inside another project. Projects can't "
                   "be inside each other.");
  } else if (QFileInfo::exists(folder) &&
             !QDir(folder).isEmpty(QDir::AllEntries | QDir::Hidden |
                                   QDir::NoDotAndDotDot)) {
    m_problem = tr("%1 already exists and isn't empty.")
                    .arg(QDir::toNativeSeparators(folder));
  }
  m_result->setText(m_problem.isEmpty()
                        ? tr("The project will be the folder %1.")
                              .arg(QDir::toNativeSeparators(folder))
                        : m_problem);
  okButton()->setEnabled(m_problem.isEmpty());
}

void NewProjectDialog::browse()
{
  const QString chosen = QFileDialog::getExistingDirectory(
      this, tr("Where the Project Goes"), location());
  if (!chosen.isEmpty()) {
    m_location->setText(QDir::toNativeSeparators(chosen));
  }
}

} // namespace ts
