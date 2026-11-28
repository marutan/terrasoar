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
 * The properties of a built-in vector layer (Shoreline, Land, Graticule):
 * its colours and line width.
 */
#ifndef TS_APP_VECTORPROPERTIESDIALOG_H
#define TS_APP_VECTORPROPERTIESDIALOG_H

#include <QColor>
#include <QDialog>

#include "ts/vector/vectorstyle.h"

class QDoubleSpinBox;
class QEvent;
class QLabel;
class QPushButton;

namespace ts
{

/**
 * The style of a built-in vector layer: its fill colour where it fills
 * (Land), its line colour and width where it draws lines (Shoreline, the
 * Graticule), as its default style does; Restore Defaults puts that back.
 *
 * @guithread
 */
class VectorPropertiesDialog : public QDialog
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(VectorPropertiesDialog)

public:
  /**
   * Creates the dialog for @p style, of the layer named @p name, whose
   * default style is @p defaults (which also says what it draws).
   */
  VectorPropertiesDialog(const VectorStyle& style, const VectorStyle& defaults,
                         QString name, QWidget* parent);

  /** Destroys it. */
  ~VectorPropertiesDialog() override;

  /** Returns the style chosen (the original's other members kept). */
  VectorStyle style() const;

  /** Returns true if it offers a fill colour. */
  bool hasFillControls() const { return m_fillButton != nullptr; }

  /** Returns true if it offers a line colour and width. */
  bool hasLineControls() const { return m_lineButton != nullptr; }

  /** Sets the fill colour, as choosing it would (for tests). */
  void setFillColor(const QColor& color);

  /** Sets the line colour, as choosing it would (for tests). */
  void setLineColor(const QColor& color);

  /** Returns the line width box (for tests); null without lines. */
  QDoubleSpinBox* widthBox() const { return m_width; }

  /** Puts the default style back, as Restore Defaults does. */
  void restoreDefaults();

protected:
  /** Re-applies all text on QEvent::LanguageChange. */
  void changeEvent(QEvent* event) override;

private:
  void retranslateUi();
  void chooseColor(QColor& color, const QString& title);
  void showColors();

  VectorStyle m_original;
  VectorStyle m_defaults;
  QString m_name;
  QColor m_fill;
  QColor m_line;
  QPushButton* m_fillButton = nullptr;
  QPushButton* m_lineButton = nullptr;
  QDoubleSpinBox* m_width = nullptr;
  QPushButton* m_restore = nullptr;
  QLabel* m_fillLabel = nullptr;
  QLabel* m_lineLabel = nullptr;
  QLabel* m_widthLabel = nullptr;
};

} // namespace ts

#endif // TS_APP_VECTORPROPERTIESDIALOG_H
