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
 * Choosing the projection a ground overlay's picture is drawn in.
 */
#ifndef TS_APP_PICTUREPROJECTION_H
#define TS_APP_PICTUREPROJECTION_H

#include <QDialog>
#include <QString>
#include <QWidget>

class QLabel;
class QLineEdit;
class QRadioButton;

namespace ts
{

/**
 * Picks a picture's projection (KmlFeature::pictureCrs): Web Mercator (as
 * web maps and their screenshots are), longitude and latitude (as KML's
 * own pictures are), or another CRS by its EPSG code.
 *
 * @guithread
 */
class PictureProjectionChooser : public QWidget
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(PictureProjectionChooser)

public:
  /** Shows @p crs chosen ("" longitude and latitude, "EPSG:3857", …). */
  explicit PictureProjectionChooser(const QString& crs, QWidget* parent);
  ~PictureProjectionChooser() override;

  /** Returns the CRS chosen: empty for longitude and latitude. */
  QString crs() const;

  /** Returns true if the choice can be drawn (a known EPSG code). */
  bool isAcceptable() const;

signals:
  /** The choice changed. */
  void changed();

private:
  void update();

  QRadioButton* m_webMercator = nullptr;
  QRadioButton* m_geographic = nullptr;
  QRadioButton* m_other = nullptr;
  QLineEdit* m_code = nullptr;
  QLabel* m_status = nullptr;
};

/**
 * Asks which projection a new ground overlay's picture is in.
 *
 * @guithread
 */
class PictureProjectionDialog : public QDialog
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(PictureProjectionDialog)

public:
  /** For the picture at @p picture, offering @p crs first. */
  PictureProjectionDialog(const QString& picture, const QString& crs,
                          QWidget* parent);
  ~PictureProjectionDialog() override;

  /** Returns the CRS chosen: empty for longitude and latitude. */
  QString crs() const;

  /** The last choice, remembered between runs ("EPSG:3857" at first). */
  static QString lastCrs();

  /** Remembers @p crs as the last choice. */
  static void setLastCrs(const QString& crs);

private:
  PictureProjectionChooser* m_chooser = nullptr;
};

} // namespace ts

#endif // TS_APP_PICTUREPROJECTION_H
