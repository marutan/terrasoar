# SPDX-License-Identifier: GPL-2.0-or-later
#
# Terra Soar - A virtual globe
#
# Copyright (C) 2026 Peter Howkins
#
# This program is free software; you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program; if not, see <https://www.gnu.org/licenses/>.
#
# The application shell's sources, without main(). Shared by app.pro and the
# UI tests in tests/ui so both build the same code.

QT += widgets $$TS_QT_OPENGLWIDGETS

INCLUDEPATH += $$PWD/src

RESOURCES += $$PWD/app.qrc $$PWD/userguide.qrc

HEADERS += \
    $$PWD/src/aboutdialog.h \
    $$PWD/src/appsettings.h \
    $$PWD/src/helpbrowser.h \
    $$PWD/src/helpwindow.h \
    $$PWD/src/iconcache.h \
    $$PWD/src/kmlexport.h \
    $$PWD/src/kmllinks.h \
    $$PWD/src/projectautosaver.h \
    $$PWD/src/themecolours.h \
    $$PWD/src/drawnicons.h \
    $$PWD/src/kmlpropertiesdialog.h \
    $$PWD/src/pictureprojection.h \
    $$PWD/src/addwebterraindialog.h \
    $$PWD/src/projectionsettingsdialog.h \
    $$PWD/src/addwfsdialog.h \
    $$PWD/src/addwmsdialog.h \
    $$PWD/src/addwmtsdialog.h \
    $$PWD/src/addsatellitesdialog.h \
    $$PWD/src/adsbdialogs.h \
    $$PWD/src/aircraftlayers.h \
    $$PWD/src/aisdialogs.h \
    $$PWD/src/aircraftpropertiesdialog.h \
    $$PWD/src/aircraftwindows.h \
    $$PWD/src/addxyzdialog.h \
    $$PWD/src/balloonwindow.h \
    $$PWD/src/clockwidget.h \
    $$PWD/src/dashcheckstyle.h \
    $$PWD/src/elevationprofiledialog.h \
    $$PWD/src/featureinfowindow.h \
    $$PWD/src/globeview.h \
    $$PWD/src/importmodedialog.h \
    $$PWD/src/labelimage.h \
    $$PWD/src/layertreedock.h \
    $$PWD/src/mainwindow.h \
    $$PWD/src/navigationoverlay.h \
    $$PWD/src/newprojectdialog.h \
    $$PWD/src/newregiondialog.h \
    $$PWD/src/nightpropertiesdialog.h \
    $$PWD/src/offlineregionmanager.h \
    $$PWD/src/packmanager.h \
    $$PWD/src/packmanagerdialog.h \
    $$PWD/src/offlineregionsdialog.h \
    $$PWD/src/satelliteinfowindow.h \
    $$PWD/src/satellitelayers.h \
    $$PWD/src/satellitelistdialog.h \
    $$PWD/src/satellitepropertiesdialog.h \
    $$PWD/src/startupmeasurement.h \
    $$PWD/src/tilepropertiesdialog.h \
    $$PWD/src/timebar.h \
    $$PWD/src/timemodebox.h \
    $$PWD/src/userguide.h \
    $$PWD/src/vectorpropertiesdialog.h \
    $$PWD/src/vessellayers.h \
    $$PWD/src/vesselwindows.h \
    $$PWD/src/wmscataloguefile.h

SOURCES += \
    $$PWD/src/aboutdialog.cpp \
    $$PWD/src/appsettings.cpp \
    $$PWD/src/helpbrowser.cpp \
    $$PWD/src/helpwindow.cpp \
    $$PWD/src/iconcache.cpp \
    $$PWD/src/kmlexport.cpp \
    $$PWD/src/kmllinks.cpp \
    $$PWD/src/projectautosaver.cpp \
    $$PWD/src/themecolours.cpp \
    $$PWD/src/drawnicons.cpp \
    $$PWD/src/kmlpropertiesdialog.cpp \
    $$PWD/src/pictureprojection.cpp \
    $$PWD/src/addwebterraindialog.cpp \
    $$PWD/src/projectionsettingsdialog.cpp \
    $$PWD/src/addwfsdialog.cpp \
    $$PWD/src/addwmsdialog.cpp \
    $$PWD/src/addwmtsdialog.cpp \
    $$PWD/src/addsatellitesdialog.cpp \
    $$PWD/src/adsbdialogs.cpp \
    $$PWD/src/aircraftlayers.cpp \
    $$PWD/src/aisdialogs.cpp \
    $$PWD/src/aircraftpropertiesdialog.cpp \
    $$PWD/src/aircraftwindows.cpp \
    $$PWD/src/addxyzdialog.cpp \
    $$PWD/src/balloonwindow.cpp \
    $$PWD/src/clockwidget.cpp \
    $$PWD/src/dashcheckstyle.cpp \
    $$PWD/src/elevationprofiledialog.cpp \
    $$PWD/src/featureinfowindow.cpp \
    $$PWD/src/globeview.cpp \
    $$PWD/src/importmodedialog.cpp \
    $$PWD/src/labelimage.cpp \
    $$PWD/src/layertreedock.cpp \
    $$PWD/src/mainwindow.cpp \
    $$PWD/src/mainwindowaircraft.cpp \
    $$PWD/src/mainwindowkml.cpp \
    $$PWD/src/mainwindowsatellites.cpp \
    $$PWD/src/mainwindowpacks.cpp \
    $$PWD/src/mainwindowquickmaps.cpp \
    $$PWD/src/mainwindowships.cpp \
    $$PWD/src/navigationoverlay.cpp \
    $$PWD/src/newprojectdialog.cpp \
    $$PWD/src/newregiondialog.cpp \
    $$PWD/src/nightpropertiesdialog.cpp \
    $$PWD/src/offlineregionmanager.cpp \
    $$PWD/src/packmanager.cpp \
    $$PWD/src/packmanagerdialog.cpp \
    $$PWD/src/offlineregionsdialog.cpp \
    $$PWD/src/satelliteinfowindow.cpp \
    $$PWD/src/satellitelayers.cpp \
    $$PWD/src/satellitelistdialog.cpp \
    $$PWD/src/satellitepropertiesdialog.cpp \
    $$PWD/src/startupmeasurement.cpp \
    $$PWD/src/tilepropertiesdialog.cpp \
    $$PWD/src/timebar.cpp \
    $$PWD/src/timemodebox.cpp \
    $$PWD/src/userguide.cpp \
    $$PWD/src/vectorpropertiesdialog.cpp \
    $$PWD/src/vessellayers.cpp \
    $$PWD/src/vesselwindows.cpp \
    $$PWD/src/wmscataloguefile.cpp

# Translations: compiled by lrelease during the build and embedded as
# :/i18n/terrasoar_<locale>.qm.
TRANSLATIONS = $$TS_ROOT/translations/terrasoar_en.ts
CONFIG += lrelease embed_translations
QM_FILES_RESOURCE_PREFIX = /i18n

# The navigation controls ask Windows whether high contrast is on.
win32: LIBS += -luser32
