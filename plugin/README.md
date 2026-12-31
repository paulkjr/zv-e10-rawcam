# The plugin change for 60 fps, sound and focus

This is a change to **[nolan2628/ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) v1.1.4** (GPL-3.0). The plugin is their work. Only the change in [`rawcam-plugin-v1.1.4.patch`](rawcam-plugin-v1.1.4.patch) is mine, under the same licence. It is not from the maker and not supported by them, so please bring questions about it here.

> **Your risk.** This puts a changed file on your camera. It ran on **one** ZV-E10 with firmware **2.03**. On firmware 2.02 nobody has tried it, and the part "60 without HDMI" stays off there, because it checks the firmware first.

## What it adds

| Command | What it does |
|---|---|
| `0x9F0F` SPEED | **60 without an HDMI cable.** The camera's main program tells its sensor program how fast the live picture has to be, and it says "30" when no HDMI cable is in. The plugin watches how the camera sends this message and sends the same one with "60" when the Mac asks. Nothing in the camera's own programs is changed for it. The camera gets its own value back when the Mac says so or when the connection ends. Refused while the camera records |
| `0x9F0E` STREAM | Sends the pictures in one long stream and copies the next one while the last one is still being sent. The normal way is too slow for 60. **New in 0.4.0:** the camera's sound behind every picture |
| `0x9F0A` STATUS | Temperature of the camera and the battery |
| `0x9F0D` REMOTE | **New in 0.4.0:** reads and moves the Zone of the camera's own autofocus. It uses the same order as the camera's menu, and only when it finds exactly the camera program it knows (firmware 2.03). Also in it, as a try-out: reads picture profile values and taps on the camera's screen. **Setting profile values was never tried on a camera.** RawCam keeps that part hidden |
| DIRECT | An earlier idea: sending without copying. It works but is too slow (about 26 per second). RawCam does not use it |

The patch also has 13 new tests (they need no camera), and the maker's install tool speaks English in it.

**Looking for the new screen with the wheel?** That is a second change on top of this one: [`screen/`](../screen).

## Build it

You need Docker ([OrbStack](https://orbstack.dev) or [Docker Desktop](https://www.docker.com)):

```bash
./plugin/build.sh
```

It downloads the maker's source, puts the change in and builds `plugin/out/libzve10plugin.so`. It does not touch the camera. At the end it says whether the file is exactly the one that runs on my camera.

There is no ready-made file to download here, on purpose: build it, or read it first.

## Put it on the camera

**First do the maker's normal install and check that RawCam works at 30.** Then swap the file the same way, with the maker's own guide: [Installation guide](https://github.com/nolan2628/ZVE10-Plugin/blob/main/docs/developer-guide.en.md) and [Notes for macOS and firmware 2.03](https://github.com/nolan2628/ZVE10-Plugin/blob/main/docs/fw203-snapshot-exit-macos-notes.md). It is the step that uploads a `.so` file (`--so <file> --stage-tmp`), with the camera on **Mass Storage**.

After that the camera needs a real cold start:

1. Switch it off and wait 15 seconds.
2. Pull the USB cable.
3. Take the battery out for 10 seconds and put it back in.
4. Switch it on, set USB to **PC Remote**, and plug the cable in.

**Going back:** upload the maker's own file the same way. No SD card in the camera = no plugin at the next start. The maker's guide explains how to remove everything.

Don't do this on a day when you need the camera.
