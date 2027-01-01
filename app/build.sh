#!/bin/zsh
# Builds RawCam.app next to this file. Uses Homebrew's libusb (built in) and the Syphon that ships inside OBS.
set -e
D="${0:A:h}"; A="$D/RawCam.app"; F=/Applications/OBS.app/Contents/Frameworks
command -v clang++ >/dev/null || { echo "Needs Apple's command line tools:  xcode-select --install"; exit 1; }
[ -d "$F/Syphon.framework" ] || { echo "Needs OBS in the Applications folder:  https://obsproject.com"; exit 1; }
U=$(brew --prefix libusb 2>/dev/null) && [ -f "$U/lib/libusb-1.0.a" ] || { echo "Needs libusb:  brew install libusb      (Homebrew: https://brew.sh)"; exit 1; }
mkdir -p "$A/Contents/MacOS" "$A/Contents/Resources"
cp "$D"/fonts/*.ttf "$D"/icon/Assets.car "$D"/icon/AppIcon.icns "$A/Contents/Resources/"
[ -f "$D/shaders_original.metal" ] || cp "$D/shaders.metal" "$D/shaders_original.metal"      # what the button "Original" brings back
cp "$D/shaders_original.metal" "$A/Contents/Resources/"
cp "$D/remote.html" "$D/remote.js" "$A/Contents/Resources/"; sips -z 180 180 "$D/icon/icon_1024.png" --out "$A/Contents/Resources/remote_icon.png" >/dev/null      # the page for the iPad and the iPhone
clang++ -std=c++17 -O2 -fobjc-arc -mmacosx-version-min=26.0 -Wall -Wno-deprecated-declarations -Wno-shadow-ivar \
  -I"$U/include/libusb-1.0" "$D/RawCam.mm" "$U/lib/libusb-1.0.a" \
  -F"$F" -Wl,-needed_framework,Syphon -Wl,-rpath,"$F" \
  -framework Cocoa -framework Metal -framework MetalPerformanceShaders -framework QuartzCore -framework ImageIO -framework Vision -framework CoreVideo -framework CoreImage -framework CoreMedia -framework CoreMediaIO -framework CoreAudio -framework AudioToolbox \
  -framework IOKit -framework CoreFoundation -framework Security -o "$A/Contents/MacOS/RawCam"
cat > "$A/Contents/Info.plist" <<'P'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>com.paulk.rawcam</string><key>CFBundleName</key><string>RawCam</string>
<key>CFBundleExecutable</key><string>RawCam</string><key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>0.4.0</string><key>CFBundleIconFile</key><string>AppIcon</string><key>CFBundleIconName</key><string>AppIcon</string><key>NSHighResolutionCapable</key><true/>
<key>NSLocalNetworkUsageDescription</key><string>So RawCam can reach your camera over Wi-Fi, and your iPad and iPhone can find RawCam.</string>
</dict></plist>
P
codesign -s - -f "$A" 2>/dev/null
echo "built $A"
