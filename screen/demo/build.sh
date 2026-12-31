#!/bin/zsh
# Builds docs/demo/camera.wasm, the camera of the web demo, from the plugin source. Run screen/build.sh once first: it fetches the source and makes the Linux box.
# Needs a Mac with Apple's command line tools (clang) and Docker. No wasm tools: link.py puts the pieces together, mini_libc.c has the few basics.
# Try it afterwards:  python3 -m http.server --directory docs/demo   and open http://localhost:8000
set -e; H="${0:A:h}"; W="$H/../out/demo"; mkdir -p "$W/x"
[ -d "$H/../source" ] || { echo "Run screen/build.sh first."; exit 1; }
docker run --rm --network none -v "$H/../source":/in:ro -v "$H":/demo:ro -v "$W/x":/x -v "$W":/out rawcam-plugin-build bash /demo/get_source.sh > "$W/source.log" 2>&1 || true
sync; sleep 2     # what the Linux box wrote shows up on the Mac a moment later
python3 "$H/compile.py" "$W/x"; python3 "$H/link.py" "$W/o/list.txt" "$W/camera.wasm"; python3 "$H/finish.py" "$W/camera.wasm" "$H/../../docs/demo/camera.wasm"; ls -l "$H/../../docs/demo/camera.wasm"
