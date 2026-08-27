/****************************************************************************
 *
 * (c) 2026 uberclokr / QGC-SIYI project
 *
 * QGroundControl is licensed according to the terms in the file
 * COPYING.md in the root of the source code directory.
 *
 ****************************************************************************/

#include "SiyiSettings.h"

#include <QtQml/QQmlEngine>

DECLARE_SETTINGGROUP(Siyi, "Siyi")
{
    qmlRegisterUncreatableType<SiyiSettings>("QGroundControl.SettingsManager", 1, 0, "SiyiSettings", "Reference only");
}

DECLARE_SETTINGSFACT(SiyiSettings, enabled)
DECLARE_SETTINGSFACT(SiyiSettings, gimbalHost)
DECLARE_SETTINGSFACT(SiyiSettings, gimbalPort)
DECLARE_SETTINGSFACT(SiyiSettings, gimbalTcp)
DECLARE_SETTINGSFACT(SiyiSettings, aiInstalled)
DECLARE_SETTINGSFACT(SiyiSettings, aiHost)
DECLARE_SETTINGSFACT(SiyiSettings, aiPort)
DECLARE_SETTINGSFACT(SiyiSettings, aiTcp)
DECLARE_SETTINGSFACT(SiyiSettings, attitudeStreamCode)
DECLARE_SETTINGSFACT(SiyiSettings, hideStockCameraPanel)
DECLARE_SETTINGSFACT(SiyiSettings, tapToTrack)
DECLARE_SETTINGSFACT(SiyiSettings, dragToMove)
DECLARE_SETTINGSFACT(SiyiSettings, dragDeadZone)
DECLARE_SETTINGSFACT(SiyiSettings, dragFullScale)
DECLARE_SETTINGSFACT(SiyiSettings, dragExpo)
DECLARE_SETTINGSFACT(SiyiSettings, dragMaxRate)
DECLARE_SETTINGSFACT(SiyiSettings, dragInvertPitch)
DECLARE_SETTINGSFACT(SiyiSettings, dragCancelsLock)
DECLARE_SETTINGSFACT(SiyiSettings, autoEnableAi)
DECLARE_SETTINGSFACT(SiyiSettings, autoRetarget)
DECLARE_SETTINGSFACT(SiyiSettings, autoRecoverYawLimit)
DECLARE_SETTINGSFACT(SiyiSettings, wheelZoom)
DECLARE_SETTINGSFACT(SiyiSettings, wheelZoomStep)
DECLARE_SETTINGSFACT(SiyiSettings, wheelInvert)
DECLARE_SETTINGSFACT(SiyiSettings, showTargetBox)
DECLARE_SETTINGSFACT(SiyiSettings, showAttitude)
DECLARE_SETTINGSFACT(SiyiSettings, gimbalYawOffset)
DECLARE_SETTINGSFACT(SiyiSettings, gimbalYawIsAbsolute)
DECLARE_SETTINGSFACT(SiyiSettings, loiterEnabled)
DECLARE_SETTINGSFACT(SiyiSettings, loiterAutoEngage)
DECLARE_SETTINGSFACT(SiyiSettings, loiterRadius)
DECLARE_SETTINGSFACT(SiyiSettings, loiterDirection)
DECLARE_SETTINGSFACT(SiyiSettings, loiterUpdateInterval)
DECLARE_SETTINGSFACT(SiyiSettings, loiterMinMove)
DECLARE_SETTINGSFACT(SiyiSettings, targetMinDepression)
DECLARE_SETTINGSFACT(SiyiSettings, targetMaxRange)
DECLARE_SETTINGSFACT(SiyiSettings, targetSmoothing)
DECLARE_SETTINGSFACT(SiyiSettings, useTerrain)
