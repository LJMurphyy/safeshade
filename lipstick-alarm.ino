// =====================================================================
//  Anti-assault "lipstick" alarm  -  ESP32 Dev Module (esp32 core 3.x)
//
//  ALARM button (twist ring): each press = next mode:
//      OFF -> FLASHLIGHT (LED steady, silent) -> ALARM (strobe + beeps) -> OFF
//  SOS button: HOLD for 2 seconds = send an emergency SMS (Textbelt)
//      to the 4 numbers in secrets.h. Short presses are ignored.
//      1 short beep = texts sent.  3 long beeps = something failed.
//
//  Serial Monitor: 115200 baud.
// =====================================================================

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include "secrets.h"   // your WiFi, Textbelt key, phone numbers, name, location

// ---------------------------------------------------------------------
// TEST_MODE: true  = only PRINT the text message (no credits used)
//            false = REALLY send texts
// ---------------------------------------------------------------------
const bool TEST_MODE = false;

// ---- Pins (no strapping pins 0/2/12/15, no input-only pins 34-39) ----
const int ALARM_BUTTON_PIN = 27;
const int SOS_BUTTON_PIN   = 26;
const int LED_PIN          = 33;  // goes to LED transistor (through 1k)
const int BUZZER_PIN       = 25;  // goes to buzzer transistor (through 1k)

// ---- Timing (all in milliseconds) ----
const unsigned long DEBOUNCE_MS       = 30;
const unsigned long SOS_HOLD_MS       = 2000;   // hold time to trigger SOS
const unsigned long SOS_COOLDOWN_MS   = 60000;  // wait between SOS sends
const unsigned long STROBE_PERIOD_MS  = 100;    // LED: 50 on / 50 off
const unsigned long STROBE_ON_MS      = 50;
const unsigned long ALARM_BEEP_PERIOD = 300;    // buzzer: 150 on / 150 off
const unsigned long ALARM_BEEP_ON_MS  = 150;
const unsigned long WIFI_RETRY_MS     = 15000;  // retry WiFi this often
const unsigned long SOS_WIFI_WAIT_MS  = 15000;  // SOS waits this long for WiFi

const char TEXTBELT_URL[] = "https://textbelt.com/text";
const int NUM_PHONES = sizeof(PHONE_NUMBERS) / sizeof(PHONE_NUMBERS[0]);

// ---- Beep patterns: on, off, on, off ... (ms) ----
const unsigned long BEEP_SUCCESS[] = {200};                     // 1 short beep
const unsigned long BEEP_FAIL[]    = {600, 200, 600, 200, 600}; // 3 long beeps

// =====================================================================
//  Buttons with debouncing
// =====================================================================
struct Button {
  int pin;
  bool stableState;          // HIGH = not pressed (INPUT_PULLUP), LOW = pressed
  bool lastReading;
  unsigned long lastChange;
};

Button alarmButton = {ALARM_BUTTON_PIN, HIGH, HIGH, 0};
Button sosButton   = {SOS_BUTTON_PIN,   HIGH, HIGH, 0};

// Returns true once each time the button's (debounced) state changes.
bool updateButton(Button &b, unsigned long now) {
  bool reading = digitalRead(b.pin);
  if (reading != b.lastReading) {
    b.lastReading = reading;
    b.lastChange = now;
  }
  if (now - b.lastChange >= DEBOUNCE_MS && reading != b.stableState) {
    b.stableState = reading;
    return true;
  }
  return false;
}

// =====================================================================
//  State
// =====================================================================
// The alarm button cycles through 3 modes: OFF -> FLASHLIGHT -> ALARM -> OFF
const int MODE_OFF        = 0;  // everything off
const int MODE_FLASHLIGHT = 1;  // LED steady on, silent
const int MODE_ALARM      = 2;  // LED strobes + buzzer beeps
int mode = MODE_OFF;
unsigned long alarmStartedAt = 0;

unsigned long sosPressStart = 0;
bool sosFiredThisPress = false;
bool sosEverSent = false;
unsigned long sosLastSentAt = 0;

// Shared between the main loop and the background SOS task
volatile bool sosBusy = false;   // true while texts are being sent
volatile bool sosDone = false;   // task sets this when finished
volatile int  sosSentCount = 0;
volatile int  sosTriedCount = 0;

// Beep pattern player
const unsigned long* beepPattern = nullptr;
int beepLength = 0;
int beepStep = 0;
unsigned long beepStepStart = 0;

// =====================================================================
//  Setup
// =====================================================================
void setup() {
  Serial.begin(115200);
  delay(500);  // short pause so the Serial Monitor catches the first lines

  pinMode(ALARM_BUTTON_PIN, INPUT_PULLUP);
  pinMode(SOS_BUTTON_PIN, INPUT_PULLUP);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);

  Serial.println();
  Serial.println("=================================");
  Serial.println(" Lipstick alarm starting up");
  Serial.println(TEST_MODE ? " TEST_MODE is ON  (texts are only printed)"
                           : " TEST_MODE is OFF (REAL texts will be sent!)");
  Serial.println("=================================");

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  Serial.print("WiFi: connecting to \"");
  Serial.print(WIFI_SSID);
  Serial.println("\" ...");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  // We do NOT wait here - the alarm works even without WiFi.

  Serial.println("Ready. Alarm button = OFF > LIGHT > ALARM. Hold SOS 2 s = send SOS.");
}

// =====================================================================
//  Main loop - every job is quick, so nothing freezes
// =====================================================================
void loop() {
  unsigned long now = millis();
  handleWiFi(now);
  handleAlarmButton(now);
  handleSosButton(now);
  handleSosResult(now);
  updateOutputs(now);
}

// ---------------------------------------------------------------------
//  WiFi: report changes and retry if not connected
// ---------------------------------------------------------------------
void handleWiFi(unsigned long now) {
  static bool wasConnected = false;
  static unsigned long lastAttempt = 0;

  bool connected = (WiFi.status() == WL_CONNECTED);

  if (connected && !wasConnected) {
    Serial.print("WiFi: CONNECTED. IP address: ");
    Serial.println(WiFi.localIP());
  } else if (!connected && wasConnected) {
    Serial.println("WiFi: connection LOST. Will keep retrying...");
    lastAttempt = now;
  }
  wasConnected = connected;

  if (!connected && now - lastAttempt >= WIFI_RETRY_MS) {
    lastAttempt = now;
    Serial.println("WiFi: still not connected - trying again...");
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

// ---------------------------------------------------------------------
//  Alarm button: each press moves to the next mode
//  OFF -> FLASHLIGHT -> ALARM -> OFF
// ---------------------------------------------------------------------
void handleAlarmButton(unsigned long now) {
  if (updateButton(alarmButton, now) && alarmButton.stableState == LOW) {
    mode = (mode + 1) % 3;
    alarmStartedAt = now;
    if (mode == MODE_OFF)        Serial.println("MODE: OFF");
    if (mode == MODE_FLASHLIGHT) Serial.println("MODE: FLASHLIGHT");
    if (mode == MODE_ALARM)      Serial.println("MODE: ALARM");
  }
}

// ---------------------------------------------------------------------
//  SOS button: must be held 2 seconds
// ---------------------------------------------------------------------
void handleSosButton(unsigned long now) {
  if (updateButton(sosButton, now)) {
    if (sosButton.stableState == LOW) {
      sosPressStart = now;
      sosFiredThisPress = false;
      Serial.println("SOS: button down - keep holding for 2 seconds...");
    } else if (!sosFiredThisPress) {
      Serial.println("SOS: released too early - ignored.");
    }
  }

  if (sosButton.stableState == LOW && !sosFiredThisPress &&
      now - sosPressStart >= SOS_HOLD_MS) {
    sosFiredThisPress = true;  // only once per hold
    startSos(now);
  }
}

void startSos(unsigned long now) {
  if (sosBusy) {
    Serial.println("SOS: already sending - please wait.");
    return;
  }
  if (sosEverSent && now - sosLastSentAt < SOS_COOLDOWN_MS) {
    unsigned long secondsLeft = (SOS_COOLDOWN_MS - (now - sosLastSentAt)) / 1000 + 1;
    Serial.print("SOS: cooldown - try again in ");
    Serial.print(secondsLeft);
    Serial.println(" seconds.");
    return;
  }

  Serial.println("SOS: TRIGGERED! Sending messages...");
  sosBusy = true;
  sosDone = false;
  // Sending over the internet takes a few seconds, so it runs as a
  // separate background task. The alarm keeps working meanwhile.
  xTaskCreatePinnedToCore(sosTask, "sosTask", 16384, nullptr, 1, nullptr, 0);
}

// Main loop: when the background task finishes, report and beep
void handleSosResult(unsigned long now) {
  if (!sosDone) return;
  sosDone = false;
  sosBusy = false;

  Serial.print("SOS: ");
  Serial.print(sosSentCount);
  Serial.print(" of ");
  Serial.print(sosTriedCount);
  Serial.println(" messages sent.");

  if (sosSentCount > 0) {
    // Start the cooldown only if at least one text went out,
    // so a failed attempt can be retried right away.
    sosEverSent = true;
    sosLastSentAt = now;
  }

  if (sosTriedCount > 0 && sosSentCount == sosTriedCount) {
    Serial.println("SOS: SUCCESS");
    playBeeps(BEEP_SUCCESS, sizeof(BEEP_SUCCESS) / sizeof(BEEP_SUCCESS[0]), now);
  } else {
    Serial.println("SOS: FAILED (see messages above)");
    playBeeps(BEEP_FAIL, sizeof(BEEP_FAIL) / sizeof(BEEP_FAIL[0]), now);
  }
}

// ---------------------------------------------------------------------
//  Background task: builds the message and sends it to each number
// ---------------------------------------------------------------------
void sosTask(void* param) {
  // TEMPORARY: plain coordinates, because Textbelt blocks links until our
  // key is verified. After verification, swap back to the Maps link line:
  //   " pressed their SOS alarm and may need help. Location: "
  //   "https://maps.google.com/?q=" + LAT + "," + LON;
  String message = String("Lipstick Alarm: EMERGENCY: ") + NAME +
                   " pressed their SOS alarm and may need help. Location: " +
                   LAT + ", " + LON;

  int sent = 0;
  int tried = 0;

  if (!TEST_MODE && WiFi.status() != WL_CONNECTED) {
    Serial.println("SOS: no WiFi yet - waiting up to 15 seconds...");
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < SOS_WIFI_WAIT_MS) {
      vTaskDelay(pdMS_TO_TICKS(250));  // lets the rest of the program run
    }
  }

  for (int i = 0; i < NUM_PHONES; i++) {
    const char* phone = PHONE_NUMBERS[i];
    if (phone == nullptr || phone[0] == '\0') continue;  // empty or missing slot = skip
    tried++;

    if (TEST_MODE) {
      Serial.print("[TEST_MODE] Would text ");
      Serial.print(phone);
      Serial.print(": ");
      Serial.println(message);
      sent++;
    } else if (WiFi.status() != WL_CONNECTED) {
      Serial.print("SOS: no WiFi - could not text ");
      Serial.println(phone);
    } else if (sendText(phone, message)) {
      sent++;
    }
  }

  sosSentCount = sent;
  sosTriedCount = tried;
  sosDone = true;      // tell the main loop we're finished
  vTaskDelete(nullptr); // end this background task
}

// Sends one text with Textbelt. Returns true if Textbelt says "success": true
bool sendText(const char* phone, const String& message) {
  Serial.print("SOS: texting ");
  Serial.print(phone);
  Serial.println(" ...");

  WiFiClientSecure client;
  client.setInsecure();  // skip certificate check (OK for a prototype)

  HTTPClient http;
  http.setTimeout(15000);
  if (!http.begin(client, TEXTBELT_URL)) {
    Serial.println("  ERROR: could not start HTTPS connection.");
    return false;
  }
  http.addHeader("Content-Type", "application/json");

  String body = String("{\"phone\":\"") + jsonEscape(phone) +
                "\",\"message\":\"" + jsonEscape(message) +
                "\",\"key\":\"" + jsonEscape(TEXTBELT_KEY) + "\"}";

  int httpCode = http.POST(body);
  if (httpCode <= 0) {
    Serial.print("  ERROR: request failed: ");
    Serial.println(http.errorToString(httpCode));
    http.end();
    return false;
  }

  String response = http.getString();
  http.end();

  Serial.print("  Textbelt replied (HTTP ");
  Serial.print(httpCode);
  Serial.print("): ");
  Serial.println(response);

  bool ok = responseSaysSuccess(response);
  Serial.println(ok ? "  -> sent!" : "  -> NOT sent.");
  return ok;
}

// Looks for  "success": true  in Textbelt's JSON reply
bool responseSaysSuccess(const String& response) {
  int i = response.indexOf("\"success\"");
  if (i < 0) return false;
  i = response.indexOf(':', i);
  if (i < 0) return false;
  i++;
  while (i < (int)response.length() && response[i] == ' ') i++;
  return response.startsWith("true", i);
}

// Makes text safe to put inside JSON quotes
String jsonEscape(const String& text) {
  String out;
  for (unsigned int i = 0; i < text.length(); i++) {
    char c = text[i];
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  return out;
}

// =====================================================================
//  Outputs: LED strobe + buzzer
// =====================================================================
void playBeeps(const unsigned long* pattern, int length, unsigned long now) {
  beepPattern = pattern;
  beepLength = length;
  beepStep = 0;
  beepStepStart = now;
}

// Returns true while a beep pattern is playing; sets buzzerOn for this moment
bool updateBeeps(unsigned long now, bool &buzzerOn) {
  if (beepPattern == nullptr) return false;
  while (now - beepStepStart >= beepPattern[beepStep]) {
    beepStepStart += beepPattern[beepStep];
    beepStep++;
    if (beepStep >= beepLength) {
      beepPattern = nullptr;
      return false;
    }
  }
  buzzerOn = (beepStep % 2 == 0);  // even steps = on, odd = off
  return true;
}

void updateOutputs(unsigned long now) {
  unsigned long t = now - alarmStartedAt;
  bool alarmOn = (mode == MODE_ALARM);

  bool ledOn = (mode == MODE_FLASHLIGHT) ||
               (alarmOn && (t % STROBE_PERIOD_MS) < STROBE_ON_MS);

  bool buzzerOn = false;
  // A confirmation beep pattern (SOS result) takes priority over the alarm beeps
  if (!updateBeeps(now, buzzerOn)) {
    buzzerOn = alarmOn && (t % ALARM_BEEP_PERIOD) < ALARM_BEEP_ON_MS;
  }

  digitalWrite(LED_PIN, ledOn ? HIGH : LOW);
  digitalWrite(BUZZER_PIN, buzzerOn ? HIGH : LOW);
}
