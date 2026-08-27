/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiProtocol.h"

#include <QtCore/QtEndian>

#include <algorithm>
#include <cmath>

namespace Siyi {

// ------------------------------------------------------------------------------------------ CRC
static const uint16_t *crcTable()
{
    static uint16_t table[256];
    static bool built = false;
    if (!built) {
        for (int i = 0; i < 256; ++i) {
            uint32_t c = static_cast<uint32_t>(i) << 8;
            for (int k = 0; k < 8; ++k) {
                c = (c & 0x8000) ? ((c << 1) ^ 0x1021) : (c << 1);
            }
            table[i] = static_cast<uint16_t>(c & 0xFFFF);
        }
        built = true;
    }
    return table;
}

uint16_t crc16(const QByteArray &data, uint16_t init)
{
    const uint16_t *tab = crcTable();
    uint16_t crc = init;
    for (const char ch : data) {
        const uint8_t b = static_cast<uint8_t>(ch);
        crc = static_cast<uint16_t>(((crc << 8) & 0xFFFF) ^ tab[((crc >> 8) & 0xFF) ^ b]);
    }
    return crc;
}

// ------------------------------------------------------------------------------------------ helpers
namespace {

inline void putU16(QByteArray &b, uint16_t v) { char t[2]; qToLittleEndian(v, t); b.append(t, 2); }
inline void putS16(QByteArray &b, int16_t v)  { char t[2]; qToLittleEndian(v, t); b.append(t, 2); }
inline void putU64(QByteArray &b, uint64_t v) { char t[8]; qToLittleEndian(v, t); b.append(t, 8); }
inline void putF32(QByteArray &b, float v)    { char t[4]; memcpy(t, &v, 4); b.append(t, 4); }

inline uint16_t getU16(const QByteArray &b, int off) { return qFromLittleEndian<uint16_t>(reinterpret_cast<const uchar *>(b.constData() + off)); }
inline int16_t  getS16(const QByteArray &b, int off) { return qFromLittleEndian<int16_t>(reinterpret_cast<const uchar *>(b.constData() + off)); }
inline uint32_t getU32(const QByteArray &b, int off) { return qFromLittleEndian<uint32_t>(reinterpret_cast<const uchar *>(b.constData() + off)); }
inline uint8_t  getU8(const QByteArray &b, int off)  { return static_cast<uint8_t>(b.at(off)); }

QString verString(uint32_t v)
{
    return QStringLiteral("%1.%2.%3").arg((v >> 16) & 0xFF).arg((v >> 8) & 0xFF).arg(v & 0xFF);
}

template <typename T> T clampT(T v, T lo, T hi) { return std::max(lo, std::min(hi, v)); }

} // namespace

// ------------------------------------------------------------------------------------------ names
QString motionModeName(MotionMode m)
{
    switch (m) {
    case MotionMode::Lock:      return QStringLiteral("Lock");
    case MotionMode::Follow:    return QStringLiteral("Follow");
    case MotionMode::Fpv:       return QStringLiteral("FPV");
    case MotionMode::AiControl: return QStringLiteral("AI control");
    default:                    return QStringLiteral("?");
    }
}

QString recordStateName(RecordState s)
{
    switch (s) {
    case RecordState::Off:            return QStringLiteral("Off");
    case RecordState::Recording:      return QStringLiteral("Recording");
    case RecordState::NoTfCard:       return QStringLiteral("No TF card");
    case RecordState::TfCardDataLoss: return QStringLiteral("TF card data loss");
    default:                          return QStringLiteral("?");
    }
}

QString aiTargetTypeName(AiTargetType t)
{
    switch (t) {
    case AiTargetType::Person:    return QStringLiteral("Person");
    case AiTargetType::Car:       return QStringLiteral("Car");
    case AiTargetType::Bus:       return QStringLiteral("Bus");
    case AiTargetType::Truck:     return QStringLiteral("Truck");
    case AiTargetType::AnyObject: return QStringLiteral("Object");
    default:                      return QStringLiteral("Target");
    }
}

QString aiTrackStateName(AiTrackState s)
{
    switch (s) {
    case AiTrackState::TrackingAi:        return QStringLiteral("Tracking");
    case AiTrackState::IntermittentLoss:  return QStringLiteral("Intermittent loss");
    case AiTrackState::Lost:              return QStringLiteral("Lost");
    case AiTrackState::Cancelled:         return QStringLiteral("Cancelled");
    case AiTrackState::TrackingAnyObject: return QStringLiteral("Tracking (object)");
    default:                              return QStringLiteral("?");
    }
}

QString aiTrackResultName(AiTrackResult r)
{
    switch (r) {
    case AiTrackResult::Error:             return QStringLiteral("Error");
    case AiTrackResult::Ok:                return QStringLiteral("OK");
    case AiTrackResult::NotInAiMode:       return QStringLiteral("Not in AI tracking mode");
    case AiTrackResult::StreamUnsupported: return QStringLiteral("Stream does not support AI tracking");
    case AiTrackResult::GimbalNotUnderAi:  return QStringLiteral("Gimbal not under AI control");
    case AiTrackResult::AlreadyTracking:   return QStringLiteral("Already tracking");
    default:                               return QStringLiteral("Unknown");
    }
}

QString hardwareModelName(const QString &hardwareId)
{
    const QString prefix = hardwareId.left(2).toUpper();
    if (prefix == QLatin1String("6B")) return QStringLiteral("ZR10");
    if (prefix == QLatin1String("73")) return QStringLiteral("A8 mini");
    if (prefix == QLatin1String("75")) return QStringLiteral("A2 mini");
    if (prefix == QLatin1String("78")) return QStringLiteral("ZR30");
    if (prefix == QLatin1String("82")) return QStringLiteral("ZT6");
    if (prefix == QLatin1String("7A")) return QStringLiteral("ZT30");
    return QStringLiteral("Unknown");
}

int dataStreamHzFromCode(int code)
{
    static const int hz[] = {0, 2, 4, 5, 10, 20, 50, 100};
    return (code >= 0 && code < 8) ? hz[code] : 0;
}

// ------------------------------------------------------------------------------------------ Frame
Frame Frame::build(uint8_t cmd, const QByteArray &data, uint16_t seq, bool needAck)
{
    Frame f;
    f.cmd = cmd;
    f.data = data;
    f.seq = seq;
    f.needAck = needAck;
    return f;
}

QByteArray Frame::encode() const
{
    QByteArray body;
    body.reserve(kHeaderLen + data.size() + kCrcLen);
    body.append('\x55');
    body.append('\x66');
    body.append(static_cast<char>(ctrl()));
    putU16(body, static_cast<uint16_t>(data.size()));
    putU16(body, seq);
    body.append(static_cast<char>(cmd));
    body.append(data);
    putU16(body, crc16(body));
    return body;
}

QString Frame::hex() const
{
    return QString::fromLatin1(encode().toHex(' '));
}

// ------------------------------------------------------------------------------------------ Parser
QVector<Frame> FrameParser::feed(const QByteArray &chunk)
{
    QVector<Frame> out;
    _buf.append(chunk);
    for (;;) {
        const int idx = _buf.indexOf("\x55\x66", 0);
        if (idx < 0) {
            // keep a trailing 0x55 in case the 0x66 arrives in the next chunk
            if (_buf.size() > 1) {
                _buf = _buf.right(1);
            }
            return out;
        }
        if (idx > 0) {
            ++_resyncs;
            _buf.remove(0, idx);
        }
        if (_buf.size() < kHeaderLen) {
            return out;
        }
        const uint8_t  ctrl = getU8(_buf, 2);
        const uint16_t dlen = getU16(_buf, 3);
        const uint16_t seq  = getU16(_buf, 5);
        const uint8_t  cmd  = getU8(_buf, 7);
        if (dlen > kMaxDataLen) {   // bogus header — skip STX and resync
            _buf.remove(0, 2);
            ++_resyncs;
            continue;
        }
        const int total = kHeaderLen + dlen + kCrcLen;
        if (_buf.size() < total) {
            return out;
        }
        const QByteArray pkt = _buf.left(total);
        _buf.remove(0, total);
        const uint16_t rxCrc = getU16(pkt, total - 2);
        if (crc16(pkt.left(total - 2)) != rxCrc) {
            ++_crcErrors;
            continue;
        }
        Frame f;
        f.cmd = cmd;
        f.seq = seq;
        f.needAck = ctrl & 1;
        f.isAck = ctrl & 2;
        f.data = pkt.mid(kHeaderLen, dlen);
        out.append(f);
    }
}

// ------------------------------------------------------------------------------------------ Decoders (gimbal)
std::optional<FirmwareInfo> decodeFirmware(const QByteArray &d)
{
    if (d.size() < 12) return std::nullopt;
    FirmwareInfo fi;
    const uint32_t cam = getU32(d, 0);
    fi.cameraFw = verString(cam);
    fi.gimbalFw = verString(getU32(d, 4));
    fi.zoomFw   = verString(getU32(d, 8));
    fi.cameraBooted = (cam & 0xFFFFFF) != 0;
    return fi;
}

std::optional<QString> decodeHardwareId(const QByteArray &d)
{
    if (d.isEmpty()) return std::nullopt;
    const int nul = d.indexOf('\0');
    return QString::fromLatin1(nul >= 0 ? d.left(nul) : d);
}

std::optional<MotionMode> decodeWorkingMode(const QByteArray &d)
{
    if (d.isEmpty()) return std::nullopt;
    const int m = getU8(d, 0);
    return (m >= 0 && m <= 3) ? static_cast<MotionMode>(m) : MotionMode::Unknown;
}

std::optional<ConfigInfo> decodeConfigInfo(const QByteArray &d)
{
    // ZR10 fw 0.4.3 returns 6 bytes (no HDMI/CVBS field); ZT6/A8 mini return 7.
    if (d.size() < 5) return std::nullopt;
    ConfigInfo ci;
    ci.hdr = getU8(d, 1) != 0;
    const int rs = getU8(d, 3);
    ci.recordState = (rs >= 0 && rs <= 3) ? static_cast<RecordState>(rs) : RecordState::Unknown;
    const int mm = getU8(d, 4);
    ci.motionMode = (mm >= 0 && mm <= 3) ? static_cast<MotionMode>(mm) : MotionMode::Unknown;
    if (d.size() >= 6) ci.mounting = getU8(d, 5);
    if (d.size() >= 7) ci.videoOut = getU8(d, 6);
    return ci;
}

std::optional<AttitudeInfo> decodeAttitude(const QByteArray &d)
{
    if (d.size() < 12) return std::nullopt;
    AttitudeInfo a;
    a.yaw       = getS16(d, 0) / 10.0;
    a.pitch     = getS16(d, 2) / 10.0;
    a.roll      = getS16(d, 4) / 10.0;
    a.yawRate   = getS16(d, 6) / 10.0;
    a.pitchRate = getS16(d, 8) / 10.0;
    a.rollRate  = getS16(d, 10) / 10.0;
    return a;
}

std::optional<double> decodeZoomLevel(const QByteArray &d)
{
    if (d.size() < 2) return std::nullopt;
    return getU8(d, 0) + getU8(d, 1) / 10.0;
}

std::optional<double> decodeManualZoomAck(const QByteArray &d)
{
    if (d.size() < 2) return std::nullopt;
    return getU16(d, 0) / 10.0;
}

std::optional<bool> decodeOk(const QByteArray &d)
{
    if (d.isEmpty()) return std::nullopt;
    return getU8(d, 0) != 0;
}

std::optional<int> decodeFunctionFeedback(const QByteArray &d)
{
    if (d.isEmpty()) return std::nullopt;
    return getU8(d, 0);
}

std::optional<CodecInfo> decodeCodec(const QByteArray &d)
{
    if (d.size() < 9) return std::nullopt;
    CodecInfo c;
    c.streamType  = getU8(d, 0);
    c.codecId     = getU8(d, 1);
    c.width       = getU16(d, 2);
    c.height      = getU16(d, 4);
    c.bitrateKbps = getU16(d, 6);
    c.fps         = getU8(d, 8);
    return c;
}

std::optional<double> decodeLaserRange(const QByteArray &d)
{
    if (d.size() < 2) return std::nullopt;
    return getU16(d, 0) / 10.0;
}

// ------------------------------------------------------------------------------------------ Decoders (AI)
std::optional<QString> decodeAiFirmware(const QByteArray &d)
{
    if (d.size() < 4) return std::nullopt;
    return verString(getU32(d, 0));
}

std::optional<bool> decodeAiEnabled(const QByteArray &d)
{
    if (d.isEmpty()) return std::nullopt;
    return getU8(d, 0) != 0;
}

std::optional<int> decodeAiTrackStatus(const QByteArray &d)
{
    if (d.isEmpty()) return std::nullopt;
    return getU8(d, 0);
}

std::optional<AiTrackResult> decodeAiTrackResult(const QByteArray &d)
{
    if (d.isEmpty()) return std::nullopt;
    switch (getU8(d, 0)) {
    case 0: return AiTrackResult::Error;
    case 1: return AiTrackResult::Ok;
    case 2: return AiTrackResult::NotInAiMode;
    case 3: return AiTrackResult::StreamUnsupported;
    case 4: return AiTrackResult::GimbalNotUnderAi;
    case 6: return AiTrackResult::AlreadyTracking;
    default: return AiTrackResult::Unknown;
    }
}

std::optional<int> decodeAiCoordStreamState(const QByteArray &d)
{
    if (d.isEmpty()) return std::nullopt;
    return getU8(d, 0);
}

std::optional<AiCoordinate> decodeAiCoordinate(const QByteArray &d)
{
    if (d.size() < 10) return std::nullopt;
    AiCoordinate c;
    c.x = getU16(d, 0);
    c.y = getU16(d, 2);
    c.w = getU16(d, 4);
    c.h = getU16(d, 6);
    const int tid = getU8(d, 8);
    switch (tid) {
    case 0: c.targetType = AiTargetType::Person; break;
    case 1: c.targetType = AiTargetType::Car; break;
    case 2: c.targetType = AiTargetType::Bus; break;
    case 3: c.targetType = AiTargetType::Truck; break;
    case 255: c.targetType = AiTargetType::AnyObject; break;
    default: c.targetType = AiTargetType::Unknown; break;
    }
    const int st = getU8(d, 9);
    c.trackState = (st >= 0 && st <= 4) ? static_cast<AiTrackState>(st) : AiTrackState::Unknown;
    return c;
}

// ------------------------------------------------------------------------------------------ Builders
QByteArray packRotation(int yawPct, int pitchPct)
{
    QByteArray b;
    b.append(static_cast<char>(static_cast<int8_t>(clampT(yawPct, -100, 100))));
    b.append(static_cast<char>(static_cast<int8_t>(clampT(pitchPct, -100, 100))));
    return b;
}

QByteArray packAngle(double yawDeg, double pitchDeg)
{
    yawDeg   = clampT(yawDeg, kZr10YawMin, kZr10YawMax);
    pitchDeg = clampT(pitchDeg, kZr10PitchMin, kZr10PitchMax);
    QByteArray b;
    putS16(b, static_cast<int16_t>(std::lround(yawDeg * 10)));
    putS16(b, static_cast<int16_t>(std::lround(pitchDeg * 10)));
    return b;
}

QByteArray packAbsZoom(double zoom)
{
    zoom = clampT(zoom, kZr10ZoomMin, kZr10ZoomMax);
    int whole = static_cast<int>(zoom);
    int frac  = static_cast<int>(std::lround((zoom - whole) * 10));
    if (frac >= 10) { ++whole; frac = 0; }
    QByteArray b;
    b.append(static_cast<char>(whole));
    b.append(static_cast<char>(frac));
    return b;
}

QByteArray packManualZoom(int direction)
{
    QByteArray b;
    b.append(static_cast<char>(static_cast<int8_t>(clampT(direction, -1, 1))));
    return b;
}

QByteArray packManualFocus(int direction)
{
    return packManualZoom(direction);
}

QByteArray packAutoFocus(int x, int y)
{
    QByteArray b;
    b.append('\x01');
    if (x || y) {
        putU16(b, static_cast<uint16_t>(x));
        putU16(b, static_cast<uint16_t>(y));
    }
    return b;
}

QByteArray packPhotoRecord(PhotoRecordFunc f)
{
    QByteArray b;
    b.append(static_cast<char>(f));
    return b;
}

QByteArray packDataStream(int dataType, int freqCode)
{
    QByteArray b;
    b.append(static_cast<char>(dataType));
    b.append(static_cast<char>(freqCode));
    return b;
}

QByteArray packCodec(int streamType, int codecId, int w, int h, int bitrateKbps)
{
    QByteArray b;
    b.append(static_cast<char>(streamType));
    b.append(static_cast<char>(codecId));
    putU16(b, static_cast<uint16_t>(w));
    putU16(b, static_cast<uint16_t>(h));
    putU16(b, static_cast<uint16_t>(bitrateKbps));
    b.append('\0');
    return b;
}

QByteArray packUtcMicros(uint64_t us)
{
    QByteArray b;
    putU64(b, us);
    return b;
}

QByteArray packFcAttitude(float roll, float pitch, float yaw, float rs, float ps, float ys)
{
    QByteArray b;
    putF32(b, roll); putF32(b, pitch); putF32(b, yaw);
    putF32(b, rs);   putF32(b, ps);    putF32(b, ys);
    return b;
}

QByteArray packAiTrack(int action, int lx, int ly, int rx, int ry)
{
    QByteArray b;
    b.append(static_cast<char>(action));
    putU16(b, static_cast<uint16_t>(clampT(lx, 0, kAiFrameWidth)));
    putU16(b, static_cast<uint16_t>(clampT(ly, 0, kAiFrameHeight)));
    if (rx != 0 || ry != 0) {
        putU16(b, static_cast<uint16_t>(clampT(rx, 0, kAiFrameWidth)));
        putU16(b, static_cast<uint16_t>(clampT(ry, 0, kAiFrameHeight)));
    }
    return b;
}

QByteArray packAiCancel()
{
    return packAiTrack(0, 640, 512);
}

QByteArray packBool(bool v)
{
    QByteArray b;
    b.append(v ? '\x01' : '\x00');
    return b;
}

} // namespace Siyi
