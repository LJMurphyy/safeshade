# SafeShade

A personal safety alarm hidden inside a lipstick tube, built on an ESP32.
Class project for DES 001, UC Davis, Fall 2026.

## What it does

- **Alarm button (twist ring):** each press moves to the next mode:
  Off → Flashlight (steady LED) → Alarm (strobing LED and siren) → Off
- **SOS button:** hold for 2 seconds to text an emergency message with a
  location link to up to 4 contacts.
  1 short beep means the texts went out. 3 long beeps means something failed.

## Hardware

- ESP32 Dev Module
- 2 push buttons (alarm on GPIO 27, SOS on GPIO 26)
- LED on GPIO 33 and buzzer on GPIO 25, each switched by a transistor through a 1k resistor
- Everything fits inside a lipstick-style tube

## How it works

- The ESP32 joins a phone's hotspot (2.4 GHz only).
- SOS texts go out through the [Textbelt](https://textbelt.com) SMS API.
- The prototype has no GPS, so the location is a fixed spot set in `secrets.h`.

## Setup

1. Copy `secrets.example.h` to `secrets.h` and fill in your WiFi, Textbelt key,
   phone numbers, name and location. `secrets.h` is git-ignored.
2. Open `lipstick-alarm.ino` in the Arduino IDE (esp32 core 3.x) and upload.
3. Set `TEST_MODE = true` to print texts to the Serial Monitor (115200 baud)
   without sending them or using credits.
