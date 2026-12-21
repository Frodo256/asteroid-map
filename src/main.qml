/*
 * Copyright (C) 2023 - Arseniy Movshev <dodoradio@outlook.com>
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */
import QtQuick
import org.asteroid.controls
import org.asteroid.gps 1.0
import QtLocation
import Nemo.Configuration 1.0
import QtSensors

Application {
    centerColor: colors.secondary
    outerColor: colors.primary
    id: app

    // Avoid starting the receiver just because a saved setting is loaded.
    property bool settingsReady: false

    // When true the map follows the current GPS position. Any manual pan or
    // pinch turns this off; the locate button turns it back on.
    property bool followPosition: true

    // Position comes from the gpscore system service (with a Geoclue fallback
    // when gpscore is not installed/running).
    GpsManager {
        id: gps
    }

    Component.onCompleted: settingsReady = true
    Component.onDestruction: gps.shutdown()

    function locate() {
        followPosition = true
        if (!prioritiseGPS.value) {
            // The setting's change handler starts the receiver.
            prioritiseGPS.value = true
        } else {
            gps.start()
            gps.refresh()
        }
    }

    Item {
        id: colors
        property string primary: "#00382d"
        property string secondary: "#00c9a0"
        property string textDefault: "#FFFFFF"
        property string textUnselected: "#999999"
    }
    Plugin {
        id: mapProvider
        name: "osm"
    }
    Compass {
        id: compass
        active: enableCompass.value
    }
    LayerStack {
        id: pageStack
        anchors.fill: parent
        firstPage: mainMapView
    }
    ConfigurationValue {
        id: enableCompass
        key: "/map/enableCompass"
        defaultValue: true
    }
    ConfigurationValue {
        id: prioritiseGPS
        key: "/map/prioritiseGPS"
        defaultValue: true
        onValueChanged: {
            if (!settingsReady)
                return
            if (value)
                gps.start()
            else
                gps.stop()
        }
    }
    Component {
        id: mainMapView
        MainMapView {
        }
    }
    Component {
        id: settingsPage
        SettingsPage {}
    }
}
