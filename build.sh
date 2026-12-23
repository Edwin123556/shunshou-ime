#!/bin/bash
# 交叉編譯：./build.sh [server|tip|all]
set -e; cd "$(dirname "$0")"; mkdir -p out/obj out/x64 out/x86; W=${1:-all}
CF="-std=c++17 -O2 -Wall -Wno-misleading-indentation -DWINVER=0x0A00 -D_WIN32_WINNT=0x0A00 -DNTDDI_VERSION=0x0A000006 -municode"
if [ $W != tip ] && [ $W != hosts ]; then
  X=x86_64-w64-mingw32; $X-windres -c 65001 -I server server/app.rc -o out/obj/app.res.o; pids=()
  for f in engine/*.cpp server/*.cpp; do o=out/obj/$(basename $f .cpp).o; if [ ! -f $o ] || [ -n "$(find engine server common -newer $o \( -name '*.h' -o -path "$f" \) | head -1)" ]; then ( $X-g++ $CF -c $f -o $o ) & pids+=($!); [ ${#pids[@]} -ge 2 ] && { wait ${pids[0]}; pids=("${pids[@]:1}"); }; fi; done; for p in "${pids[@]}"; do wait $p; done
  $X-g++ -municode -mwindows -static -s -o out/ShunShou.exe $(for f in engine/*.cpp server/*.cpp; do echo out/obj/$(basename $f .cpp).o; done) out/obj/app.res.o -lgdiplus -lwinhttp -lcrypt32 -lcomctl32 -lole32 -lshell32 -ladvapi32 -lgdi32 -luser32 -lversion
fi
if [ $W != server ] && [ $W != hosts ]; then for a in x86_64:x64 i686:x86; do X=${a%%:*}-w64-mingw32; D=${a##*:}; $X-windres -c 65001 tip/tip.rc -o out/obj/tip.$D.res.o
  $X-g++ $CF -fno-exceptions -fno-rtti -shared -static -s -o out/$D/ShunShouTip.dll tip/tip.cpp out/obj/tip.$D.res.o tip/tip.def -lole32 -loleaut32 -luuid -ladvapi32 -lgdi32 -luser32 -Wl,--enable-stdcall-fixup; done; fi
if [ $W = hosts ] || [ $W = all ]; then for a in x86_64:x64 i686:x86; do X=${a%%:*}-w64-mingw32; D=${a##*:}; [ out/$D/tsf_host.exe -nt tests/tsf_host.cpp ] || $X-g++ -std=c++17 -O1 -municode -static -s -o out/$D/tsf_host.exe tests/tsf_host.cpp -lole32 -loleaut32 -luuid -lgdi32 -luser32 -ladvapi32; done
  [ out/x64/en_host.exe -nt tests/en_host.cpp ] || x86_64-w64-mingw32-g++ -std=c++17 -O1 -municode -static -s -o out/x64/en_host.exe tests/en_host.cpp -lgdi32 -luser32; fi
ls -la out/*.exe out/x*/*.dll 2>/dev/null | awk '{print $5,$9}'
