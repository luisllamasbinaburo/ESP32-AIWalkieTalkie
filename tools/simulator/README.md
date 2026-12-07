# Simulator

Runs the screen code of `AIWalkieTalkie` on a PC and plays a scripted conversation, to generate the images of the README.

## Build and run

Needs CMake and a C++17 compiler (Visual Studio, GCC or Clang). From the repository root:

```bash
bash tools/simulator/make_images.sh
```

or by hand:

```bash
cmake -S tools/simulator -B tools/simulator/build
cmake --build tools/simulator/build --config Release
tools/simulator/build/Release/walkie_sim docs/images      # tools/simulator/build/walkie_sim with GCC/Clang
magick docs/images/demo.gif -layers Optimize docs/images/demo.gif   # optional, makes the GIF much smaller
```

It writes:

| File | Content |
|---|---|
| `demo.gif` | One turn on an M5StickC Plus: ready, hold A and talk, thinking, the answer in two pages |
| `states.png` | Four screens of the M5StickC Plus: ready, recording, thinking and an error |
| `core2.png` | The M5Stack Core2 speaking an answer in Spanish, with accents and `ñ` |

## How it works

- Only the hardware-free files of the sketch are compiled, unchanged: `WalkieView.cpp` (the screen) and `TextLayout.cpp` (UTF-8 to code page 437, word wrapping). The `.ino` (microphone, speaker, buttons, WiFi, HTTP) stays out.
- `fake/M5Unified.h` is an RGB565 canvas with the few drawing calls the screen uses. Text uses the classic 5x7 font (`fake/glcdfont.h`, from Adafruit GFX, BSD license), the same `Font0` the device uses, with the same code page 437 glyphs.
- The script sets the phase, the time and the buttons like the sketch does, and feeds one microphone level every 40 ms (one per audio block) from a synthetic voice: words, syllables and room noise.
- `GifWriter.h` is a tiny GIF encoder (from [ESP32_Faces](https://github.com/luisllamasbinaburo/ESP32_Faces)), with a transparent colour for the background around the devices.
