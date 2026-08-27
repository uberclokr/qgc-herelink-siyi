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
import QGroundControl.Controls
import QGroundControl.ScreenTools
import QGroundControl.Palette

/// Compact SIYI camera / AI / lock-n-loiter panel. Replaces the stock PhotoVideoControl when a SIYI gimbal is active.
Rectangle {
    id: _root
    width:      mainLayout.width + _margins * 2
    height:     mainLayout.height + _margins * 2
    color:      Qt.rgba(qgcPal.window.r, qgcPal.window.g, qgcPal.window.b, 0.6)
    radius:     _margins
    visible:    _siyi && _siyi.active

    readonly property var  _siyi:     QGroundControl.siyiManager
    readonly property var  _gimbal:   _siyi.gimbal
    readonly property var  _ai:       _siyi.ai
    readonly property var  _loiter:   _siyi.loiter
    readonly property real _margins:  ScreenTools.defaultFontPixelHeight / 2
    readonly property real _btnW:     ScreenTools.defaultFontPixelWidth * 11
    readonly property real _btnH:     ScreenTools.defaultFontPixelHeight * 2.2

    QGCPalette { id: qgcPal; colorGroupEnabled: enabled }

    component PanelButton: QGCButton {
        Layout.preferredWidth:  _btnW
        Layout.preferredHeight: _btnH
        Layout.fillWidth:       true
        pointSize:              ScreenTools.smallFontPointSize
    }

    component Dot: Rectangle {
        property bool on: false
        width: ScreenTools.defaultFontPixelHeight * 0.55; height: width; radius: width / 2
        color: on ? "#2ecc71" : "#e74c3c"
    }

    ColumnLayout {
        id: mainLayout
        anchors.centerIn: parent
        spacing: _margins / 2

        // ---- header: connection dots ----
        RowLayout {
            Layout.fillWidth: true
            spacing: _margins / 2
            QGCLabel { text: _gimbal.model.length ? _gimbal.model : "SIYI"; font.bold: true }
            Item { Layout.fillWidth: true }
            Dot { on: _gimbal.connected && _gimbal.booted }
            QGCLabel { text: qsTr("CAM"); font.pointSize: ScreenTools.smallFontPointSize }
            Dot { on: _ai.connected; visible: _siyi.aiInstalled }
            QGCLabel { text: qsTr("AI"); font.pointSize: ScreenTools.smallFontPointSize; visible: _siyi.aiInstalled }
        }

        // ---- AI / lock (hidden on gimbal-only rigs) ----
        RowLayout {
            spacing: _margins / 2
            visible: !_siyi.gimbalOnly
            PanelButton {
                text:       _ai.aiEnabled ? qsTr("AI ON") : qsTr("AI OFF")
                checkable:  true
                checked:    _ai.aiEnabled
                enabled:    _ai.connected
                onClicked:  _siyi.toggleAi()
            }
            PanelButton {
                text:       qsTr("CANCEL")
                enabled:    _ai.tracking || _loiter.engaged
                onClicked:  _siyi.cancelLock()
                background: Rectangle { color: enabled ? "#b03030" : qgcPal.button; radius: 3 }
            }
        }

        // ---- lock-n-loiter ----
        RowLayout {
            spacing: _margins / 2
            visible: _loiter.available
            PanelButton {
                text:       _loiter.engaged ? qsTr("STOP LOITER") : (_loiter.boresightMode ? qsTr("LOITER ON VIEW") : qsTr("LOITER ON TARGET"))
                enabled:    _loiter.engaged || _loiter.canEngage
                onClicked:  _loiter.engaged ? _loiter.disengage() : _loiter.engage()
                background: Rectangle { color: _loiter.engaged ? "#3050b0" : (enabled ? "#207040" : qgcPal.button); radius: 3 }
            }
        }
        QGCLabel {
            visible:            _loiter.available && !_loiter.engaged && !_loiter.canEngage
            text:               _loiter.blockReason
            font.pointSize:     ScreenTools.smallFontPointSize
            color:              qgcPal.warningText
            Layout.maximumWidth: _btnW * 2 + _margins / 2
            wrapMode:           Text.WordWrap
        }

        // ---- gimbal ----
        RowLayout {
            spacing: _margins / 2
            PanelButton { text: qsTr("CENTER");   onClicked: _siyi.centerGimbal() }
            PanelButton { text: qsTr("RECENTER"); visible: _siyi.warningText.length > 0; onClicked: _siyi.recoverYawLimit() }
            QGCComboBox {
                Layout.preferredWidth: _btnW
                Layout.preferredHeight: _btnH
                visible: _siyi.warningText.length === 0
                model: [qsTr("Lock"), qsTr("Follow"), qsTr("FPV")]
                currentIndex: (_gimbal.motionMode >= 0 && _gimbal.motionMode <= 2) ? _gimbal.motionMode : -1
                displayText: _gimbal.motionMode === 3 ? qsTr("AI ctrl") : (currentIndex >= 0 ? currentText : qsTr("Mode"))
                onActivated: (index) => _siyi.setMotionMode(index)
            }
        }

        // ---- zoom ----
        RowLayout {
            spacing: _margins / 2
            PanelButton {
                text: "−"
                onPressed:  _siyi.zoomStep(-1)
                onReleased: _siyi.zoomStep(0)
                onCanceled: _siyi.zoomStep(0)
            }
            QGCLabel {
                Layout.alignment: Qt.AlignHCenter
                text: _gimbal.zoom.toFixed(1) + "×"
                font.bold: true
            }
            PanelButton {
                text: "+"
                onPressed:  _siyi.zoomStep(1)
                onReleased: _siyi.zoomStep(0)
                onCanceled: _siyi.zoomStep(0)
            }
        }

        // ---- camera ----
        RowLayout {
            spacing: _margins / 2
            PanelButton { text: qsTr("PHOTO"); onClicked: _siyi.takePhoto() }
            PanelButton {
                text: _gimbal.recording ? qsTr("STOP REC") : qsTr("REC")
                onClicked: _siyi.toggleRecord()
                background: Rectangle { color: _gimbal.recording ? "#b03030" : qgcPal.button; radius: 3 }
            }
            PanelButton { text: qsTr("AF"); onClicked: _siyi.autoFocus() }
        }
    }
}
