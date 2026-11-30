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
#include "labelimage.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QChar>
#include <QFontMetricsF>
#include <QPainter>

namespace ts
{

namespace
{

/** The halo's alpha where it is solid, as the old stroked halo's. */
constexpr int32_t haloAlpha = 170;

/** One step of the halo's spread: how far, and how strongly. */
struct Spread {
  int32_t dx;
  int32_t dy;
  /** Out of 256. */
  int32_t weight;
};

/**
 * The halo's spread for a radius of @p radius device pixels: full inside
 * it, weaker just beyond (rounding the corners), none further out.
 */
std::vector<Spread> spreadFor(int32_t radius)
{
  std::vector<Spread> out;
  for (int32_t dy = -radius; dy <= radius; ++dy) {
    for (int32_t dx = -radius; dx <= radius; ++dx) {
      const double distance =
          std::hypot(static_cast<double>(dx), static_cast<double>(dy));
      if (distance <= radius) {
        out.push_back(Spread{dx, dy, 256});
      } else if (distance <= radius + 0.5) {
        out.push_back(Spread{dx, dy, 154});
      }
    }
  }
  return out;
}

int32_t ceilToInt(double value)
{
  return static_cast<int32_t>(std::ceil(value));
}

} // namespace

LabelImage renderLabelImage(const QString& text, const QFont& font,
                            const QColor& color, double devicePixelRatio)
{
  const double dpr = std::max(devicePixelRatio, 1.0);
  const QFontMetricsF metrics(font);
  const int32_t radius =
      std::max(1, static_cast<int32_t>(std::lround(1.25 * dpr)));
  // Room for the halo and its soft edge, in device pixels.
  const int32_t pad = radius + 1;
  const int32_t ascent = ceilToInt(metrics.ascent() * dpr);
  const int32_t width = ceilToInt(metrics.horizontalAdvance(text) * dpr) +
                        ceilToInt(dpr) + 2 * pad;
  const int32_t height = ceilToInt(metrics.height() * dpr) + 2 * pad;
  const QPointF origin(pad / dpr, (pad + ascent) / dpr);

  // The text's coverage: greyscale antialiased, as the raster engine draws.
  QImage coverage(width, height, QImage::Format_Alpha8);
  coverage.setDevicePixelRatio(dpr);
  coverage.fill(0);
  {
    QPainter painter(&coverage);
    painter.setFont(font);
    painter.setPen(Qt::black);
    painter.drawText(origin, text);
  }

  // The halo: the coverage spread out by the radius.
  const std::vector<Spread> spread = spreadFor(radius);
  std::vector<int32_t> halo(
      static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);
  for (int32_t y = 0; y < height; ++y) {
    const uchar* in = coverage.constScanLine(y);
    for (int32_t x = 0; x < width; ++x) {
      const int32_t a = in[x];
      if (a == 0) {
        continue;
      }
      for (const Spread& step : spread) {
        const int32_t hx = x + step.dx;
        const int32_t hy = y + step.dy;
        if (hx < 0 || hy < 0 || hx >= width || hy >= height) {
          continue;
        }
        int32_t& out = halo[static_cast<std::size_t>(hy) *
                                static_cast<std::size_t>(width) +
                            static_cast<std::size_t>(hx)];
        out = std::max(out, a * step.weight / 256);
      }
    }
  }

  // The text in its colour over the black halo, premultiplied.
  LabelImage label;
  label.origin = origin;
  label.image = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
  label.image.setDevicePixelRatio(dpr);
  const int32_t alpha = color.alpha();
  for (int32_t y = 0; y < height; ++y) {
    const uchar* in = coverage.constScanLine(y);
    // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast)
    QRgb* out = reinterpret_cast<QRgb*>(label.image.scanLine(y));
    for (int32_t x = 0; x < width; ++x) {
      const int32_t textA = in[x] * alpha / 255;
      const int32_t haloA =
          halo[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
               static_cast<std::size_t>(x)] *
          haloAlpha / 255 * alpha / 255;
      const int32_t a = textA + haloA * (255 - textA) / 255;
      out[x] = qRgba(color.red() * textA / 255, color.green() * textA / 255,
                     color.blue() * textA / 255, a);
    }
  }
  return label;
}

const LabelImage& LabelImageCache::image(const QString& text, const QFont& font,
                                         const QColor& color,
                                         double devicePixelRatio)
{
  const QChar gap(0x1f);
  const QString key = text + gap + font.key() + gap +
                      QString::number(color.rgba()) + gap +
                      QString::number(devicePixelRatio);
  QHash<QString, Entry>::iterator found = m_images.find(key);
  if (found == m_images.end()) {
    found = m_images.insert(
        key, Entry{renderLabelImage(text, font, color, devicePixelRatio), 0});
  }
  found->lastFrame = m_frame;
  return found->label;
}

void LabelImageCache::endFrame()
{
  const bool full = m_images.size() > mostImages;
  if (full || m_frame % 32 == 0) {
    const uint64_t keep = full ? 0 : keepFrames;
    std::vector<QString> stale;
    for (QHash<QString, Entry>::const_iterator it = m_images.cbegin();
         it != m_images.cend(); ++it) {
      if (m_frame - it->lastFrame > keep) {
        stale.push_back(it.key());
      }
    }
    for (const QString& key : stale) {
      m_images.remove(key);
    }
  }
  ++m_frame;
}

} // namespace ts
