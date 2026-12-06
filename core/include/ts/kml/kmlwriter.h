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
 * Writing KML and KMZ: documents made in Terra Soar in KML 2.2's order,
 * documents read from files with everything not changed as it was.
 */
#ifndef TS_KML_KMLWRITER_H
#define TS_KML_KMLWRITER_H

#include <cstdint>
#include <functional>
#include <vector>

#include <QByteArray>
#include <QString>
#include <QStringList>

#include "ts/kml/kmldocument.h"

namespace ts
{

/**
 * Returns @p document as KML (UTF-8). A document read with its source kept
 * (KmlReadOptions::keepSource) is written as it was read wherever it is
 * unchanged: elements, their order, the text and comments between them,
 * and elements Terra Soar doesn't know; changed elements are written anew,
 * and new ones where KML 2.2's order puts them. Other documents are written
 * in KML 2.2's order, with unknown elements after the element they
 * followed.
 */
QByteArray writeKml(const KmlDocument& document);

/**
 * Writes @p document to @p path: KML, or a KMZ archive if @p path ends
 * ".kmz", holding doc.kml and the local icons and pictures it uses (those
 * given by relative address keep it; others go in files/ and the document
 * points there). Web addresses are left as they are. Returns false and sets
 * @p errorString if it can't be written; @p missing (if given) gets the
 * addresses of local files that couldn't be read.
 */
bool writeKmlFile(const KmlDocument& document, const QString& path,
                  QString* errorString, QStringList* missing = nullptr);

/**
 * Writes @p document into the folder @p dir (made if missing) as a KMZ
 * holds it, unpacked: `doc.kml`, and the local icons and pictures it uses
 * beside it (those given by relative address keep it; others go in
 * `files/` and the document points there), with the copies of projected
 * pictures in `files/`. Files already there as they are aren't written
 * again; every file written replaces the old one whole. Returns false and
 * sets @p errorString if something can't be written; @p missing (if
 * given) gets the addresses of local files that couldn't be read.
 */
bool writeKmlFolder(const KmlDocument& document, const QString& dir,
                    QString* errorString, QStringList* missing = nullptr);

/**
 * Returns the element of @p feature in @p slot as Terra Soar writes it
 * (KmlSourcePart::slot; the @p ordinal-th for repeated ones), or empty if
 * it has none. For telling whether an element read has changed.
 */
QString kmlFeatureElement(const KmlFeature& feature, const QString& slot,
                          int32_t ordinal);

/** Returns the hash used for KmlSourcePart::hash of @p text. */
uint64_t kmlTextHash(const QString& text);

/**
 * Returns a new document holding a copy of the feature at @p featurePath
 * of @p document (child indices from the root, as kmlContainer()), with
 * the shared styles and style maps of @p document it uses. Its source is
 * kept as @p document's, so it is written as it was read.
 */
KmlDocument kmlExtract(const KmlDocument& document, const QString& featurePath);

/**
 * Copies the feature at @p featurePath of @p from (with what is inside it)
 * into the container @p folder of @p into at @p row (at the end if out of
 * range), written anew (no source kept); returns its path in @p into, or
 * empty if it can't go there. The shared styles and style maps of @p from
 * it uses go with it into @p into's Document; one whose id @p into already
 * has gets a new id (`id-2`, …), and the copy's style URLs follow. Each
 * local file it uses (icons, pictures), found through @p from, is given to
 * @p relocate, which puts it where @p into can use it and returns the
 * address the copy gives it (empty keeps the address as it was).
 */
QString kmlCopyFeatureInto(
    const KmlDocument& from, const QString& featurePath, KmlDocument& into,
    const QString& folder, int32_t row,
    const std::function<QString(const QString& where)>& relocate);

/**
 * Returns a document named @p name holding a placemark for each of
 * @p placemarks (each a name and a geometry), drawn in @p color (lines
 * and outlines; areas filled with it at a third of its opacity).
 */
KmlDocument
kmlDocumentOf(const QString& name,
              const std::vector<std::pair<QString, KmlGeometry>>& placemarks,
              const QColor& color);

} // namespace ts

#endif // TS_KML_KMLWRITER_H
