# Good to know before you start

[← Back to RawCam](../README.md)

## The risk

* The plugin changes files on your camera. It is not from Sony, and you do it at your own risk.
* Everything here was tested on **one** ZV-E10 (firmware 2.03) and **one** Mac (M1 Pro).
* On firmware 2.03 there is no full backup of the camera to go back to.
* **Never set the 120p movie settings while RAW runs.** My camera most likely crashed from it.
* **A long stream of several hours is not tested yet.** My longest run in one piece was 40 minutes. Have a second camera or scene ready.

## What it cannot do

* **HDMI is black** while the camera is in this mode. The camera does that, not the app. So you use USB **or** HDMI.
* **No sound.** This is only the picture.
* **No 4K.** 2016 x 1134 at 30 or 60, a little more than full HD.
* **60 is always Sony's compressed RAW.** Full RAW, Wide and Follow me work at 30.
* **Try-outs, not finished:** *Wide* (3:2) with *Follow me*, where the picture follows you when you walk, and *click to focus*. Follow me was only tested with recorded clips, and click to focus is switched off.
* **Moving the focus by hand from the Mac** is built in, but not tested with the camera yet.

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
