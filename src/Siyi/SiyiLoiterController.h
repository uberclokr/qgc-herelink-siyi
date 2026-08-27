/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QElapsedTimer>
#include <QtCore/QLoggingCategory>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtPositioning/QGeoCoordinate>

#include "SiyiTargetSolver.h"

Q_DECLARE_LOGGING_CATEGORY(SiyiLoiterLog)

class SiyiGimbal;
class SiyiAiModule;
class SiyiSettings;
class Vehicle;
class TerrainAtCoordinateQuery;

/// Lock-n-loiter: continuously estimates the ground position of the AI-locked target from aircraft
/// position/attitude + gimbal attitude + the target's place in the picture (+ terrain), and — when
/// engaged — keeps an ArduPlane vehicle loitering around that point in GUIDED mode, re-centring as
/// the target moves.
///
/// Safety policy (see docs/siyi/DESIGN.md):
///  * engage is explicit (a setting can auto-engage on lock),
///  * any flight-mode change we did not make disengages immediately — never fight the pilot,
///  * target lost → hold the last good centre and say so,
///  * geometry sanity gate (min look-down angle, max range) blocks bad solutions.
class SiyiLoiterController : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool           available         READ available         NOTIFY stateChanged)   ///< feature on, vehicle present
    Q_PROPERTY(bool           canEngage         READ canEngage         NOTIFY stateChanged)
    Q_PROPERTY(QString        blockReason       READ blockReason       NOTIFY stateChanged)   ///< why canEngage is false
    Q_PROPERTY(bool           engaged           READ engaged           NOTIFY stateChanged)
    Q_PROPERTY(bool           holding           READ holding           NOTIFY stateChanged)   ///< engaged but target lost: holding last centre
    Q_PROPERTY(bool           boresightMode     READ boresightMode     NOTIFY stateChanged)   ///< no AI lock: loiter on where the camera looks
    Q_PROPERTY(QString        statusText        READ statusText        NOTIFY stateChanged)
    Q_PROPERTY(bool           targetValid       READ targetValid       NOTIFY targetChanged)
    Q_PROPERTY(QString        targetReason      READ targetReason      NOTIFY targetChanged)
    Q_PROPERTY(QGeoCoordinate targetCoordinate  READ targetCoordinate  NOTIFY targetChanged)  ///< smoothed ground point
    Q_PROPERTY(double         targetRange       READ targetRange       NOTIFY targetChanged)  ///< slant range m
    Q_PROPERTY(double         targetBearing     READ targetBearing     NOTIFY targetChanged)
    Q_PROPERTY(bool           terrainWarning    READ terrainWarning    NOTIFY targetChanged)  ///< flat-earth fallback in use
    Q_PROPERTY(QGeoCoordinate loiterCenter      READ loiterCenter      NOTIFY loiterChanged)  ///< last commanded centre
    Q_PROPERTY(double         loiterRadius      READ loiterRadius      NOTIFY loiterChanged)
    Q_PROPERTY(int            loiterDirection   READ loiterDirection   NOTIFY loiterChanged)  ///< +1 CW, -1 CCW

public:
    SiyiLoiterController(SiyiGimbal *gimbal, SiyiAiModule *ai, SiyiSettings *settings, QObject *parent = nullptr);

    bool available() const;
    bool canEngage() const { return _canEngage; }
    QString blockReason() const { return _blockReason; }
    bool engaged() const { return _engaged; }
    bool holding() const { return _engaged && _holding; }
    bool boresightMode() const { return _boresight; }
    /// Gimbal-only rigs: the "target" is the camera boresight; the operator steers by dragging.
    void setBoresightMode(bool on);
    QString statusText() const;
    bool targetValid() const { return _targetValid; }
    QString targetReason() const { return _targetReason; }
    QGeoCoordinate targetCoordinate() const { return _smoothed; }
    double targetRange() const { return _lastResult.slantRangeM; }
    double targetBearing() const { return _lastResult.bearingDeg; }
    bool terrainWarning() const { return _terrainWarning; }
    QGeoCoordinate loiterCenter() const { return _commandedCenter; }
    double loiterRadius() const { return _commandedRadius; }
    int loiterDirection() const { return _direction; }

    Q_INVOKABLE void engage();
    Q_INVOKABLE void disengage();      ///< stop commanding; vehicle stays in its current mode

    /// Called by SiyiManager when the lock is cancelled by the user.
    void onLockCancelled();
    /// Called by SiyiManager when a fresh lock is achieved (for auto-engage).
    void onLocked();

    /// Raw ATTITUDE yaw from MAVLink (degrees, true), fed by SiyiManager for full precision.
    void setAircraftYaw(double yawDeg);

signals:
    void stateChanged();
    void targetChanged();
    void loiterChanged();
    void message(const QString &text);   ///< user-facing toasts

private slots:
    void _activeVehicleChanged(Vehicle *vehicle);
    void _vehicleFlightModeChanged(const QString &mode);
    void _solveTick();
    void _commandTick();
    void _terrainReceived(bool success, const QList<double> &heights);

private:
    void _evaluateGate();
    void _setEngaged(bool engaged, const QString &why);
    void _requestTerrain(const QGeoCoordinate &at);
    double _groundAltGuess() const;
    void _sendCenter(const QGeoCoordinate &center, bool force);
    double _signedRadius() const;

    SiyiGimbal   *_gimbal   = nullptr;
    SiyiAiModule *_ai       = nullptr;
    SiyiSettings *_settings = nullptr;
    QPointer<Vehicle> _vehicle;

    QTimer _solveTimer;
    QTimer _commandTimer;
    QElapsedTimer _clock;

    // solution
    SiyiTargetSolver::Result _lastResult;
    bool _targetValid = false;
    QString _targetReason;
    QGeoCoordinate _smoothed;
    qint64 _lastSmoothNs = -1;
    double _aircraftYaw = qQNaN();

    // terrain
    QPointer<TerrainAtCoordinateQuery> _terrainQuery;
    QGeoCoordinate _terrainAt;           ///< where the current groundAlt applies
    double _terrainAlt = qQNaN();
    bool _terrainWarning = false;
    qint64 _lastTerrainReqNs = -1;

    // engagement
    bool _engaged = false;
    bool _holding = false;
    bool _canEngage = false;
    QString _blockReason;
    QString _expectedMode;               ///< flight mode we put the vehicle in
    bool _modeCommandPending = false;
    QGeoCoordinate _commandedCenter;
    double _commandedRadius = 0;
    int _direction = +1;
    bool _boresight = false;
};
