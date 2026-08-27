/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiGimbal.h"

#include "QGCLoggingCategory.h"

#include <cmath>

QGC_LOGGING_CATEGORY(SiyiGimbalLog, "qgc.siyi.gimbal")

using namespace Siyi;

SiyiGimbal::SiyiGimbal(QObject *parent)
    : QObject(parent)
{
    connect(&_link, &SiyiLink::frameReceived, this, &SiyiGimbal::_onFrame);
    connect(&_link, &SiyiLink::aliveChanged, this, &SiyiGimbal::_onAliveChanged);
    connect(&_link, &SiyiLink::openChanged, this, [this](bool) { emit linkStateChanged(); });
    connect(&_link, &SiyiLink::errorOccurred, this, [this](const QString &) { emit linkStateChanged(); });

    _pollTimer.setInterval(1000);
    connect(&_pollTimer, &QTimer::timeout, this, &SiyiGimbal::_poll);
}

void SiyiGimbal::configure(const QString &host, int port, SiyiLink::Protocol protocol)
{
    _link.setEndpoint(host, port, protocol);
}

void SiyiGimbal::start()
{
    _resetInfo();
    _link.open();
    _pollTimer.start();
    _identify();
    _enableAttitudeStream();
}

void SiyiGimbal::stop()
{
    _pollTimer.stop();
    _link.close();
    _resetInfo();
}

void SiyiGimbal::_resetInfo()
{
    _hardwareId.clear();
    _model.clear();
    _cameraFw.clear();
    _gimbalFw.clear();
    _zoomFw.clear();
    _booted = false;
    _motionMode = MotionMode::Unknown;
    _recordState = RecordState::Unknown;
    _pollTick = 0;
    emit infoChanged();
    emit stateChanged();
}

// ------------------------------------------------------------------------------------------ identify / poll
void SiyiGimbal::_identify()
{
    _link.request(GimbalCmd::HardwareId, {}, [this](std::optional<QByteArray> d) {
        if (!d) return;
        if (const auto id = decodeHardwareId(*d)) {
            _hardwareId = *id;
            _model = hardwareModelName(*id);
            qCDebug(SiyiGimbalLog) << "identified" << _model << _hardwareId;
            emit infoChanged();
        }
    });
    _link.request(GimbalCmd::FirmwareVersion, {}, [this](std::optional<QByteArray> d) {
        if (!d) return;
        if (const auto fw = decodeFirmware(*d)) {
            _cameraFw = fw->cameraFw;
            _gimbalFw = fw->gimbalFw;
            _zoomFw   = fw->zoomFw;
            _booted   = fw->cameraBooted;
            emit infoChanged();
        }
    });
    _link.request(GimbalCmd::MaxZoom, {}, [this](std::optional<QByteArray> d) {
        if (!d) return;
        if (const auto z = decodeZoomLevel(*d); z && *z > 0) {
            _maxZoom = *z;
            emit zoomChanged();
        }
    });
}

void SiyiGimbal::_enableAttitudeStream()
{
    _link.request(GimbalCmd::GimbalDataStream, packDataStream(1, _attitudeStreamCode), [](std::optional<QByteArray>) {});
}

void SiyiGimbal::setAttitudeStreamCode(int freqCode)
{
    _attitudeStreamCode = qBound(0, freqCode, 7);
    if (_link.isOpen()) {
        _enableAttitudeStream();
    }
}

void SiyiGimbal::_poll()
{
    ++_pollTick;
    if (!identified() || !_booted) {
        _identify();               // camera reports 0.0.0 for ~30 s after power-on
    }
    requestState();
    if (_pollTick % 10 == 0) {
        _enableAttitudeStream();   // re-arm in case the device rebooted
    }
}

void SiyiGimbal::requestState()
{
    _link.request(GimbalCmd::WorkingMode, {}, [this](std::optional<QByteArray> d) {
        if (!d) return;
        if (const auto m = decodeWorkingMode(*d)) {
            _setMotionMode(*m);
        }
    });
    _link.request(GimbalCmd::ConfigInfo, {}, [this](std::optional<QByteArray> d) {
        if (!d) return;
        if (const auto ci = decodeConfigInfo(*d)) {
            _applyConfig(*ci);
        }
    });
    _link.request(GimbalCmd::CurrentZoom, {}, [this](std::optional<QByteArray> d) {
        if (!d) return;
        if (const auto z = decodeZoomLevel(*d); z && !qFuzzyCompare(*z, _zoom)) {
            _zoom = *z;
            emit zoomChanged();
        }
    });
}

// ------------------------------------------------------------------------------------------ rx
void SiyiGimbal::_onFrame(const Frame &frame)
{
    switch (static_cast<GimbalCmd>(frame.cmd)) {
    case GimbalCmd::Attitude:
        if (const auto a = decodeAttitude(frame.data)) {
            _applyAttitude(*a);
        }
        break;
    case GimbalCmd::FunctionFeedback:
        if (const auto code = decodeFunctionFeedback(frame.data)) {
            static const char *texts[] = {"Success", "Photo failed (check TF card)", "HDR on", "HDR off", "Record failed (check TF card)"};
            const QString text = (*code >= 0 && *code < 5) ? QString::fromLatin1(texts[*code]) : QStringLiteral("code %1").arg(*code);
            emit functionFeedback(*code, text);
            requestState();
        }
        break;
    case GimbalCmd::ManualZoom:
        if (const auto z = decodeManualZoomAck(frame.data); z && *z > 0 && !qFuzzyCompare(*z, _zoom)) {
            _zoom = *z;
            emit zoomChanged();
        }
        break;
    default:
        break;
    }
}

void SiyiGimbal::_onAliveChanged(bool alive)
{
    if (!alive) {
        _motionMode = MotionMode::Unknown;
        emit stateChanged();
    }
    emit linkStateChanged();
}

void SiyiGimbal::_applyAttitude(const AttitudeInfo &a)
{
    _att = a;
    // ZR10 mounted upside-down (0x0A mounting=2) reports pitch around ±180°; fold it back to the -90..25 frame.
    double p = a.pitch;
    if (upsideDown() && std::fabs(p) > 90.0) {
        p = (p > 0) ? p - 180.0 : p + 180.0;
    }
    _foldedPitch = p;
    emit attitudeChanged();
}

void SiyiGimbal::_applyConfig(const ConfigInfo &ci)
{
    bool changed = false;
    if (ci.hdr != _hdr) { _hdr = ci.hdr; changed = true; }
    if (ci.recordState != _recordState) { _recordState = ci.recordState; changed = true; }
    if (ci.mounting != _mounting) { _mounting = ci.mounting; changed = true; }
    if (changed) {
        emit stateChanged();
    }
    _setMotionMode(ci.motionMode);
}

void SiyiGimbal::_setMotionMode(MotionMode m)
{
    if (m == _motionMode) {
        return;
    }
    qCDebug(SiyiGimbalLog) << "motion mode" << Siyi::motionModeName(_motionMode) << "->" << Siyi::motionModeName(m);
    _motionMode = m;
    emit stateChanged();
    emit motionModeChanged(static_cast<int>(m));
}

bool SiyiGimbal::atYawLimit() const
{
    return std::fabs(_att.yaw) >= kZr10YawMax;
}

// ------------------------------------------------------------------------------------------ commands
void SiyiGimbal::rotate(int yawPct, int pitchPct)
{
    _link.send(GimbalCmd::Rotation, packRotation(yawPct, pitchPct));
}

void SiyiGimbal::center()
{
    _link.request(GimbalCmd::Center, packBool(true), [](std::optional<QByteArray>) {});
}

void SiyiGimbal::setAngle(double yawDeg, double pitchDeg)
{
    _link.request(GimbalCmd::ControlAngle, packAngle(yawDeg, pitchDeg), [](std::optional<QByteArray>) {});
}

void SiyiGimbal::setMotionMode(int mode)
{
    PhotoRecordFunc f;
    switch (mode) {
    case 0: f = PhotoRecordFunc::MotionLock; break;
    case 1: f = PhotoRecordFunc::MotionFollow; break;
    case 2: f = PhotoRecordFunc::MotionFpv; break;
    default: return;
    }
    _link.send(GimbalCmd::PhotoRecord, packPhotoRecord(f));   // no ack — confirmed via 0x19 poll (~0.5 s to leave mode 3)
    QTimer::singleShot(600, this, &SiyiGimbal::requestState);
}

void SiyiGimbal::zoomStep(int direction)
{
    _link.send(GimbalCmd::ManualZoom, packManualZoom(direction));
}

void SiyiGimbal::zoomTo(double zoom)
{
    _link.request(GimbalCmd::AbsoluteZoom, packAbsZoom(qBound(kZr10ZoomMin, zoom, _maxZoom)), [this](std::optional<QByteArray>) {
        QTimer::singleShot(300, this, &SiyiGimbal::requestState);
    });
}

void SiyiGimbal::focusStep(int direction)
{
    _link.send(GimbalCmd::ManualFocus, packManualFocus(direction));
}

void SiyiGimbal::autoFocus(int x, int y)
{
    _link.request(GimbalCmd::AutoFocus, packAutoFocus(x, y), [](std::optional<QByteArray>) {});
}

void SiyiGimbal::takePhoto()
{
    _link.send(GimbalCmd::PhotoRecord, packPhotoRecord(PhotoRecordFunc::TakePhoto));
}

void SiyiGimbal::toggleRecord()
{
    _link.send(GimbalCmd::PhotoRecord, packPhotoRecord(PhotoRecordFunc::ToggleRecord));
    QTimer::singleShot(500, this, &SiyiGimbal::requestState);
}

void SiyiGimbal::toggleHdr()
{
    _link.send(GimbalCmd::PhotoRecord, packPhotoRecord(PhotoRecordFunc::ToggleHdr));
    QTimer::singleShot(500, this, &SiyiGimbal::requestState);
}

void SiyiGimbal::sendFcAttitude(float rollDeg, float pitchDeg, float yawDeg)
{
    _link.send(GimbalCmd::FcAttitude, packFcAttitude(rollDeg, pitchDeg, yawDeg));
}

double SiyiGimbal::horizontalFovDeg(double zoom, const QString &model)
{
    // ZR10 manual: HFOV 61.5° at 1×, 7° at 10× optical (digital zoom beyond 10× is a crop, same formula).
    double wideHfov = 61.5;
    if (model == QLatin1String("ZR30")) wideHfov = 56.9;          // published spec, unverified
    else if (model == QLatin1String("A8 mini")) wideHfov = 81.0;   // fixed lens
    zoom = std::max(1.0, zoom);
    const double halfTan = std::tan(wideHfov * 0.5 * M_PI / 180.0) / zoom;
    return 2.0 * std::atan(halfTan) * 180.0 / M_PI;
}
