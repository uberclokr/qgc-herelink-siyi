/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include <QtCore/QString>
#include <QtPositioning/QGeoCoordinate>

/// Pure geometry: where on the ground is the camera (or the tracked box inside the picture) looking?
///
/// The solver is deliberately synchronous and side-effect free. Terrain is handled by iterating:
/// call solve() with a ground altitude guess, query terrain at the returned point, call again with
/// the new ground altitude, until the point stops moving. SiyiLoiterController drives that loop.
namespace SiyiTargetSolver {

struct Inputs {
    QGeoCoordinate aircraft;          ///< lat/lon, altitude() must be AMSL metres
    double aircraftHeadingDeg = 0;    ///< true heading, 0..360
    double gimbalYawDeg = 0;          ///< as reported by the gimbal (+ user offset applied by caller)
    bool   gimbalYawIsAbsolute = false; ///< false: relative to airframe nose; true: already a compass bearing
    double gimbalPitchDeg = 0;        ///< earth-referenced (IMU stabilised), negative = looking down
    double hfovDeg = 61.5;            ///< horizontal FOV at current zoom
    double aspect = 16.0 / 9.0;       ///< picture aspect (AI frame is 1280×720)
    double targetNx = 0.5;            ///< target position in the picture, 0..1, 0.5 = centre
    double targetNy = 0.5;
    double minDepressionDeg = 10;     ///< reject shallower look angles
    double maxRangeM = 3000;          ///< reject longer slant ranges
};

struct Result {
    bool ok = false;
    QString reason;                   ///< why not ok (for the UI)
    QGeoCoordinate ground;            ///< lat/lon/alt(AMSL) of the intersection
    double bearingDeg = 0;            ///< aircraft → target, true
    double depressionDeg = 0;         ///< look-down angle below horizontal (positive = down)
    double slantRangeM = 0;
    double horizontalRangeM = 0;
};

/// Line-of-sight direction after adding the in-picture offset of the target box.
void lineOfSight(const Inputs &in, double &bearingDeg, double &depressionDeg);

/// Intersect the line of sight with a horizontal plane at groundAltAMSL.
Result solve(const Inputs &in, double groundAltAMSL);

/// Gimbal angle change that brings the picture point (nx, ny) to the centre of the frame, for a pan/tilt
/// gimbal whose pan axis is vertical (so a horizontal picture offset needs more pan the further the camera
/// is pitched down). dyawDeg positive to the right, dpitchDeg positive up.
void pointingDelta(double hfovDeg, double aspect, double nx, double ny, double currentPitchDeg, double &dyawDeg, double &dpitchDeg);

/// Loiter direction that keeps the target on the side with more gimbal yaw margin.
/// Returns +1 for clockwise (target on the right), -1 for counter-clockwise (target on the left).
int preferredLoiterDirection(double gimbalYawRelativeDeg);

} // namespace SiyiTargetSolver
