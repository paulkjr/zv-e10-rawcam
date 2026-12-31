#!/bin/zsh
# Draws the icon again and packs it for macOS: writes Assets.car and AppIcon.icns next to this file. build.sh puts them into the app.
set -e
D="${0:A:h}"; W=$(mktemp -d); swift "$D/make_icon.swift" "$W"
cp "$W"/{dial,dot,lens,iris}.png "$D/AppIcon.icon/Assets/"; cp "$W/icon_1024.png" "$D/"
xcrun actool "$D/AppIcon.icon" --compile "$W" --platform macosx --minimum-deployment-target 26.0 --app-icon AppIcon --output-partial-info-plist "$W/p.plist" >/dev/null
cp "$W/Assets.car" "$W/AppIcon.icns" "$D/"; rm -r "$W"; echo "icon ready"
