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
 * The properties of a tile layer, imagery or terrain: its name (and an
 * imagery layer's opacity), and where its tiles come from.
 */
#ifndef TS_APP_TILEPROPERTIESDIALOG_H
#define TS_APP_TILEPROPERTIESDIALOG_H

#include <QDialog>
#include <QString>

#include "ts/layers/layerdefinition.h"

class QEvent;
class QFormLayout;
class QGroupBox;
class QLabel;
class QLineEdit;
class QSpinBox;

namespace ts
{

/** What the Properties dialog of a tile layer starts with. */
struct TileProperties {
  /** The name in the layer list. */
  QString name;
  /** Its own opacity, 0 to 1 (not shown for terrain). */
  double opacity = 1.0;
  /** The layer: its source is described (not changed). */
  LayerDefinition definition;
  /** Whom to credit for the tiles; empty if nobody is named. */
  QString attribution;
  /** What is wrong with the source; empty when it works. */
  QString status;
};

/**
 * A tile layer's name, and an imagery layer's opacity, which the user can
 * change, and where its tiles come from (the service, its address, layer
 * and format, the file or the pack, a terrain layer's encoding and height
 * reference, whom to credit and whether it works), shown to read and copy.
 *
 * @guithread
 */
class TilePropertiesDialog : public QDialog
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(TilePropertiesDialog)

public:
  /** Creates the dialog for @p properties. */
  TilePropertiesDialog(TileProperties properties, QWidget* parent);

  /** Destroys it. */
  ~TilePropertiesDialog() override;

  /** Returns the name chosen (trimmed; the old name if left empty). */
  QString name() const;

  /** Returns the opacity chosen, 0 to 1. */
  double opacity() const;

  /** The name box. */
  QLineEdit* nameBox() const { return m_name; }

  /** The opacity box, in per cent. */
  QSpinBox* opacityBox() const { return m_opacity; }

  /**
   * Returns the text shown for the source's @p key: "type", "address",
   * "layer", "format", "projection", "zoom", "file", "dataset", "colour",
   * "encoding", "datum", "credit" or "status"; empty if it has no such
   * row.
   */
  QString sourceValue(const QString& key) const;

protected:
  /** Translates the texts again when the language changes. */
  void changeEvent(QEvent* event) override;

private:
  void retranslateUi();
  bool isElevation() const;
  static QString datumText(const QString& datum);
  void fillSource();
  void fillImagerySource();
  void fillElevationSource();
  void addSourceRow(const QString& key, const QString& label,
                    const QString& value);

  TileProperties m_properties;
  QLabel* m_nameLabel = nullptr;
  QLineEdit* m_name = nullptr;
  QLabel* m_opacityLabel = nullptr;
  QSpinBox* m_opacity = nullptr;
  QGroupBox* m_sourceBox = nullptr;
  QFormLayout* m_sourceForm = nullptr;
};

} // namespace ts

#endif // TS_APP_TILEPROPERTIESDIALOG_H
