# EQ Presets for NanoApps (iPod nano 7th gen)

A NanoApps homebrew app that lists all 22 built-in EQ presets plus Off as tappable
buttons. It highlights the active preset and stays in sync with the Settings app.
It only reads and writes the OS `Playback.EQ` setting.
The goal is to eventually turn this into a custom 3-6 band equalizer.

## Install
1. Download `EQ-Presets.nanoapp.zip` from the Releases page and unzip it.
2. Connect the iPod and copy the `EQ Presets.nanoapp` folder into the `Apps` folder on its disk.
3. Eject. If the icon doesn't show, open Settings and go Home, or restart the iPod.

## Build from source
Copy this folder to `apps/eq_presets` inside a clone of
https://github.com/nfzerox/NanoApps, then run `./start` and choose "Install one app".
