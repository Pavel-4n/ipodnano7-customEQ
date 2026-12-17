cat <<'EOF' > ~/nanoapps-eq-presets/README.md
# Custom EQ (iPod Nano 7G)

A custom 5-band live equalizer NanoApp for the iPod Nano 7th Generation (`ipodnano7-customEQ`), featuring real-time peaking filter audio shaping and a clean 5-slider custom UI.

## Features
- **5-Band Real-Time Audio Shaping:** Adjusts frequency bands across the mix (`60Hz` bass, `230Hz` vocal body/proximity, `910Hz` midrange clarity/presence, `3.6k` hi-hats, and `14k` air/tambourine) using biquad peaking filter math (`type 7`).
- **Custom 5-Slider Screen:** Individual `-12` to `+12` dB vertical sliders with a quick **Flat (0dB)** reset, **Presets** navigation, **Dump**, and **Rescan** controls.
- **Crisp Nano 7G Layout:** Centered `44px` frequency column labels rendered in `14pt` Montserrat (`&lv_font_montserrat_14`) with clipping enabled so labels don't overlap on the sides.

## Installation (Release `.nanoapp.zip`)
1. Download `EQ-Presets.nanoapp.zip` from the latest release.
2. Extract `EQ Presets.nanoapp` and copy it into the `Apps/` folder on your iPod Nano 7G (or install it via your NanoApps installer/workflow).
3. Safely eject/unmount the iPod, start audio playback, and open **Custom EQ** from the home screen.

## Building & Deploying from WSL
1. Build and stage the app:
