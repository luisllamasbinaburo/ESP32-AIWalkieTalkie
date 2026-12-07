// Settings of the AI Walkie-Talkie that are not secret. WiFi, PC address and token go in secrets.h.
#pragma once

#include <stddef.h>
#include <stdint.h>

// Where the answer is spoken:
//   AUDIO_OUTPUT_AUTO   on the device if it has a speaker (Core2, or a StickC Plus with a HAT SPK2), else on the PC
//   AUDIO_OUTPUT_PC     always on the PC speakers
//   AUDIO_OUTPUT_DEVICE always on the device (needs a speaker)
#define AUDIO_OUTPUT_AUTO 0
#define AUDIO_OUTPUT_PC 1
#define AUDIO_OUTPUT_DEVICE 2
#ifndef AUDIO_OUTPUT
#define AUDIO_OUTPUT AUDIO_OUTPUT_AUTO
#endif

// 1 if a HAT SPK2 is plugged into the M5StickC Plus. The StickC Plus has only a buzzer, not a speaker for voice.
#ifndef USE_HAT_SPK2
#define USE_HAT_SPK2 0
#endif

namespace cfg
{
// Microphone: 16 kHz mono PCM, sent in 40 ms blocks
constexpr uint32_t MIC_RATE = 16000;
constexpr size_t BLOCK_SAMPLES = 640;
constexpr uint8_t MIC_GAIN = 16;              // M5Unified magnification of the PDM microphone
constexpr uint32_t MAX_RECORD_MS = 20000;     // the bridge accepts up to 20 s
constexpr size_t MAX_BLOCKS = MAX_RECORD_MS * MIC_RATE / 1000 / BLOCK_SAMPLES;
constexpr size_t QUEUE_BLOCKS = 8;            // 320 ms of slack if the WiFi stalls

// Answer audio from the bridge: 24 kHz mono PCM, up to 45 s
constexpr uint32_t SPEAKER_RATE = 24000;
constexpr size_t MAX_ANSWER_AUDIO = SPEAKER_RATE * 2 * 45;
constexpr uint8_t SPEAKER_VOLUME = 180;

// Walkie-talkie beeps when you start and stop talking (buzzer on the StickC Plus, speaker on the Core2)
constexpr bool BEEPS = true;
constexpr uint8_t BEEP_VOLUME = 64;

// Timings
constexpr uint32_t CONNECT_TIMEOUT_MS = 2500;
constexpr uint32_t ANSWER_TIMEOUT_MS = 245000; // the bridge gives up at 240 s
constexpr uint32_t HEALTH_PERIOD_MS = 4000;    // how often the bridge is checked while idle
constexpr uint32_t HOLD_RESET_MS = 1500;       // hold B this long to start a new conversation
constexpr uint32_t FRAME_MS = 50;              // screen refresh while something moves

// Screen
constexpr uint8_t BRIGHTNESS = 120;

// Red LED of the M5StickC Plus (on while recording), active low
constexpr int STICK_LED_PIN = 10;
}
