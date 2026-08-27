/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiProtocolTest.h"
#include "SiyiProtocol.h"

#include <QtTest/QTest>

using namespace Siyi;

static QByteArray hexBytes(const char *hex)
{
    return QByteArray::fromHex(QByteArray(hex).replace(' ', ""));
}

void SiyiProtocolTest::_encodeVectors()
{
    struct V { const char *name; const char *hex; Frame frame; };
    const V vectors[] = {
        {"tcp heartbeat",           "55 66 01 01 00 00 00 00 00 59 8B", Frame::build(static_cast<uint8_t>(0x00), QByteArray(1, '\0'))},
        {"working mode",            "55 66 01 00 00 00 00 19 5D 57",    Frame::build(GimbalCmd::WorkingMode)},
        {"zoom +1",                 "55 66 01 01 00 00 00 05 01 8d 64", Frame::build(GimbalCmd::ManualZoom, packManualZoom(1))},
        {"zoom -1",                 "55 66 01 01 00 00 00 05 FF 5c 6a", Frame::build(GimbalCmd::ManualZoom, packManualZoom(-1))},
        {"abs zoom 4.5 (seq 0x10)", "55 66 01 02 00 10 00 0f 04 05 6b 15", Frame::build(GimbalCmd::AbsoluteZoom, packAbsZoom(4.5), 0x10)},
        {"photo",                   "55 66 01 01 00 00 00 0c 00 34 ce", Frame::build(GimbalCmd::PhotoRecord, packPhotoRecord(PhotoRecordFunc::TakePhoto))},
        {"record",                  "55 66 01 01 00 00 00 0c 02 76 ee", Frame::build(GimbalCmd::PhotoRecord, packPhotoRecord(PhotoRecordFunc::ToggleRecord))},
        {"rotate 100 100",          "55 66 01 02 00 00 00 07 64 64 3d cf", Frame::build(GimbalCmd::Rotation, packRotation(100, 100))},
        {"center",                  "55 66 01 01 00 00 00 08 01 d1 12", Frame::build(GimbalCmd::Center, packBool(true))},
        {"hw id",                   "55 66 01 00 00 00 00 02 07 f4",    Frame::build(GimbalCmd::HardwareId)},
        {"fw",                      "55 66 01 00 00 00 00 01 64 c4",    Frame::build(GimbalCmd::FirmwareVersion)},
        {"codec main HD",           "55 66 01 09 00 00 00 21 01 02 00 05 d0 02 dc 05 00 58 45", Frame::build(GimbalCmd::CodecSet, packCodec(1, 2, 1280, 720, 1500))},
        {"codec rec 4K h265 15M",   "55 66 01 09 00 00 00 21 00 02 00 0f 70 08 98 3a 00 70 be", Frame::build(GimbalCmd::CodecSet, packCodec(0, 2, 3840, 2160, 15000))},
        {"ai mode on",              "55 66 01 01 00 00 00 04 01 bc 57", Frame::build(AiCmd::AiModeSet, packBool(true))},
        {"ai track (640,512)",      "55 66 01 05 00 00 00 06 01 80 02 00 02 e7 1a", Frame::build(AiCmd::TrackTarget, packAiTrack(1, 640, 512))},
        {"ai cancel",               "55 66 01 05 00 00 00 06 00 80 02 00 02 b6 b0", Frame::build(AiCmd::TrackTarget, packAiCancel())},
        {"ai stream on (seq 2)",    "55 66 01 01 00 02 00 09 01 88 cc", Frame::build(AiCmd::CoordStreamSet, packBool(true), 2)},
    };
    for (const V &v : vectors) {
        const QByteArray want = hexBytes(v.hex);
        const QByteArray got = v.frame.encode();
        QVERIFY2(got == want, qPrintable(QStringLiteral("%1: got %2 want %3").arg(v.name, QString::fromLatin1(got.toHex(' ')), QString::fromLatin1(want.toHex(' ')))));
    }
}

void SiyiProtocolTest::_parseAiCoordinateStream()
{
    FrameParser p;
    const QVector<Frame> frames = p.feed(hexBytes("55 66 02 0a 00 bc 04 0a 80 02 75 01 01 05 b1 02 00 00 59 67"));
    QCOMPARE(frames.size(), 1);
    QVERIFY(frames[0].isAck);
    QCOMPARE(p.crcErrors(), 0);
    const auto c = decodeAiCoordinate(frames[0].data);
    QVERIFY(c.has_value());
    QCOMPARE(c->x, 640);
    QCOMPARE(c->y, 373);
    QCOMPARE(c->w, 0x0501);
    QCOMPARE(c->h, 0x02b1);
    QCOMPARE(c->targetType, AiTargetType::Person);
    QCOMPARE(c->trackState, AiTrackState::TrackingAi);
}

void SiyiProtocolTest::_parseSplitAndGarbage()
{
    const QByteArray raw = hexBytes("55 66 02 01 00 02 00 08 00 1a 37");
    FrameParser p;
    QVERIFY(p.feed(QByteArray("\x00\x11", 2) + raw.left(5)).isEmpty());
    const QVector<Frame> frames = p.feed(raw.mid(5) + QByteArray("\x55", 1));
    QCOMPARE(frames.size(), 1);
    QCOMPARE(frames[0].cmd, static_cast<uint8_t>(0x08));
    QCOMPARE(decodeAiCoordStreamState(frames[0].data).value_or(-1), 0);
    QCOMPARE(p.resyncs(), 1);
}

void SiyiProtocolTest::_crcReject()
{
    FrameParser p;
    QVERIFY(p.feed(hexBytes("55 66 01 01 00 00 00 08 01 d1 13")).isEmpty());
    QCOMPARE(p.crcErrors(), 1);
}

void SiyiProtocolTest::_decodeAttitude()
{
    const auto a = decodeAttitude(hexBytes("3a02 c4ff 0500 0000 0000 0000"));
    QVERIFY(a.has_value());
    QCOMPARE(a->yaw, 57.0);
    QCOMPARE(a->pitch, -6.0);
    QCOMPARE(a->roll, 0.5);
}

void SiyiProtocolTest::_decodeConfigVariants()
{
    // ZR10 fw 0.4.3: 6 bytes, upside-down mount, AI control mode
    const auto c6 = decodeConfigInfo(hexBytes("00 01 00 02 03 02"));
    QVERIFY(c6.has_value());
    QVERIFY(c6->hdr);
    QCOMPARE(c6->recordState, RecordState::NoTfCard);
    QCOMPARE(c6->motionMode, MotionMode::AiControl);
    QCOMPARE(c6->mounting, 2);
    QCOMPARE(c6->videoOut, -1);
    // 7-byte variant
    const auto c7 = decodeConfigInfo(hexBytes("00 00 00 01 01 01 00"));
    QVERIFY(c7.has_value());
    QCOMPARE(c7->recordState, RecordState::Recording);
    QCOMPARE(c7->motionMode, MotionMode::Follow);
    QCOMPARE(c7->videoOut, 0);
    QVERIFY(!decodeConfigInfo(hexBytes("00 01")).has_value());

    const auto fw = decodeFirmware(hexBytes("00 00 00 00 03 04 00 00 03 02 00 00"));
    QVERIFY(fw.has_value());
    QVERIFY(!fw->cameraBooted);
    QCOMPARE(fw->gimbalFw, QStringLiteral("0.4.3"));
    QCOMPARE(hardwareModelName(QStringLiteral("6B02219649")), QStringLiteral("ZR10"));
}

void SiyiProtocolTest::_packClamps()
{
    QCOMPARE(packRotation(250, -250), hexBytes("64 9c"));
    QCOMPARE(packAngle(200, -200), hexBytes("46 05 7c fc"));        // 135.0° / -90.0° in deci-degrees
    QCOMPARE(packAngle(20, 10), hexBytes("c8 00 64 00"));
    QCOMPARE(packAbsZoom(4.96), hexBytes("05 00"));
    QCOMPARE(packAbsZoom(99), hexBytes("1e 00"));
    QCOMPARE(packAiTrack(1, 100, 200, 300, 400).size(), 9);
    QCOMPARE(packAiTrack(1, 100, 200).size(), 5);
}
