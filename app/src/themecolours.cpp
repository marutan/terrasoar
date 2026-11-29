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
#include "themecolours.h"

#include <QPalette>

namespace ts
{

bool isDarkPalette(const QPalette& palette)
{
  return palette.color(QPalette::Window).lightness() < 128;
}

QColor errorTextColor(const QPalette& palette)
{
  return isDarkPalette(palette) ? QColor(0xff, 0x6e, 0x5e)
                                : QColor(0xc0, 0x39, 0x2b);
}

QColor warningTextColor(const QPalette& palette)
{
  return isDarkPalette(palette) ? QColor(0xff, 0xa0, 0x40)
                                : QColor(0xc0, 0x60, 0x00);
}

QString errorTextStyleSheet(const QPalette& palette)
{
  return QStringLiteral("color: %1;")
      .arg(errorTextColor(palette).name(QColor::HexRgb));
}

} // namespace ts
