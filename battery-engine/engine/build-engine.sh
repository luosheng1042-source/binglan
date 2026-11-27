#!/usr/bin/env bash
# Build BatteryEngine.dll + bhcli.exe with the MinGW-w64 cross toolchain (Linux host, Windows target).
# BatteryHub's own Windows build is MinGW-based (see src/windows/CMakeLists.txt), so the engine
# sources compile unchanged. Two BLE headers missing from older distro mingw packages
# (bthledef.h, bluetoothleapis.h — public-domain mingw-w64 headers) are vendored in engine/include/.
#
# Usage: engine/build-engine.sh            # incremental, outputs to engine/out/
set -euo pipefail
cd "$(dirname "$0")/.."

CXX=${CXX:-x86_64-w64-mingw32-g++}
CXXFLAGS="-std=c++20 -O2 -D_WIN32_WINNT=0x0A00 -DWINVER=0x0A00 -DUNICODE -D_UNICODE -Isrc -Iengine/include"
OUT=engine/out
mkdir -p "$OUT/obj"

# Engine translation units: everything except the app/UI layer
# (main.cpp, widget.cpp, dialogs, updater). battery_history.cpp carries a chart window next to its
# data layer; it compiles whole for now — splitting it is a later cleanup, the window code is simply
# never called through the DLL surface.
CORE="hid devices status_json labels brands i18n report battery_history"
objs=""
for f in $CORE; do
  o="$OUT/obj/$f.o"
  [ -f "$o" ] && [ "$o" -nt "src/$f.cpp" ] || $CXX $CXXFLAGS -c "src/$f.cpp" -o "$o"
  objs="$objs $o"
done
for f in src/drivers/*.cpp; do
  n=$(basename "$f" .cpp)
  o="$OUT/obj/drv_$n.o"
  [ -f "$o" ] && [ "$o" -nt "$f" ] || $CXX $CXXFLAGS -c "$f" -o "$o"
  objs="$objs $o"
done
o="$OUT/obj/bh_engine.o"
[ -f "$o" ] && [ "$o" -nt engine/bh_engine.cpp ] || $CXX $CXXFLAGS -c engine/bh_engine.cpp -o "$o"
objs="$objs $o"

$CXX -shared -o "$OUT/BatteryEngine.dll" $objs \
  -lhid -lsetupapi -lcfgmgr32 -lole32 -loleaut32 -lcomctl32 -lgdi32 \
  -lws2_32 -lwinhttp -lbcrypt -lversion -lbluetoothapis -lruntimeobject -static

$CXX -std=c++20 -O2 -o "$OUT/bhcli.exe" engine/bhcli.cpp -static

echo "built: $OUT/BatteryEngine.dll $OUT/bhcli.exe"
