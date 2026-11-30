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
 * The properties of a day-and-night layer: how dark its night side is.
 */
#ifndef TS_APP_NIGHTPROPERTIESDIALOG_H
#define TS_APP_NIGHTPROPERTIESDIALOG_H

#include <QDialog>
#include <QString>

class QEvent;
class QLabel;
class QSpinBox;

namespace ts
{

/**
 * The night side's opacity of a day-and-night layer, 0 % (none) to 100 %
 * (black); Restore Defaults puts back 60 %.
 *
 * @guithread
 */
class NightPropertiesDialog : public QDialog
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(NightPropertiesDialog)

public:
  /** Creates the dialog for @p opacity (0 to 1), of the layer @p name. */
  NightPropertiesDialog(double opacity, QString name, QWidget* parent);

  /** Destroys it. */
  ~NightPropertiesDialog() override;

  /** Returns the opacity chosen, 0 to 1. */
  double opacity() const;

  /** The night side's opacity by default. */
  static constexpr double defaultOpacity = 0.6;

protected:
  /** Translates the texts again when the language changes. */
  void changeEvent(QEvent* event) override;

private:
  void retranslateUi();

  QString m_name;
  QLabel* m_opacityLabel = nullptr;
  QSpinBox* m_opacity = nullptr;
  QLabel* m_note = nullptr;
};

} // namespace ts

#endif // TS_APP_NIGHTPROPERTIESDIALOG_H
