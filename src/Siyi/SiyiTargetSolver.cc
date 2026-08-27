/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiTargetSolver.h"

#include <cmath>

namespace SiyiTargetSolver {

static constexpr double kDeg2Rad = M_PI / 180.0;
static constexpr double kRad2Deg = 180.0 / M_PI;

static double wrap360(double deg)
{
    deg = std::fmod(deg, 360.0);
    if (deg < 0) deg += 360.0;
    return deg;
}

void lineOfSight(const Inputs &in, double &bearingDeg, double &depressionDeg)
{
    // Pinhole model: the picture spans hfov horizontally; a point at normalised x maps to an angle
    // atan((x-0.5)*2*tan(hfov/2)) off the optical axis. Vertical uses the aspect ratio.
    const double halfTanH = std::tan(in.hfovDeg * 0.5 * kDeg2Rad);
    const double halfTanV = halfTanH / in.aspect;
    const double dx = (in.targetNx - 0.5) * 2.0 * halfTanH;   // right positive
    const double dy = (in.targetNy - 0.5) * 2.0 * halfTanV;   // down positive (screen y grows downward)

    // Optical axis in a camera frame: pitch about the horizontal axis. Build the ray in an
    // aircraft-carried NED-like frame where yaw is measured from the nose (or from north when absolute).
    const double pitch = in.gimbalPitchDeg * kDeg2Rad;        // negative = down
    // camera frame: x forward (optical axis), y right, z down
    double cx = 1.0, cy = dx, cz = dy;
    const double n = std::sqrt(cx * cx + cy * cy + cz * cz);
    cx /= n; cy /= n; cz /= n;
    // rotate by pitch about y (negative pitch tips the axis down, i.e. toward +z)
    const double fx = cx * std::cos(pitch) + cz * std::sin(pitch);
    const double fz = -cx * std::sin(pitch) + cz * std::cos(pitch);
    const double fy = cy;
    // fz: positive = down. depression is the angle below horizontal.
    const double horiz = std::sqrt(fx * fx + fy * fy);
    depressionDeg = std::atan2(fz, horiz) * kRad2Deg;
    const double yawInFrame = std::atan2(fy, fx) * kRad2Deg;
    const double base = in.gimbalYawIsAbsolute ? in.gimbalYawDeg : (in.aircraftHeadingDeg + in.gimbalYawDeg);
    bearingDeg = wrap360(base + yawInFrame);
}

Result solve(const Inputs &in, double groundAltAMSL)
{
    Result r;
    if (!in.aircraft.isValid() || std::isnan(in.aircraft.altitude())) {
        r.reason = QStringLiteral("no aircraft position");
        return r;
    }
    lineOfSight(in, r.bearingDeg, r.depressionDeg);

    if (r.depressionDeg < in.minDepressionDeg) {
        r.reason = QStringLiteral("look angle too shallow (%1°)").arg(r.depressionDeg, 0, 'f', 1);
        return r;
    }
    const double height = in.aircraft.altitude() - groundAltAMSL;
    if (height <= 1.0) {
        r.reason = QStringLiteral("aircraft not above ground");
        return r;
    }
    const double dep = r.depressionDeg * kDeg2Rad;
    r.horizontalRangeM = height / std::tan(dep);
    r.slantRangeM = height / std::sin(dep);
    if (r.slantRangeM > in.maxRangeM) {
        r.reason = QStringLiteral("target beyond max range (%1 m)").arg(r.slantRangeM, 0, 'f', 0);
        return r;
    }
    r.ground = in.aircraft.atDistanceAndAzimuth(r.horizontalRangeM, r.bearingDeg);
    r.ground.setAltitude(groundAltAMSL);
    r.ok = true;
    return r;
}

void pointingDelta(double hfovDeg, double aspect, double nx, double ny, double currentPitchDeg, double &dyawDeg, double &dpitchDeg)
{
    // Same ray construction as lineOfSight(), expressed in the gimbal base frame (yaw 0 = current pan).
    Inputs in;
    in.hfovDeg = hfovDeg;
    in.aspect = aspect;
    in.targetNx = nx;
    in.targetNy = ny;
    in.gimbalPitchDeg = currentPitchDeg;
    in.gimbalYawDeg = 0;
    in.aircraftHeadingDeg = 0;
    double bearing = 0, depression = 0;
    lineOfSight(in, bearing, depression);
    if (bearing > 180.0) bearing -= 360.0;
    dyawDeg   = bearing;                          // pan needed so the ray lies in the vertical plane ahead
    dpitchDeg = (-depression) - currentPitchDeg;  // new pitch (negative = down) minus current
}

int preferredLoiterDirection(double gimbalYawRelativeDeg)
{
    // Target to the right of the nose → fly clockwise (right-hand turn keeps it on the right).
    double y = std::fmod(gimbalYawRelativeDeg + 180.0, 360.0);
    if (y < 0) y += 360.0;
    y -= 180.0;
    return (y >= 0) ? +1 : -1;
}

} // namespace SiyiTargetSolver
