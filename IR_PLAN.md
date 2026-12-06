# ESP32-S3 — IR Receive + Transmit (with API-driven sending)

A detailed plan to extend the existing `api-call.ino` WiFi web server so the board can:

1. **Read** IR signals from an IR receiver module (decode remote-control codes).
2. **Transmit** IR signals through an IR LED (re-emit captured codes or arbitrary codes).
3. **Transmit codes that come from an API** — either an external caller POSTs a code to the ESP32, or the ESP32 fetches
   a code from a remote API and blasts it.

> Current board assumption: **ESP32-S3** (your `RGB_PIN 48` onboard WS2812 confirms S3). Pin numbers below are S3-safe.
> If you are on a plain ESP32 (WROOM), see the note in [Pin selection](#pin-selection).

---

## 1. What "IR sensor" means here

There are two different "IR sensor" parts people confuse — pick the right one:

| Part                                                                                 | What it does                                                               | Use for this project?             |
|--------------------------------------------------------------------------------------|----------------------------------------------------------------------------|-----------------------------------|
| **IR obstacle / proximity sensor** (digital HIGH/LOW)                                | Detects "something is in front of me"                                      | ❌ No — cannot decode remote codes |
| **IR receiver module** — VS1838B / TSOP38238 / TSOP1838 (38 kHz demodulator, 3 pins) | Decodes modulated IR from remote controls into a clean digital pulse train | ✅ **Yes — this is what you want** |

To *transmit*, you need an **IR LED (940 nm)**, ideally driven through a small NPN transistor so you get usable range (a
few meters instead of a few centimeters).

---

## 2. Bill of materials

| Qty | Component                                    | Notes                                            |
|-----|----------------------------------------------|--------------------------------------------------|
| 1   | ESP32-S3 dev board                           | Already have it                                  |
| 1   | IR receiver module — **VS1838B** / TSOP38238 | 38 kHz, 3 pins (VCC/GND/OUT). Runs fine at 3.3 V |
| 1   | IR LED, 940 nm                               | The clear/blue-tinted emitter LED                |
| 1   | NPN transistor — **2N2222** / BC547 / S8050  | Drives the IR LED for range                      |
| 1   | Resistor **~100 Ω**                          | IR LED current limit                             |
| 1   | Resistor **~470 Ω – 1 kΩ**                   | Transistor base resistor                         |
| —   | Breadboard + jumper wires                    |                                                  |

Optional (noise filtering on the receiver, recommended): **100 Ω** series resistor on receiver VCC + **4.7 µF**
capacitor across receiver VCC→GND.

---

## 3. Pin selection

| Signal                              | GPIO (ESP32-S3) | Direction | Notes                      |
|-------------------------------------|-----------------|-----------|----------------------------|
| IR receiver `OUT`                   | **GPIO 4**      | input     | Any free input pin         |
| IR transmitter (to transistor base) | **GPIO 5**      | output    | Driven by RMT peripheral   |
| Onboard RGB LED                     | GPIO 48         | output    | Unchanged (used as status) |

**Avoid** strapping/USB pins: GPIO 0, 3, 19, 20, 45, 46 (S3). GPIO 4 and 5 are safe.

> **Plain ESP32 (WROOM) instead?** Use e.g. receiver on **GPIO 15**, transmitter on **GPIO 4**. Avoid input-only pins
> 34–39 for the transmitter, and avoid GPIO 6–11 (flash).

---

## 4. Circuit diagram

### IR receiver (VS1838B / TSOP38238)

Looking at the front (domed side) of a VS1838B, pins are usually **OUT – GND – VCC** (left→right), but **check your
module's silkscreen** — they vary.

```
   VS1838B / TSOP receiver
   ┌─────────────┐
   │   (  dome )  │
   └──┬───┬───┬───┘
      │   │   │
     OUT GND VCC
      │   │   │
      │   │   └──────── 3V3   (optionally via 100Ω, with 4.7µF to GND)
      │   └──────────── GND
      └──────────────── GPIO 4   (input)
```

The receiver output idles HIGH and pulses LOW; it has an internal pull-up, so no external resistor is needed on OUT.

### IR transmitter (IR LED via NPN transistor)

```
                         +5V (or 3V3 for short range)
                          │
                         [100Ω]
                          │
                        IR LED  (anode ▲ to +V, cathode ▼ down)
                          │
                          ▼
                          C (collector)
   GPIO 5 ──[470Ω–1kΩ]── B (base)   2N2222 NPN
                          E (emitter)
                          │
                         GND
```

- GPIO 5 HIGH → transistor conducts → current flows through the IR LED.
- Using **+5V** (VIN/USB 5V) through the transistor gives good range. GPIO itself stays at 3.3 V logic on the base.
- If you drive the LED directly from a GPIO (no transistor): `GPIO 5 ──[100Ω]── IR LED ── GND`. Works for ~10–30 cm
  only.

### Common grounds

All grounds (ESP32 GND, receiver GND, transistor emitter) **must be tied together**.

---

## 5. Library

Use **IRremoteESP8266** (despite the name, it fully supports ESP32 / ESP32-S3 and uses the RMT peripheral for precise
timing).

**Arduino IDE:** `Tools → Manage Libraries…` → search **"IRremoteESP8266"** (by David Conran / crankyoldgit) → Install.

**PlatformIO** (`platformio.ini`):

```ini
lib_deps = crankyoldgit/IRremoteESP8266
```

---

## 6. Code changes to `api-call.ino`

Below is the full modified sketch. New/changed parts are marked with `// +++`.

```cpp
#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>          // +++ for fetching codes from an external API

// +++ IR libraries
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRsend.h>
#include <IRutils.h>

const char* ssid = "Abdullah_2.4G";
const char* pass = "Sabdullah95";

#define RGB_PIN 48               // internal (onboard) RGB LED

// +++ IR pins
const uint16_t kRecvPin  = 4;    // IR receiver OUT
const uint16_t kIrLedPin = 5;    // IR LED (through transistor)

WebServer server(80);
bool ledOn = false;

// +++ IR objects
IRrecv irrecv(kRecvPin, 1024 /*buffer*/, 50 /*timeout ms*/, true /*save raw*/);
IRsend irsend(kIrLedPin);
decode_results results;

// +++ remember the last code we received
decode_type_t lastProtocol = decode_type_t::UNKNOWN;
uint64_t      lastCode      = 0;
uint16_t      lastBits      = 0;

void setLed(bool on) {
  ledOn = on;
  if (on) rgbLedWrite(RGB_PIN, 0, 40, 0);   // green
  else    rgbLedWrite(RGB_PIN, 0, 0, 0);    // off
}

void sendJson(int code, String body) {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(code, "application/json", body + "\n");
}

// +++ transmit a code of a given protocol. Returns true if we knew how to send it.
bool sendIr(decode_type_t protocol, uint64_t code, uint16_t bits) {
  if (protocol == decode_type_t::UNKNOWN || !hasACState(protocol)) {
    // hasACState == false means it's a "simple" (code+bits) protocol -> use generic send
    bool ok = irsend.send(protocol, code, bits);
    Serial.printf("TX %s code=0x%llX bits=%u -> %s\n",
                  typeToString(protocol).c_str(), code, bits, ok ? "ok" : "unsupported");
    return ok;
  }
  // AC / state-based protocols need a byte array, not a single code — out of scope here.
  Serial.println("TX: state-based (AC) protocol not supported by this endpoint");
  return false;
}

// +++ GET /ir/read  -> last received IR code
void handleIrRead() {
  String body = "{";
  body += "\"protocol\":\"" + typeToString(lastProtocol) + "\",";
  body += "\"code\":\"0x" + uint64ToString(lastCode, 16) + "\",";
  body += "\"bits\":" + String(lastBits);
  body += "}";
  sendJson(200, body);
}

// +++ GET /ir/send?protocol=NEC&code=0x20DF10EF&bits=32
void handleIrSend() {
  String pStr = server.arg("protocol");
  String cStr = server.arg("code");
  String bStr = server.arg("bits");

  if (cStr.length() == 0) { sendJson(400, "{\"error\":\"missing code\"}"); return; }

  decode_type_t protocol = (pStr.length() ? strToDecodeType(pStr.c_str())
                                           : decode_type_t::NEC);
  uint64_t code = strtoull(cStr.c_str(), nullptr, 0);   // accepts 0x.. hex or decimal
  uint16_t bits = (bStr.length() ? bStr.toInt() : 32);

  bool ok = sendIr(protocol, code, bits);
  setLed(ok);   // flash status LED green on success
  sendJson(ok ? 200 : 400,
           String("{\"sent\":") + (ok ? "true" : "false") +
           ",\"protocol\":\"" + typeToString(protocol) +
           "\",\"code\":\"0x" + uint64ToString(code, 16) +
           "\",\"bits\":" + String(bits) + "}");
}

// +++ GET /ir/send-from-api  -> ESP32 fetches a code from a remote API, then transmits it.
// Expects the API to return JSON like: {"protocol":"NEC","code":"0x20DF10EF","bits":32}
void handleSendFromApi() {
  const char* apiUrl = "http://your-api.example.com/next-ir-code";  // <-- set this

  if (WiFi.status() != WL_CONNECTED) { sendJson(503, "{\"error\":\"wifi down\"}"); return; }

  HTTPClient http;
  http.begin(apiUrl);
  int httpCode = http.GET();
  if (httpCode != 200) {
    http.end();
    sendJson(502, "{\"error\":\"api http " + String(httpCode) + "\"}");
    return;
  }
  String payload = http.getString();
  http.end();

  // --- minimal manual parse (or use ArduinoJson for robustness) ---
  // Example assumes the fields exist; replace with ArduinoJson in production.
  // For now we re-use the query parser by pulling substrings:
  int pc = payload.indexOf("\"code\":\"");
  if (pc < 0) { sendJson(502, "{\"error\":\"bad api payload\"}"); return; }
  int cs = pc + 8;
  int ce = payload.indexOf('"', cs);
  String cStr = payload.substring(cs, ce);
  uint64_t code = strtoull(cStr.c_str(), nullptr, 0);

  bool ok = sendIr(decode_type_t::NEC, code, 32);   // adjust protocol/bits parsing as needed
  sendJson(ok ? 200 : 400, String("{\"sent\":") + (ok ? "true" : "false") +
                           ",\"code\":\"" + cStr + "\"}");
}

void setup() {
  Serial.begin(115200);
  delay(2000);

  setLed(false);

  irrecv.enableIRIn();   // +++ start the receiver
  irsend.begin();        // +++ start the transmitter

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, pass);

  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println();
  Serial.print("ESP32 IP address: ");
  Serial.println(WiFi.localIP());

  server.on("/status", HTTP_GET, []() {
    sendJson(200, "{\"led\":" + String(ledOn ? "true" : "false") + "}");
  });

  server.on("/led", HTTP_GET, []() {
    String s = server.arg("state");
    if (s == "on")       setLed(true);
    else if (s == "off") setLed(false);
    else { sendJson(400, "{\"error\":\"use state=on or off\"}"); return; }
    sendJson(200, "{\"ok\":true,\"led\":" + String(ledOn ? "true" : "false") + "}");
  });

  // +++ IR endpoints
  server.on("/ir/read",          HTTP_GET, handleIrRead);
  server.on("/ir/send",          HTTP_GET, handleIrSend);
  server.on("/ir/send-from-api", HTTP_GET, handleSendFromApi);

  server.begin();
  Serial.println("Ready for requests");
}

void loop() {
  server.handleClient();

  // +++ continuously decode incoming IR
  if (irrecv.decode(&results)) {
    lastProtocol = results.decode_type;
    lastCode     = results.value;
    lastBits     = results.bits;
    Serial.printf("RX %s  code=0x%llX  bits=%u\n",
                  typeToString(lastProtocol).c_str(), lastCode, lastBits);
    irrecv.resume();   // ready for the next code
  }
}
```

### Notes on the code

- `irrecv.decode()` is polled in `loop()`; the last code is cached in `lastProtocol/lastCode/lastBits` and exposed via
  `/ir/read`.
- `irsend.send(protocol, code, bits)` handles all "simple" protocols (NEC, Sony, RC5, Samsung, LG, …).
  Air-conditioner ("state-based") protocols need a byte array and are intentionally out of scope for the simple
  endpoints.
- The manual JSON parse in `handleSendFromApi()` is deliberately minimal. For anything real, add **ArduinoJson** (
  `bblanchon/ArduinoJson`) and parse `protocol`, `code`, `bits` properly.

---

## 7. HTTP endpoint reference

| Method | Path                 | Example                                         | Purpose                                                 |
|--------|----------------------|-------------------------------------------------|---------------------------------------------------------|
| GET    | `/status`            | `/status`                                       | LED state (existing)                                    |
| GET    | `/led?state=on\|off` | `/led?state=on`                                 | Toggle onboard LED (existing)                           |
| GET    | `/ir/read`           | `/ir/read`                                      | Last received IR code                                   |
| GET    | `/ir/send`           | `/ir/send?protocol=NEC&code=0x20DF10EF&bits=32` | Transmit a code you supply                              |
| GET    | `/ir/send-from-api`  | `/ir/send-from-api`                             | ESP32 fetches a code from a remote API and transmits it |

**Capture-then-replay flow:**

```bash
# 1. Point a remote at the receiver, press a button, then:
curl http://<esp32-ip>/ir/read
# -> {"protocol":"NEC","code":"0x20DF10EF","bits":32}

# 2. Replay that exact code:
curl "http://<esp32-ip>/ir/send?protocol=NEC&code=0x20DF10EF&bits=32"
```

---

## 8. The two "API" directions

Your requirement *"IR value can come from an API that needs to be transmitted"* can mean either direction. Both are
covered:

**A. External caller → ESP32 (push).** Your app/server calls `GET /ir/send?...` on the ESP32. The ESP32 is the server;
the code to transmit arrives in the query string. Simplest; use when your backend decides when to blast.

**B. ESP32 → remote API (pull).** The ESP32 calls out to your API with `HTTPClient` (`/ir/send-from-api`), receives the
code, and transmits it. Use when the ESP32 should poll for "what should I send next." You can also move this into
`loop()` on a timer (e.g. every 5 s with `millis()`) instead of triggering it via an endpoint.

---

## 9. Bring-up / testing steps

1. **Wire the receiver only.** Upload, open Serial Monitor @ 115200, press buttons on any remote. You should see
   `RX NEC code=0x... bits=32`. If `UNKNOWN`, the remote may use an unsupported protocol — still works for raw replay.
2. **Verify `/ir/read`** over HTTP returns the last code.
3. **Wire the transmitter.** Call `/ir/send?...` with a captured code aimed at the target device (TV/AC). The onboard
   LED flashes green on success.
4. **Can't see IR light?** Phone cameras (especially the front camera) can see 940 nm IR — point the IR LED at your
   phone camera and watch for a faint purple flash while sending.
5. **Hook up the API** (`handleSendFromApi` URL, or have your backend hit `/ir/send`).

---

## 10. Troubleshooting

| Symptom                                           | Likely cause / fix                                                                                                 |
|---------------------------------------------------|--------------------------------------------------------------------------------------------------------------------|
| Receiver always reads `UNKNOWN` / garbage         | Wrong pinout on the module (swap VCC/OUT), or ambient IR from sunlight/fluorescent. Add the 100 Ω + 4.7 µF filter. |
| Nothing received at all                           | OUT not on GPIO 4; or receiver powered from 5 V but logic expects 3.3 V — VS1838B is fine on 3.3 V.                |
| Transmit works only at a few cm                   | Driving IR LED straight from GPIO. Add the transistor + 5 V as in the diagram.                                     |
| Target device ignores the code                    | Wrong `bits` or `protocol`; recapture with `/ir/read` and send back the exact values.                              |
| Compile error `decode_type_t` / `strToDecodeType` | Old IRremoteESP8266; update the library.                                                                           |
| RMT / transmit conflicts                          | IRremoteESP8266 uses an RMT channel; avoid using the same channel elsewhere.                                       |
| Board resets when IR LED fires                    | IR LED pulling too much current off a weak 3.3 V rail — power the LED from 5 V through the transistor.             |

---

## 11. Optional next steps

- **ArduinoJson** for robust API payload parsing.
- **Raw capture/replay** (`results.rawbuf` / `irsend.sendRaw`) for protocols that decode as `UNKNOWN`.
- **Store captured codes** in NVS/`Preferences` so they survive reboot, exposed as named "buttons".
- **Push model with MQTT** instead of HTTP polling if you want instant, server-initiated blasts.
