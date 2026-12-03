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
 * Icons drawn in a given colour, normally the palette's button text, so
 * they suit the program's theme, light or dark.
 */
#ifndef TS_APP_DRAWNICONS_H
#define TS_APP_DRAWNICONS_H

#include <functional>

#include <QIcon>

class QColor;
class QPainter;
class QRectF;

namespace ts
{

/**
 * An icon drawn by @p draw in @p colour at each toolbar size, so it is sharp
 * at any scale and fits the style's light or dark text. @p draw is given
 * the painter, its pen already set, and the square to draw in, inset by
 * half the pen and a little more.
 */
QIcon drawnIcon(const QColor& colour,
                const std::function<void(QPainter&, const QRectF&)>& draw);

/** Play: a triangle pointing right, filled in @p colour. */
QIcon playIcon(const QColor& colour);

/** Pause: two upright bars, filled in @p colour. */
QIcon pauseIcon(const QColor& colour);

/** Step back: two triangles pointing left, filled in @p colour. */
QIcon seekBackwardIcon(const QColor& colour);

/** Step forward: two triangles pointing right, filled in @p colour. */
QIcon seekForwardIcon(const QColor& colour);

} // namespace ts

#endif // TS_APP_DRAWNICONS_H
