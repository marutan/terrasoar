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

#include "projectautosaver.h"

#include <utility>

namespace ts
{

ProjectAutosaver::ProjectAutosaver(std::function<bool()> save, QObject* parent)
    : QObject(parent), m_save(std::move(save))
{
  m_dataTimer.setSingleShot(true);
  m_dataTimer.setInterval(dataDelayMs);
  m_viewTimer.setSingleShot(true);
  m_viewTimer.setInterval(viewDelayMs);
  connect(&m_dataTimer, &QTimer::timeout, this, &ProjectAutosaver::save);
  connect(&m_viewTimer, &QTimer::timeout, this, &ProjectAutosaver::save);
}

void ProjectAutosaver::dataChanged()
{
  if (!m_suspended) {
    // Restarted at each change: a run of changes is saved once.
    m_dataTimer.start();
  }
}

void ProjectAutosaver::viewChanged()
{
  // Not restarted: a camera moving all the time is still saved now and
  // then.
  if (!m_suspended && !m_viewTimer.isActive()) {
    m_viewTimer.start();
  }
}

bool ProjectAutosaver::flush()
{
  if (!isPending()) {
    return true;
  }
  m_dataTimer.stop();
  m_viewTimer.stop();
  ++m_saves;
  return m_save();
}

void ProjectAutosaver::discard()
{
  m_dataTimer.stop();
  m_viewTimer.stop();
}

void ProjectAutosaver::save()
{
  // One save writes everything: whatever else was waiting is saved too.
  m_dataTimer.stop();
  m_viewTimer.stop();
  ++m_saves;
  m_save();
}

} // namespace ts
