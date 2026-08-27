/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiLoiterController.h"

#include "QGCLoggingCategory.h"

#include "FirmwarePlugin.h"
#include "MultiVehicleManager.h"
#include "SiyiAiModule.h"
#include "SiyiGimbal.h"
#include "SiyiSettings.h"
#include "TerrainQuery.h"
#include "Vehicle.h"

#include <cmath>

QGC_LOGGING_CATEGORY(SiyiLoiterLog, "qgc.siyi.loiter")

static constexpr int    kSolveMs            = 250;
static constexpr double kTerrainRefreshM    = 50.0;    // re-query terrain when the point moved this far
static constexpr qint64 kTerrainRefreshNs   = 5LL * 1000000000LL;

SiyiLoiterController::SiyiLoiterController(SiyiGimbal *gimbal, SiyiAiModule *ai, SiyiSettings *settings, QObject *parent)
    : QObject(parent)
    , _gimbal(gimbal)
    , _ai(ai)
    , _settings(settings)
{
    _clock.start();

    _solveTimer.setInterval(kSolveMs);
    connect(&_solveTimer, &QTimer::timeout, this, &SiyiLoiterController::_solveTick);
    _solveTimer.start();

    _commandTimer.setInterval(2000);
    connect(&_commandTimer, &QTimer::timeout, this, &SiyiLoiterController::_commandTick);

    connect(MultiVehicleManager::instance(), &MultiVehicleManager::activeVehicleChanged, this, &SiyiLoiterController::_activeVehicleChanged);
    _activeVehicleChanged(MultiVehicleManager::instance()->activeVehicle());

    connect(_ai, &SiyiAiModule::stateChanged, this, &SiyiLoiterController::_evaluateGate);
    connect(_ai, &SiyiAiModule::targetChanged, this, &SiyiLoiterController::_evaluateGate);
    connect(_settings->loiterEnabled(), &Fact::rawValueChanged, this, [this](const QVariant &) { _evaluateGate(); });
}

bool SiyiLoiterController::available() const
{
    return _settings->loiterEnabled()->rawValue().toBool() && _vehicle && _vehicle->apmFirmware();
}

QString SiyiLoiterController::statusText() const
{
    if (!_engaged) {
        return _canEngage ? tr("Ready") : _blockReason;
    }
    if (_holding) {
        return _boresight ? tr("NO SOLUTION — HOLDING") : tr("LOST — HOLDING");
    }
    return _boresight ? tr("LOITERING ON VIEW") : tr("LOITERING ON TARGET");
}

void SiyiLoiterController::setBoresightMode(bool on)
{
    if (_boresight == on) {
        return;
    }
    _boresight = on;
    qCDebug(SiyiLoiterLog) << (on ? "boresight (loiter-on-view) mode" : "target (AI lock) mode");
    _evaluateGate();
    emit stateChanged();
}

// ------------------------------------------------------------------------------------------ vehicle
void SiyiLoiterController::_activeVehicleChanged(Vehicle *vehicle)
{
    if (_vehicle) {
        disconnect(_vehicle, nullptr, this, nullptr);
        if (_engaged) {
            _setEngaged(false, tr("vehicle disconnected"));
        }
    }
    _vehicle = vehicle;
    if (_vehicle) {
        connect(_vehicle, &Vehicle::flightModeChanged, this, &SiyiLoiterController::_vehicleFlightModeChanged);
        connect(_vehicle, &Vehicle::armedChanged, this, [this](bool armed) {
            if (!armed && _engaged) _setEngaged(false, tr("disarmed"));
            _evaluateGate();
        });
        connect(_vehicle, &Vehicle::flyingChanged, this, [this](bool) { _evaluateGate(); });
    }
    _aircraftYaw = qQNaN();
    _evaluateGate();
    emit stateChanged();
}

void SiyiLoiterController::_vehicleFlightModeChanged(const QString &mode)
{
    if (!_engaged) {
        return;
    }
    if (_modeCommandPending && mode == _expectedMode) {
        _modeCommandPending = false;
        return;
    }
    if (mode != _expectedMode) {
        _setEngaged(false, tr("flight mode changed to %1").arg(mode));
    }
}

void SiyiLoiterController::setAircraftYaw(double yawDeg)
{
    _aircraftYaw = yawDeg;
}

// ------------------------------------------------------------------------------------------ solving
double SiyiLoiterController::_groundAltGuess() const
{
    if (!std::isnan(_terrainAlt)) {
        return _terrainAlt;
    }
    if (_vehicle) {
        const QGeoCoordinate home = _vehicle->homePosition();
        if (home.isValid() && !std::isnan(home.altitude())) {
            return home.altitude();
        }
    }
    return 0.0;
}

void SiyiLoiterController::_solveTick()
{
    if (!_vehicle || !_gimbal->connected()) {
        if (_targetValid) {
            _targetValid = false;
            _targetReason = tr("no vehicle / gimbal");
            emit targetChanged();
        }
        return;
    }

    SiyiTargetSolver::Inputs in;
    in.aircraft = _vehicle->coordinate();
    in.aircraft.setAltitude(_vehicle->altitudeAMSL()->rawValue().toDouble());
    in.aircraftHeadingDeg = std::isnan(_aircraftYaw) ? _vehicle->heading()->rawValue().toDouble() : _aircraftYaw;
    in.gimbalYawDeg = _gimbal->yaw() + _settings->gimbalYawOffset()->rawValue().toDouble();
    in.gimbalYawIsAbsolute = _settings->gimbalYawIsAbsolute()->rawValue().toBool();
    in.gimbalPitchDeg = _gimbal->pitch();
    in.hfovDeg = SiyiGimbal::horizontalFovDeg(_gimbal->zoom(), _gimbal->model());
    if (!_boresight && _ai->tracking() && _ai->targetFresh()) {
        const QPointF c = _ai->targetCenter();
        in.targetNx = c.x();
        in.targetNy = c.y();
    }
    in.minDepressionDeg = _settings->targetMinDepression()->rawValue().toDouble();
    in.maxRangeM = _settings->targetMaxRange()->rawValue().toDouble();

    const bool useTerrain = _settings->useTerrain()->rawValue().toBool();
    SiyiTargetSolver::Result r = SiyiTargetSolver::solve(in, _groundAltGuess());
    if (r.ok && useTerrain) {
        // second pass with the terrain height at the first solution if we have one nearby
        if (_terrainAt.isValid() && !std::isnan(_terrainAlt) && _terrainAt.distanceTo(r.ground) < kTerrainRefreshM) {
            r = SiyiTargetSolver::solve(in, _terrainAlt);
        } else {
            _requestTerrain(r.ground);
        }
    }
    _lastResult = r;

    const bool wasValid = _targetValid;
    _targetValid = r.ok;
    _targetReason = r.ok ? QString() : r.reason;

    if (r.ok) {
        // exponential low-pass on the ground point
        const qint64 now = _clock.nsecsElapsed();
        const double tau = _settings->targetSmoothing()->rawValue().toDouble();
        if (!_smoothed.isValid() || _lastSmoothNs < 0 || tau <= 0.0 || !wasValid) {
            _smoothed = r.ground;
        } else {
            const double dt = (now - _lastSmoothNs) / 1e9;
            const double a = 1.0 - std::exp(-dt / tau);
            const double lat = _smoothed.latitude()  + a * (r.ground.latitude()  - _smoothed.latitude());
            const double lon = _smoothed.longitude() + a * (r.ground.longitude() - _smoothed.longitude());
            const double alt = _smoothed.altitude()  + a * (r.ground.altitude()  - _smoothed.altitude());
            _smoothed = QGeoCoordinate(lat, lon, alt);
        }
        _lastSmoothNs = now;
    }
    emit targetChanged();
    _evaluateGate();
}

void SiyiLoiterController::_requestTerrain(const QGeoCoordinate &at)
{
    const qint64 now = _clock.nsecsElapsed();
    const bool moved = !_terrainAt.isValid() || _terrainAt.distanceTo(at) > kTerrainRefreshM;
    const bool stale = _lastTerrainReqNs < 0 || (now - _lastTerrainReqNs) > kTerrainRefreshNs;
    if (!moved && !stale) {
        return;
    }
    if (_terrainQuery) {
        disconnect(_terrainQuery, nullptr, this, nullptr);
        _terrainQuery = nullptr;   // autoDelete: it frees itself when its reply lands
    }
    _lastTerrainReqNs = now;
    _terrainAt = at;
    _terrainQuery = new TerrainAtCoordinateQuery(true /* autoDelete */);
    connect(_terrainQuery, &TerrainAtCoordinateQuery::terrainDataReceived, this, &SiyiLoiterController::_terrainReceived);
    _terrainQuery->requestData(QList<QGeoCoordinate>{at});
}

void SiyiLoiterController::_terrainReceived(bool success, const QList<double> &heights)
{
    _terrainQuery = nullptr;
    const bool ok = success && !heights.isEmpty() && !std::isnan(heights.first());
    if (ok) {
        _terrainAlt = heights.first();
    } else {
        _terrainAlt = qQNaN();
        _terrainAt = QGeoCoordinate();
    }
    if (_terrainWarning == ok) {
        _terrainWarning = !ok;
        if (_terrainWarning) {
            emit message(tr("SIYI: no terrain data — using flat ground, expect undesired handling"));
        }
        emit targetChanged();
    }
}

// ------------------------------------------------------------------------------------------ gate / engage
void SiyiLoiterController::_evaluateGate()
{
    QString why;
    if (!_settings->loiterEnabled()->rawValue().toBool())      why = tr("lock-n-loiter disabled");
    else if (!_vehicle)                                         why = tr("no vehicle");
    else if (!_vehicle->apmFirmware())                          why = tr("ArduPilot only");
    else if (!_vehicle->armed())                                why = tr("not armed");
    else if (!_vehicle->flying())                               why = tr("not flying");
    else if (!_boresight && !_ai->connected())                  why = tr("AI module offline");
    else if (!_boresight && (!_ai->tracking() || !_ai->targetFresh())) why = tr("no target locked");
    else if (!_targetValid)                                     why = _targetReason.isEmpty() ? tr("no ground solution") : _targetReason;

    const bool can = why.isEmpty();
    if (can != _canEngage || why != _blockReason) {
        _canEngage = can;
        _blockReason = why;
        emit stateChanged();
    }

    if (_engaged) {
        const bool lost = _boresight ? !_targetValid
                                     : (!_ai->tracking() || !_ai->targetFresh() || _ai->targetLost() || !_targetValid);
        if (lost != _holding) {
            _holding = lost;
            qCDebug(SiyiLoiterLog) << (lost ? "target lost — holding last centre" : "target reacquired");
            emit stateChanged();
        }
    }
}

void SiyiLoiterController::onLocked()
{
    if (!_engaged && _settings->loiterAutoEngage()->rawValue().toBool()) {
        // gate may need a solve tick first
        QTimer::singleShot(kSolveMs * 2, this, [this]() { if (_canEngage && !_engaged) engage(); });
    }
}

void SiyiLoiterController::onLockCancelled()
{
    if (_engaged) {
        _setEngaged(false, tr("lock cancelled"));
    }
}

double SiyiLoiterController::_signedRadius() const
{
    const double radius = std::max(20.0, _settings->loiterRadius()->rawValue().toDouble());
    return _direction >= 0 ? radius : -radius;
}

void SiyiLoiterController::engage()
{
    _evaluateGate();
    if (!_canEngage || !_vehicle) {
        emit message(tr("SIYI loiter: %1").arg(_blockReason));
        return;
    }
    const int dirSetting = _settings->loiterDirection()->rawValue().toInt();
    if (dirSetting == 1)      _direction = +1;
    else if (dirSetting == 2) _direction = -1;
    else                      _direction = SiyiTargetSolver::preferredLoiterDirection(_gimbal->yaw() + _settings->gimbalYawOffset()->rawValue().toDouble());

    _expectedMode = _vehicle->gotoFlightMode();
    _modeCommandPending = (_vehicle->flightMode() != _expectedMode);
    _engaged = true;
    _holding = false;
    _commandTimer.setInterval(static_cast<int>(_settings->loiterUpdateInterval()->rawValue().toDouble() * 1000));
    _commandTimer.start();
    _sendCenter(_smoothed, true);
    qCDebug(SiyiLoiterLog) << "engaged, dir" << _direction << "radius" << _signedRadius();
    emit message(_boresight ? tr("SIYI: loitering on view") : tr("SIYI: loitering on target"));
    emit stateChanged();
}

void SiyiLoiterController::disengage()
{
    _setEngaged(false, tr("stopped by user"));
}

void SiyiLoiterController::_setEngaged(bool engaged, const QString &why)
{
    if (_engaged == engaged) {
        return;
    }
    _engaged = engaged;
    _holding = false;
    _modeCommandPending = false;
    if (!engaged) {
        _commandTimer.stop();
        qCDebug(SiyiLoiterLog) << "disengaged:" << why;
        emit message(tr("SIYI: loiter ended — %1").arg(why));
    }
    emit stateChanged();
}

void SiyiLoiterController::_commandTick()
{
    if (!_engaged || !_vehicle) {
        return;
    }
    if (_holding) {
        return;   // keep the last centre
    }
    _sendCenter(_smoothed, false);
}

void SiyiLoiterController::_sendCenter(const QGeoCoordinate &center, bool force)
{
    if (!_vehicle || !center.isValid()) {
        return;
    }
    const double minMove = _settings->loiterMinMove()->rawValue().toDouble();
    if (!force && _commandedCenter.isValid() && _commandedCenter.distanceTo(center) < minMove
        && qFuzzyCompare(_commandedRadius, _signedRadius())) {
        return;
    }
    _commandedCenter = center;
    _commandedRadius = _signedRadius();
    qCDebug(SiyiLoiterLog) << "reposition" << center << "radius" << _commandedRadius;
    // MAV_CMD_DO_REPOSITION with CHANGE_MODE: plane loiters around the point at the signed radius, current AMSL held.
    // Go through the firmware plugin directly: Vehicle::guidedModeGotoLocation() applies the fly-view
    // "max goto distance" UI gate (1000 m default) with a toast on every call — our own range gate applies here.
    if (!_vehicle->guidedModeSupported() || !_vehicle->coordinate().isValid()) {
        return;
    }
    _vehicle->firmwarePlugin()->guidedModeGotoLocation(_vehicle, center, _commandedRadius);
    emit loiterChanged();
}
