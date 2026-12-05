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
 * Writing a file whole, replacing the one there.
 */
#ifndef TS_BASE_REPLACEFILE_H
#define TS_BASE_REPLACEFILE_H

#include <QByteArray>
#include <QString>

namespace ts
{

/**
 * Writes @p bytes to @p path, replacing the file there whole: they are
 * written elsewhere first (QSaveFile) and renamed over it, so a failure
 * or crash leaves the old file or the new one, never a mix. When the
 * rename is refused it tries again a few times (well under a second in
 * all): on Windows another program, such as a virus scanner, often has a
 * file just written open for a moment. Returns false and sets
 * @p errorString (the system's reason) if it can't be written.
 *
 * @reentrant
 */
bool replaceFile(const QString& path, const QByteArray& bytes,
                 QString* errorString);

} // namespace ts

#endif // TS_BASE_REPLACEFILE_H
