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
 * Asks for a new project's name and the folder it goes in.
 */
#ifndef TS_APP_NEWPROJECTDIALOG_H
#define TS_APP_NEWPROJECTDIALOG_H

#include <QDialog>
#include <QString>

class QDialogButtonBox;
class QEvent;
class QLabel;
class QLineEdit;
class QPushButton;

namespace ts
{

/**
 * Asks for a project's name and the folder it is made in (New Project,
 * Save Copy of Project As, a folder saved as a project). Shows the
 * folder the project will be, and accepts only a name that isn't empty
 * and a place that isn't inside another project.
 *
 * @guithread
 */
class NewProjectDialog : public QDialog
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(NewProjectDialog)

public:
  /**
   * Creates the dialog titled @p title, suggesting @p name in the folder
   * @p location.
   */
  NewProjectDialog(QString title, const QString& name, const QString& location,
                   QWidget* parent);

  /** Destroys it. */
  ~NewProjectDialog() override;

  /** Returns the name typed, trimmed. */
  QString name() const;

  /** Returns the folder the project is made in. */
  QString location() const;

  /** The name box. */
  QLineEdit* nameBox() const { return m_name; }

  /** The location box. */
  QLineEdit* locationBox() const { return m_location; }

  /** The OK button. */
  QPushButton* okButton() const;

  /** Returns why OK is off (empty when it is on). */
  QString problem() const { return m_problem; }

protected:
  /** Translates the texts again when the language changes. */
  void changeEvent(QEvent* event) override;

private:
  void retranslateUi();
  void check();
  void browse();

  QString m_title;
  QString m_problem;
  QLabel* m_nameLabel = nullptr;
  QLineEdit* m_name = nullptr;
  QLabel* m_locationLabel = nullptr;
  QLineEdit* m_location = nullptr;
  QPushButton* m_browse = nullptr;
  QLabel* m_result = nullptr;
  QDialogButtonBox* m_buttons = nullptr;
};

} // namespace ts

#endif // TS_APP_NEWPROJECTDIALOG_H
