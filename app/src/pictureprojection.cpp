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

#include "pictureprojection.h"

#include <memory>

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QRegularExpression>
#include <QSettings>
#include <QVBoxLayout>

#include "appsettings.h"
#include "ts/kml/kmloverlays.h"

namespace ts
{

namespace
{

constexpr const char* webMercatorCode = "EPSG:3857";

QString webMercator()
{
  return QString::fromLatin1(webMercatorCode);
}
const char* const lastCrsKey = "kml/pictureCrs";

/** "EPSG:n" from what was typed ("27700", "epsg:27700"); empty if not. */
QString epsgCode(const QString& typed)
{
  static const QRegularExpression code(
      QStringLiteral("^\\s*(?:EPSG\\s*:\\s*)?(\\d{3,6})\\s*$"),
      QRegularExpression::CaseInsensitiveOption);
  const QRegularExpressionMatch match = code.match(typed);
  return match.hasMatch() ? QStringLiteral("EPSG:") + match.captured(1)
                          : QString();
}

} // namespace

PictureProjectionChooser::PictureProjectionChooser(const QString& crs,
                                                   QWidget* parent)
    : QWidget(parent),
      m_webMercator(new QRadioButton(
          tr("&Web Mercator: web maps and screenshots of them"), this)),
      m_geographic(new QRadioButton(
          tr("&Longitude and latitude: evenly spaced in degrees, as KML's "
             "own"),
          this)),
      m_other(new QRadioButton(tr("&Other, by its EPSG code:"), this)),
      m_code(new QLineEdit(this)), m_status(new QLabel(this))
{
  setObjectName(QStringLiteral("pictureProjection"));
  m_webMercator->setObjectName(QStringLiteral("pictureWebMercator"));
  m_geographic->setObjectName(QStringLiteral("pictureGeographic"));
  m_other->setObjectName(QStringLiteral("pictureOther"));
  m_code->setObjectName(QStringLiteral("pictureCode"));
  m_code->setPlaceholderText(tr("27700, say"));
  m_status->setWordWrap(true);
  const QString code = crs.trimmed().toUpper();
  if (kmlPictureIsGeographic(code)) {
    m_geographic->setChecked(true);
  } else if (code == webMercator()) {
    m_webMercator->setChecked(true);
  } else {
    m_other->setChecked(true);
    m_code->setText(code);
  }
  QHBoxLayout* other = new QHBoxLayout;
  other->addWidget(m_other);
  other->addWidget(m_code, 1);
  QVBoxLayout* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(m_webMercator);
  layout->addWidget(m_geographic);
  layout->addLayout(other);
  layout->addWidget(m_status);
  for (QRadioButton* button : {m_webMercator, m_geographic, m_other}) {
    connect(button, &QRadioButton::toggled, this,
            &PictureProjectionChooser::update);
  }
  connect(m_code, &QLineEdit::textChanged, this, [this]() {
    if (!m_code->text().isEmpty()) {
      m_other->setChecked(true);
    }
    update();
  });
  update();
}

PictureProjectionChooser::~PictureProjectionChooser() = default;

QString PictureProjectionChooser::crs() const
{
  if (m_webMercator->isChecked()) {
    return webMercator();
  }
  if (m_other->isChecked()) {
    const QString code = epsgCode(m_code->text());
    return kmlPictureIsGeographic(code) ? QString() : code;
  }
  return QString();
}

bool PictureProjectionChooser::isAcceptable() const
{
  if (!m_other->isChecked()) {
    return true;
  }
  const QString code = epsgCode(m_code->text());
  return !code.isEmpty() && kmlPictureCrsIsUsable(code);
}

void PictureProjectionChooser::update()
{
  if (!m_other->isChecked()) {
    m_status->clear();
  } else if (epsgCode(m_code->text()).isEmpty()) {
    m_status->setText(tr("Type the number of an EPSG code."));
  } else if (!isAcceptable()) {
    m_status->setText(tr("This CRS is not known here."));
  } else {
    m_status->setText(tr("The picture is evenly spaced in %1's metres.")
                          .arg(epsgCode(m_code->text())));
  }
  emit changed();
}

// The picture's path, then the CRS offered first.
// NOLINTNEXTLINE(bugprone-easily-swappable-parameters)
PictureProjectionDialog::PictureProjectionDialog(const QString& picture,
                                                 const QString& crs,
                                                 QWidget* parent)
    : QDialog(parent), m_chooser(new PictureProjectionChooser(crs, this))
{
  setObjectName(QStringLiteral("pictureProjectionDialog"));
  setWindowTitle(tr("The Picture's Projection"));
  QLabel* question = new QLabel(
      tr("Which projection is \"%1\" in? Its corners go where you drag "
         "them; between them it is drawn in this projection.")
          .arg(QFileInfo(picture).fileName()),
      this);
  question->setWordWrap(true);
  QDialogButtonBox* buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  connect(m_chooser, &PictureProjectionChooser::changed, this,
          [this, buttons]() {
            buttons->button(QDialogButtonBox::Ok)
                ->setEnabled(m_chooser->isAcceptable());
          });
  buttons->button(QDialogButtonBox::Ok)->setEnabled(m_chooser->isAcceptable());
  QVBoxLayout* layout = new QVBoxLayout(this);
  layout->addWidget(question);
  layout->addWidget(m_chooser);
  layout->addWidget(buttons);
}

PictureProjectionDialog::~PictureProjectionDialog() = default;

QString PictureProjectionDialog::crs() const
{
  return m_chooser->crs();
}

QString PictureProjectionDialog::lastCrs()
{
  const std::unique_ptr<QSettings> settings = openSettings();
  return settings->value(QLatin1String(lastCrsKey), webMercator()).toString();
}

void PictureProjectionDialog::setLastCrs(const QString& crs)
{
  const std::unique_ptr<QSettings> settings = openSettings();
  settings->setValue(QLatin1String(lastCrsKey), crs);
}

} // namespace ts
