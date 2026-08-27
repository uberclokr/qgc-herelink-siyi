/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

/// SIYI SDK wire protocol — shared by the ZR10 family of gimbal cameras and the AI Tracking Module II.
///
/// Frame layout (all multi-byte fields little-endian), per ZR10 User Manual v1.7 §3.5.1 and
/// AI Tracking Module II User Manual v1.2 §3.7.1:
///
///     STX      2  0x55 0x66
///     CTRL     1  bit0: need_ack, bit1: is_ack (0x01 = request wanting ack, 0x02 = ack)
///     DATA_LEN 2
///     SEQ      2
///     CMD_ID   1
///     DATA     n
///     CRC16    2  CRC-16/CCITT (poly 0x1021, init 0) over everything before it
///
/// Ported from the verified PoC (uberclokr/siyi-system, siyi/protocol.py). Behavioural notes that
/// came from real hardware (ZR10 fw 0.4.3 / AI Module II fw 1.1.0) are marked "observed".

#include <QtCore/QByteArray>
#include <QtCore/QString>
#include <QtCore/QVector>

#include <cstdint>
#include <optional>

namespace Siyi {

constexpr int kHeaderLen = 8;
constexpr int kCrcLen    = 2;
constexpr int kMaxDataLen = 4096;

/// Native resolution of the AI Tracking Module's coordinate frame (0x0A, 0x06). Origin top-left.
constexpr int kAiFrameWidth  = 1280;
constexpr int kAiFrameHeight = 720;

/// ZR10 mechanical limits (degrees).
constexpr double kZr10YawMin   = -135.0;
constexpr double kZr10YawMax   =  135.0;
constexpr double kZr10PitchMin =  -90.0;
constexpr double kZr10PitchMax =   25.0;
constexpr double kZr10ZoomMin  =    1.0;
constexpr double kZr10ZoomMax  =   30.0;

uint16_t crc16(const QByteArray &data, uint16_t init = 0);

// ---------------------------------------------------------------------------------------- CMD IDs
enum class GimbalCmd : uint8_t {
    Heartbeat        = 0x00,
    FirmwareVersion  = 0x01,
    HardwareId       = 0x02,
    AutoFocus        = 0x04,
    ManualZoom       = 0x05,
    ManualFocus      = 0x06,
    Rotation         = 0x07,
    Center           = 0x08,
    ConfigInfo       = 0x0A,
    FunctionFeedback = 0x0B,
    PhotoRecord      = 0x0C,
    Attitude         = 0x0D,
    ControlAngle     = 0x0E,
    AbsoluteZoom     = 0x0F,
    ImageModeGet     = 0x10,
    ImageModeSet     = 0x11,
    PointTemp        = 0x12,
    BoxTemp          = 0x13,
    FullTemp         = 0x14,
    LaserRange       = 0x15,
    MaxZoom          = 0x16,
    LaserTargetLatLon= 0x17,
    CurrentZoom      = 0x18,
    WorkingMode      = 0x19,
    ThermalPaletteGet= 0x1A,
    ThermalPaletteSet= 0x1B,
    CodecGet         = 0x20,
    CodecSet         = 0x21,
    FcAttitude       = 0x22,
    FcDataStreamReq  = 0x24,
    GimbalDataStream = 0x25,
    SetUtcTime       = 0x30,
    LaserStateGet    = 0x31,
    LaserStateSet    = 0x32,
    FcGps            = 0x3E,
    SingleAxis       = 0x41,
    FormatSd         = 0x48,
    SoftRestart      = 0x80,
};

enum class AiCmd : uint8_t {
    Heartbeat       = 0x00,
    FirmwareVersion = 0x01,
    AiModeGet       = 0x03,
    AiModeSet       = 0x04,
    TrackStatus     = 0x05,
    TrackTarget     = 0x06,
    CoordStreamGet  = 0x08,
    CoordStreamSet  = 0x09,
    CoordStream     = 0x0A,
    RtspToggle      = 0x0B,
};

/// Gimbal motion (working) mode as reported by 0x19 / 0x0A.
enum class MotionMode : int {
    Lock      = 0,
    Follow    = 1,
    Fpv       = 2,
    AiControl = 3,   ///< observed, undocumented: gimbal is being steered by the AI Tracking Module
    Unknown   = -1,
};

enum class RecordState : int { Off = 0, Recording = 1, NoTfCard = 2, TfCardDataLoss = 3, Unknown = -1 };

/// 0x0C function types.
enum class PhotoRecordFunc : uint8_t {
    TakePhoto      = 0,
    ToggleHdr      = 1,
    ToggleRecord   = 2,
    MotionLock     = 3,
    MotionFollow   = 4,
    MotionFpv      = 5,
};

/// AI 0x0A target type ids.
enum class AiTargetType : int { Person = 0, Car = 1, Bus = 2, Truck = 3, AnyObject = 255, Unknown = -1 };

/// AI 0x0A tracking state.
enum class AiTrackState : int {
    TrackingAi        = 0,
    IntermittentLoss  = 1,
    Lost              = 2,
    Cancelled         = 3,
    TrackingAnyObject = 4,
    Unknown           = -1,
};

/// AI 0x06 ack status.
enum class AiTrackResult : int {
    Error             = 0,
    Ok                = 1,
    NotInAiMode       = 2,
    StreamUnsupported = 3,
    GimbalNotUnderAi  = 4,   ///< gimbal left mode 3 (e.g. after a 0x0C mode command) — re-arm AI
    AlreadyTracking   = 6,   ///< observed on fw 1.1.0: cancel first, then retarget
    Unknown           = -1,
};

QString motionModeName(MotionMode m);
QString recordStateName(RecordState s);
QString aiTargetTypeName(AiTargetType t);
QString aiTrackStateName(AiTrackState s);
QString aiTrackResultName(AiTrackResult r);
QString hardwareModelName(const QString &hardwareId);   ///< "6B..." → "ZR10"

/// Attitude stream frequency codes for 0x25 (data_type 1).
int dataStreamHzFromCode(int code);   ///< 0→0, 1→2, 2→4, 3→5, 4→10, 5→20, 6→50, 7→100

// ---------------------------------------------------------------------------------------- Frame
struct Frame {
    uint8_t    cmd     = 0;
    QByteArray data;
    uint16_t   seq     = 0;
    bool       needAck = true;
    bool       isAck   = false;

    uint8_t    ctrl() const { return (needAck ? 1 : 0) | (isAck ? 2 : 0); }
    QByteArray encode() const;
    QString    hex() const;   ///< "55 66 01 ..." lower-case, space separated

    static Frame build(uint8_t cmd, const QByteArray &data = {}, uint16_t seq = 0, bool needAck = true);
    static Frame build(GimbalCmd cmd, const QByteArray &data = {}, uint16_t seq = 0, bool needAck = true) { return build(static_cast<uint8_t>(cmd), data, seq, needAck); }
    static Frame build(AiCmd cmd, const QByteArray &data = {}, uint16_t seq = 0, bool needAck = true) { return build(static_cast<uint8_t>(cmd), data, seq, needAck); }
};

/// Incremental parser: feed bytes (UDP datagrams or a TCP stream), get complete CRC-checked frames back.
class FrameParser {
public:
    QVector<Frame> feed(const QByteArray &chunk);

    int crcErrors() const { return _crcErrors; }
    int resyncs()   const { return _resyncs; }
    void reset() { _buf.clear(); }

private:
    QByteArray _buf;
    int _crcErrors = 0;
    int _resyncs   = 0;
};

// ---------------------------------------------------------------------------------------- Decoded payloads
struct FirmwareInfo {
    QString cameraFw, gimbalFw, zoomFw;
    bool cameraBooted = false;   ///< camera reports 0.0.0 for ~30 s after power-on (observed)
};

struct AttitudeInfo {
    double yaw = 0, pitch = 0, roll = 0;          ///< degrees
    double yawRate = 0, pitchRate = 0, rollRate = 0;   ///< deg/s
};

struct ConfigInfo {
    bool hdr = false;
    RecordState recordState = RecordState::Unknown;
    MotionMode  motionMode  = MotionMode::Unknown;
    int  mounting = -1;          ///< 1 normal, 2 upside down (observed on the bench ZR10), -1 unknown
    int  videoOut = -1;          ///< 0 HDMI, 1 CVBS, -1 not reported (ZR10 fw 0.4.3 reply is 6 bytes)
};

struct CodecInfo {
    int streamType = 0, codecId = 0, width = 0, height = 0, bitrateKbps = 0, fps = 0;
};

struct AiCoordinate {
    int x = 0, y = 0, w = 0, h = 0;   ///< box centre + size in the 1280×720 frame (origin top-left)
    AiTargetType targetType = AiTargetType::Unknown;
    AiTrackState trackState = AiTrackState::Unknown;
};

/// Decoders: each returns std::nullopt if the payload is too short for that command.
std::optional<FirmwareInfo> decodeFirmware(const QByteArray &d);
std::optional<QString>      decodeHardwareId(const QByteArray &d);
std::optional<MotionMode>   decodeWorkingMode(const QByteArray &d);
std::optional<ConfigInfo>   decodeConfigInfo(const QByteArray &d);
std::optional<AttitudeInfo> decodeAttitude(const QByteArray &d);
std::optional<double>       decodeZoomLevel(const QByteArray &d);          ///< 0x16 / 0x18: int + tenths
std::optional<double>       decodeManualZoomAck(const QByteArray &d);      ///< 0x05: uint16 tenths
std::optional<bool>         decodeOk(const QByteArray &d);                 ///< generic 1-byte success
std::optional<int>          decodeFunctionFeedback(const QByteArray &d);
std::optional<CodecInfo>    decodeCodec(const QByteArray &d);
std::optional<double>       decodeLaserRange(const QByteArray &d);

std::optional<QString>       decodeAiFirmware(const QByteArray &d);
std::optional<bool>          decodeAiEnabled(const QByteArray &d);
std::optional<int>           decodeAiTrackStatus(const QByteArray &d);    ///< 0 none, 1 tracking, 2 tracking any-object (observed)
std::optional<AiTrackResult> decodeAiTrackResult(const QByteArray &d);
std::optional<int>           decodeAiCoordStreamState(const QByteArray &d);
std::optional<AiCoordinate>  decodeAiCoordinate(const QByteArray &d);

// ---------------------------------------------------------------------------------------- Payload builders
QByteArray packRotation(int yawPct, int pitchPct);              ///< 0x07: -100..100 each
QByteArray packAngle(double yawDeg, double pitchDeg);           ///< 0x0E: deci-degrees (verified on hardware)
QByteArray packAbsZoom(double zoom);                            ///< 0x0F: int + tenths
QByteArray packManualZoom(int direction);                       ///< 0x05: 1 in, -1 out, 0 stop
QByteArray packManualFocus(int direction);                      ///< 0x06: 1 far, -1 near, 0 stop
QByteArray packAutoFocus(int x = 0, int y = 0);                 ///< 0x04: 1 byte, or 5 with a touch point
QByteArray packPhotoRecord(PhotoRecordFunc f);                  ///< 0x0C (no ack)
QByteArray packDataStream(int dataType, int freqCode);          ///< 0x25
QByteArray packCodec(int streamType, int codecId, int w, int h, int bitrateKbps);
QByteArray packUtcMicros(uint64_t us);
QByteArray packFcAttitude(float roll, float pitch, float yaw, float rs = 0, float ps = 0, float ys = 0);
QByteArray packAiTrack(int action, int lx, int ly, int rx = 0, int ry = 0);   ///< action 1 = start, 0 = cancel; 5-byte point or 9-byte box
QByteArray packAiCancel();                                       ///< cancel at (640,512) as in the manual example
QByteArray packBool(bool v);

} // namespace Siyi
