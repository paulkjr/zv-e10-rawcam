# Good to know before you start

[← Back to RawCam](../README.md)

## The risk

* The plugin changes files on your camera. It is not from Sony, and you do it at your own risk.
* Everything here was tested on **one** ZV-E10 (firmware 2.03) and **one** Mac (M1 Pro).
* On firmware 2.03 there is no full backup of the camera to go back to.
* **Never set the 120p movie settings while RAW runs.** My camera most likely crashed from it.
* **A real live of several hours is not tested yet.** My longest run was about 9 hours in one piece at 60 with 0 lost pictures, but at night, without a stream. Have a second camera or scene ready.
* **The [new camera screen](../screen) is newer than the rest.** It runs on my camera since December 31, 2026. Its Wi-Fi remote has not been tried on a real camera yet.
* **USB powers the camera, but not fully.** In those 9 hours the battery went from 93% to 72%.

## What it cannot do

* **HDMI is black** while the camera is in this mode. The camera does that, not the app. So you use USB **or** HDMI.
* **Sound needs one more step.** The camera's microphone arrives, but OBS and video calls only get it through a virtual microphone. [How](guide.md#sound)
* **The camera for other apps is called "OBS Virtual Camera"**, not RawCam, and it needs OBS on the Mac.
* **No 4K.** 2016 x 1134 at 30 or 60, a little more than full HD.
* **60 is always Sony's compressed RAW.** Full RAW, Wide and Follow me work at 30.
* **Focus:** the size of the Zone and the sizes S and M of the Flexible Spot stay on the camera. Moving the Zone makes a few pictures come late (up to about 90 milliseconds), none get lost.
* **Try-out, not finished:** *Wide RAW* (3:2) with *Follow me*, where the picture follows you when you walk. I only tested it with recorded clips.

## What it does with your camera

* The app reads the picture and sets ISO, shutter, f-stop and focus. It writes nothing to the SD card. (One exception, only by script and off by default: `recordFor60=1` is my older way to 60, and it makes the camera record.)
* The camera's movie format goes to HD 30p for this (that is right for 60 too), and the plugin puts it back at the next start.
* Right after a battery pull the camera is on 4K. RawCam switches it to HD by itself. The first picture can take about 20 seconds.

## On the Mac

* macOS has a photo helper (`ptpcamerad`) that grabs every camera. RawCam stops it for a moment to get the camera. It comes back by itself.
* If the folder is on your Desktop or in Documents, macOS asks if RawCam may read it. The app waits for your answer.

## On the iPhone and iPad

* The page only works while RawCam runs on the Mac.
* You can use and star LUTs there, but you sort the folders on the Mac.
* On a long stream, set Auto-Lock on the device to Never, or the screen goes dark.
* I tested the page in Apple's iPad and iPhone simulators. If something looks wrong on your device, please [open an issue](https://github.com/paulkjr/zv-e10-rawcam/issues).
