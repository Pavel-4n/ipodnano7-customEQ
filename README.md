# Custom EQ (iPod Nano 7G)

## Screenshots

![Custom EQ screenshot 1](screenshots/screenshot0003.bmp)
![Custom EQ screenshot 2](screenshots/screenshot0004.bmp)
![Custom EQ screenshot 3](screenshots/screenshot0005.bmp)

A custom 5-band live equalizer NanoApp for the iPod Nano 7th Generation (`ipodnano7-customEQ`), featuring real-time peaking filter audio shaping and a clean 5-slider custom UI.

## Features
- **5-Band Real-Time Audio Shaping:** Adjusts frequency bands across the mix (`60Hz` bass, `230Hz` vocal body/proximity, `910Hz` midrange clarity/presence, `3.6k` hi-hats, and `14k` air/tambourine) using biquad peaking filter math (`type 7`).
- **Custom 5-Slider Screen:** Individual `-12` to `+12` dB vertical sliders with live color-coded dB readouts (`+8` teal for boosts, `-4` coral for cuts, `0` neutral gray), auto-save on adjustment, and stacked full-width **Flat (0dB)** and **Back** buttons.
- **Crisp Nano 7G Layout:** Centered `44px` frequency column labels rendered in `14pt` Montserrat (`&lv_font_montserrat_14`) with clipping enabled so labels don't overlap on the sides, plus a custom 5-band icon (`icon.png`).

## Installation (Release `.nanoapp.zip`)
1. Download `Custom-EQ.nanoapp.zip` from the latest release.
2. Extract `Custom EQ.nanoapp` and copy it into the `Apps/` folder on your iPod Nano 7G (or install it via your NanoApps workflow).
3. Safely eject/unmount the iPod, start audio playback, and open **Custom EQ** from the home screen.

## Building & Deploying from WSL
1. Build and stage the app:
   ```bash
   python3 ~/NanoApps/tools/build_apps.py eq_presets
