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
#include "drawnicons.h"

#include <algorithm>
#include <cstdint>

#include <QColor>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPointF>
#include <QPolygonF>
#include <QRectF>
#include <QVector>

namespace ts
{

namespace
{

/** The point at fractions @p fx across and @p fy down @p box. */
QPointF at(const QRectF& box, qreal fx, qreal fy)
{
  return QPointF(box.left() + fx * box.width(), box.top() + fy * box.height());
}

/**
 * A triangle filled in the pen's colour, its upright side at @p baseX and
 * its point at @p tipX (fractions across @p box), as tall as the box's
 * middle three quarters.
 */
void drawTriangle(QPainter& painter, const QRectF& box, qreal baseX, qreal tipX)
{
  painter.setBrush(painter.pen().color());
  painter.drawPolygon(QPolygonF(QVector<QPointF>{
      at(box, baseX, 0.12), at(box, tipX, 0.5), at(box, baseX, 0.88)}));
}

} // namespace

QIcon drawnIcon(const QColor& colour,
                const std::function<void(QPainter&, const QRectF&)>& draw)
{
  QIcon icon;
  for (const int32_t size : {16, 22, 24, 32, 48, 64}) {
    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing);
    const qreal pen = std::max(1.0, size / 16.0);
    painter.setPen(QPen(colour, pen));
    const qreal inset = pen / 2.0 + size / 32.0;
    draw(painter, QRectF(inset, inset, size - 2.0 * inset, size - 2.0 * inset));
    painter.end();
    icon.addPixmap(pixmap);
  }
  return icon;
}

QIcon playIcon(const QColor& colour)
{
  return drawnIcon(colour, [](QPainter& painter, const QRectF& box) {
    drawTriangle(painter, box, 0.2, 0.9);
  });
}

QIcon pauseIcon(const QColor& colour)
{
  return drawnIcon(colour, [](QPainter& painter, const QRectF& box) {
    painter.setBrush(painter.pen().color());
    painter.drawRect(QRectF(at(box, 0.2, 0.12), at(box, 0.4, 0.88)));
    painter.drawRect(QRectF(at(box, 0.6, 0.12), at(box, 0.8, 0.88)));
  });
}

QIcon seekBackwardIcon(const QColor& colour)
{
  return drawnIcon(colour, [](QPainter& painter, const QRectF& box) {
    drawTriangle(painter, box, 0.5, 0.05);
    drawTriangle(painter, box, 0.95, 0.5);
  });
}

QIcon seekForwardIcon(const QColor& colour)
{
  return drawnIcon(colour, [](QPainter& painter, const QRectF& box) {
    drawTriangle(painter, box, 0.05, 0.5);
    drawTriangle(painter, box, 0.5, 0.95);
  });
}

} // namespace ts
