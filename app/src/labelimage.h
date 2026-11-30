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
 * Labels over the view (aircraft, ships, satellites, KML places) drawn
 * once, with their dark halo, into images that are copied to the screen.
 *
 * The OpenGL paint engine antialiases shapes only with multisampling,
 * which the globe view doesn't use, so text drawn there as paths loses
 * pixels from its thin strokes. The raster engine draws it whole.
 */
#ifndef TS_APP_LABELIMAGE_H
#define TS_APP_LABELIMAGE_H

#include <cstdint>

#include <QColor>
#include <QFont>
#include <QHash>
#include <QImage>
#include <QPointF>
#include <QString>

namespace ts
{

/** A label and its halo, ready to copy to the screen. */
struct LabelImage {
  /** The picture, with the device pixel ratio it was drawn for. */
  QImage image;
  /**
   * Where the text starts (the left end of its baseline) in the image,
   * logical pixels from its top-left; a whole number of device pixels.
   */
  QPointF origin;
};

/**
 * Draws @p text in @p font and @p color, with a dark halo about 1.25
 * logical pixels wide, for a screen of @p devicePixelRatio. The halo fades
 * with the colour's alpha.
 */
LabelImage renderLabelImage(const QString& text, const QFont& font,
                            const QColor& color, double devicePixelRatio);

/**
 * Label images by text, font, colour and pixel ratio, so a label is drawn
 * only when it changes. Images not asked for in a while are dropped by
 * endFrame().
 *
 * @guithread
 */
class LabelImageCache
{
public:
  /** Returns the image for the label, drawing it if it isn't kept. */
  const LabelImage& image(const QString& text, const QFont& font,
                          const QColor& color, double devicePixelRatio);

  /**
   * Ends a frame: drops the images no frame has asked for in the last
   * keepFrames, or, past mostImages, all not asked for in this one.
   */
  void endFrame();

  /** Returns how many images are kept. */
  int32_t size() const { return static_cast<int32_t>(m_images.size()); }

  /** Frames an unused image is kept for. */
  static constexpr uint64_t keepFrames = 120;
  /** Images kept before the unused ones go at once. */
  static constexpr int32_t mostImages = 4096;

private:
  struct Entry {
    LabelImage label;
    uint64_t lastFrame = 0;
  };

  QHash<QString, Entry> m_images;
  uint64_t m_frame = 0;
};

} // namespace ts

#endif // TS_APP_LABELIMAGE_H
