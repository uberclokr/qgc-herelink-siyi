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
#include <QtCore/QTimer>

#include "SiyiLink.h"
#include "SiyiProtocol.h"

Q_DECLARE_LOGGING_CATEGORY(SiyiGimbalLog)

/// Live model of a SIYI gimbal camera (ZR10 and family) over one SiyiLink.
///
/// Owns identification (hardware id, firmware), the attitude stream, periodic state polls
/// (working mode / config / zoom) and every command. Exposed to QML as
/// QGroundControl.siyiManager.gimbal.
class SiyiGimbal : public QObject
{
    Q_OBJECT

    Q_PROPERTY(bool     linkOpen        READ linkOpen       NOTIFY linkStateChanged)
    Q_PROPERTY(bool     connected       READ connected      NOTIFY linkStateChanged)   ///< something answered recently
    Q_PROPERTY(bool     identified      READ identified     NOTIFY infoChanged)        ///< hardware id received
    Q_PROPERTY(bool     booted          READ booted         NOTIFY infoChanged)        ///< camera firmware != 0.0.0
    Q_PROPERTY(QString  model           READ model          NOTIFY infoChanged)
    Q_PROPERTY(QString  hardwareId      READ hardwareId     NOTIFY infoChanged)
    Q_PROPERTY(QString  cameraFirmware  READ cameraFirmware NOTIFY infoChanged)
    Q_PROPERTY(QString  gimbalFirmware  READ gimbalFirmware NOTIFY infoChanged)
    Q_PROPERTY(QString  zoomFirmware    READ zoomFirmware   NOTIFY infoChanged)

    Q_PROPERTY(double   yaw             READ yaw            NOTIFY attitudeChanged)   ///< deg, gimbal frame as reported
    Q_PROPERTY(double   pitch           READ pitch          NOTIFY attitudeChanged)   ///< deg, folded for upside-down mount
    Q_PROPERTY(double   roll            READ roll           NOTIFY attitudeChanged)
    Q_PROPERTY(double   rawPitch        READ rawPitch       NOTIFY attitudeChanged)
    Q_PROPERTY(double   yawRate         READ yawRate        NOTIFY attitudeChanged)
    Q_PROPERTY(double   pitchRate       READ pitchRate      NOTIFY attitudeChanged)
    Q_PROPERTY(bool     atYawLimit      READ atYawLimit     NOTIFY attitudeChanged)   ///< |yaw| beyond the mechanical stop

    Q_PROPERTY(double   zoom            READ zoom           NOTIFY zoomChanged)
    Q_PROPERTY(double   maxZoom         READ maxZoom        NOTIFY zoomChanged)
    Q_PROPERTY(int      motionMode      READ motionModeInt  NOTIFY stateChanged)      ///< Siyi::MotionMode
    Q_PROPERTY(QString  motionModeName  READ motionModeName NOTIFY stateChanged)
    Q_PROPERTY(bool     aiControlled    READ aiControlled   NOTIFY stateChanged)      ///< motion mode 3
    Q_PROPERTY(int      recordState     READ recordStateInt NOTIFY stateChanged)
    Q_PROPERTY(bool     recording       READ recording      NOTIFY stateChanged)
    Q_PROPERTY(bool     hdr             READ hdr            NOTIFY stateChanged)
    Q_PROPERTY(bool     upsideDown      READ upsideDown     NOTIFY stateChanged)
    Q_PROPERTY(QString  lastError       READ lastError      NOTIFY linkStateChanged)

public:
    explicit SiyiGimbal(QObject *parent = nullptr);

    SiyiLink *link() { return &_link; }

    void configure(const QString &host, int port, SiyiLink::Protocol protocol);
    void start();     ///< open the link and begin identify / polling
    void stop();

    bool    linkOpen()       const { return _link.isOpen(); }
    bool    connected()      const { return _link.alive(); }
    bool    identified()     const { return !_hardwareId.isEmpty(); }
    bool    booted()         const { return _booted; }
    QString model()          const { return _model; }
    QString hardwareId()     const { return _hardwareId; }
    QString cameraFirmware() const { return _cameraFw; }
    QString gimbalFirmware() const { return _gimbalFw; }
    QString zoomFirmware()   const { return _zoomFw; }
    QString lastError()      const { return _link.lastError(); }

    double yaw()       const { return _att.yaw; }
    double pitch()     const { return _foldedPitch; }
    double roll()      const { return _att.roll; }
    double rawPitch()  const { return _att.pitch; }
    double yawRate()   const { return _att.yawRate; }
    double pitchRate() const { return _att.pitchRate; }
    bool   atYawLimit() const;

    double zoom()    const { return _zoom; }
    double maxZoom() const { return _maxZoom; }
    Siyi::MotionMode motionMode() const { return _motionMode; }
    int     motionModeInt()  const { return static_cast<int>(_motionMode); }
    QString motionModeName() const { return Siyi::motionModeName(_motionMode); }
    bool    aiControlled()   const { return _motionMode == Siyi::MotionMode::AiControl; }
    int     recordStateInt() const { return static_cast<int>(_recordState); }
    bool    recording()      const { return _recordState == Siyi::RecordState::Recording; }
    bool    hdr()            const { return _hdr; }
    bool    upsideDown()     const { return _mounting == 2; }

    // ---- motion
    /// Rate control, -100..100 % per axis. Send at ~10 Hz while a gesture is active; (0,0) stops.
    Q_INVOKABLE void rotate(int yawPct, int pitchPct);
    Q_INVOKABLE void center();
    Q_INVOKABLE void setAngle(double yawDeg, double pitchDeg);
    /// 0 Lock, 1 Follow, 2 FPV via 0x0C (no ack). NOTE: this ends AI control (mode 3) — SiyiManager owns that policy.
    Q_INVOKABLE void setMotionMode(int mode);

    // ---- optics
    Q_INVOKABLE void zoomStep(int direction);         ///< 1 in, -1 out, 0 stop (continuous while != 0)
    Q_INVOKABLE void zoomTo(double zoom);
    Q_INVOKABLE void focusStep(int direction);        ///< 1 far, -1 near, 0 stop
    Q_INVOKABLE void autoFocus(int x = 0, int y = 0);

    // ---- camera
    Q_INVOKABLE void takePhoto();
    Q_INVOKABLE void toggleRecord();
    Q_INVOKABLE void toggleHdr();

    // ---- streams / misc
    void setAttitudeStreamCode(int freqCode);          ///< 0x25 code (default 4 = 10 Hz)
    void sendFcAttitude(float rollDeg, float pitchDeg, float yawDeg);
    Q_INVOKABLE void requestState();                   ///< immediate poll (mode / config / zoom)

    /// Horizontal field of view (deg) of this camera at the given zoom. ZR10 optics: 61.5° at 1×, 7° at 10×.
    static double horizontalFovDeg(double zoom, const QString &model = QStringLiteral("ZR10"));

signals:
    void linkStateChanged();
    void infoChanged();
    void attitudeChanged();
    void zoomChanged();
    void stateChanged();
    void motionModeChanged(int mode);
    void functionFeedback(int code, const QString &text);

private slots:
    void _onFrame(const Siyi::Frame &frame);
    void _onAliveChanged(bool alive);
    void _poll();

private:
    void _identify();
    void _enableAttitudeStream();
    void _applyConfig(const Siyi::ConfigInfo &ci);
    void _applyAttitude(const Siyi::AttitudeInfo &a);
    void _setMotionMode(Siyi::MotionMode m);
    void _resetInfo();

    SiyiLink _link{QStringLiteral("gimbal")};
    QTimer   _pollTimer;
    int      _pollTick = 0;
    int      _attitudeStreamCode = 4;

    QString _hardwareId, _model, _cameraFw, _gimbalFw, _zoomFw;
    bool    _booted = false;
    Siyi::AttitudeInfo _att;
    double  _foldedPitch = 0;
    double  _zoom = 1.0;
    double  _maxZoom = Siyi::kZr10ZoomMax;
    Siyi::MotionMode  _motionMode  = Siyi::MotionMode::Unknown;
    Siyi::RecordState _recordState = Siyi::RecordState::Unknown;
    bool    _hdr = false;
    int     _mounting = -1;
};
