/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QPointF>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QtCore/qapplicationstatic.h>

#include "MAVLinkLib.h"

Q_DECLARE_LOGGING_CATEGORY(SiyiManagerLog)

class SiyiGimbal;
class SiyiAiModule;
class SiyiLoiterController;
class SiyiSettings;
class Vehicle;

/// Singleton that owns the SIYI devices and implements the operator-facing policy:
/// detection, tap-to-lock, drag-to-steer, named/bindable actions, lock lifecycle automation and
/// the status chip. Exposed to QML as QGroundControl.siyiManager.
class SiyiManager : public QObject
{
    Q_OBJECT
    Q_MOC_INCLUDE("SiyiGimbal.h")
    Q_MOC_INCLUDE("SiyiAiModule.h")
    Q_MOC_INCLUDE("SiyiLoiterController.h")

    Q_PROPERTY(SiyiGimbal*           gimbal        READ gimbal        CONSTANT)
    Q_PROPERTY(SiyiAiModule*         ai            READ ai            CONSTANT)
    Q_PROPERTY(SiyiLoiterController* loiter        READ loiter        CONSTANT)
    Q_PROPERTY(bool     enabled        READ enabled        NOTIFY activeChanged)
    Q_PROPERTY(bool     active         READ active         NOTIFY activeChanged)   ///< enabled and the gimbal answers
    Q_PROPERTY(bool     aiActive       READ aiActive       NOTIFY activeChanged)
    Q_PROPERTY(bool     aiInstalled    READ aiInstalled    NOTIFY activeChanged)   ///< setting: an AI module is part of this rig
    Q_PROPERTY(bool     gimbalOnly     READ gimbalOnly     NOTIFY activeChanged)   ///< no AI module configured, or it has never answered
    Q_PROPERTY(int      lockState      READ lockState      NOTIFY lockStateChanged)
    Q_PROPERTY(QString  lockStateName  READ lockStateName  NOTIFY lockStateChanged)
    Q_PROPERTY(QString  statusText     READ statusText     NOTIFY lockStateChanged)   ///< chip text
    Q_PROPERTY(QString  warningText    READ warningText    NOTIFY warningChanged)     ///< yaw stop etc., empty = none
    Q_PROPERTY(bool     busy           READ busy           NOTIFY busyChanged)        ///< arming / retarget sequence running
    Q_PROPERTY(bool     dragging       READ dragging       NOTIFY dragChanged)
    Q_PROPERTY(QPointF  dragOrigin     READ dragOrigin     NOTIFY dragChanged)        ///< normalised
    Q_PROPERTY(QPointF  dragVector     READ dragVector     NOTIFY dragChanged)        ///< -1..1 per axis after shaping
    Q_PROPERTY(QStringList actionNames READ actionNames    CONSTANT)

public:
    enum LockState { LockOff = 0, LockSearching, LockLocked, LockLost };
    Q_ENUM(LockState)

    explicit SiyiManager(QObject *parent = nullptr);
    ~SiyiManager() override;

    static SiyiManager *instance();

    SiyiGimbal *gimbal() const { return _gimbal; }
    SiyiAiModule *ai() const { return _ai; }
    SiyiLoiterController *loiter() const { return _loiter; }
    SiyiSettings *settings() const { return _settings; }

    bool enabled() const;
    bool active() const;
    bool aiActive() const;
    bool aiInstalled() const;
    bool gimbalOnly() const;
    LockState lockState() const { return _lockState; }
    int lockStateInt() const { return _lockState; }
    QString lockStateName() const;
    QString statusText() const;
    QString warningText() const { return _warning; }
    bool busy() const { return _busy; }
    bool dragging() const { return _dragging; }
    QPointF dragOrigin() const { return _dragOrigin; }
    QPointF dragVector() const { return _dragVector; }
    QStringList actionNames() const;

    // ---- gestures (normalised video coordinates, 0..1, top-left origin)
    Q_INVOKABLE void tap(double nx, double ny);
    Q_INVOKABLE void dragBegin(double nx, double ny, double minScreenDim);
    Q_INVOKABLE void dragUpdate(double nx, double ny);
    Q_INVOKABLE void dragEnd();
    Q_INVOKABLE void wheel(int notches);   ///< +1 zoom in per notch (setting can invert)

    // ---- named actions (bindable to Herelink buttons through the joystick action list)
    Q_INVOKABLE void performAction(const QString &name);
    Q_INVOKABLE void cancelLock();
    Q_INVOKABLE void toggleAi();
    Q_INVOKABLE void centerGimbal();
    Q_INVOKABLE void recoverYawLimit();      ///< Follow + center
    Q_INVOKABLE void setMotionMode(int mode);
    Q_INVOKABLE void zoomStep(int direction);
    Q_INVOKABLE void zoomBy(double delta);
    Q_INVOKABLE void takePhoto();
    Q_INVOKABLE void toggleRecord();
    Q_INVOKABLE void autoFocus();
    Q_INVOKABLE void reconnect();

    static constexpr const char *kActionZoomIn      = "SIYI Zoom In";
    static constexpr const char *kActionZoomOut     = "SIYI Zoom Out";
    static constexpr const char *kActionCancelLock  = "SIYI Cancel Lock";
    static constexpr const char *kActionCenter      = "SIYI Center Gimbal";
    static constexpr const char *kActionToggleAi    = "SIYI Toggle AI";
    static constexpr const char *kActionPhoto       = "SIYI Take Photo";
    static constexpr const char *kActionRecord      = "SIYI Toggle Record";
    static constexpr const char *kActionLoiter      = "SIYI Loiter On Target";
    static constexpr const char *kActionStopLoiter  = "SIYI Stop Loiter";

signals:
    void activeChanged();
    void lockStateChanged();
    void warningChanged();
    void busyChanged();
    void dragChanged();
    void toast(const QString &text);

private slots:
    void _applySettings();
    void _updateLockState();
    void _reconnectTick();
    void _dragTick();
    void _onGimbalAttitude();
    void _onGimbalMotionMode(int mode);
    void _activeVehicleChanged(Vehicle *vehicle);
    void _mavlinkMessageReceived(const mavlink_message_t &message);

private:
    void _pickTarget(double nx, double ny);
    void _pointCameraAt(double nx, double ny);
    void _waitForAiControl(int attemptsLeft, std::function<void(bool)> then);
    void _setBusy(bool busy);
    void _setWarning(const QString &text);
    void _setLockState(LockState s);
    double _shape(double v) const;

    SiyiSettings *_settings = nullptr;
    SiyiGimbal *_gimbal = nullptr;
    SiyiAiModule *_ai = nullptr;
    SiyiLoiterController *_loiter = nullptr;
    QPointer<Vehicle> _vehicle;

    QTimer _reconnectTimer;
    QTimer _dragTimer;
    int _reconnectBackoffS = 2;
    qint64 _silentSinceMs = -1;

    LockState _lockState = LockOff;
    QString _warning;
    bool _busy = false;

    bool _dragging = false;
    QPointF _dragOrigin;
    QPointF _dragRaw;      // normalised delta
    QPointF _dragVector;
    double _dragScale = 1.0;
    int _lastYawPct = 0, _lastPitchPct = 0;
    bool _zoomHeld = false;
    bool _aiEverSeen = false;
};

Q_APPLICATION_STATIC(SiyiManager, _siyiManagerInstance);
