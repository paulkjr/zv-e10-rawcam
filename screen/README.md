# A new UI for the ZV-E10, without flashing the firmware

<p align="center"><b><a href="https://paulkjr.github.io/zv-e10-rawcam/demo/">▶ Try it in your browser</a></b><br>Touch it like a real camera, on a phone or a computer. Nothing to install.</p>

<p align="center"><a href="https://paulkjr.github.io/zv-e10-rawcam/demo/"><img src="../docs/camera-screen.webp" width="620" alt="The new screen in the demo: a wheel for color temperature, shutter and ISO, the Fn page, the values inside a picture profile, the menu, guide lines, and only the picture"></a></p>
<p align="center"><i>The real menu and wheel code of the plugin, running on a drawn camera. The picture and the numbers are made up here.</i></p>

> **It runs on a real camera now: mine.** One ZV-E10, firmware **2.03**, since December 31, 2026. Nobody has tried it on a second one. It compares the camera's program first: if that is not exactly 2.03, the camera's own values and the PC Remote switch stay off.
>
> **Not tried on a real camera yet: the Wi-Fi remote.** It passed its tests on the computer, but no phone has talked to a real camera so far. It is off until you switch it on.

It is a second change to **[nolan2628/ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) v1.1.4** (GPL-3.0), on top of the [60 fps change](../plugin). The plugin is the work of nolan2628. Only the change is mine. It is not from the maker and not supported by them, so please bring questions about it here.

## No firmware flashing

Sony's firmware is not changed and not replaced. The plugin is one file that the camera loads when it starts, and it only changes things in memory while the camera is on. To make that happen, the plugin's install puts that file on the camera and changes a few start settings. The maker's uninstall takes the file away and puts the settings back.

It is still a change to your camera, and there is no full backup on firmware 2.03. So: your risk.

## What it does

* **Its own main screen**, a few seconds after you switch the camera on: the menu words at the top, battery and temperature, one line of values, a sound meter. Sony's own signs go away while it is there (SYSTEM, "Sony's signs").
* **A wheel.** Turn the ring on the back or the dial on top, and it comes in by itself. Or tap a value, or scroll on it with a finger. It stays 3 seconds after the last click of the ring.
* **Shutter, f-stop, exposure, ISO and color temperature on that wheel.** It asks the camera for its values and sets them with the functions that Sony's own screen uses.
* **Fn opens its own page** with 12 settings: picture profile, white balance, color temperature, ISO, exposure, metering, focus, focus area, face / eye and SteadyShot. Two of them, style and AF speed, only open Sony's page. Turn the ring to go through them, press OK, turn to change, press OK again. Fn goes back. The word SONY at the top opens Sony's own Fn page.
* **Inside a picture profile.** In PROFILE pick PP8, for example, and press left or right: gamma, black level, knee, color mode, saturation, color phase, color depth, detail. 23 values on three pages, and every profile keeps its own.
* **MENU opens the new menu**, the word **SONY** at the top opens Sony's. C1 opens the new menu too. You can change both in SYSTEM.
* **PC Remote as a switch**, in SYSTEM. No search in Sony's menu. Pull the cable out to change it, the camera does not allow it otherwise.
* **DISP** goes round like you know it: info, guide lines, only the picture. You choose what is on the screen.
* **All the plugin's pages** in the new look, and a CAMERA page with 256 settings in one place. Most of Sony's settings only show you the way to Sony's menu for now. The ones on the Fn page can be changed right here.

## What works with and without RawCam

| | Alone | With RawCam on the cable |
|---|---|---|
| ISO, shutter, f-stop | **on the wheel** | **on the wheel**, RawCam shows them too |
| Color temperature | **on the wheel** when white balance stands on a number | **on the wheel**, changes "Warmth" in RawCam |
| Exposure value | on the wheel, where the camera allows it | no |
| Mode, picture profile | on the wheel | locked on the wheel, so nothing changes in a live by mistake. On the Fn page you can change the profile |
| The values inside a picture profile | on the Fn page | on the Fn page, but **RAW does not use them**. They are for the camera's screen, HDMI and recordings |
| Brightness of the screen, the camera's own look | on the wheel | on the wheel (RAW does not use the look) |
| Battery | shown | shown |
| Name of the LUT, lost pictures | no | shown |

Not there yet: a level of its own. Nobody has found out where the camera keeps that number.

## The Wi-Fi remote (only tested on the computer)

SYSTEM, **Wi-Fi remote**. The camera goes into your Wi-Fi, or makes its own for outside, and shows a code. Scan it with your phone or iPad: a page opens with the same wheel, the focus zones and the camera's own screen with its menu. RawCam learns the code by itself while the USB cable is in. Pull the cable out and it goes on over Wi-Fi: the values and the camera's screen, no live picture.

* It does not use Sony's PC Remote, so the picture on HDMI should stay. **Not proven yet.**
* **The code is the key.** Who has it can change your camera's values. "New code" throws everybody out. The key itself never goes over the air, but the values are not encrypted, so somebody in the same Wi-Fi could read them.
* No record button and no Sony menu over Wi-Fi, on purpose.
* While it is on, the camera does not go to sleep by itself. That costs battery.

## What I saw on my camera

* **RAW at 60 together with the new screen:** 91,298 pictures in one piece, 0 lost.
* **The wheel got about three times faster.** With RAW at 60 running, a fast turn moved one step every 127 ms. Now it is one step every 35 to 43 ms.
* **Inside the profiles:** I read all ten. In PP5 I changed 15 values and put them back. Each one took less than half a second. Five of the six color depths and the five fine detail values were changed only on the pretend camera.
* **The names fit the picture.** Sony counts with numbers, so I had to find out which word belongs to which number. I went through gamma, color mode, black gamma, color phase and detail on the real camera and compared the pictures with what Sony writes about each one. Not proven: High and Low for the sensitivity of the automatic knee.
* **The camera restarts itself after off and on with the USB cable in.** In that case it woke up only halfway: black screen, no picture. I don't know why yet. The plugin notices it after 12 seconds and restarts the camera. It took about 33 seconds until it was back, and no battery had to come out. Tested one time.
* After the camera's own sleep the new screen comes back by itself. Tested one time.
* The body got up to 47 °C in my tests, with RAW at 60 most of a morning.
* **Not tested:** off and on with the switch without a cable, a real live of several hours, the Wi-Fi remote.

## How the camera and RawCam talk

**On the cable:** no extra question while 60 pictures per second run. RawCam sends one small number along with every request for pictures (`0x9F0E`, fifth number). The camera puts what you turned into the head of the sound that already comes behind every picture. At 30 pictures per second there is one small command, `0x9F10`. RawCam only uses this when the plugin says it can (INFO bit 20), so old and new versions work together. The words are in `include/zvp_link.h` in the patch and in [`app/link.h`](../app/link.h).

Measured with the pretend camera: 60.0 per second, 0 lost, 0 twice, also while the wheel turns. Pull the cable and the wheel shows the camera's own values again.

**Over Wi-Fi:** a small server in the plugin, port 4003, name `zv-e10.local`, up to 6 devices. Both sides prove that they know the key with HMAC-SHA256 over two random numbers. The words are in `include/zvp_air.h` in the patch and in [`app/air.h`](../app/air.h).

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
* After a start that did not end well, the part that was new in it (the camera's own values, PC Remote, Wi-Fi) stays off.

## The demo in the browser

[The demo](https://paulkjr.github.io/zv-e10-rawcam/demo/) is the same menu and wheel code, built for the browser, with a pretend camera around it ([`demo/demo.c`](demo/demo.c)). Made up in it: the picture, the sound, the numbers, Sony's own pages. What a picture profile does to the picture is only rough there. The Wi-Fi remote has its page there, but it needs the real camera. "Planned settings" also shows what nobody can read from the camera so far. It never talks to a camera and sends nothing anywhere.

Build it yourself on a Mac, after `./screen/build.sh`:

```bash
./screen/demo/build.sh
```

The page is in [`docs/demo`](../docs/demo).

## Letters and icons

Letters: [Manrope](https://github.com/googlefonts/manrope) and [Sora](https://github.com/sora-xor/sora-font), SIL Open Font License ([Manrope](../app/fonts/OFL-Manrope.txt), [Sora](../app/fonts/OFL-Sora.txt)). The icons of the new menu are drawn for this project. It is an independent project, not made or endorsed by Sony.
