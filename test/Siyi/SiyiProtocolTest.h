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

/// Wire-format tests using the example packets printed in the SIYI manuals (ported from the PoC's tests/test_protocol.py).
class SiyiProtocolTest : public UnitTest
{
    Q_OBJECT

private slots:
    void _encodeVectors();
    void _parseAiCoordinateStream();
    void _parseSplitAndGarbage();
    void _crcReject();
    void _decodeAttitude();
    void _decodeConfigVariants();
    void _packClamps();
};
