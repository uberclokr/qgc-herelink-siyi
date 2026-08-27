/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiManager.h"

#include "QGCLoggingCategory.h"

#include "Joystick.h"
#include "JoystickManager.h"
#include "MultiVehicleManager.h"
#include "SettingsManager.h"
#include "SiyiAiModule.h"
#include "SiyiGimbal.h"
#include "SiyiLoiterController.h"
#include "SiyiSettings.h"
#include "SiyiTargetSolver.h"
#include "Vehicle.h"

#include <QtCore/QDateTime>

#include <cmath>

QGC_LOGGING_CATEGORY(SiyiManagerLog, "qgc.siyi.manager")

using namespace Siyi;

static constexpr int kDragHz = 10;
static constexpr int kReconnectAfterSilentS = 10;
static constexpr int kReconnectMaxBackoffS = 30;

SiyiManager *SiyiManager::instance()
{
    return _siyiManagerInstance();
}

SiyiManager::SiyiManager(QObject *parent)
    : QObject(parent)
    , _settings(SettingsManager::instance()->siyiSettings())
    , _gimbal(new SiyiGimbal(this))
    , _ai(new SiyiAiModule(this))
{
    _loiter = new SiyiLoiterController(_gimbal, _ai, _settings, this);

    connect(_gimbal, &SiyiGimbal::linkStateChanged, this, &SiyiManager::activeChanged);
    connect(_gimbal, &SiyiGimbal::infoChanged, this, &SiyiManager::activeChanged);
    connect(_gimbal, &SiyiGimbal::attitudeChanged, this, &SiyiManager::_onGimbalAttitude);
    connect(_gimbal, &SiyiGimbal::motionModeChanged, this, &SiyiManager::_onGimbalMotionMode);
    connect(_gimbal, &SiyiGimbal::stateChanged, this, &SiyiManager::_updateLockState);
    connect(_gimbal, &SiyiGimbal::functionFeedback, this, [this](int code, const QString &text) {
        if (code != 0) emit toast(QStringLiteral("SIYI: %1").arg(text));
    });
    connect(_ai, &SiyiAiModule::linkStateChanged, this, [this]() {
        if (_ai->connected() && !_aiEverSeen) {
            _aiEverSeen = true;
            qCDebug(SiyiManagerLog) << "AI module answered — leaving gimbal-only mode";
        }
        _loiter->setBoresightMode(gimbalOnly());
        emit activeChanged();
    });
    connect(_ai, &SiyiAiModule::linkStateChanged, this, &SiyiManager::_updateLockState);
    connect(_ai, &SiyiAiModule::stateChanged, this, &SiyiManager::_updateLockState);
    connect(_ai, &SiyiAiModule::targetChanged, this, &SiyiManager::_updateLockState);
    connect(_loiter, &SiyiLoiterController::message, this, &SiyiManager::toast);

    // settings that change the links
    for (Fact *f : {_settings->enabled(), _settings->gimbalHost(), _settings->gimbalPort(), _settings->gimbalTcp(),
                    _settings->aiInstalled(), _settings->aiHost(), _settings->aiPort(), _settings->aiTcp(), _settings->attitudeStreamCode()}) {
        connect(f, &Fact::rawValueChanged, this, [this](const QVariant &) { _applySettings(); });
    }

    _reconnectTimer.setInterval(1000);
    connect(&_reconnectTimer, &QTimer::timeout, this, &SiyiManager::_reconnectTick);

    _dragTimer.setInterval(1000 / kDragHz);
    connect(&_dragTimer, &QTimer::timeout, this, &SiyiManager::_dragTick);

    connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged, this, &SiyiManager::_activeVehicleChanged);
    _activeVehicleChanged(MultiVehicleManager::instance()->activeVehicle());

    // Named actions bound to Herelink buttons arrive as Joystick::unknownAction (button-down only).
    auto hookJoystick = [this](Joystick *joystick) {
        if (joystick) {
            connect(joystick, &Joystick::unknownAction, this, &SiyiManager::performAction, Qt::UniqueConnection);
        }
    };
    connect(JoystickManager::instance(), &JoystickManager::activeJoystickChanged, this, hookJoystick);
    hookJoystick(JoystickManager::instance()->activeJoystick());

    _applySettings();
}

SiyiManager::~SiyiManager()
{
    _gimbal->stop();
    _ai->stop();
}

// ------------------------------------------------------------------------------------------ lifecycle
bool SiyiManager::enabled() const  { return _settings->enabled()->rawValue().toBool(); }
bool SiyiManager::active() const   { return enabled() && _gimbal->connected(); }
bool SiyiManager::aiActive() const { return enabled() && aiInstalled() && _ai->connected(); }
bool SiyiManager::aiInstalled() const
{
    return _settings->aiInstalled()->rawValue().toBool() && !_settings->aiHost()->rawValue().toString().trimmed().isEmpty();
}
bool SiyiManager::gimbalOnly() const { return !aiInstalled() || !_aiEverSeen; }

void SiyiManager::_applySettings()
{
    _gimbal->stop();
    _ai->stop();
    _reconnectTimer.stop();
    if (!enabled()) {
        emit activeChanged();
        _updateLockState();
        return;
    }
    _gimbal->configure(_settings->gimbalHost()->rawValue().toString(), _settings->gimbalPort()->rawValue().toInt(),
                       _settings->gimbalTcp()->rawValue().toBool() ? SiyiLink::Protocol::Tcp : SiyiLink::Protocol::Udp);
    _gimbal->setAttitudeStreamCode(_settings->attitudeStreamCode()->rawValue().toInt());
    _ai->configure(_settings->aiHost()->rawValue().toString(), _settings->aiPort()->rawValue().toInt(),
                   _settings->aiTcp()->rawValue().toBool() ? SiyiLink::Protocol::Tcp : SiyiLink::Protocol::Udp);
    _aiEverSeen = false;
    _gimbal->start();
    if (aiInstalled()) {
        _ai->start();
    }
    _loiter->setBoresightMode(gimbalOnly());
    _reconnectBackoffS = 2;
    _silentSinceMs = QDateTime::currentMSecsSinceEpoch();
    _reconnectTimer.start();
    emit activeChanged();
    _updateLockState();
}

void SiyiManager::reconnect()
{
    _applySettings();
}

void SiyiManager::_reconnectTick()
{
    // Links are opened once; UDP just keeps polling. TCP (and a UDP socket that errored) needs a
    // periodic re-open while the device is silent — with a slow backoff so an absent device costs nothing.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool anySilent = !_gimbal->connected() || (aiInstalled() && !_ai->connected());
    if (!anySilent) {
        _silentSinceMs = now;
        _reconnectBackoffS = 2;
        return;
    }
    if (_silentSinceMs < 0) {
        _silentSinceMs = now;
    }
    if ((now - _silentSinceMs) / 1000 < std::max(kReconnectAfterSilentS, _reconnectBackoffS)) {
        return;
    }
    qCDebug(SiyiManagerLog) << "re-opening silent links (backoff" << _reconnectBackoffS << "s)";
    if (!_gimbal->connected()) _gimbal->start();
    if (aiInstalled() && !_ai->connected()) _ai->start();
    _silentSinceMs = now;
    _reconnectBackoffS = std::min(kReconnectMaxBackoffS, _reconnectBackoffS * 2);
}

void SiyiManager::_activeVehicleChanged(Vehicle *vehicle)
{
    if (_vehicle) {
        disconnect(_vehicle, &Vehicle::mavlinkMessageReceived, this, &SiyiManager::_mavlinkMessageReceived);
    }
    _vehicle = vehicle;
    if (_vehicle) {
        connect(_vehicle, &Vehicle::mavlinkMessageReceived, this, &SiyiManager::_mavlinkMessageReceived);
    }
}

void SiyiManager::_mavlinkMessageReceived(const mavlink_message_t &message)
{
    if (message.msgid == MAVLINK_MSG_ID_ATTITUDE) {
        mavlink_attitude_t att;
        mavlink_msg_attitude_decode(&message, &att);
        double yawDeg = att.yaw * 180.0 / M_PI;
        if (yawDeg < 0) yawDeg += 360.0;
        _loiter->setAircraftYaw(yawDeg);
        if (_gimbal->connected()) {
            // helps the gimbal's own stabilisation / lock mode
            _gimbal->sendFcAttitude(att.roll * 180.0f / float(M_PI), att.pitch * 180.0f / float(M_PI), float(yawDeg));
        }
    }
}

// ------------------------------------------------------------------------------------------ state chip
void SiyiManager::_updateLockState()
{
    LockState s = LockOff;
    if (!gimbalOnly() && aiActive() && _ai->aiEnabled()) {
        if (_ai->tracking() && _ai->targetFresh()) {
            s = _ai->targetLost() ? LockLost : LockLocked;
        } else if (_ai->tracking()) {
            s = LockLost;
        } else {
            s = LockSearching;
        }
    }
    _setLockState(s);
}

void SiyiManager::_setLockState(LockState s)
{
    if (s == _lockState) {
        emit lockStateChanged();   // target label / mode may have changed
        return;
    }
    const LockState old = _lockState;
    _lockState = s;
    qCDebug(SiyiManagerLog) << "lock state" << lockStateName();
    if (s == LockLocked && old != LockLocked) {
        _loiter->onLocked();
    }
    emit lockStateChanged();
}

QString SiyiManager::lockStateName() const
{
    switch (_lockState) {
    case LockSearching: return tr("SEARCHING");
    case LockLocked:    return tr("LOCKED");
    case LockLost:      return tr("LOST");
    default:            return tr("AI OFF");
    }
}

QString SiyiManager::statusText() const
{
    if (!active()) {
        return enabled() ? tr("SIYI: no gimbal") : QString();
    }
    if (gimbalOnly()) {
        // no AI on this rig: the chip only shows the gimbal mode (and that the module is missing if it was expected)
        QString s = aiInstalled() ? tr("AI: NOT FOUND") : tr("GIMBAL");
        if (_gimbal->motionMode() != MotionMode::Unknown) {
            s += QStringLiteral("  [") + _gimbal->motionModeName() + QLatin1Char(']');
        }
        return s;
    }
    QString s = lockStateName();
    if (_lockState == LockLocked || _lockState == LockLost) {
        s += QStringLiteral(" · ") + _ai->targetTypeName().toLower();
    }
    if (_gimbal->motionMode() != MotionMode::Unknown) {
        s += QStringLiteral("  [") + _gimbal->motionModeName() + QLatin1Char(']');
    }
    return s;
}

void SiyiManager::_setWarning(const QString &text)
{
    if (_warning != text) {
        _warning = text;
        emit warningChanged();
    }
}

void SiyiManager::_setBusy(bool busy)
{
    if (_busy != busy) {
        _busy = busy;
        emit busyChanged();
    }
}

void SiyiManager::_onGimbalAttitude()
{
    if (_gimbal->atYawLimit() && _gimbal->aiControlled()) {
        if (_settings->autoRecoverYawLimit()->rawValue().toBool()) {
            _setWarning(tr("Gimbal yaw stop — recovering"));
            recoverYawLimit();
        } else {
            _setWarning(tr("Gimbal at yaw stop — tap RECENTER"));
        }
    } else if (!_warning.isEmpty() && !_gimbal->atYawLimit()) {
        _setWarning(QString());
    }
}

void SiyiManager::_onGimbalMotionMode(int mode)
{
    Q_UNUSED(mode);
    _updateLockState();
}

// ------------------------------------------------------------------------------------------ tap → lock
void SiyiManager::tap(double nx, double ny)
{
    if (!_settings->tapToTrack()->rawValue().toBool()) {
        return;
    }
    if (gimbalOnly()) {
        _pointCameraAt(nx, ny);
        return;
    }
    if (!aiActive()) {
        emit toast(tr("SIYI: AI module offline"));
        return;
    }
    if (_busy) {
        return;
    }
    if (_ai->tracking() && !_settings->autoRetarget()->rawValue().toBool()) {
        emit toast(tr("SIYI: cancel the current lock first"));
        return;
    }
    if (!_ai->aiEnabled()) {
        if (!_settings->autoEnableAi()->rawValue().toBool()) {
            emit toast(tr("SIYI: AI recognition is off"));
            return;
        }
        _setBusy(true);
        _ai->setAiEnabled(true, [this, nx, ny](bool ok) {
            if (!ok) {
                _setBusy(false);
                emit toast(tr("SIYI: could not enable AI"));
                return;
            }
            _waitForAiControl(15, [this, nx, ny](bool armed) {
                _setBusy(false);
                if (armed) _pickTarget(nx, ny);
                else emit toast(tr("SIYI: gimbal did not enter AI control"));
            });
        });
        return;
    }
    if (!_gimbal->aiControlled() && _gimbal->connected()) {
        // AI is on but the gimbal fell out of mode 3 (a Lock/Follow/FPV command ends it): re-arm
        _setBusy(true);
        _ai->rearm([this, nx, ny](bool ok) {
            if (!ok) {
                _setBusy(false);
                emit toast(tr("SIYI: re-arm failed"));
                return;
            }
            _waitForAiControl(15, [this, nx, ny](bool armed) {
                _setBusy(false);
                if (armed) _pickTarget(nx, ny);
                else emit toast(tr("SIYI: gimbal did not enter AI control"));
            });
        });
        return;
    }
    _pickTarget(nx, ny);
}

void SiyiManager::_waitForAiControl(int attemptsLeft, std::function<void(bool)> then)
{
    if (_gimbal->aiControlled() || !_gimbal->connected()) {
        then(true);   // without a gimbal link we cannot confirm; let the module answer
        return;
    }
    if (attemptsLeft <= 0) {
        then(false);
        return;
    }
    _gimbal->requestState();
    QTimer::singleShot(200, this, [this, attemptsLeft, then]() { _waitForAiControl(attemptsLeft - 1, then); });
}

void SiyiManager::_pickTarget(double nx, double ny)
{
    _setBusy(true);
    const int x = static_cast<int>(qBound(0.0, nx, 1.0) * kAiFrameWidth);
    const int y = static_cast<int>(qBound(0.0, ny, 1.0) * kAiFrameHeight);
    qCDebug(SiyiManagerLog) << "pick target at" << x << y;
    _ai->trackPoint(x, y, [this](AiTrackResult r) {
        _setBusy(false);
        if (r == AiTrackResult::Ok) {
            emit toast(tr("SIYI: target locked"));
            _ai->setCoordStream(true);
        } else if (r == AiTrackResult::GimbalNotUnderAi) {
            emit toast(tr("SIYI: gimbal not under AI control — tap again"));
        } else {
            emit toast(tr("SIYI: %1").arg(aiTrackResultName(r)));
        }
        _updateLockState();
    });
}

void SiyiManager::_pointCameraAt(double nx, double ny)
{
    // No AI: slew the gimbal so the tapped spot becomes the centre of the picture, then autofocus there.
    if (!active()) {
        return;
    }
    if (_gimbal->aiControlled()) {
        _gimbal->setMotionMode(1);   // cannot happen without a module, but never send angles into mode 3
        return;
    }
    double dyaw = 0, dpitch = 0;
    SiyiTargetSolver::pointingDelta(SiyiGimbal::horizontalFovDeg(_gimbal->zoom(), _gimbal->model()), 16.0 / 9.0, nx, ny, _gimbal->pitch(), dyaw, dpitch);
    const double yaw   = qBound(kZr10YawMin,   _gimbal->yaw()   + dyaw,   kZr10YawMax);
    const double pitch = qBound(kZr10PitchMin, _gimbal->pitch() + dpitch, kZr10PitchMax);
    qCDebug(SiyiManagerLog) << "point camera at" << nx << ny << "->" << yaw << pitch;
    _gimbal->setAngle(yaw, pitch);
    _gimbal->autoFocus(static_cast<int>(qBound(0.0, nx, 1.0) * kAiFrameWidth), static_cast<int>(qBound(0.0, ny, 1.0) * kAiFrameHeight));
}

void SiyiManager::cancelLock()
{
    _loiter->onLockCancelled();
    _ai->cancelTrack([this](AiTrackResult) {
        _updateLockState();
    });
}

// ------------------------------------------------------------------------------------------ drag → rate
double SiyiManager::_shape(double v) const
{
    const double dead = _settings->dragDeadZone()->rawValue().toDouble();
    const double full = std::max(dead + 0.01, _settings->dragFullScale()->rawValue().toDouble());
    const double expo = qBound(0.0, _settings->dragExpo()->rawValue().toDouble(), 1.0);
    const double mag = std::fabs(v);
    if (mag <= dead) return 0.0;
    double n = qBound(0.0, (mag - dead) / (full - dead), 1.0);
    n = (1.0 - expo) * n + expo * n * n * n;
    return std::copysign(n, v);
}

void SiyiManager::dragBegin(double nx, double ny, double minScreenDim)
{
    if (!_settings->dragToMove()->rawValue().toBool() || !active()) {
        return;
    }
    if (_gimbal->aiControlled()) {
        if (!_settings->dragCancelsLock()->rawValue().toBool()) {
            emit toast(tr("SIYI: gimbal under AI control — cancel lock to steer"));
            return;
        }
        // Manual motion is ignored in mode 3: drop the lock and take the gimbal back (Follow).
        cancelLock();
        _gimbal->setMotionMode(1);
    }
    _dragging = true;
    _dragOrigin = QPointF(nx, ny);
    _dragRaw = QPointF(0, 0);
    _dragVector = QPointF(0, 0);
    _dragScale = std::max(1.0, minScreenDim);
    _lastYawPct = _lastPitchPct = 0;
    _dragTimer.start();
    emit dragChanged();
}

void SiyiManager::dragUpdate(double nx, double ny)
{
    if (!_dragging) return;
    // normalised deltas are in "fraction of the smaller screen dimension" so the feel is size-independent;
    // QML passes nx/ny as fractions of the video item, so rescale by the item size ratio it also supplies.
    _dragRaw = QPointF(nx - _dragOrigin.x(), ny - _dragOrigin.y());
    _dragVector = QPointF(_shape(_dragRaw.x()), _shape(_dragRaw.y()));
    emit dragChanged();
}

void SiyiManager::dragEnd()
{
    if (!_dragging) return;
    _dragging = false;
    _dragTimer.stop();
    _dragVector = QPointF(0, 0);
    _gimbal->rotate(0, 0);
    _lastYawPct = _lastPitchPct = 0;
    emit dragChanged();
}

void SiyiManager::_dragTick()
{
    if (!_dragging) return;
    const double maxRate = _settings->dragMaxRate()->rawValue().toDouble();
    const double invert = _settings->dragInvertPitch()->rawValue().toBool() ? 1.0 : -1.0;   // screen y down = pitch down
    const int yawPct   = static_cast<int>(std::lround(_dragVector.x() * maxRate));
    const int pitchPct = static_cast<int>(std::lround(_dragVector.y() * maxRate * invert));
    _gimbal->rotate(yawPct, pitchPct);
    _lastYawPct = yawPct;
    _lastPitchPct = pitchPct;
}

// ------------------------------------------------------------------------------------------ zoom / actions
void SiyiManager::wheel(int notches)
{
    if (!_settings->wheelZoom()->rawValue().toBool() || !active() || notches == 0) return;
    if (_settings->wheelInvert()->rawValue().toBool()) notches = -notches;
    zoomBy(notches * _settings->wheelZoomStep()->rawValue().toDouble());
}

void SiyiManager::zoomBy(double delta)
{
    _gimbal->zoomTo(_gimbal->zoom() + delta);
}

void SiyiManager::zoomStep(int direction)
{
    _gimbal->zoomStep(direction);
}

void SiyiManager::toggleAi()
{
    if (!aiActive()) return;
    const bool on = !_ai->aiEnabled();
    if (!on) {
        _loiter->onLockCancelled();
    }
    _ai->setAiEnabled(on, [this, on](bool ok) {
        if (!ok) emit toast(tr("SIYI: AI switch failed"));
        else if (on) _ai->setCoordStream(true);
        _updateLockState();
    });
}

void SiyiManager::centerGimbal()
{
    _gimbal->center();
}

void SiyiManager::recoverYawLimit()
{
    _loiter->onLockCancelled();
    _gimbal->setMotionMode(1);
    QTimer::singleShot(700, this, [this]() { _gimbal->center(); });
}

void SiyiManager::setMotionMode(int mode)
{
    if (_gimbal->aiControlled()) {
        _loiter->onLockCancelled();
    }
    _gimbal->setMotionMode(mode);
}

void SiyiManager::takePhoto()    { _gimbal->takePhoto(); }
void SiyiManager::toggleRecord() { _gimbal->toggleRecord(); }
void SiyiManager::autoFocus()    { _gimbal->autoFocus(); }

QStringList SiyiManager::actionNames() const
{
    return {kActionZoomIn, kActionZoomOut, kActionCancelLock, kActionCenter, kActionToggleAi,
            kActionPhoto, kActionRecord, kActionLoiter, kActionStopLoiter};
}

void SiyiManager::performAction(const QString &name)
{
    if (!active()) return;
    if      (name == QLatin1String(kActionZoomIn))     zoomBy(+_settings->wheelZoomStep()->rawValue().toDouble());
    else if (name == QLatin1String(kActionZoomOut))    zoomBy(-_settings->wheelZoomStep()->rawValue().toDouble());
    else if (name == QLatin1String(kActionCancelLock)) cancelLock();
    else if (name == QLatin1String(kActionCenter))     centerGimbal();
    else if (name == QLatin1String(kActionToggleAi))   toggleAi();
    else if (name == QLatin1String(kActionPhoto))      takePhoto();
    else if (name == QLatin1String(kActionRecord))     toggleRecord();
    else if (name == QLatin1String(kActionLoiter))     _loiter->engage();
    else if (name == QLatin1String(kActionStopLoiter)) _loiter->disengage();
}
