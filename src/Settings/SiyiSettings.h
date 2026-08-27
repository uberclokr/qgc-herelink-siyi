/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#pragma once

#include "SettingsGroup.h"

/// Settings for the SIYI gimbal camera / AI Tracking Module integration and lock-n-loiter.
class SiyiSettings : public SettingsGroup
{
    Q_OBJECT

public:
    SiyiSettings(QObject* parent = nullptr);

    DEFINE_SETTING_NAME_GROUP()

    // devices
    DEFINE_SETTINGFACT(enabled)
    DEFINE_SETTINGFACT(gimbalHost)
    DEFINE_SETTINGFACT(gimbalPort)
    DEFINE_SETTINGFACT(gimbalTcp)
    DEFINE_SETTINGFACT(aiInstalled)
    DEFINE_SETTINGFACT(aiHost)
    DEFINE_SETTINGFACT(aiPort)
    DEFINE_SETTINGFACT(aiTcp)
    DEFINE_SETTINGFACT(attitudeStreamCode)
    DEFINE_SETTINGFACT(hideStockCameraPanel)

    // gestures
    DEFINE_SETTINGFACT(tapToTrack)
    DEFINE_SETTINGFACT(dragToMove)
    DEFINE_SETTINGFACT(dragDeadZone)
    DEFINE_SETTINGFACT(dragFullScale)
    DEFINE_SETTINGFACT(dragExpo)
    DEFINE_SETTINGFACT(dragMaxRate)
    DEFINE_SETTINGFACT(dragInvertPitch)
    DEFINE_SETTINGFACT(dragCancelsLock)

    // automation
    DEFINE_SETTINGFACT(autoEnableAi)
    DEFINE_SETTINGFACT(autoRetarget)
    DEFINE_SETTINGFACT(autoRecoverYawLimit)

    // hardware
    DEFINE_SETTINGFACT(wheelZoom)
    DEFINE_SETTINGFACT(wheelZoomStep)
    DEFINE_SETTINGFACT(wheelInvert)

    // overlay
    DEFINE_SETTINGFACT(showTargetBox)
    DEFINE_SETTINGFACT(showAttitude)

    // geometry
    DEFINE_SETTINGFACT(gimbalYawOffset)
    DEFINE_SETTINGFACT(gimbalYawIsAbsolute)

    // lock-n-loiter
    DEFINE_SETTINGFACT(loiterEnabled)
    DEFINE_SETTINGFACT(loiterAutoEngage)
    DEFINE_SETTINGFACT(loiterRadius)
    DEFINE_SETTINGFACT(loiterDirection)
    DEFINE_SETTINGFACT(loiterUpdateInterval)
    DEFINE_SETTINGFACT(loiterMinMove)
    DEFINE_SETTINGFACT(targetMinDepression)
    DEFINE_SETTINGFACT(targetMaxRange)
    DEFINE_SETTINGFACT(targetSmoothing)
    DEFINE_SETTINGFACT(useTerrain)
};
