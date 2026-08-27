#!/usr/bin/env bash
# Install the toolchain needed to build QGroundControl-Herelink (Qt 6.6.3, Android API 25/NDK r25b)
# inside the `ubuntu24` distrobox. Idempotent; re-run anytime:
#   distrobox enter ubuntu24 -- bash tools/setup-herelink-toolchain.sh
# Installs to ~/Qt (aqtinstall) and ~/Android/Sdk (sdkmanager). Mirrors .github/actions/qt-android.
set -uo pipefail
QT_VER=6.6.3
QT_DIR=$HOME/Qt
SDK=$HOME/Android/Sdk
NDK_PKG="ndk;25.1.8937393"   # r25b
MODULES="qtcharts qtlocation qtpositioning qtspeech qt5compat qtmultimedia qtserialport qtimageformats qtshadertools qtconnectivity qtquick3d qtsensors"

echo "== apt packages"
sudo apt-get update -qq
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq \
  build-essential cmake ninja-build git pipx openjdk-17-jdk-headless unzip rsync \
  libgl1-mesa-dev libglu1-mesa-dev libxkbcommon-dev libxkbcommon-x11-dev libfontconfig1-dev \
  libx11-xcb-dev libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-randr0 libxcb-render-util0 libxcb-shape0 libxcb-xinerama0 libxcb-xkb1 \
  libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev libgstreamer-plugins-bad1.0-dev gstreamer1.0-plugins-good gstreamer1.0-plugins-bad gstreamer1.0-libav gstreamer1.0-gl gstreamer1.0-x \
  libpulse-dev libasound2-dev libudev-dev libusb-1.0-0-dev patchelf speech-dispatcher libspeechd-dev \
  || { echo "apt failed"; exit 1; }

echo "== aqtinstall"
pipx install aqtinstall >/dev/null 2>&1 || pipx upgrade aqtinstall >/dev/null 2>&1
export PATH=$HOME/.local/bin:$PATH

for arch in gcc_64 android_arm64_v8a; do
  target=desktop; [ "$arch" = gcc_64 ] || target=android
  if [ -x "$QT_DIR/$QT_VER/$arch/bin/qmake" ] || [ -x "$QT_DIR/$QT_VER/$arch/bin/qt-cmake" ]; then
    echo "== Qt $QT_VER $arch already present"; continue
  fi
  echo "== Qt $QT_VER $arch ($target)"
  aqt install-qt linux $target $QT_VER $arch -O "$QT_DIR" -m $MODULES || { echo "aqt $arch failed"; exit 1; }
done

echo "== Android SDK"
export ANDROID_HOME=$SDK ANDROID_SDK_ROOT=$SDK
SDKM=$SDK/cmdline-tools/latest/bin/sdkmanager
yes | "$SDKM" --licenses >/dev/null 2>&1
"$SDKM" --install "platform-tools" "platforms;android-35" "platforms;android-25" "build-tools;35.0.0" "$NDK_PKG" >/dev/null || { echo "sdkmanager failed"; exit 1; }

cat > "$HOME/.herelink-qgc-env" <<ENV
# source me before building QGC-Herelink (created by tools/setup-herelink-toolchain.sh)
export QT_ROOT_DIR=$QT_DIR/$QT_VER/android_arm64_v8a
export QT_HOST_PATH=$QT_DIR/$QT_VER/gcc_64
export ANDROID_HOME=$SDK
export ANDROID_SDK_ROOT=$SDK
export ANDROID_NDK_ROOT=$SDK/ndk/25.1.8937393
export ANDROID_NDK_HOME=\$ANDROID_NDK_ROOT
export ANDROID_NDK=\$ANDROID_NDK_ROOT
export JAVA_HOME=/usr/lib/jvm/java-17-openjdk-amd64
export PATH=\$JAVA_HOME/bin:\$QT_HOST_PATH/bin:\$ANDROID_HOME/platform-tools:\$PATH
ENV
echo "== DONE. source ~/.herelink-qgc-env"
