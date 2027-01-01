#!/bin/zsh
# Builds nolan2628's ZVE10-Plugin v1.1.4 (full, English) with the 60 fps change, the new screen and the Wi-Fi remote in it. Needs Docker (OrbStack or Docker Desktop), git and the internet.
# Result: screen/out/libzve10plugin.so. This script does not touch the camera.
set -e
D="${0:A:h}"; O="$D/out"; Q="$D/source"; W=/home/runner/work/ZVE10-Plugin/ZVE10-Plugin
SHA=857caf5662d3517bc5d70270a5fec9909e3db588ebb33c1610f585cf0a5071e7      # the file that passed the tests on my computer
command -v docker >/dev/null || { echo "Needs Docker:  https://orbstack.dev  or  https://www.docker.com"; exit 1; }
if [ ! -d "$Q" ]; then
  git clone --depth 1 --branch v1.1.4 https://github.com/nolan2628/ZVE10-Plugin.git "$Q"
  git -C "$Q" submodule update --init --depth 1 third_party/lvgl
  git -C "$Q" apply --whitespace=nowarn "$D/../plugin/rawcam-plugin-v1.1.4.patch"
  git -C "$Q" apply --whitespace=nowarn "$D/camera-screen.patch"
fi
mkdir -p "$O"; docker build -t rawcam-plugin-build "$D/../plugin"
docker run --rm --network none -v "$Q":/in:ro -v "$O":/out rawcam-plugin-build bash -c "mkdir -p $W && cp -a /in/. $W/ && cd $W && cmake -G Ninja -B build-arm -DCMAKE_TOOLCHAIN_FILE=cmake/zve10_arm_soft.cmake -DZVP_PROFILE=FULL -DZVP_FEAT_CRAW=ON -DZVP_LANG_EN=ON > /out/build.log 2>&1 && cmake --build build-arm --target zve10plugin >> /out/build.log 2>&1 && python3 tools/verify_elf_abi.py build-arm/libzve10plugin.so >> /out/build.log 2>&1 && cp build-arm/libzve10plugin.so /out/" || { tail -30 "$O/build.log"; echo "NOT built. Do not install anything."; exit 1; }
echo "built $O/libzve10plugin.so"
[ "$(shasum -a 256 "$O/libzve10plugin.so" | cut -c1-64)" = $SHA ] && echo "It is exactly the file I tested on the computer. My camera runs the same code, plus my own way to put updates on it." || echo "NOTE: it is not byte for byte the file I tested (a newer compiler can do that). Nobody has tried this one."
