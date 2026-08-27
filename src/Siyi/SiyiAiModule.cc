/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiAiModule.h"

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(SiyiAiLog, "qgc.siyi.ai")

using namespace Siyi;

static constexpr qint64 kFreshNs = 1000LL * 1000000LL;   // 0x0A arrives at 30 Hz while tracking

SiyiAiModule::SiyiAiModule(QObject *parent)
    : QObject(parent)
{
    _clock.start();
    connect(&_link, &SiyiLink::frameReceived, this, &SiyiAiModule::_onFrame);
    connect(&_link, &SiyiLink::aliveChanged, this, &SiyiAiModule::_onAliveChanged);
    connect(&_link, &SiyiLink::openChanged, this, [this](bool) { emit linkStateChanged(); });
    connect(&_link, &SiyiLink::errorOccurred, this, [this](const QString &) { emit linkStateChanged(); });

    _pollTimer.setInterval(1000);
    connect(&_pollTimer, &QTimer::timeout, this, &SiyiAiModule::_poll);
    _freshTimer.setInterval(250);
    connect(&_freshTimer, &QTimer::timeout, this, &SiyiAiModule::_freshnessCheck);
}

void SiyiAiModule::configure(const QString &host, int port, SiyiLink::Protocol protocol)
{
    _link.setEndpoint(host, port, protocol);
}

void SiyiAiModule::start()
{
    _firmware.clear();
    _link.open();
    _pollTimer.start();
    _freshTimer.start();
    _identify();
}

void SiyiAiModule::stop()
{
    _pollTimer.stop();
    _freshTimer.stop();
    _link.close();
    _firmware.clear();
    _setAiEnabled(false);
    _setTrackStatus(0);
    emit infoChanged();
}

void SiyiAiModule::_identify()
{
    _link.request(AiCmd::FirmwareVersion, {}, [this](std::optional<QByteArray> d) {
        if (!d) return;
        if (const auto fw = decodeAiFirmware(*d)) {
            if (_firmware != *fw) {
                _firmware = *fw;
                qCDebug(SiyiAiLog) << "AI module fw" << _firmware;
                emit infoChanged();
            }
        }
    });
}

void SiyiAiModule::_poll()
{
    if (!identified()) {
        _identify();
    }
    requestState();
}

void SiyiAiModule::requestState()
{
    _link.request(AiCmd::AiModeGet, {}, [this](std::optional<QByteArray> d) {
        if (!d) return;
        if (const auto on = decodeAiEnabled(*d)) {
            _setAiEnabled(*on);
        }
    });
    _link.request(AiCmd::TrackStatus, {}, [this](std::optional<QByteArray> d) {
        if (!d) return;
        if (const auto st = decodeAiTrackStatus(*d)) {
            _setTrackStatus(*st);
        }
    });
}

void SiyiAiModule::_onFrame(const Frame &frame)
{
    if (static_cast<AiCmd>(frame.cmd) == AiCmd::CoordStream) {
        if (const auto c = decodeAiCoordinate(frame.data)) {
            _coord = *c;
            _lastCoordNs = _clock.nsecsElapsed();
            const bool lost = targetLost();
            if (lost != _wasLost) {
                _wasLost = lost;
                emit targetLostChanged(lost);
            }
            _wasFresh = true;
            emit targetChanged();
        }
    }
}

void SiyiAiModule::_onAliveChanged(bool alive)
{
    if (!alive) {
        _setAiEnabled(false);
        _setTrackStatus(0);
    }
    emit linkStateChanged();
}

void SiyiAiModule::_freshnessCheck()
{
    const bool fresh = targetFresh();
    if (fresh != _wasFresh) {
        _wasFresh = fresh;
        emit targetChanged();
    }
}

bool SiyiAiModule::targetFresh() const
{
    return _lastCoordNs >= 0 && (_clock.nsecsElapsed() - _lastCoordNs) < kFreshNs;
}

QRectF SiyiAiModule::trackingRect() const
{
    if (!targetFresh() || _coord.w <= 0 || _coord.h <= 0) {
        return {};
    }
    return QRectF((_coord.x - _coord.w / 2.0) / kAiFrameWidth,
                  (_coord.y - _coord.h / 2.0) / kAiFrameHeight,
                  double(_coord.w) / kAiFrameWidth,
                  double(_coord.h) / kAiFrameHeight);
}

QPointF SiyiAiModule::targetCenter() const
{
    return QPointF(double(_coord.x) / kAiFrameWidth, double(_coord.y) / kAiFrameHeight);
}

void SiyiAiModule::_setAiEnabled(bool on)
{
    if (_aiEnabled != on) {
        _aiEnabled = on;
        qCDebug(SiyiAiLog) << "AI recognition" << (on ? "on" : "off");
        emit stateChanged();
    }
}

void SiyiAiModule::_setTrackStatus(int st)
{
    if (_trackStatus != st) {
        _trackStatus = st;
        qCDebug(SiyiAiLog) << "track status" << st;
        emit stateChanged();
    }
}

// ------------------------------------------------------------------------------------------ commands
void SiyiAiModule::setAiEnabled(bool on, std::function<void(bool)> done)
{
    _link.request(AiCmd::AiModeSet, packBool(on), [this, on, done](std::optional<QByteArray> d) {
        const bool ok = d && decodeAiEnabled(*d).value_or(!on) == on;
        if (ok) {
            _setAiEnabled(on);
        }
        if (done) done(ok);
    });
}

void SiyiAiModule::rearm(std::function<void(bool)> done)
{
    qCDebug(SiyiAiLog) << "re-arming AI control";
    setAiEnabled(false, [this, done](bool) {
        QTimer::singleShot(800, this, [this, done]() {
            setAiEnabled(true, [done](bool ok) {
                if (done) QTimer::singleShot(800, [done, ok]() { done(ok); });
            });
        });
    });
}

void SiyiAiModule::_sendTrack(const QByteArray &payload, ResultHandler done, int retriesLeft)
{
    _link.request(AiCmd::TrackTarget, payload, [this, payload, done, retriesLeft](std::optional<QByteArray> d) {
        const AiTrackResult r = d ? decodeAiTrackResult(*d).value_or(AiTrackResult::Unknown) : AiTrackResult::Unknown;
        emit trackResult(static_cast<int>(r), aiTrackResultName(r));

        // fw 1.1.0 answers 6 when a target is already locked: cancel and retry. Status 0 can appear for a
        // moment after a cancel, so poll a few times (~2 s) before giving up.
        if (r == AiTrackResult::AlreadyTracking && retriesLeft > 0) {
            cancelTrack([this, payload, done, retriesLeft](AiTrackResult) {
                QTimer::singleShot(300, this, [this, payload, done, retriesLeft]() { _sendTrack(payload, done, retriesLeft - 1); });
            });
            return;
        }
        if (r == AiTrackResult::Error && retriesLeft > 0 && retriesLeft < 7) {
            QTimer::singleShot(300, this, [this, payload, done, retriesLeft]() { _sendTrack(payload, done, retriesLeft - 1); });
            return;
        }
        if (r == AiTrackResult::Ok) {
            _setTrackStatus(1);
        }
        if (done) done(r);
    });
}

void SiyiAiModule::trackPoint(int x, int y, ResultHandler done)
{
    _sendTrack(packAiTrack(1, x, y), std::move(done), 7);
}

void SiyiAiModule::trackBox(int lx, int ly, int rx, int ry, ResultHandler done)
{
    _sendTrack(packAiTrack(1, lx, ly, rx, ry), std::move(done), 7);
}

void SiyiAiModule::cancelTrack(ResultHandler done)
{
    _link.request(AiCmd::TrackTarget, packAiCancel(), [this, done](std::optional<QByteArray> d) {
        const AiTrackResult r = d ? decodeAiTrackResult(*d).value_or(AiTrackResult::Unknown) : AiTrackResult::Unknown;
        _setTrackStatus(0);
        _lastCoordNs = -1;
        _coord = AiCoordinate{};
        emit targetChanged();
        if (done) done(r);
    });
}

void SiyiAiModule::trackNormalized(double nx, double ny)
{
    trackPoint(static_cast<int>(qBound(0.0, nx, 1.0) * kAiFrameWidth), static_cast<int>(qBound(0.0, ny, 1.0) * kAiFrameHeight));
}

void SiyiAiModule::cancel()
{
    cancelTrack();
}

void SiyiAiModule::setCoordStream(bool on)
{
    _link.request(AiCmd::CoordStreamSet, packBool(on), [](std::optional<QByteArray>) {});
}

void SiyiAiModule::setRtspOutput(bool on)
{
    _link.request(AiCmd::RtspToggle, packBool(on), [](std::optional<QByteArray>) {});
}
