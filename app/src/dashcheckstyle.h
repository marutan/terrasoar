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
 * The layer tree's style: the application's, with a dash in the check box
 * of a collection that is partly on.
 */
#ifndef TS_APP_DASHCHECKSTYLE_H
#define TS_APP_DASHCHECKSTYLE_H

#include <QProxyStyle>

class QObject;
class QPainter;
class QStyleOption;
class QWidget;

namespace ts
{

/**
 * The application's style, but a collection whose entries are some on and
 * some off shows a dash in its box (some styles fill the box instead).
 *
 * @guithread
 */
class DashCheckStyle : public QProxyStyle
{
  Q_OBJECT
  Q_DISABLE_COPY_MOVE(DashCheckStyle)

public:
  /** Creates the style, owned by @p parent (which must outlive its users). */
  explicit DashCheckStyle(QObject* parent);

  /** Destroys it. */
  ~DashCheckStyle() override;

  /** Draws an item view's check box with a dash for "some". */
  void drawPrimitive(PrimitiveElement element, const QStyleOption* option,
                     QPainter* painter,
                     const QWidget* widget = nullptr) const override;
};

} // namespace ts

#endif // TS_APP_DASHCHECKSTYLE_H
