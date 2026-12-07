# ESP32 AI Walkie-Talkie

A push-to-talk walkie-talkie for your AI. Hold a button on an M5StickC Plus or an M5Stack Core2, ask your question out loud and release it: a small bridge on your PC asks **OpenAI**, **Codex** or **Claude Code**, and the answer shows on the screen and is read aloud.

<p align="center">
  <img src="docs/images/demo.gif" alt="An M5StickC Plus with the AI Walkie-Talkie. It shows Hold A to talk; while button A is held a red REC timer runs over a live waveform of the voice; after releasing it a spinner says Thinking, asking Claude Code; then the question and the answer appear, and button B shows the second page" width="676">
</p>

<p align="center">
  <img alt="Platform: ESP32" src="https://img.shields.io/badge/platform-ESP32-E7352C">
  <img alt="Devices: M5StickC Plus, M5Stack Core2" src="https://img.shields.io/badge/devices-M5StickC%20Plus%20%7C%20Core2-FF6A13">
  <img alt="Framework: Arduino" src="https://img.shields.io/badge/framework-Arduino-00979D">
  <img alt="PC: .NET 10" src="https://img.shields.io/badge/PC-.NET%2010-512BD4">
  <img alt="AI: OpenAI, Codex, Claude Code" src="https://img.shields.io/badge/AI-OpenAI%20%7C%20Codex%20%7C%20Claude%20Code-10A37F">
  <img alt="License: MIT" src="https://img.shields.io/badge/license-MIT-blue">
</p>

Talking is the fastest way to ask something, and a coding agent is more fun when you do not have to sit at the keyboard. This project turns a tiny ESP32 into the remote control of your assistant: ask it how your project works, or, if you let it, to fix a bug and run the tests, from the sofa. The ESP32 only records and streams the audio; the PC does the heavy work (speech to text, the AI and the voice), so it runs on an M5StickC Plus with no PSRAM.

## Features

- **Push to talk**: hold A and speak, release to send. Up to 20 seconds per question.
- **Three AI providers**: a chat with OpenAI that remembers the last turns, or **Codex CLI** / **Claude Code** working on a folder of your PC, with their session resumed turn after turn.
- **Read-only by default**: the agents can read your code but not change it, unless you enable it on the PC.
- **Live screen**: waveform of your voice while recording, a 20 s bar, a spinner with the AI that is working and the seconds it takes, and the answer in pages. Status of WiFi, PC bridge and battery always visible.
- **Voice on the PC or on the device**: the M5StickC Plus has only a buzzer, so the answer is spoken by the PC; the Core2 speaks it with its own speaker, and so does a StickC Plus with a HAT SPK2. Beeps like a real walkie-talkie when you start and stop.
- **Streaming audio**: 40 ms blocks over a chunked HTTP upload, so the recording never has to fit in the RAM of the device. If the WiFi cannot keep up, the turn fails instead of losing words silently.
- **Any language**: the answer comes in the language you speak, with accents, `ñ`, `¿` and `¡` on the screen.
- **Tested bridge**: 55 integration checks with the real HTTP server and the real Windows voice, against fake OpenAI and fake CLIs (no real AI calls, no cost).

<p align="center">
  <img src="docs/images/states.png" alt="Four M5StickC Plus screens: Hold A to talk with a microphone icon; REC at 6 seconds over a waveform; Thinking, asking OpenAI, 4 seconds; and Error 401, the token does not match" width="676">
</p>

## How it works

<p align="center">
  <img src="docs/images/how-it-works.svg" alt="The device streams 16 kHz audio in 40 ms chunks over WiFi to a .NET bridge on the PC. The bridge transcribes it with OpenAI, asks OpenAI, Codex CLI or Claude Code, and speaks the answer with a Windows voice on the PC speakers or sends it back to the Core2 or HAT SPK2. The text goes back to the device as JSON." width="860">
</p>

1. **Record**: while A is held, M5Unified fills two 40 ms buffers in turn from the PDM microphone (16 kHz, 16-bit). Each full buffer is copied to a queue and given back to the microphone at once, so the recording has no gaps. The level of each block draws the waveform.
2. **Stream**: the main loop sends each block as one chunk of a `POST /api/turn` with `Transfer-Encoding: chunked`. The bridge accepts the audio at the speed it is spoken and keeps the whole recording on the PC. When A is released, the last chunk closes the request.
3. **Think**: the bridge checks the token, rejects silence or a dead microphone, and sends the audio to the OpenAI transcription API. The text goes to the provider you chose: the OpenAI Responses API, or `codex exec` / `claude -p` run in your working folder, with the text through `stdin`, never through a shell.
4. **Answer**: the reply (up to 400 characters) is spoken by a Windows voice into 24 kHz PCM. The bridge answers the POST with a small JSON with the transcript, the reply and a link to the audio. The device converts the UTF-8 text to the code page 437 glyphs of its built-in font, wraps it by words and shows it in pages. The voice plays on the PC, or the device streams it from `GET /api/audio/{id}` to its speaker in 2 KB blocks.

While idle, the device asks the bridge for `GET /health` every 4 seconds, so the header shows if the PC is reachable and which AI it is using.

## Hardware

| Device | Microphone | Voice of the answer | Status |
|---|---|---|---|
| M5StickC Plus | built-in | PC speakers | 🟡 compiles, not tested on hardware |
| M5StickC Plus + [HAT SPK2](https://docs.m5stack.com/en/hat/hat_spk2) | built-in | HAT speaker | 🟡 not tested on hardware |
| M5Stack Core2 | built-in | built-in speaker | 🟡 not tested on hardware |

The firmware uses [M5Unified](https://github.com/m5stack/M5Unified), so other M5Stack devices with a microphone and a screen may work, but they are not compiled or tested.

On the PC you need **Windows 10/11** (for the voice), the **[.NET 10 SDK](https://dotnet.microsoft.com/download)**, an **OpenAI API key** (speech to text, and the chat with the `openai` provider) and, for the agents, **[Codex CLI](https://github.com/openai/codex)** or **[Claude Code](https://docs.claude.com/en/docs/claude-code)** installed and logged in. The device and the PC must be on the same network, 2.4 GHz WiFi for the device.

## Controls

| Button | When | Action |
|---|---|---|
| A (hold) | Ready, answer or error | Record. Release to send. At 20 s it sends by itself |
| B (press) | Answer | Next page |
| B (hold 1.5 s) | Ready or answer | New conversation: the bridge forgets the context (a bar fills while you hold) |
| B (press) | Recording or thinking | Cancel the turn |
| B (press) | Speaking on the device | Stop the voice |
| B (press) | Error | Close the message |

On the Core2, A, B and C are the three touch buttons under the screen; the footer labels each one. On the M5StickC Plus, the red LED is on while recording.

## Getting started

### 1. Start the bridge on the PC

Copy the example settings and fill them in:

```powershell
Copy-Item config/local.example.ps1 config/local.ps1
notepad config/local.ps1
```

Set `OPENAI_API_KEY`, a random `WALKIE_TOKEN` (16 to 128 characters, no spaces) and the provider. Then:

```powershell
./tools/start.ps1
```

or double-click `start.cmd`. The bridge listens on port **5058** and prints the IPv4 addresses of the PC: you need one of them for the device. Allow the bridge in the Windows firewall for your private network if it asks.

To try everything **without an API key**, start the demo mode (`demo.cmd` or `./tools/start.ps1 -Demo`): it accepts the recording and answers with a fixed text and two tones, with no AI.

### 2. Flash the device (Arduino IDE)

1. In *File → Preferences → Additional boards manager URLs*, add
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
   and install **esp32 by Espressif Systems** from *Tools → Board → Boards Manager* (compiled with **4.0.0**).
2. In *Tools → Manage Libraries*, install **M5Unified** (0.3.1 or later, it installs **M5GFX** too) and **ArduinoJson** (6.19 or later; 7.x also works).
3. Copy `AIWalkieTalkie/secrets.example.h` as `AIWalkieTalkie/secrets.h` and set your WiFi, `PC_HOST` (the IPv4 of the PC, without `http://`) and `DEVICE_TOKEN` (the same as `WALKIE_TOKEN`).
4. Open `AIWalkieTalkie/AIWalkieTalkie.ino`, choose the board in *Tools → Board → esp32*: **M5StickCPlus** or **M5Core2**, the port, and upload. On the StickC Plus keep the default *Partition Scheme*, **Huge APP**: the firmware does not fit in the 1.2 MB ones.

With a HAT SPK2 on the StickC Plus, set `#define USE_HAT_SPK2 1` in `Config.h` first.

With [arduino-cli](https://arduino.github.io/arduino-cli/):

```bash
arduino-cli compile --fqbn esp32:esp32:m5stack_stickc_plus AIWalkieTalkie
arduino-cli upload --fqbn esp32:esp32:m5stack_stickc_plus --port COM5 AIWalkieTalkie
```

(`esp32:esp32:m5stack_core2` for the Core2.) The serial monitor runs at 115200 baud.

### 3. Talk

The header turns green when the bridge answers. Hold A, ask, release, and wait for the answer.

## Using Codex or Claude Code

Install the CLI, log in once in a normal terminal (`codex --help` or `claude --help` should work), and start the bridge with the same Windows user. In `config/local.ps1`:

```powershell
$env:WALKIE_PROVIDER = 'claude'                    # or 'codex'
$env:WALKIE_WORKSPACE = 'C:/path/to/your/project'
$env:WALKIE_AGENT_WRITE = 'false'
```

- The bridge runs `codex exec --json` or `claude -p --output-format json` in `WALKIE_WORKSPACE`, and keeps the session ID it returns to resume it in the next turn. *Hold B* starts a new session (the CLI keeps its own history files).
- By default Codex runs in its `read-only` sandbox and Claude Code may only use `Read`, `Glob` and `Grep`. With `WALKIE_AGENT_WRITE=true`, Codex gets `workspace-write` and Claude Code also `Edit`, `Write` and `Bash`. Their own settings and permissions still apply, and the bridge cannot answer interactive approval prompts.
- npm `.cmd` launchers are resolved to their JavaScript entry and run with Node. For other installs, set `WALKIE_CODEX_PATH` or `WALKIE_CLAUDE_PATH` to an `.exe` or `.js` file.

Try: *"Explain how this project talks to the ESP32"*, *"What changed in the last commit?"* or, with writing enabled, *"Fix the failing test and run the tests"*. A cancelled or timed-out order may have done part of its work: check the project before you repeat it. The bridge never retries.

## Configuration

### Device (`AIWalkieTalkie/Config.h`)

| Setting | Default | What it does |
|---|---|---|
| `AUDIO_OUTPUT` | `AUDIO_OUTPUT_AUTO` | Where the answer is spoken: on the device if it has a speaker, else on the PC. `AUDIO_OUTPUT_PC` or `AUDIO_OUTPUT_DEVICE` force it |
| `USE_HAT_SPK2` | `0` | `1` with a HAT SPK2 on the M5StickC Plus |
| `MIC_GAIN` | `16` | Gain of the PDM microphone |
| `MAX_RECORD_MS` | `20000` | Longest question (the bridge accepts up to 20 s) |
| `SPEAKER_VOLUME` | `180` | Volume of the answer on the device |
| `BEEPS`, `BEEP_VOLUME` | `true`, `64` | Walkie-talkie beeps |
| `HOLD_RESET_MS` | `1500` | How long to hold B for a new conversation |
| `HEALTH_PERIOD_MS` | `4000` | How often the bridge is checked while idle |
| `BRIGHTNESS` | `120` | Screen brightness |

### PC (`config/local.ps1`)

| Variable | Default | What it does |
|---|---|---|
| `WALKIE_TOKEN` | required | Shared with the device, 16 to 128 ASCII characters without spaces |
| `OPENAI_API_KEY` | required (not in demo) | Speech to text, and the chat with the `openai` provider |
| `WALKIE_PROVIDER` | `openai` | `openai`, `codex` or `claude` |
| `WALKIE_WORKSPACE` | current folder | Folder the agent works on |
| `WALKIE_AGENT_WRITE` | `false` | Let the agent change files and run commands |
| `WALKIE_LANGUAGE` | `en` | Language hint for the transcription and the Windows voice (`es`, `fr`...) |
| `WALKIE_VOICE` | voice of the language | Exact name of an installed Windows voice |
| `WALKIE_STT_MODEL` | `gpt-transcribe` | Transcription model |
| `WALKIE_CHAT_MODEL` | `gpt-6.2-sol` | Model of the `openai` provider |
| `WALKIE_INSTRUCTIONS` | short spoken answers in the user's language | System instructions |
| `WALKIE_CODEX_PATH`, `WALKIE_CLAUDE_PATH` | `codex`, `claude` | Path to the CLIs |
| `WALKIE_PLAYBACK` | `true` | `false` never plays sound on the PC |
| `WALKIE_DEMO` | `false` | Demo mode without AI |
| `ASPNETCORE_URLS` | `http://0.0.0.0:5058` | Address and port of the bridge |

The models must be available in your OpenAI account. To list the Windows voices, in Windows PowerShell:

```powershell
Add-Type -AssemblyName System.Speech
(New-Object System.Speech.Synthesis.SpeechSynthesizer).GetInstalledVoices() | ForEach-Object { $_.VoiceInfo.Name }
```

## Protocol and limits

| Request | Content |
|---|---|
| `POST /api/turn` | PCM s16le mono 16 kHz, `application/octet-stream`, chunked or with `Content-Length`. Headers `X-Device-Token` and `X-Audio-Output: pc` or `device`. Answers JSON: `transcript`, `reply`, `audio_path`, `audio_bytes`, `sample_rate` (24000), `output` |
| `GET /api/audio/{id}` | The voice of the last answer, PCM s16le mono 24 kHz, for 5 minutes |
| `DELETE /api/conversation` | Forgets the context, the agent session and the audio |
| `GET /health` | Status and provider, no token |

- One turn at a time. Recordings from 250 ms to 20 s; silence or a constant signal is rejected. A turn may take up to 240 s (agents are slow); the device waits 245 s.
- Errors: **401** wrong token, **409** busy, **413** too long, **422** no voice, **502** the AI or the voice failed, **504** timeout. The device explains each one on screen.
- **Security**: the link between the device and the PC is plain HTTP for a trusted LAN; the token and the audio travel unencrypted. Do not expose the bridge to the Internet. The bridge does not store recordings or answers on disk and never logs keys, audio or transcripts; the CLIs may keep their own sessions.

## Tests

```powershell
./tools/test.ps1                                     # builds the bridge and runs 55 integration checks
./tools/check-firmware.ps1                           # compiles the firmware with the example secrets
./tools/check-firmware.ps1 -Board m5stack_core2
./tools/check-firmware.ps1 -Hat
```

The integration tests (`tests/integration.py`, Python standard library only) start the real bridge and talk to it like the ESP32: chunked uploads, authentication, limits, silence, busy and dropped connections, audio download, context and agent sessions. OpenAI and the CLIs are replaced by local fakes, and the Windows voice is real. The GitHub Actions workflow runs them and compiles the three firmware variants.

## Simulator

The images of this README are drawn by the real screen code of the sketch running on the PC. See [tools/simulator](tools/simulator/README.md):

```bash
bash tools/simulator/make_images.sh
```

<p align="center">
  <img src="docs/images/core2.png" alt="An M5Stack Core2 answering in Spanish with Codex: the question ¿Cuántos ficheros tiene este proyecto? and an answer with accents, while an equalizer shows it is speaking; the footer labels the touch buttons STOP and the page 1/2" width="368">
</p>

## Project structure

```
AIWalkieTalkie/          Arduino sketch
  AIWalkieTalkie.ino     buttons, microphone, network and the phases of a turn
  WalkieView.*           the screen (no hardware: the simulator builds it)
  TextLayout.*           UTF-8 to the built-in font, word wrapping
  Config.h               settings
  secrets.example.h      WiFi, PC address and token (copy as secrets.h)
pc/WalkieBridge/         .NET bridge: HTTP API, OpenAI, Codex, Claude Code, Windows voice
config/                  example settings of the bridge
tests/                   integration tests and a fake CLI
tools/                   start, test and compile scripts, simulator
docs/images/             images of this README
```

## License

MIT. Made by [Luis Llamas](https://www.luisllamas.es).
