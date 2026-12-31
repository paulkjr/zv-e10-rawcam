# A new screen for the ZV-E10

<p align="center"><img src="../docs/camera-screen.webp" width="620" alt="The new screen in the demo: a wheel for color temperature and ISO, the menu, guide lines, and only the picture"></p>
<p align="center"><i>The real menu and wheel code of the plugin, running on a drawn camera. The picture and Sony's own line with 1/125 are made up here.</i></p>

> **Not on a real camera yet.** This is brand new. It passed all its tests on the computer, with the real camera code and a pretend camera. **Nobody has started it on a camera so far.** Mine gets it next. If you have only one camera, please wait until this line is gone.

It is a second change to **[nolan2628/ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) v1.1.4** (GPL-3.0), on top of the [60 fps change](../plugin). The plugin is the work of nolan2628. Only the change is mine. It is not from the maker and not supported by them, so please bring questions about it here.

## What it does

* **Its own main screen**, a few seconds after you switch the camera on: the menu words at the top, one line of values, a sound meter. Sony's own screen and menu are one tap away (**SONY**, or the MENU key).
* **A wheel.** Tap a value or scroll on it. Turn it with a finger, the ring on the back or the dial on top. The numbers roll with it.
* **Color temperature, ISO, shutter and f-stop on that wheel**, while [RawCam](../README.md) is connected.
* **DISP** goes round like you know it: info, guide lines, only the picture. You choose what is on the screen.
* **All the plugin's pages** in the new look, and a CAMERA page with 256 settings in one place. Most of Sony's settings only show you the way to Sony's menu for now.

## What works with and without RawCam

| | Alone | With RawCam connected |
|---|---|---|
| Mode, picture profile | on the wheel | locked, so nothing changes in a live by mistake |
| Brightness of the screen, the camera's own look | on the wheel | on the wheel (RAW does not use the look) |
| Color temperature | shows the camera's number when white balance stands on a number | **on the wheel**, changes "Warmth" in RawCam |
| ISO, shutter, f-stop | Sony's own display | **on the wheel**, RawCam sets them |
| Name of the LUT, lost pictures | no | shown |

Not there yet: battery, exposure value and a level of its own. Nobody has found out where the camera keeps these numbers.

## How the camera and RawCam talk

No extra question while 60 pictures per second run. RawCam sends one small number along with every request for pictures (`0x9F0E`, fifth number). The camera puts what you turned into the head of the sound that already comes behind every picture. At 30 pictures per second there is one small command, `0x9F10`. RawCam only uses this when the plugin says it can (INFO bit 20), so old and new versions work together. The words are in `include/zvp_link.h` in the patch and in [`app/link.h`](../app/link.h).

Measured with the pretend camera: 60.0 per second, 0 lost, 0 twice, also while the wheel turns. Pull the cable and the wheel for these values goes away; plug it in and it comes back.

## Build it

You need Docker ([OrbStack](https://orbstack.dev) or [Docker Desktop](https://www.docker.com)):

```bash
./screen/build.sh
```

It downloads the maker's source, puts both changes in and builds `screen/out/libzve10plugin.so`. It does not touch the camera. There is no ready-made file here, on purpose.

Installing it and going back works like for [the 60 fps change](../plugin#put-it-on-the-camera). **Ways out if something is wrong:**

* No SD card in the camera = no plugin at the next start. An empty file with the name `ZVP_OFF` on the card does the same.
* The first three starts are a trial. If the camera restarts by itself in the first 10 seconds, the new main screen stays off.
* You can switch it off yourself: SYSTEM, "New main screen".

## Letters and icons

Letters: [Manrope](https://github.com/googlefonts/manrope) and [Sora](https://github.com/sora-xor/sora-font), SIL Open Font License ([Manrope](../app/fonts/OFL-Manrope.txt), [Sora](../app/fonts/OFL-Sora.txt)). The icons of the new menu are drawn for this project. It is an independent project, not made or endorsed by Sony.
