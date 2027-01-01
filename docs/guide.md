# Guide: from a normal Sony ZV-E10 to RAW video in OBS

[← Back to RawCam](../README.md)

## What you need

| | |
|---|---|
| Camera | Sony ZV-E10, the **first** one (`ILCE-ZV-E10`). Not the ZV-E10 II |
| Firmware | 2.02 or 2.03 (mine: 2.03). Older? Update with Sony's own updater first |
| SD card | One must be in the camera, or the plugin does not start. RawCam does not record on it |
| Cable | A USB-C cable with real USB 3 speed (5 Gbps). No HDMI cable. 30 pictures per second need about 70 MB per second, 60 need about 140. Many charging cables are USB 2, and that is too slow |
| Mac | macOS 26. I use an M1 Pro. Intel Macs are not tested |
| Programs | [OBS](https://obsproject.com) in the Applications folder, [Homebrew](https://brew.sh) |

## Step 1: the plugin on the camera

The hard part was done by **[nolan2628](https://github.com/nolan2628)** with **[ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin)**. It runs inside the camera and can send the RAW picture out over USB. It also brings film looks, a touch menu, open gate and much more. The main page is in Chinese, but there are English pages and an English version of the plugin.

Follow the maker's own guide, not a copy from me, because it changes often:

| What | English | 中文 |
|---|---|---|
| Start here | [README](https://github.com/nolan2628/ZVE10-Plugin/blob/main/README.en.md) | [README](https://github.com/nolan2628/ZVE10-Plugin/blob/main/README.md) |
| Install and remove it | [Installation guide](https://github.com/nolan2628/ZVE10-Plugin/blob/main/docs/developer-guide.en.md) | [安装指南](https://github.com/nolan2628/ZVE10-Plugin/blob/main/docs/developer-guide.md) |
| What every page does | [User guide](https://github.com/nolan2628/ZVE10-Plugin/blob/main/docs/user-guide.en.md) | [使用指南](https://github.com/nolan2628/ZVE10-Plugin/blob/main/docs/user-guide.md) |
| Installing from a Mac | [Notes for macOS and firmware 2.03](https://github.com/nolan2628/ZVE10-Plugin/blob/main/docs/fw203-snapshot-exit-macos-notes.md) | |
| Download | [Releases](https://github.com/nolan2628/ZVE10-Plugin/releases) (I use v1.1.4, `full`, `en`) | |

Good to know before you start:

* For the install, the camera's USB mode is **Mass Storage**. Never run two USB tools at the same time.
* On firmware 2.03 the backup of the whole camera does not work (the maker's notes say so too). So there is **no full copy** to go back to.
* **Ways back:** no SD card in the camera = the plugin does not start. An empty file named `ZVP_UNINSTALL` on the card = it removes itself at the next start. The maker's guide explains both.
* It works when the **C1** button opens the plugin's menu.

**Want 60 fps?** Do the maker's install first and check that 30 works. Then see [`plugin/`](../plugin) for the changed plugin.

## Step 2: build RawCam

There is no ready-made app to download. You build it on your own Mac, which takes less than a minute:

```bash
xcode-select --install
brew install libusb
git clone https://github.com/paulkjr/zv-e10-rawcam.git ~/zv-e10-rawcam
cd ~/zv-e10-rawcam/app
./build.sh
open RawCam.app
```

Leave the app in this folder. It keeps your settings, looks and photos next to it.

**Did you build RawCam before the folder `app` was there?** The code has moved, and your settings are still in the main folder. If you want them in the new place, quit RawCam and move `settings.json`, `remote_key` and the folders `looks`, `photos`, `clips` and `luts` into `app` (you may not have all of them).

## Step 3: connect the camera

1. SD card in, camera on, movie mode.
2. In the camera menu, set the USB connection to **PC Remote**.
3. Plug the USB-C cable into the camera and the Mac.
4. Open RawCam. The picture comes by itself after a few seconds. You don't have to start anything in the plugin's menu.

**60 fps:** on the Developer page, set **RAW** to **60 fps** and the button under it, **60 without HDMI**, to **On**. This needs the changed plugin.

## Step 4: OBS

1. Add a source: **Syphon Client**.
2. As its source, pick the line with **RawCam** and **ZV-E10 RAW**.
3. Don't put a LUT on it in OBS. RawCam has already done the color.
4. For 60 fps, set OBS to 60 as well (Settings, Video).

If the source stays black after you restart RawCam, open it and pick RawCam again. Closing the RawCam window does **not** stop the picture. Quit (Cmd + Q) stops it and frees the camera.

## Focus

Open the camera page and press **Focus**. The names and icons are the camera's own.

* **Wide:** the camera looks everywhere. Click on something, and the camera's own tracking follows it.
* **Zone:** nine places. One click moves the Zone there, a double-click starts the tracking. The arrows, pulling, and two fingers on the touchpad move it too. *Moving the Zone needs [the changed plugin](../plugin), version 0.4.0.*
* **Flexible Spot:** a small frame. A click puts it there, two fingers move it.
* **Tracking Cancel** ends the tracking. Right after it the camera takes no new click for 3 to 4 seconds. RawCam waits and then sends yours.
* **Manual Focus:** the wheel and the + and - buttons.

On the iPhone and iPad, tap and double-tap do the same.

## A camera for FaceTime and other apps

1. Open OBS one time and press **Start Virtual Camera**. This puts OBS's camera on your Mac. Then quit OBS.
2. In RawCam, point at the glass icon on the live picture, press **FaceTime** and pick **16:9** or **9:16**.
3. In the other app, choose the camera **OBS Virtual Camera**. (That name comes from OBS. A camera with RawCam's own name needs a paid Apple developer account.)

16:9 fits almost every app. 9:16 is only for apps that take an upright camera. While OBS is open, the camera belongs to OBS, and RawCam takes over again when you quit it.

## Sound

The camera's microphone comes over the same USB-C cable. You see it as a small **level meter** on the live picture. Click the meter to turn it upright, and hide it with the eye button.

To hear it or use it in another app, press **FaceTime** and pick an output behind **Sound**. For a video call or OBS, that has to be a virtual microphone like [BlackHole](https://github.com/ExistentialAudio/BlackHole). Pick it in RawCam and also in the other app.

*At 30 this works with the maker's plugin. At 60 it needs [the changed plugin](../plugin), version 0.4.0.*

## The camera over Wi-Fi, without the cable

**Not tried on a real camera yet.** This needs the plugin with the [new camera screen](../screen).

1. On the camera: SYSTEM, **Wi-Fi remote**, and pick your Wi-Fi.
2. Plug the USB cable in one time. RawCam learns the camera's address and key by itself and keeps them in the file `air_key`, which only your user can read.
3. Pull the cable out. After about 3 seconds RawCam goes on over Wi-Fi: ISO, shutter, f-stop, color temperature, and the camera's own screen where the live picture was. Focus and RAW need the cable.

The switch is the **Wi-Fi** button behind the glass icon. For your phone and iPad, scan the code on the camera's screen.

## RawCam on your iPhone and iPad

RawCam on the Mac serves the page itself, and Safari opens it. No app to install, no account.

1. On the Mac, press the round button with the iPad and iPhone on the live picture and pick **At home**.
2. Point the camera of your iPhone or iPad at the code and open the link.
3. In Safari: Share, then **Add to Home Screen**. Now it has its own icon and opens full screen, like an app.

* **The same five pages as on the Mac:** camera, picture, LUTs, looks and developer. They fit upright and sideways.
* **Everything stays in step.** Turn the ISO on the iPhone, and the Mac and the iPad show it too.
* **Away from home:** pick **Everywhere** and scan the new code. This needs [Tailscale](https://tailscale.com) on the Mac and on the phone (a private network between your own devices). An icon you made with **At home** only works at home.

**Who can use it:** it is off until you switch it on. *At home* only answers devices in your own network, *Everywhere* also your Tailscale network. The code holds a long random key, and without it there is no picture and no control. **So treat the code like a key and never show it on stream:** whoever has it and is in your network can see your camera and change it. **New code** throws every device out. At home the page is plain http, so use it only in a network you trust. Nothing goes through a cloud.

## Your LUTs

Press **Edit**, then **Add LUTs**, or put `.cube` files into a folder named `luts` next to the app. Click a LUT, and the live picture changes right away. OBS gets the picture with the LUT already on it.

* LUTs made for S-Log3 need **For LOG**, normal ones (Rec.709) need **For normal**.
* The star puts a LUT into your favorites.
* Hold Option and click **My LUT** to make the LUT you see now your own.
* Your files are never moved, changed or deleted.

## Try it without a camera

```bash
cd ~/zv-e10-rawcam/app
python3 -m pip install numpy pillow
python3 tools/make_test_clip.py test.RAW
./RawCam.app/Contents/MacOS/RawCam --play test.RAW
```

This draws a made-up RAW clip with a neon triangle, a ball and a color chart, and plays it like a camera. Add `--tall` for a camera on its side, and press **9:16** at the bottom of the picture.
