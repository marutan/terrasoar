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
 * Colours for text that must stand out, chosen to suit the program's
 * theme, light or dark.
 */
#ifndef TS_APP_THEMECOLOURS_H
#define TS_APP_THEMECOLOURS_H

#include <QColor>
#include <QString>

class QPalette;

namespace ts
{

/** Returns true if @p palette is dark (light text on a dark window). */
bool isDarkPalette(const QPalette& palette);

/**
 * Returns the red for error messages: a deep red on a light window, a
 * lighter one on a dark window so it stays easy to read.
 */
QColor errorTextColor(const QPalette& palette);

/**
 * Returns the orange for warnings: a deep orange on a light window, a
 * lighter one on a dark window.
 */
QColor warningTextColor(const QPalette& palette);

/** Returns a style sheet colouring a label's text errorTextColor(). */
QString errorTextStyleSheet(const QPalette& palette);

} // namespace ts

#endif // TS_APP_THEMECOLOURS_H
