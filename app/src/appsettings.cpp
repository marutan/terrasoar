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
#include "appsettings.h"

#include <QDir>
#include <QSettings>
#include <QStandardPaths>

namespace ts
{

QString settingsFilePath()
{
  // TS_CONFIG_DIR: the tests that start the program give it settings of
  // its own, on every system.
  const QString overridden = qEnvironmentVariable("TS_CONFIG_DIR");
  return QDir(overridden.isEmpty() ? QStandardPaths::writableLocation(
                                         QStandardPaths::AppConfigLocation)
                                   : overridden)
      .filePath(QStringLiteral("terrasoar.ini"));
}

std::unique_ptr<QSettings> openSettings()
{
  return std::make_unique<QSettings>(settingsFilePath(), QSettings::IniFormat);
}

} // namespace ts
