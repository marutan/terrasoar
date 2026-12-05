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
 * Asks whether a file added to a project is copied into it or linked.
 */
#ifndef TS_APP_IMPORTMODEDIALOG_H
#define TS_APP_IMPORTMODEDIALOG_H

#include <cstdint>

#include <QDialog>
#include <QString>

class QEvent;
class QLabel;
class QRadioButton;

namespace ts
{

/**
 * Asks how a data file (imagery, elevation, a recording, element sets)
 * becomes part of the project: **copied** into it, so the project owns it
 * whatever happens to the file, or **linked** where it is, read only. A
 * file larger than linkAboveBytes starts with Link chosen, else Copy.
 *
 * @guithread
 */
class ImportModeDialog : public QDialog
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(ImportModeDialog)

public:
  /** Above this size Link is chosen at first (1 GB). */
  static constexpr int64_t linkAboveBytes = int64_t{1} << 30;

  /** Asks about the file @p path, @p bytes large with its sidecars. */
  ImportModeDialog(QString path, int64_t bytes, QWidget* parent);

  /** Destroys it. */
  ~ImportModeDialog() override;

  /** Returns true if Copy is chosen, false for Link. */
  bool copy() const;

  /** Chooses Copy (true) or Link. */
  void setCopy(bool copy);

protected:
  /** Translates the texts again when the language changes. */
  void changeEvent(QEvent* event) override;

private:
  void retranslateUi();

  QString m_path;
  int64_t m_bytes;
  QLabel* m_question = nullptr;
  QRadioButton* m_copy = nullptr;
  QRadioButton* m_link = nullptr;
};

} // namespace ts

#endif // TS_APP_IMPORTMODEDIALOG_H
