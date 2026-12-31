# How RawCam works

[← Back to RawCam](../README.md)

`camera sensor → plugin → USB-C → RawCam (Metal) → Syphon → OBS`  
`                                             → OBS Virtual Camera → FaceTime and other apps`

* **USB:** the plugin's own commands (`0x9F01` to `0x9F09`) for the picture, `0x9F0A`, `0x9F0D`, `0x9F0E` and `0x9F0F` of the changed plugin for temperature, the place of the Zone, 60 with sound, and the speed, Sony's normal PC Remote commands for the settings. All of it is in [`RawCam.mm`](../app/RawCam.mm).
* **Picture:** unpack Sony's RAW, noise filter over time, make colors out of the sensor dots, white balance, S-Gamut3.Cine and S-Log3, your LUT, tone curve, glow. All in 16-bit or 32-bit numbers until the last step.
* **Delay:** the camera keeps a line of up to 45 pictures. A normal start can leave you 1.5 seconds behind, so RawCam measures it and restarts the stream until it is at the newest picture. The latency bar on the Developer page adds a small wait if you want a more even video, and the app tells you how much it advises.
* **Focus:** the camera does it, RawCam only sends the click. It asks the camera about 5 times a second where its own focus frames are and draws them on the picture ([`areas.h`](../app/areas.h)).
* **Sound:** 48 kHz stereo. At 60 the plugin puts a small piece of it behind every picture, so picture and sound use the same cable at the same time ([`camout.h`](../app/camout.h)).
* **iPad and iPhone:** a small web server inside the app ([`remote.h`](../app/remote.h), port 4002) and one page ([`remote.html`](../app/remote.html), [`remote.js`](../app/remote.js)). No library and no cloud.
* **Scripts** can control it: [`ctl.py`](../app/ctl.py), for example `python3 ctl.py iso=640 shutter=160`.

## Why 60 fps was hard

Without an HDMI cable, the camera tells its own sensor to run at 30. Plug an HDMI cable in, and it runs at 60, even if nobody looks at the HDMI picture. The [changed plugin](../plugin) sends the camera the same message that it sends itself when the cable goes in. When you close the app or pull the USB cable, the camera gets its own setting back.

## Measured on my camera

| | |
|---|---|
| 60 fps, USB-C cable only, no HDMI, 10 minutes | 36,263 pictures, 59.94 per second, 0 lost |
| 60 fps with OBS and other programs open, 40 minutes | 144,606 pictures, 59.95 per second, 0 lost |
| 60 fps through the night, about 9 hours in one piece (OBS closed) | 0 lost, camera body 36.7 °C, battery from 93% to 72% |
| Sound at 60 | 192,014 bytes per second (192,000 = nothing missing) |
| Every picture checked one by one | 600 pictures, 0 missing, 0 sent twice |
| Camera body in those 10 minutes | 34.1 to 34.8 °C, battery stayed at 63% (the USB cable powers the camera) |
| Work on the Mac (M1 Pro) | 2 to 5 milliseconds per picture, about 16% of one CPU core at 60 fps |
| Two test programs watching like an iPad and an iPhone | the Mac stayed at 60.0 per second, 0 lost (25 seconds). The devices get 30, to save Wi-Fi |

## More things inside

* **Compressed or Full RAW** at 30 fps. Full is Sony's 16-bit kind and needs 137 MB per second.
* **One glass icon** for all buttons on the picture, drawn with its own Metal code, so it stays glass even when macOS has "Reduce transparency" on.
* **Picture modes** like the camera's own profiles, on the RAW picture: S-Log2, S-Log3, HLG, Cine and normal. Cine1 and Cine2 are only close, because Sony does not publish them.
* **Temperature** of the camera and the battery on the picture (needs the changed plugin).
* **Change the picture code while it runs.** Open [`shaders.metal`](../app/shaders.metal) in the app, change a line, press Save, and you see it live. A mistake never stops the picture. You can even add your own sliders.
* **Record** 5-second RAW clips and save photos.
