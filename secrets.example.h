// secrets.example.h - TEMPLATE ONLY (safe to share / commit).
//
// How to use:
//   1. Make a copy of this file named  secrets.h  (same folder).
//   2. Fill in your real values in secrets.h.
//   3. Never share secrets.h - it is listed in .gitignore, so git skips it.

#pragma once

// ---- Phone hotspot WiFi ----
// The ESP32 only sees 2.4 GHz WiFi. On iPhone: Settings > Personal Hotspot >
// turn ON "Maximize Compatibility". The hotspot name is the phone's name
// (Settings > General > About > Name). Avoid apostrophes - iPhones use a
// curly one that is hard to type correctly.
const char WIFI_SSID[]     = "YOUR_HOTSPOT_NAME";
const char WIFI_PASSWORD[] = "YOUR_HOTSPOT_PASSWORD";

// ---- Textbelt API key ----
// Buy credits at https://textbelt.com (1 credit = 1 text).
// The free "textbelt" key no longer works for US numbers.
const char TEXTBELT_KEY[] = "YOUR_TEXTBELT_KEY";

// ---- Up to 4 people who get the SOS text ----
// Format: +1 then the 10-digit number, e.g. "+15305551234".
// Leave a slot as "" (or delete it) to skip it.
const char* const PHONE_NUMBERS[4] = {
  "+15555550001",
  "",
  "",
  "",
};

// ---- Your name and a fixed location (the prototype has no GPS) ----
const char NAME[] = "YOUR_NAME";
const char LAT[]  = "38.5382";    // example: UC Davis
const char LON[]  = "-121.7617";
