/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiTargetSolverTest.h"
#include "SiyiTargetSolver.h"
#include "SiyiGimbal.h"

#include <QtTest/QTest>

#include <cmath>

using namespace SiyiTargetSolver;

static Inputs baseInputs()
{
    Inputs in;
    in.aircraft = QGeoCoordinate(47.3977, 8.5456, 600.0);   // 100 m above 500 m ground
    in.aircraftHeadingDeg = 0;
    in.gimbalYawDeg = 0;
    in.gimbalPitchDeg = -45;
    in.hfovDeg = 61.5;
    in.minDepressionDeg = 10;
    in.maxRangeM = 3000;
    return in;
}

void SiyiTargetSolverTest::_straightDown()
{
    Inputs in = baseInputs();
    in.gimbalPitchDeg = -90;
    const Result r = solve(in, 500.0);
    QVERIFY2(r.ok, qPrintable(r.reason));
    QVERIFY(std::fabs(r.depressionDeg - 90.0) < 0.01);
    QVERIFY(r.horizontalRangeM < 0.1);
    QVERIFY(std::fabs(r.slantRangeM - 100.0) < 0.01);
    QVERIFY(in.aircraft.distanceTo(r.ground) < 0.5);
    QCOMPARE(r.ground.altitude(), 500.0);
}

void SiyiTargetSolverTest::_forwardLookDown()
{
    Inputs in = baseInputs();   // 45° down, heading north
    const Result r = solve(in, 500.0);
    QVERIFY2(r.ok, qPrintable(r.reason));
    QVERIFY(std::fabs(r.depressionDeg - 45.0) < 0.01);
    QVERIFY(std::fabs(r.horizontalRangeM - 100.0) < 0.01);
    QVERIFY(std::fabs(r.bearingDeg - 0.0) < 0.01 || std::fabs(r.bearingDeg - 360.0) < 0.01);
    QVERIFY(std::fabs(in.aircraft.distanceTo(r.ground) - 100.0) < 0.5);
    QVERIFY(std::fabs(in.aircraft.azimuthTo(r.ground) - 0.0) < 0.5 || std::fabs(in.aircraft.azimuthTo(r.ground) - 360.0) < 0.5);
}

void SiyiTargetSolverTest::_yawRelativeToHeading()
{
    Inputs in = baseInputs();
    in.aircraftHeadingDeg = 90;    // flying east
    in.gimbalYawDeg = 90;          // camera to the right of the nose → looking south
    Result r = solve(in, 500.0);
    QVERIFY2(r.ok, qPrintable(r.reason));
    QVERIFY(std::fabs(r.bearingDeg - 180.0) < 0.01);

    in.gimbalYawIsAbsolute = true; // reported yaw already a compass bearing
    r = solve(in, 500.0);
    QVERIFY(std::fabs(r.bearingDeg - 90.0) < 0.01);

    in.gimbalYawIsAbsolute = false;
    in.gimbalYawDeg = -100;        // left of the nose, wraps: 90 - 100 = -10 → 350
    r = solve(in, 500.0);
    QVERIFY(std::fabs(r.bearingDeg - 350.0) < 0.01);
}

void SiyiTargetSolverTest::_inPictureOffset()
{
    Inputs in = baseInputs();
    in.gimbalPitchDeg = -30;
    // target at the right edge of the picture: bearing shifts right by ~hfov/2 (in the pitched plane)
    in.targetNx = 1.0;
    Result right = solve(in, 500.0);
    QVERIFY2(right.ok, qPrintable(right.reason));
    QVERIFY(right.bearingDeg > 20.0 && right.bearingDeg < 40.0);

    in.targetNx = 0.0;
    Result left = solve(in, 500.0);
    QVERIFY(left.bearingDeg > 320.0 && left.bearingDeg < 340.0);
    QVERIFY(std::fabs((360.0 - left.bearingDeg) - right.bearingDeg) < 0.01);   // symmetric

    // target at the bottom of the picture looks steeper (larger depression) than the centre
    in.targetNx = 0.5;
    in.targetNy = 1.0;
    Result bottom = solve(in, 500.0);
    QVERIFY(bottom.depressionDeg > 30.0 + 10.0);
    in.targetNy = 0.0;
    Result top = solve(in, 500.0);
    QVERIFY(top.depressionDeg < 30.0 - 10.0);
    // vertical half-FOV at 16:9 from 61.5° HFOV is ~18.5°
    QVERIFY(std::fabs((bottom.depressionDeg - 30.0) - 18.5) < 0.6);
}

void SiyiTargetSolverTest::_sanityGates()
{
    Inputs in = baseInputs();
    in.gimbalPitchDeg = -5;   // shallower than the 10° gate
    Result r = solve(in, 500.0);
    QVERIFY(!r.ok);
    QVERIFY(r.reason.contains(QStringLiteral("shallow")));

    in.gimbalPitchDeg = -12;
    in.maxRangeM = 200;       // slant range would be ~481 m
    r = solve(in, 500.0);
    QVERIFY(!r.ok);
    QVERIFY(r.reason.contains(QStringLiteral("range")));

    in.maxRangeM = 3000;
    r = solve(in, 650.0);     // "ground" above the aircraft
    QVERIFY(!r.ok);

    in.aircraft = QGeoCoordinate();
    r = solve(in, 500.0);
    QVERIFY(!r.ok);
}

void SiyiTargetSolverTest::_terrainIteration()
{
    // A rising slope in front of the aircraft: iterating with the terrain height at the previous
    // solution must converge to a closer point than the flat-earth guess.
    Inputs in = baseInputs();
    in.gimbalPitchDeg = -30;
    auto terrainAt = [&](const QGeoCoordinate &c) {   // 500 m at the aircraft, +0.3 m per metre north
        return 500.0 + 0.3 * in.aircraft.distanceTo(c);
    };
    Result flat = solve(in, 500.0);
    QVERIFY(flat.ok);
    Result it = flat;
    for (int i = 0; i < 20; ++i) {
        Result next = solve(in, terrainAt(it.ground));
        QVERIFY(next.ok);
        it = next;
    }
    QVERIFY(it.horizontalRangeM < flat.horizontalRangeM);
    // converged: the terrain height at the solution matches the height the solution used
    QVERIFY(std::fabs(terrainAt(it.ground) - it.ground.altitude()) < 0.5);
    // analytic: h/tan(30°) with h = 100 - 0.3 d → d = 100/(tan30 + 0.3)
    const double d = 100.0 / (std::tan(30.0 * M_PI / 180.0) + 0.3);
    QVERIFY(std::fabs(it.horizontalRangeM - d) < 0.5);
}

void SiyiTargetSolverTest::_loiterDirection()
{
    QCOMPARE(preferredLoiterDirection(30), +1);     // target right → clockwise
    QCOMPARE(preferredLoiterDirection(-30), -1);
    QCOMPARE(preferredLoiterDirection(0), +1);
    QCOMPARE(preferredLoiterDirection(200), -1);    // 200° wraps to -160° (left)
    QCOMPARE(preferredLoiterDirection(-200), +1);
}

void SiyiTargetSolverTest::_fovModel()
{
    QVERIFY(std::fabs(SiyiGimbal::horizontalFovDeg(1.0) - 61.5) < 0.01);
    QVERIFY(std::fabs(SiyiGimbal::horizontalFovDeg(10.0) - 7.0) < 0.3);    // manual: 7° at 10×
    QVERIFY(SiyiGimbal::horizontalFovDeg(30.0) < SiyiGimbal::horizontalFovDeg(10.0));
    QVERIFY(std::fabs(SiyiGimbal::horizontalFovDeg(0.5) - 61.5) < 0.01);   // clamps below 1×
}

void SiyiTargetSolverTest::_pointingDelta()
{
    double dy = 0, dp = 0;
    pointingDelta(61.5, 16.0 / 9.0, 0.5, 0.5, 0.0, dy, dp);
    QVERIFY(std::fabs(dy) < 1e-9 && std::fabs(dp) < 1e-9);

    pointingDelta(61.5, 16.0 / 9.0, 1.0, 0.5, 0.0, dy, dp);    // level camera, right edge → +half HFOV
    QVERIFY(std::fabs(dy - 30.75) < 1e-6);
    QVERIFY(std::fabs(dp) < 1e-9);

    pointingDelta(61.5, 16.0 / 9.0, 0.5, 1.0, 0.0, dy, dp);    // bottom edge → pitch down by half VFOV (~18.5°)
    QVERIFY(std::fabs(dy) < 1e-9);
    QVERIFY(dp < 0 && std::fabs(-dp - 18.5) < 0.6);

    pointingDelta(7.0, 16.0 / 9.0, 0.0, 0.0, 0.0, dy, dp);     // zoomed in: small deltas, up-left
    QVERIFY(std::fabs(dy + 3.5) < 1e-6);
    QVERIFY(dp > 0 && dp < 3.5);

    // pitched down 60°: the same right-edge offset needs much more pan than 30.75°
    pointingDelta(61.5, 16.0 / 9.0, 1.0, 0.5, -60.0, dy, dp);
    QVERIFY(dy > 40.0);
    QVERIFY(dp > 0);                                            // and the new pitch is shallower

    // exactness: after applying the deltas, the picture centre looks where the tapped point was
    Inputs in = baseInputs();
    in.gimbalPitchDeg = -40; in.targetNx = 0.8; in.targetNy = 0.3;
    double b1, d1; lineOfSight(in, b1, d1);
    pointingDelta(in.hfovDeg, in.aspect, in.targetNx, in.targetNy, in.gimbalPitchDeg, dy, dp);
    Inputs c = in; c.targetNx = 0.5; c.targetNy = 0.5; c.gimbalYawDeg += dy; c.gimbalPitchDeg += dp;
    double b2, d2; lineOfSight(c, b2, d2);
    QVERIFY(std::fabs(b1 - b2) < 1e-6);
    QVERIFY(std::fabs(d1 - d2) < 1e-6);
}
