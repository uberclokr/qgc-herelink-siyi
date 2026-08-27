/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.ScreenTools
import QGroundControl.Palette

/// SIYI gesture surface + minimal HUD drawn over the fly-view video.
///  tap   → pick the object under the finger (AI point-pick)
///  drag  → virtual joystick rate control of the gimbal
///  wheel → zoom
/// Coordinates handed to C++ are normalised to the *video picture* (letterbox removed), 0..1, top-left origin.
Item {
    id: _root

    property Item videoItem            ///< FlightDisplayViewVideo: provides getWidth()/getHeight() of the picture
    property bool fullScreenVideo: false

    readonly property var  _siyi:     QGroundControl.siyiManager
    readonly property var  _settings: QGroundControl.settingsManager.siyiSettings
    readonly property bool active:    _siyi && _siyi.active && fullScreenVideo
    readonly property real _margin:   ScreenTools.defaultFontPixelHeight / 2
    readonly property real _tapSlop:  ScreenTools.defaultFontPixelHeight * 0.6

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    // ---- picture geometry (video is aspect-fit inside this item) ----
    function _picW() { return videoItem ? videoItem.getWidth() : width }
    function _picH() { return videoItem ? videoItem.getHeight() : height }
    function _picX() { return (width  - _picW()) / 2 }
    function _picY() { return (height - _picH()) / 2 }
    function _nx(x)  { return Math.max(0, Math.min(1, (x - _picX()) / _picW())) }
    function _ny(y)  { return Math.max(0, Math.min(1, (y - _picY()) / _picH())) }

    // ---- gestures ----
    MouseArea {
        id:             gestureArea
        anchors.fill:   parent
        enabled:        _root.active
        preventStealing: true

        property real   _x0: 0
        property real   _y0: 0
        property bool   _dragging: false
        property real   _minDim: Math.min(_root._picW(), _root._picH())

        onPressed: (mouse) => {
            _x0 = mouse.x; _y0 = mouse.y; _dragging = false
        }
        onPositionChanged: (mouse) => {
            if (!pressed) return
            if (!_dragging) {
                if (Math.abs(mouse.x - _x0) > _root._tapSlop || Math.abs(mouse.y - _y0) > _root._tapSlop) {
                    _dragging = true
                    // deltas are expressed as a fraction of the smaller picture dimension
                    _siyi.dragBegin(_x0 / _minDim, _y0 / _minDim, _minDim)
                } else {
                    return
                }
            }
            _siyi.dragUpdate(mouse.x / _minDim, mouse.y / _minDim)
        }
        onReleased: (mouse) => {
            if (_dragging) {
                _siyi.dragEnd()
                _dragging = false
            } else {
                _siyi.tap(_root._nx(mouse.x), _root._ny(mouse.y))
            }
        }
        onCanceled: { if (_dragging) { _siyi.dragEnd(); _dragging = false } }
    }

    WheelHandler {
        enabled:        _root.active
        acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad
        onWheel: (event) => {
            var notches = Math.round(event.angleDelta.y / 120)
            if (notches === 0) notches = event.angleDelta.y > 0 ? 1 : -1
            _siyi.wheel(notches)
        }
    }

    // ---- drag ghost stick ----
    Item {
        visible: _root.active && _siyi.dragging
        anchors.fill: parent
        property real ox: _siyi.dragOrigin.x * gestureArea._minDim
        property real oy: _siyi.dragOrigin.y * gestureArea._minDim
        property real r:  _settings.dragFullScale.rawValue * gestureArea._minDim

        Rectangle {   // dead zone
            x: parent.ox - width / 2; y: parent.oy - height / 2
            width: _settings.dragDeadZone.rawValue * gestureArea._minDim * 2; height: width; radius: width / 2
            color: "transparent"; border.color: Qt.rgba(1, 1, 1, 0.5); border.width: 1
        }
        Rectangle {   // full scale
            x: parent.ox - width / 2; y: parent.oy - height / 2
            width: parent.r * 2; height: width; radius: width / 2
            color: "transparent"; border.color: Qt.rgba(1, 1, 1, 0.35); border.width: 1
        }
        Rectangle {   // stick head
            x: parent.ox + _siyi.dragVector.x * parent.r - width / 2
            y: parent.oy + _siyi.dragVector.y * parent.r - height / 2
            width: ScreenTools.defaultFontPixelHeight * 1.2; height: width; radius: width / 2
            color: Qt.rgba(qgcPal.brandingBlue.r, qgcPal.brandingBlue.g, qgcPal.brandingBlue.b, 0.8)
        }
    }

    // ---- optional target box from the 0x0A stream ----
    Rectangle {
        visible: _root.active && _settings.showTargetBox.rawValue && _siyi.ai.targetFresh && _siyi.ai.trackingRect.width > 0
        x:      _root._picX() + _siyi.ai.trackingRect.x * _root._picW()
        y:      _root._picY() + _siyi.ai.trackingRect.y * _root._picH()
        width:  _siyi.ai.trackingRect.width  * _root._picW()
        height: _siyi.ai.trackingRect.height * _root._picH()
        color:  "transparent"
        border.color: _siyi.ai.targetLost ? "orange" : "#00e0ff"
        border.width: 2
    }

    // ---- status chip (top centre) ----
    Rectangle {
        visible: _root.active
        anchors.top: parent.top
        anchors.topMargin: _margin
        anchors.horizontalCenter: parent.horizontalCenter
        width: chipRow.width + _margin * 2
        height: chipRow.height + _margin
        radius: height / 2
        color: {
            if (_siyi.gimbalOnly) return Qt.rgba(0, 0, 0, 0.55)
            switch (_siyi.lockState) {
            case 2:  return Qt.rgba(0, 0.55, 0.2, 0.75)       // locked
            case 3:  return Qt.rgba(0.9, 0.45, 0, 0.8)        // lost
            case 1:  return Qt.rgba(0.1, 0.35, 0.8, 0.75)     // searching
            default: return Qt.rgba(0, 0, 0, 0.55)
            }
        }
        Row {
            id: chipRow
            anchors.centerIn: parent
            spacing: _margin
            QGCLabel { text: _siyi.statusText; font.bold: true; color: "white" }
            QGCLabel { visible: _siyi.busy; text: "…"; color: "white" }
        }
    }

    // ---- warning chip ----
    Rectangle {
        visible: _root.active && (_siyi.warningText.length > 0 || _siyi.loiter.terrainWarning)
        anchors.top: parent.top
        anchors.topMargin: _margin * 5
        anchors.horizontalCenter: parent.horizontalCenter
        width: warnLabel.width + _margin * 2
        height: warnLabel.height + _margin
        radius: height / 2
        color: Qt.rgba(0.8, 0.1, 0.1, 0.8)
        QGCLabel {
            id: warnLabel
            anchors.centerIn: parent
            color: "white"
            font.bold: true
            text: _siyi.warningText.length > 0 ? _siyi.warningText : qsTr("TERRAIN: FLAT — expect undesired handling")
        }
    }

    // ---- loiter status (below the chip) ----
    Rectangle {
        visible: _root.active && _siyi.loiter.engaged
        anchors.top: parent.top
        anchors.topMargin: _margin * 3
        anchors.horizontalCenter: parent.horizontalCenter
        width: loiterLabel.width + _margin * 2
        height: loiterLabel.height + _margin / 2
        radius: height / 2
        color: _siyi.loiter.holding ? Qt.rgba(0.9, 0.45, 0, 0.8) : Qt.rgba(0.2, 0.2, 0.6, 0.75)
        QGCLabel { id: loiterLabel; anchors.centerIn: parent; color: "white"; text: _siyi.loiter.statusText }
    }

    // ---- readouts (bottom-left) ----
    Column {
        visible: _root.active
        anchors.left: parent.left
        anchors.bottom: parent.bottom
        anchors.margins: _margin
        spacing: 2
        QGCLabel {
            text: _siyi.gimbal.zoom.toFixed(1) + "×"
            font.pointSize: ScreenTools.largeFontPointSize
            font.bold: true
            color: "white"
            style: Text.Outline; styleColor: "black"
        }
        QGCLabel {
            visible: _settings.showAttitude.rawValue
            text: qsTr("Y %1°  P %2°").arg(_siyi.gimbal.yaw.toFixed(0)).arg(_siyi.gimbal.pitch.toFixed(0))
            color: "white"
            style: Text.Outline; styleColor: "black"
        }
        QGCLabel {
            visible: _siyi.loiter.targetValid
            text: qsTr("TGT %1 m  brg %2°").arg(_siyi.loiter.targetRange.toFixed(0)).arg(_siyi.loiter.targetBearing.toFixed(0))
            color: "white"
            style: Text.Outline; styleColor: "black"
        }
    }

    // ---- REC (bottom-right) ----
    Row {
        visible: _root.active && _siyi.gimbal.recording
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: _margin
        spacing: _margin / 2
        Rectangle { width: ScreenTools.defaultFontPixelHeight * 0.8; height: width; radius: width / 2; color: "red"; anchors.verticalCenter: parent.verticalCenter
            SequentialAnimation on opacity { loops: Animation.Infinite; NumberAnimation { to: 0.2; duration: 600 } NumberAnimation { to: 1; duration: 600 } } }
        QGCLabel { text: "REC"; font.bold: true; color: "white"; style: Text.Outline; styleColor: "black" }
    }
}
