/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.FactSystem
import QGroundControl.FactControls
import QGroundControl.Controls
import QGroundControl.ScreenTools

SettingsPage {
    property var    _s:         QGroundControl.settingsManager.siyiSettings
    property var    _siyi:      QGroundControl.siyiManager
    property real   _fieldW:    ScreenTools.defaultFontPixelWidth * 20

    SettingsGroupLayout {
        Layout.fillWidth:   true
        heading:            qsTr("SIYI Devices")
        headingDescription: _siyi.active
                            ? qsTr("%1 connected (cam %2 / gimbal %3 / zoom %4) — AI module %5")
                                .arg(_siyi.gimbal.model).arg(_siyi.gimbal.cameraFirmware).arg(_siyi.gimbal.gimbalFirmware)
                                .arg(_siyi.gimbal.zoomFirmware).arg(_siyi.ai.connected ? (qsTr("fw ") + _siyi.ai.firmware) : qsTr("offline"))
                            : qsTr("No SIYI gimbal answering")

        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Enable SIYI integration"); fact: _s.enabled }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Gimbal camera address"); fact: _s.gimbalHost; textFieldPreferredWidth: _fieldW }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Gimbal camera port");    fact: _s.gimbalPort; textFieldPreferredWidth: _fieldW }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Gimbal link over TCP"); fact: _s.gimbalTcp }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("AI Tracking Module installed"); fact: _s.aiInstalled }
        QGCLabel {
            Layout.fillWidth: true; wrapMode: Text.WordWrap; font.pointSize: ScreenTools.smallFontPointSize
            text: _siyi.gimbalOnly ? qsTr("Gimbal-only mode: tap points the camera at the tapped spot; lock-n-loiter loiters on the camera's boresight (\"loiter on view\").")
                                   : qsTr("AI mode: tap picks a target for the AI module.")
        }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("AI module address"); fact: _s.aiHost; textFieldPreferredWidth: _fieldW; visible: _s.aiInstalled.rawValue }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("AI module port");    fact: _s.aiPort; textFieldPreferredWidth: _fieldW; visible: _s.aiInstalled.rawValue }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("AI link over TCP"); fact: _s.aiTcp; visible: _s.aiInstalled.rawValue }
        LabelledFactComboBox { Layout.fillWidth: true; label: qsTr("Attitude stream rate"); fact: _s.attitudeStreamCode; indexModel: false }
        RowLayout {
            Layout.fillWidth: true
            QGCLabel { text: qsTr("Links: gimbal %1, AI %2").arg(_siyi.gimbal.connected ? qsTr("alive") : qsTr("silent")).arg(_siyi.ai.connected ? qsTr("alive") : qsTr("silent")) }
            Item { Layout.fillWidth: true }
            QGCButton { text: qsTr("Reconnect"); onClicked: _siyi.reconnect() }
        }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Hide stock camera panel when SIYI is active"); fact: _s.hideStockCameraPanel }
    }

    SettingsGroupLayout {
        Layout.fillWidth:   true
        heading:            qsTr("Touch Gestures")
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Tap on video picks a target"); fact: _s.tapToTrack }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Drag on video steers the gimbal"); fact: _s.dragToMove }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Drag while locked cancels the lock"); fact: _s.dragCancelsLock }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Invert pitch drag"); fact: _s.dragInvertPitch }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Dead zone (fraction of screen)"); fact: _s.dragDeadZone; textFieldPreferredWidth: _fieldW }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Full-scale distance (fraction)"); fact: _s.dragFullScale; textFieldPreferredWidth: _fieldW }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Exponential (0 linear … 1 cubic)"); fact: _s.dragExpo; textFieldPreferredWidth: _fieldW }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Maximum rate"); fact: _s.dragMaxRate; textFieldPreferredWidth: _fieldW }
    }

    SettingsGroupLayout {
        Layout.fillWidth:   true
        heading:            qsTr("Lock Automation")
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Auto-enable AI on tap"); fact: _s.autoEnableAi }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Tap while locked retargets"); fact: _s.autoRetarget }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Auto-recover from yaw stop (Follow + center)"); fact: _s.autoRecoverYawLimit }
    }

    SettingsGroupLayout {
        Layout.fillWidth:   true
        heading:            qsTr("Herelink Wheel")
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Wheel controls zoom"); fact: _s.wheelZoom }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Invert wheel"); fact: _s.wheelInvert }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Zoom per notch"); fact: _s.wheelZoomStep; textFieldPreferredWidth: _fieldW }
        QGCLabel {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pointSize: ScreenTools.smallFontPointSize
            text: qsTr("Herelink buttons can be bound to the SIYI actions (zoom, cancel lock, center, AI, photo, record, loiter) in Vehicle Setup → Joystick.")
        }
    }

    SettingsGroupLayout {
        Layout.fillWidth:   true
        heading:            qsTr("Overlay")
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Draw target box from AI coordinates"); fact: _s.showTargetBox }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Show gimbal yaw/pitch"); fact: _s.showAttitude }
    }

    SettingsGroupLayout {
        Layout.fillWidth:   true
        heading:            qsTr("Lock-n-Loiter")
        headingDescription: qsTr("Computes where the locked target is on the ground and keeps an ArduPlane loitering around it in GUIDED mode, re-centring as it moves.")
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Enable lock-n-loiter"); fact: _s.loiterEnabled }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Engage automatically on lock"); fact: _s.loiterAutoEngage }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Loiter radius"); fact: _s.loiterRadius; textFieldPreferredWidth: _fieldW }
        LabelledFactComboBox { Layout.fillWidth: true; label: qsTr("Loiter direction"); fact: _s.loiterDirection; indexModel: false }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Centre update interval"); fact: _s.loiterUpdateInterval; textFieldPreferredWidth: _fieldW }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Minimum centre movement to re-send"); fact: _s.loiterMinMove; textFieldPreferredWidth: _fieldW }
    }

    SettingsGroupLayout {
        Layout.fillWidth:   true
        heading:            qsTr("Target Geometry")
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Use terrain elevation (internet / cached tiles)"); fact: _s.useTerrain }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Minimum look-down angle"); fact: _s.targetMinDepression; textFieldPreferredWidth: _fieldW }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Maximum target range"); fact: _s.targetMaxRange; textFieldPreferredWidth: _fieldW }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Ground point smoothing"); fact: _s.targetSmoothing; textFieldPreferredWidth: _fieldW }
        LabelledFactTextField { Layout.fillWidth: true; label: qsTr("Gimbal yaw offset"); fact: _s.gimbalYawOffset; textFieldPreferredWidth: _fieldW }
        FactCheckBoxSlider { Layout.fillWidth: true; text: qsTr("Gimbal yaw is earth-referenced"); fact: _s.gimbalYawIsAbsolute }
        QGCLabel {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            font.pointSize: ScreenTools.smallFontPointSize
            text: _siyi.loiter.targetValid
                  ? qsTr("Live solution: %1, %2  range %3 m  bearing %4°%5")
                        .arg(_siyi.loiter.targetCoordinate.latitude.toFixed(6)).arg(_siyi.loiter.targetCoordinate.longitude.toFixed(6))
                        .arg(_siyi.loiter.targetRange.toFixed(0)).arg(_siyi.loiter.targetBearing.toFixed(0))
                        .arg(_siyi.loiter.terrainWarning ? qsTr("  (FLAT-EARTH FALLBACK)") : "")
                  : qsTr("No ground solution: %1").arg(_siyi.loiter.targetReason)
        }
    }
}
