# RawCam: use your Sony ZV-E10 as a RAW camera over USB

![RawCam on a Mac: the live RAW picture on the left, the camera settings on the right](docs/rawcam.jpg)

**One USB cable. The RAW picture from the sensor goes live into your Mac and straight into OBS. The same app is a custom remote control for the camera, and it puts your LUT on the picture in real time.**

From the factory, the ZV-E10 cannot do this. Its own USB streaming mode is a small, compressed webcam picture, and HDMI gives you a picture the camera has already finished. With a free Chinese plugin on the camera ([ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) by nolan2628) and this app on the Mac, USB becomes a RAW input: 2016 x 1134 pixels, 30 pictures per second.

I'm a DJ and I stream live. I wanted a better picture from the camera I already have, so I made this for myself. Now it is free for everybody.

> **Read this first.** The plugin changes files on your camera. It is not from Sony and you do it at your own risk. The live part was tested on **one** ZV-E10 and **one** Mac, with a build from just before this release. This exact version was checked with recorded clips, not with the camera yet. See [What you should know](#what-you-should-know).

## A custom remote control for the camera

RawCam is also my own remote for the ZV-E10, with my own design: one big dial, one big number, five round buttons.

![The dial on four pages: ISO, shutter, f-stop and warmth](docs/remote.jpg)

* **Turn the dial** or press - and +. **ISO, shutter, f-stop and focus** change on the camera itself, over the same USB cable, and the picture keeps running. You don't have to reach for the camera.
* **The color tells you something.** ISO goes from blue (clean) to red (grainy). Orange on shutter and f-stop means more light. Warmth goes from blue (cool) to orange (warm).
* **Warmth** is set in the Mac on the RAW picture, not on a finished one.
* Upright (9:16) or wide (16:9), and you can pull the border to make the picture or the remote bigger.

## Real-time LUT mode

Click a LUT and the live picture changes right away. OBS gets the picture with the LUT already on it, so you need no LUT filter there.

![The made-up test clip four times: no LUT, Warm Film, Neon Teal, Black and White](docs/lut_live.jpg)
*The made-up test clip: no LUT, then three LUTs, one click each*

* **Every picture gets the LUT, 30 times per second.** My Mac (M1 Pro) needs 2 to 5 milliseconds for the whole picture, LUT included.
* **A strength slider**, live as well.
* **Your own `.cube` files** in your own folders, with stars for favorites. For flat LOG looks (S-Log3) and for normal ones (Rec.709).

## What else it does

* **RAW over USB, live.** The Mac develops every picture itself: noise, sharpness, white balance, color. My Mac (M1 Pro) needs 2 to 5 milliseconds for that.
* **Straight into OBS** as a source, no capture card.
* **Tone curve and knobs:** brightness, contrast, highlights, shadows, blacks, color, noise filter, neon glow.
* **Looks:** save the whole picture and bring it back with one click.
* **Change the picture code while it runs.** The whole picture is made in one file, [`shaders.metal`](shaders.metal). Open it in the app, change a line, press Save, and you see it live. A mistake never stops the picture. You can even add your own sliders.
* **Record** 5-second RAW clips and save photos.

![Tone curve and knobs](docs/light.jpg)
*Tone curve and knobs*

![LUTs with folders and favorites](docs/lut.jpg)
*LUTs with folders and favorites*

## Guide: from a normal ZV-E10 to RAW in OBS

### What you need

| | |
|---|---|
| Camera | Sony ZV-E10, the **first** one (`ILCE-ZV-E10`). Not the ZV-E10 II |
| Firmware | 2.02 or 2.03 (mine: 2.03). Older? Update with Sony's own updater first |
| SD card | One must be in the camera, or the plugin does not start. RawCam does not record on it |
| Cable | A real USB 3 cable (5 Gbps). The picture needs about 70 MB per second. Many charging cables are USB 2, and that is too slow |
| Mac | macOS 26. I use an M1 Pro. Intel Macs are not tested |
| Programs | [OBS](https://obsproject.com) in the Applications folder, [Homebrew](https://brew.sh) |

### Step 1: the plugin on the camera (the Chinese part)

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

### Step 2: build RawCam

There is no ready-made app to download. You build it on your own Mac, which takes less than a minute:

```bash
xcode-select --install
brew install libusb
git clone https://github.com/paulkjr/zv-e10-rawcam.git ~/zv-e10-rawcam
cd ~/zv-e10-rawcam
./build.sh
open RawCam.app
```

Leave the app in this folder. It keeps your settings, looks and photos next to it.

**No camera yet?** Try it with a made-up clip:

```bash
python3 -m pip install numpy pillow
python3 tools/make_test_clip.py test.RAW
./RawCam.app/Contents/MacOS/RawCam --play test.RAW
```

![The made-up test clip in 16:9](docs/test_clip.jpg)
*The made-up test clip in 16:9*

### Step 3: connect the camera

1. SD card in, camera on, movie mode.
2. In the camera menu, set the USB connection to **PC Remote**.
3. Plug in the USB 3 cable.
4. Open RawCam. The picture comes by itself after a few seconds. You don't have to start anything in the plugin's menu.

### Step 4: OBS

1. Add a source: **Syphon Client**.
2. As its source, pick the line with **RawCam** and **ZV-E10 RAW**.
3. Don't put a LUT on it in OBS. RawCam has already done the color.

If the source stays black after you restart RawCam, open it and pick RawCam again. Closing the RawCam window does **not** stop the picture. Quit (Cmd + Q) stops it and frees the camera.

### Your LUTs

Press **Edit**, then **Add LUTs**, or put `.cube` files into a folder named `luts` next to the app. Hold Option and click **My LUT** to make the LUT you see now your own. LUTs made for S-Log3 need **For LOG**, normal ones need **For normal**. Your files are never moved, changed or deleted.

## What you should know

* **HDMI is black** while the camera is in this mode. The camera does that, not the app. So you use USB **or** HDMI.
* **No sound.** This is only the picture.
* **30 pictures per second, 2016 x 1134.** That is a little more than full HD. No 60, no 4K.
* It is Sony's **compressed** RAW, not the uncompressed kind.
* The app reads the picture and sets ISO, shutter, f-stop and focus. It writes nothing to the SD card. The plugin sets the camera's movie format to HD 30p for this and puts it back at the next start.
* **Moving the focus by hand from the Mac** is built in, but not tested with the camera yet.
* **Heat and battery in a long stream are not tested yet.** Have a second camera or scene ready.
* macOS has a photo helper (`ptpcamerad`) that grabs every camera. RawCam stops it for a moment to get the camera. It comes back by itself.
* If the folder is on your Desktop or in Documents, macOS asks if RawCam may read it. The app waits for your answer.

## How it works

`camera sensor → plugin → USB → RawCam (Metal) → Syphon → OBS`

* USB: the plugin's own commands (`0x9F01` to `0x9F09`) for the picture, Sony's normal PC Remote commands for the settings. All of it is in [`RawCam.mm`](RawCam.mm).
* Picture: unpack Sony's RAW, noise filter over time, make colors out of the sensor dots, white balance, S-Gamut3.Cine and S-Log3, your LUT, tone curve, glow. All in 16-bit or 32-bit numbers until the last step.
* Delay: the camera keeps a line of up to 45 pictures. A normal start can leave you 1.5 seconds behind, so RawCam measures it and restarts the stream until it is at the newest picture.
* Scripts can control it: [`ctl.py`](ctl.py), for example `python3 ctl.py iso=640 shutter=160`.
* The window is the design of my [Okie Motor](https://github.com/paulkjr/okie-motor) and [Okie Thermo Dial](https://github.com/paulkjr/okie-thermo-dial), drawn new for the Mac.

## Credits

* **[nolan2628/ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin)** (GPL-3.0): the plugin that gets RAW out of the camera, and the USB commands this app follows. Without it none of this works. Please give the project a star, and read their [credits](https://github.com/nolan2628/ZVE10-Plugin/blob/main/README.en.md#-acknowledgments) too: it stands on the work of many camera hackers.
* [LibRaw](https://www.libraw.org): the color numbers of the ZV-E10 sensor.
* [Syphon](https://syphon.github.io) (the copy inside OBS) and [libusb](https://libusb.info).
* Fonts: [Sora](https://github.com/sora-xor/sora-font) and [Manrope](https://github.com/googlefonts/manrope), both under the SIL Open Font License (see [`fonts`](fonts)), cut down to the letters the app needs.

RawCam is an independent project. It is not made or endorsed by Sony, by nolan2628 or by OBS. Built by directing Claude Code (an AI coding assistant): I design the app, test it on my camera and decide what ships.

## Support

Enjoying this? Buy me a coffee, I wanna be a full time DJ/designer: https://ko-fi.com/paulkmusic

## Licence

GPL-3.0, like the plugin it talks to (see [LICENSE](LICENSE)).
