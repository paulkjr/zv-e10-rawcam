<p align="center">
  <a href="#get-started">
    <picture>
      <source media="(max-width: 600px)" srcset="docs/hero-phone.webp">
      <img src="docs/hero.webp" width="100%" alt="RawCam: RAW 60 fps video from a Sony ZV-E10 over USB-C, not HDMI, live in OBS on the Mac">
    </picture>
  </a>
</p>

<h1 align="center">RawCam: RAW 60 fps over USB-C <br>for the Sony ZV-E10</h1>

<p align="center">
  <b>Not HDMI. No capture card. One USB-C cable, live into OBS on the Mac.</b><br>
  Real-time LUTs, focus where you click, and a remote control on your Mac, iPhone and iPad.
</p>

<p align="center">
  <a href="#get-started"><img src="docs/button-start.png" height="44" alt="Get started"></a>&nbsp;
  <a href="#questions"><img src="docs/button-questions.png" height="44" alt="Questions"></a>&nbsp;
  <a href="docs/good-to-know.md"><img src="docs/button-know.png" height="44" alt="Good to know"></a>
</p>

<p align="center">Free and open source · macOS · made by a DJ who streams live</p>

<br>

<p align="center">
  <img src="docs/demo.webp" width="620" alt="RawCam in action: turning the ISO dial, moving the focus with a click, opening the glass button bar, clicking through LUTs and bending the tone curve on the live picture">
</p>
<p align="center"><i>The real app. It plays a made-up test clip and pretend sound here.</i></p>

> [!IMPORTANT]
> RawCam needs a free plugin on the camera. The plugin is not from Sony, it changes files on the camera, and you use it at your own risk. I tested it on **one** ZV-E10 and **one** Mac. 60 fps needs the changed plugin from [this page](plugin), the normal one gives 30. Please read [Good to know](docs/good-to-know.md) first.

## What you get

<p>
<picture>
  <source media="(max-width: 600px)" srcset="docs/features-phone.webp">
  <img src="docs/features.webp" width="100%" alt="60 pictures per second, real-time LUTs, tone curve and knobs, the app on iPhone and iPad, RAW over USB-C straight into OBS without HDMI and without a capture card, focus where you click, a camera for video calls, one glass icon for every button, and the camera's sound">
</picture>
</p>

* **RAW over USB-C, not HDMI.** The camera sends what the sensor sees, 2016 x 1134 pixels, live. The Mac makes the picture, not the camera.
* **60 fps over USB-C.** About 9 hours in one piece on my camera, 0 pictures lost. (60 needs [one more change to the plugin](plugin). Without it you get 30.)
* **Real-time LUTs.** Your own `.cube` files, with folders, favorites and a strength slider.
* **A remote for the camera.** ISO, shutter, f-stop and focus change on the ZV-E10 itself, and the picture keeps running.
* **Focus where you click.** The camera's own focus areas (Wide, Zone, Flexible Spot) and its own tracking, on the live picture. Click to move the Zone, double-click to track something. (Moving the Zone needs [the changed plugin](plugin).)
* **A camera for video calls.** FaceTime and other apps can use the picture, in 16:9 or 9:16.
* **Sound.** The camera's microphone comes over the same cable, with a level meter on the picture.
* **On your iPhone and iPad.** Scan a code, and Safari opens the whole app. No App Store, no account, no cloud.
* **Tone curve, noise filter, neon glow and looks** you can save and bring back with one click.
* **Straight into OBS** as a source, with the color already done.
* **Open to the last line.** The picture is made in one file, [`shaders.metal`](app/shaders.metal). You can change it while it runs.

## New: a new UI for the camera, without flashing the firmware

<p align="center">
  <a href="https://paulkjr.github.io/zv-e10-rawcam/demo/"><img src="docs/camera-screen.webp" width="620" alt="The new screen for the ZV-E10 in the demo: turning a wheel for color temperature, shutter and ISO, the Fn page, the values inside a picture profile, the menu, guide lines, and only the picture"></a>
</p>

**[▶ Try it in your browser](https://paulkjr.github.io/zv-e10-rawcam/demo/)** Touch it like a real camera, on a phone or a computer. Nothing to install.

A new main screen and menu, with a wheel for shutter, f-stop, exposure, ISO and color temperature. Turn the ring on the camera and the wheel comes in. It works alone, and RawCam follows it when the cable is in. Fn opens its own page with 12 settings, and from there you get inside the picture profiles: gamma, color mode, saturation and more. **Sony's firmware stays as it is:** the plugin loads when the camera starts, and it can be taken off again.

**It runs on my ZV-E10 now**, together with 60 fps RAW. So far that is one camera, so: your risk.

**Also new, but only tested on the computer: a Wi-Fi remote.** Scan a code on the camera, and your phone or iPad gets the wheel without a cable. RawCam can use it too. **I have not tried it with a real camera and a phone yet.**

[What it does, what is not proven, and how to build it](screen)

## What makes it different

| | Sony's USB streaming | HDMI | **RawCam** |
|---|---|---|---|
| Cable | USB-C | HDMI, and a capture card | **only USB-C** |
| Picture | 1280 x 720 | full HD | **2016 x 1134** |
| Frames per second | 30 | 60 | **60** (30 without the changed plugin) |
| What arrives | compressed (MJPEG) | finished by the camera | **RAW from the sensor** |
| Real-time LUTs | in OBS | in OBS | **in the app, made from the RAW** |
| Change the camera from the Mac while you are live | no | no | **yes** |
| Sound | yes | yes | yes, [with one more step](docs/guide.md#sound) |
| Changes the camera | no | no | yes, a plugin |

<sub>Sony's numbers are from the <a href="https://helpguide.sony.net/ilc/2070/v1/en/contents/TP1000201566.html">ZV-E10 Help Guide</a>.</sub>

## Get started

**You need:** a Sony ZV-E10 (the first one) with firmware 2.02 or 2.03, an SD card in the camera, a USB-C cable with USB 3 speed (5 Gbps), a Mac with macOS 26, [OBS](https://obsproject.com) and [Homebrew](https://brew.sh).

**1. Put the plugin on the camera.** It is [ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) by nolan2628, a free project from China with an English guide. [My notes](docs/guide.md#step-1-the-plugin-on-the-camera)

**2. Build RawCam.** It takes less than a minute:

```bash
xcode-select --install
brew install libusb
git clone https://github.com/paulkjr/zv-e10-rawcam.git ~/zv-e10-rawcam
cd ~/zv-e10-rawcam/app
./build.sh
open RawCam.app
```

**3. Plug in the camera** with the USB-C cable and set its USB connection to **PC Remote**. The picture comes by itself.

**4. In OBS**, add a **Syphon Client** source and pick **RawCam**. Done.

The [full guide](docs/guide.md) has every step, 60 fps, focus, LUTs, video calls, and the iPhone and iPad. **No camera here?** You can [try RawCam with a made-up clip](docs/guide.md#try-it-without-a-camera).

## Questions

<details>
<summary><b>Can I use the Sony ZV-E10 as a webcam on a Mac?</b></summary><br>

Yes. Point at the glass icon on the live picture, press **FaceTime** and pick 16:9 or 9:16. In the other app, choose the camera **OBS Virtual Camera**: that is the camera OBS installs on your Mac, and RawCam feeds it while OBS is closed. While OBS is open, use OBS's own **Start Virtual Camera**. [More in the guide](docs/guide.md#a-camera-for-facetime-and-other-apps)
</details>

<details>
<summary><b>Can the ZV-E10 give RAW video?</b></summary><br>

Not from the factory. With the plugin, the camera sends the RAW picture of the sensor over USB-C, and RawCam makes the video from it live.
</details>

<details>
<summary><b>How do I get 60 fps from the ZV-E10 over USB-C?</b></summary><br>

With the changed plugin in [`plugin/`](plugin). Then you get the whole picture 60 times per second with only the USB-C cable: no HDMI, no recording. The maker's normal plugin gives 30.
</details>

<details>
<summary><b>Do I need a capture card for OBS?</b></summary><br>

No. The picture comes over USB-C, not HDMI, and goes into OBS with Syphon, a free way to share live video between Mac apps. OBS already has it built in.
</details>

<details>
<summary><b>Does it work with the ZV-E10 II, the a6400 or other Sony cameras?</b></summary><br>

No. The plugin is only made for the first ZV-E10 (`ILCE-ZV-E10`).
</details>

<details>
<summary><b>Is there a Windows version?</b></summary><br>

No. RawCam uses Metal and Syphon, and both are only on the Mac.
</details>

<details>
<summary><b>Can I still use HDMI at the same time?</b></summary><br>

No. The camera turns the HDMI picture black while RawCam is connected. When you quit RawCam, HDMI comes back.
</details>

<details>
<summary><b>Can this break my camera?</b></summary><br>

Nobody can promise that it can't. The plugin changes files on the camera, and Sony does not support that. The plugin maker built in ways back: without an SD card it does not start, and it can remove itself. Mine has run fine so far. Read [Good to know](docs/good-to-know.md) before you decide.
</details>

## Credits

The hard part inside the camera is the work of **[nolan2628](https://github.com/nolan2628)**: [ZVE10-Plugin](https://github.com/nolan2628/ZVE10-Plugin) gets the RAW picture out, and without it none of this works. Please give the project a star. The changes for 60 fps, sound at 60, the Zone and the new screen are mine, so please don't ask them for help with those.

Also thanks to [LibRaw](https://www.libraw.org) (color numbers of the sensor), [Syphon](https://syphon.github.io), [libusb](https://libusb.info), and the fonts [Sora](https://github.com/sora-xor/sora-font) and [Manrope](https://github.com/googlefonts/manrope). The window is my own design, from [Okie Motor](https://github.com/paulkjr/okie-motor) and [Okie Thermo Dial](https://github.com/paulkjr/okie-thermo-dial).

RawCam is an independent project. It is not made or endorsed by Sony, nolan2628 or OBS. Built by directing Claude Code (an AI coding assistant): I design the app, test it on my camera and decide what ships.

## Support

If RawCam helps your stream, a star helps other people find it. And if you want to buy me a coffee, I wanna be a full time DJ/designer: https://ko-fi.com/paulkmusic

<sub>[How it works](docs/how-it-works.md) · [Good to know](docs/good-to-know.md) · [Guide](docs/guide.md) · [GPL-3.0 licence](LICENSE)</sub>
