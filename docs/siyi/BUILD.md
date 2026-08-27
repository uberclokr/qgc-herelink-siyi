# Building & deploying QGC-SIYI

All commands run inside the `ubuntu24` distrobox on `holmes` (`distrobox enter ubuntu24`).

## One-time toolchain
```bash
bash tools/setup-herelink-toolchain.sh      # Qt 6.6.3 (gcc_64 + android_arm64_v8a), JDK 17, SDK 35, NDK r25b
source ~/.herelink-qgc-env
```

## Desktop (primary dev loop, Debug + unit tests)
```bash
mkdir -p build/desktop && cd build/desktop
$QT_HOST_PATH/bin/qt-cmake -S ../.. -B . -G Ninja -DCMAKE_BUILD_TYPE=Debug -DQGC_BUILD_TESTING=ON \
    -DQGC_QT_MINIMUM_VERSION=6.6.3 -DQGC_QT_MAXIMUM_VERSION=6.6.3
ninja
./Debug/QGroundControl-v5 --unittest:SiyiProtocolTest
./Debug/QGroundControl-v5 --unittest:SiyiTargetSolverTest
QT_LOGGING_RULES="qgc.siyi.*=true" ./Debug/QGroundControl-v5
```
The desktop build is pinned to the same Qt 6.6.3 as the handset (upstream wants 6.8.3 on desktop).

### Against the PoC simulator (no hardware)
```bash
(cd ~/Documents/projects/siyi-system && .venv/bin/python -m siyi.sim --gimbal-port 37260 --ai-port 37261)
```
then in `~/.config/Cubepilot/QGroundControl-v5 Daily.ini`:
```ini
[Siyi]
gimbalHost=127.0.0.1
aiHost=127.0.0.1
aiPort=37261
```

## Herelink APK (Release, arm64-v8a, unsigned)
```bash
mkdir -p build/android && cd build/android
$QT_ROOT_DIR/bin/qt-cmake -S ../.. -B . -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_WARN_DEPRECATED=FALSE \
    -DQT_ANDROID_ABIS="arm64-v8a" -DQT_ANDROID_BUILD_ALL_ABIS=OFF -DQT_HOST_PATH="$QT_HOST_PATH" \
    -DQT_ANDROID_SIGN_APK=OFF -DQGC_ENABLE_HERELINK=ON
cmake --build . --target all --config Release
ls android-build/*.apk
```
### Signed release APK
The release signing key lives on `holmes` in `~/.config/secrets/qgc-herelink-siyi-release.keystore`, with the
environment in `~/.config/secrets/qgc-herelink-siyi-signing.env` (both `600`, never committed). **Keep them: an APK
signed with a different key cannot update an installed one without uninstalling first.**
```bash
source ~/.config/secrets/qgc-herelink-siyi-signing.env
mkdir -p build/android-release && cd build/android-release
$QT_ROOT_DIR/bin/qt-cmake -S ../.. -B . -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_WARN_DEPRECATED=FALSE \
    -DQT_ANDROID_ABIS="arm64-v8a" -DQT_ANDROID_BUILD_ALL_ABIS=OFF -DQT_HOST_PATH="$QT_HOST_PATH" \
    -DQT_ANDROID_SIGN_APK=ON -DQGC_ENABLE_HERELINK=ON -DQGC_STABLE_BUILD=ON
cmake --build . --target all --config Release
gh release create <tag> android-build/*.apk --title "<title>" --notes-file <notes>
```

## Deploy to the handset
```bash
adb connect 192.168.1.127:5555
adb install -r android-build/*.apk       # package org.cubepilot.qgroundcontrol_herelink replaces stock QGC
adb logcat | grep -iE "siyi|qml"          # QGC logs go to logcat on Android
```
