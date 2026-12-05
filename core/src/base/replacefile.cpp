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

#include "ts/base/replacefile.h"

#include <cstdint>

#include <QSaveFile>
#include <QThread>

namespace ts
{

bool replaceFile(const QString& path, const QByteArray& bytes,
                 QString* errorString)
{
  // Waits of 20, 40, 80 and 160 ms between tries: 0.3 s at most.
  constexpr int32_t tries = 5;
  constexpr uint32_t firstWaitMs = 20;
  uint32_t waitMs = firstWaitMs;
  QString why;
  for (int32_t attempt = 1; attempt <= tries; ++attempt) {
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
      // Not something waiting mends (no folder, no room).
      if (errorString != nullptr) {
        *errorString = file.errorString();
      }
      return false;
    }
    if (file.commit()) {
      return true;
    }
    why = file.errorString();
    if (attempt < tries) {
      QThread::msleep(waitMs);
      waitMs *= 2;
    }
  }
  if (errorString != nullptr) {
    *errorString = why;
  }
  return false;
}

} // namespace ts
