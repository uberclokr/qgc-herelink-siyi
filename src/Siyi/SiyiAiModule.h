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
#include <QtCore/QPointF>
#include <QtCore/QRectF>
#include <QtCore/QTimer>

#include "SiyiLink.h"
#include "SiyiProtocol.h"

Q_DECLARE_LOGGING_CATEGORY(SiyiAiLog)

/// Live model of the SIYI AI Tracking Module II over one SiyiLink (TCP by default — the module
/// only keeps serving while a TCP session is open, and the heartbeat doubles as liveness).
///
/// Target coordinates are in the module's 1280×720 frame (origin top-left). trackingRect() is the
/// same box normalised to 0..1 for drawing over any video size.
class SiyiAiModule : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool     linkOpen      READ linkOpen      NOTIFY linkStateChanged)
    Q_PROPERTY(bool     connected     READ connected     NOTIFY linkStateChanged)
    Q_PROPERTY(bool     identified    READ identified    NOTIFY infoChanged)
    Q_PROPERTY(QString  firmware      READ firmware      NOTIFY infoChanged)
    Q_PROPERTY(bool     aiEnabled     READ aiEnabled     NOTIFY stateChanged)
    Q_PROPERTY(int      trackStatus   READ trackStatus   NOTIFY stateChanged)     ///< 0x05: 0 none, 1 tracking, 2 tracking object
    Q_PROPERTY(bool     tracking      READ tracking      NOTIFY stateChanged)
    Q_PROPERTY(bool     targetFresh   READ targetFresh   NOTIFY targetChanged)    ///< 0x0A seen within the last second
    Q_PROPERTY(QRectF   trackingRect  READ trackingRect  NOTIFY targetChanged)    ///< normalised 0..1 (x,y,w,h), top-left origin
    Q_PROPERTY(QPointF  targetCenter  READ targetCenter  NOTIFY targetChanged)    ///< normalised centre
    Q_PROPERTY(int      targetType    READ targetType    NOTIFY targetChanged)
    Q_PROPERTY(QString  targetTypeName READ targetTypeName NOTIFY targetChanged)
    Q_PROPERTY(int      targetState   READ targetState   NOTIFY targetChanged)    ///< Siyi::AiTrackState
    Q_PROPERTY(QString  targetStateName READ targetStateName NOTIFY targetChanged)
    Q_PROPERTY(bool     targetLost    READ targetLost    NOTIFY targetChanged)
    Q_PROPERTY(QString  lastError     READ lastError     NOTIFY linkStateChanged)

public:
    explicit SiyiAiModule(QObject *parent = nullptr);

    SiyiLink *link() { return &_link; }

    void configure(const QString &host, int port, SiyiLink::Protocol protocol);
    void start();
    void stop();

    bool    linkOpen()   const { return _link.isOpen(); }
    bool    connected()  const { return _link.alive(); }
    bool    identified() const { return !_firmware.isEmpty(); }
    QString firmware()   const { return _firmware; }
    bool    aiEnabled()  const { return _aiEnabled; }
    int     trackStatus() const { return _trackStatus; }
    bool    tracking()   const { return _trackStatus > 0; }
    bool    targetFresh() const;
    QRectF  trackingRect() const;
    QPointF targetCenter() const;
    int     targetType() const { return static_cast<int>(_coord.targetType); }
    QString targetTypeName() const { return Siyi::aiTargetTypeName(_coord.targetType); }
    int     targetState() const { return static_cast<int>(_coord.trackState); }
    QString targetStateName() const { return Siyi::aiTrackStateName(_coord.trackState); }
    bool    targetLost() const { return _coord.trackState == Siyi::AiTrackState::Lost || _coord.trackState == Siyi::AiTrackState::IntermittentLoss; }
    QString lastError() const { return _link.lastError(); }
    const Siyi::AiCoordinate &coordinate() const { return _coord; }

    using ResultHandler = std::function<void(Siyi::AiTrackResult)>;

    /// AI recognition on/off (0x04). Turning it on makes the module claim the gimbal (mode 3).
    void setAiEnabled(bool on, std::function<void(bool ok)> done = {});
    /// AI off → on. Needed after any gimbal 0x0C mode command, which silently ends AI control.
    void rearm(std::function<void(bool ok)> done = {});
    /// Pick the object at a point in the 1280×720 frame. Handles status 6 (already tracking) by cancelling and retrying.
    void trackPoint(int x, int y, ResultHandler done = {});
    void trackBox(int lx, int ly, int rx, int ry, ResultHandler done = {});
    void cancelTrack(ResultHandler done = {});
    /// Normalised (0..1) convenience wrappers for QML.
    Q_INVOKABLE void trackNormalized(double nx, double ny);
    Q_INVOKABLE void cancel();
    void setCoordStream(bool on);
    void setRtspOutput(bool on);
    Q_INVOKABLE void requestState();

signals:
    void linkStateChanged();
    void infoChanged();
    void stateChanged();
    void targetChanged();
    void trackResult(int result, const QString &text);   ///< every 0x06 ack (for toasts)
    void targetLostChanged(bool lost);

private slots:
    void _onFrame(const Siyi::Frame &frame);
    void _onAliveChanged(bool alive);
    void _poll();
    void _freshnessCheck();

private:
    void _identify();
    void _sendTrack(const QByteArray &payload, ResultHandler done, int retriesLeft);
    void _setAiEnabled(bool on);
    void _setTrackStatus(int st);

    SiyiLink _link{QStringLiteral("ai")};
    QTimer   _pollTimer;
    QTimer   _freshTimer;
    QElapsedTimer _clock;
    qint64   _lastCoordNs = -1;
    bool     _wasFresh = false;
    bool     _wasLost = false;

    QString  _firmware;
    bool     _aiEnabled = false;
    int      _trackStatus = 0;
    Siyi::AiCoordinate _coord;
};
