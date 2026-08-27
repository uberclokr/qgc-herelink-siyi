/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include "UnitTest.h"

/// Geometry tests for the lock-n-loiter ground-point solver.
class SiyiTargetSolverTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _straightDown();
    void _forwardLookDown();
    void _yawRelativeToHeading();
    void _inPictureOffset();
    void _sanityGates();
    void _terrainIteration();
    void _loiterDirection();
    void _fovModel();
    void _pointingDelta();
};
