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
 * When the open project is saved: soon after it changes, and at once
 * when asked.
 */
#ifndef TS_APP_PROJECTAUTOSAVER_H
#define TS_APP_PROJECTAUTOSAVER_H

#include <cstdint>
#include <functional>

#include <QObject>
#include <QTimer>

namespace ts
{

/**
 * Decides when the open project is saved.
 *
 * Changes to the layers and data are saved dataDelayMs after the last
 * one; changes to the view (camera, clock) at most every viewDelayMs. No
 * timer runs while nothing has changed, so an idle program does nothing.
 * flush() saves at once what is waiting (on quitting and on changing
 * project).
 *
 * @guithread
 */
class ProjectAutosaver : public QObject
{
  Q_OBJECT

public:
  /** Changes to the layers and data are saved this long after the last. */
  static constexpr int32_t dataDelayMs = 1000;
  /** Changes to the view are saved at most this often. */
  static constexpr int32_t viewDelayMs = 10000;

  /**
   * Creates the saver. @p save writes the project, returning false if it
   * couldn't (it is tried again at the next change).
   */
  explicit ProjectAutosaver(std::function<bool()> save,
                            QObject* parent = nullptr);

  /** The layers or data changed: saved after dataDelayMs. */
  void dataChanged();

  /** The view changed: saved within viewDelayMs. */
  void viewChanged();

  /**
   * Saves now if anything is waiting. Returns false if the save failed;
   * true if it succeeded or there was nothing to save.
   */
  bool flush();

  /** Forgets what is waiting, without saving (a project just opened). */
  void discard();

  /**
   * While @p suspended (a project being opened), changes are ignored.
   */
  void setSuspended(bool suspended) { m_suspended = suspended; }

  /** Returns true if a change is waiting to be saved. */
  bool isPending() const
  {
    return m_dataTimer.isActive() || m_viewTimer.isActive();
  }

  /** Returns how many times the project has been saved. */
  int64_t saveCount() const { return m_saves; }

private:
  void save();

  std::function<bool()> m_save;
  QTimer m_dataTimer;
  QTimer m_viewTimer;
  bool m_suspended = false;
  int64_t m_saves = 0;
};

} // namespace ts

#endif // TS_APP_PROJECTAUTOSAVER_H
