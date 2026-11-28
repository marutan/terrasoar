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
#include "dashcheckstyle.h"

#include <algorithm>
#include <cstdint>

#include <QPainter>
#include <QStyleOption>
#include <QWidget>

namespace ts
{

DashCheckStyle::DashCheckStyle(QObject* parent)
{
  setParent(parent);
}

DashCheckStyle::~DashCheckStyle() = default;

void DashCheckStyle::drawPrimitive(PrimitiveElement element,
                                   const QStyleOption* option,
                                   QPainter* painter,
                                   const QWidget* widget) const
{
  if (element != PE_IndicatorItemViewItemCheck ||
      !option->state.testFlag(State_NoChange)) {
    QProxyStyle::drawPrimitive(element, option, painter, widget);
    return;
  }
  // The empty box, then the dash across its middle.
  QStyleOptionViewItem empty;
  if (const QStyleOptionViewItem* item =
          qstyleoption_cast<const QStyleOptionViewItem*>(option)) {
    empty = *item;
  } else {
    empty.QStyleOption::operator=(*option);
  }
  empty.state &= ~State_NoChange;
  empty.state |= State_Off;
  QProxyStyle::drawPrimitive(element, &empty, painter, widget);
  const QRect box = option->rect;
  const int32_t thickness = std::max(2, box.height() / 7);
  const int32_t length = std::max(4, box.width() / 2);
  const QRect dash(box.center().x() - length / 2 + 1,
                   box.center().y() - thickness / 2 + 1, length, thickness);
  painter->fillRect(dash,
                    option->palette.color(option->state.testFlag(State_Enabled)
                                              ? QPalette::Active
                                              : QPalette::Disabled,
                                          QPalette::Text));
}

} // namespace ts
