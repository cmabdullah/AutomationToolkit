#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>          // +++ for fetching codes from an external API

// +++ IR libraries
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRsend.h>
#include <IRutils.h>
#include <IRac.h>
#include <ir_Daikin.h>
#include <cJSON.h>  // Included with the ESP32 core.
#include <cstring>
#include <cmath>

const char* ssid = "Abdullah_2.4G";
const char* pass = "Sabdullah95";

#define RGB_PIN 48               // internal (onboard) RGB LED

// +++ IR pins
const uint16_t kRecvPin  = 4;    // IR receiver OUT
const uint16_t kIrLedPin = 5;    // IR LED (through transistor)
const uint8_t kAcMinTemperature = 16;
const uint8_t kAcMaxTemperature = 30;

WebServer server(80);
bool ledOn = false;

// +++ IR objects
IRrecv irrecv(kRecvPin, 1024 /*buffer*/, 50 /*timeout ms*/, true /*save raw*/);
IRsend irsend(kIrLedPin);
IRDaikin216 daikin(kIrLedPin);
decode_results results;

// Startup state captured from this remote: Cool, 16C, Auto fan, vertical swing.
// Preserve the remote's protocol bytes instead of using generic AC defaults.
const uint8_t kInitialDaikinState[kDaikin216StateLength] = {
  0x02, 0x20, 0xE0, 0x04, 0x00, 0x00, 0x00, 0x06,
  0x02, 0x20, 0xE0, 0x04, 0x00, 0x31, 0x20, 0x80,
  0xAF, 0x00, 0x00, 0x06, 0x60, 0x00, 0x00, 0x80,
  0x00, 0x06, 0x72
};

// +++ remember the last code we received
decode_type_t lastProtocol = decode_type_t::UNKNOWN;
// Keep the full hexadecimal message, including AC states longer than 64 bits.
String        lastCode      = "0x0";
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
  body += "\"code\":\"" + lastCode + "\",";
  body += "\"bits\":" + String(lastBits);
  body += "}";
  sendJson(200, body);
}

// Returns an owned JSON object, or sends an error and returns nullptr.
cJSON* readAcRequest(uint8_t maxFields) {
  String contentType = server.header("Content-Type");
  const int separator = contentType.indexOf(';');
  if (separator >= 0) contentType = contentType.substring(0, separator);
  contentType.trim();
  if (!contentType.equalsIgnoreCase("application/json")) {
    sendJson(415, "{\"error\":\"use Content-Type: application/json\"}");
    return nullptr;
  }

  const String body = server.arg("plain");
  if (body.length() > 128) {
    sendJson(413, "{\"error\":\"request body too large\"}");
    return nullptr;
  }
  cJSON* request = cJSON_ParseWithLengthOpts(body.c_str(), body.length() + 1,
                                           nullptr, true);
  if (!cJSON_IsObject(request) || cJSON_GetArraySize(request) < 1 ||
      cJSON_GetArraySize(request) > maxFields) {
    cJSON_Delete(request);
    sendJson(400, "{\"error\":\"expected a JSON object with the supported fields\"}");
    return nullptr;
  }
  return request;
}

// Shared Cool/Heat settings, retained in RAM across Auto and remote commands.
// Until a valid manual state is seen, use the startup state's 16C/Auto fan.
uint8_t rememberedTemperature = kAcMinTemperature;
uint8_t rememberedFan = kDaikinFanAuto;

void rememberManualSettings() {
  if (daikin.getMode() == kDaikinAuto) return;
  const uint8_t temperature = daikin.getTemp();
  if (temperature >= kAcMinTemperature && temperature <= kAcMaxTemperature)
    rememberedTemperature = temperature;
  const uint8_t fan = daikin.getFan();
  if ((fan >= 1 && fan <= 5) || fan == kDaikinFanAuto || fan == kDaikinFanQuiet)
    rememberedFan = fan;
}

// Used only for checksum-validated incoming Daikin states.
void learnAcState(const uint8_t* state) {
  rememberManualSettings();
  daikin.setRaw(state);
  rememberManualSettings();
}

String acTemperatureJson() {
  return daikin.getMode() == kDaikinAuto ? String("null") : String(daikin.getTemp());
}

// Transmit the remembered state and return its complete hexadecimal message.
String transmitAcState() {
  rememberManualSettings();
  // Avoid recording our own transmission as a new remote command.
  irrecv.disableIRIn();
  daikin.send();  // Sends all 27 bytes at 38 kHz; getRaw() updates checksums.
  irrecv.enableIRIn();

  decode_results sent = {};
  sent.decode_type = decode_type_t::DAIKIN216;
  sent.bits = kDaikin216Bits;
  std::memcpy(sent.state, daikin.getRaw(), kDaikin216StateLength);
  const String state = resultToHexidecimal(&sent);
  Serial.printf("TX DAIKIN216 state=%s bits=%u\n", state.c_str(), sent.bits);
  Serial.print("AC: ");
  Serial.println(daikin.toString());
  Serial.printf("Swing(V) raw code: 0x%X\n", sent.state[16] & 0x0F);
  setLed(true);
  return state;
}

// POST /ir/ac/power with JSON {"power":"on"} or {"power":"off"}.
// Changes only power; retains the latest known Daikin settings and protocol bytes.
void handleAcPower() {
  cJSON* request = readAcRequest(1);
  if (request == nullptr) return;
  const cJSON* power = cJSON_GetObjectItemCaseSensitive(request, "power");
  const bool valid = cJSON_IsString(power) &&
      (strcmp(power->valuestring, "on") == 0 ||
       strcmp(power->valuestring, "off") == 0);
  if (!valid) {
    cJSON_Delete(request);
    sendJson(400, "{\"error\":\"expected exactly {\\\"power\\\":\\\"on\\\"} or {\\\"power\\\":\\\"off\\\"}\"}");
    return;
  }
  const bool on = strcmp(power->valuestring, "on") == 0;
  cJSON_Delete(request);

  daikin.setPower(on);
  const String state = transmitAcState();

  // 'sent' describes transmission, not an acknowledgement from the AC.
  sendJson(200, String("{\"sent\":true,\"protocol\":\"DAIKIN216\",\"power\":\"") +
      (on ? "on" : "off") + "\",\"temperature\":" + acTemperatureJson() +
      ",\"code\":\"" + state + "\",\"bits\":216}");
}

// POST /ir/ac/temperature: {"temperature":24}, {"delta":1}, or {"delta":-1}.
void handleAcTemperature() {
  cJSON* request = readAcRequest(1);
  if (request == nullptr) return;
  const cJSON* temperature = cJSON_GetObjectItemCaseSensitive(request, "temperature");
  const cJSON* delta = cJSON_GetObjectItemCaseSensitive(request, "delta");
  const cJSON* value = temperature != nullptr ? temperature : delta;
  if (!cJSON_IsNumber(value) || !std::isfinite(value->valuedouble) ||
      std::floor(value->valuedouble) != value->valuedouble ||
      (delta != nullptr && value->valuedouble != 1 && value->valuedouble != -1)) {
    cJSON_Delete(request);
    sendJson(400, "{\"error\":\"use an integer temperature or delta of 1 or -1\"}");
    return;
  }

  const uint8_t previousTemperature = daikin.getTemp();
  // Keep the value signed and wide until validation; never truncate or wrap input.
  const double target = temperature != nullptr ? value->valuedouble :
      previousTemperature + value->valuedouble;
  cJSON_Delete(request);
  if (daikin.getMode() == kDaikinAuto) {
    sendJson(409, "{\"error\":\"select cool or heat before setting temperature\"}");
    return;
  }
  if (target < kAcMinTemperature || target > kAcMaxTemperature) {
    sendJson(422, "{\"error\":\"target temperature must be between 16 and 30 C\"}");
    return;
  }

  daikin.setTemp(static_cast<uint8_t>(target));
  const String state = transmitAcState();
  sendJson(200, String("{\"sent\":true,\"protocol\":\"DAIKIN216\",\"power\":\"") +
      (daikin.getPower() ? "on" : "off") +
      "\",\"previousTemperature\":" + String(previousTemperature) +
      ",\"temperature\":" + String(daikin.getTemp()) +
      ",\"code\":\"" + state + "\",\"bits\":216}");
}

// POST /ir/ac/fan: {"fan":"low"|"medium"|"high"|"auto"}, or fan 1, 3, 5, 10.
// This controls fan speed, not the AC operating mode (Cool/Heat/Fan-only).
// Optional "position": 1..5 or "auto" selects the captured vertical-direction code.
void handleAcFan() {
  cJSON* request = readAcRequest(2);
  if (request == nullptr) return;
  const cJSON* fan = cJSON_GetObjectItemCaseSensitive(request, "fan");
  const cJSON* position = cJSON_GetObjectItemCaseSensitive(request, "position");
  // Counting recognized fields also rejects duplicate and unknown fields.
  if (fan == nullptr || cJSON_GetArraySize(request) != (position ? 2 : 1)) {
    cJSON_Delete(request);
    sendJson(400, "{\"error\":\"use fan and optional position only, without duplicates\"}");
    return;
  }
  const bool hasPosition = position != nullptr;
  uint8_t direction = 0;
  if (hasPosition) {
    if (cJSON_IsString(position) && strcmp(position->valuestring, "auto") == 0) {
      direction = 0x0F;
    } else if (cJSON_IsNumber(position) && position->valuedouble >= 1 &&
               position->valuedouble <= 5 &&
               std::floor(position->valuedouble) == position->valuedouble) {
      direction = static_cast<uint8_t>(position->valuedouble);
    } else {
      cJSON_Delete(request);
      sendJson(400, "{\"error\":\"position must be an integer from 1 to 5 or auto\"}");
      return;
    }
  }
  const char* names[] = {"low", "medium", "high", "auto"};
  const uint8_t speeds[] = {1, 3, 5, kDaikinFanAuto};
  const char* fanName = nullptr;
  uint8_t fanSpeed = 0;
  for (uint8_t i = 0; i < 4; ++i) {
    if ((cJSON_IsString(fan) && strcmp(fan->valuestring, names[i]) == 0) ||
        (cJSON_IsNumber(fan) && fan->valuedouble == speeds[i])) {
      fanName = names[i];
      fanSpeed = speeds[i];
      break;
    }
  }
  cJSON_Delete(request);
  if (fanName == nullptr) {
    sendJson(400, "{\"error\":\"fan must be low, medium, high, auto, or numeric 1, 3, 5, 10\"}");
    return;
  }
  if (daikin.getMode() == kDaikinAuto && fanSpeed != kDaikinFanAuto) {
    sendJson(409, "{\"error\":\"auto mode requires auto fan; select cool or heat for manual fan speed\"}");
    return;
  }

  const uint8_t previousFanSpeed = daikin.getFan();
  daikin.setFan(fanSpeed);  // Preserves the vertical-direction bits in byte 16.
  if (hasPosition) {
    uint8_t raw[kDaikin216StateLength];
    std::memcpy(raw, daikin.getRaw(), sizeof(raw));
    // The library's boolean setter cannot represent captured positions 1..5.
    raw[16] = (raw[16] & 0xF0) | direction;
    daikin.setRaw(raw);  // transmitAcState() refreshes the checksum before sending.
  }
  const String state = transmitAcState();
  const uint8_t swingCode = daikin.getRaw()[16] & 0x0F;
  sendJson(200, String("{\"sent\":true,\"protocol\":\"DAIKIN216\",\"power\":\"") +
      (daikin.getPower() ? "on" : "off") +
      "\",\"temperature\":" + acTemperatureJson() +
      ",\"previousFanSpeed\":" + String(previousFanSpeed) +
      ",\"fan\":\"" + fanName + "\",\"fanSpeed\":" + String(daikin.getFan()) +
      ",\"swingCode\":" + String(swingCode) +
      ",\"code\":\"" + state + "\",\"bits\":216}");
}

// POST /ir/ac/mode: {"mode":"cool"}, {"mode":"heat"}, or {"mode":"auto"}.
void handleAcMode() {
  cJSON* request = readAcRequest(1);
  if (request == nullptr) return;
  const cJSON* mode = cJSON_GetObjectItemCaseSensitive(request, "mode");
  const char* names[] = {"cool", "heat", "auto"};
  const uint8_t values[] = {kDaikinCool, kDaikinHeat, kDaikinAuto};
  const char* modeName = nullptr;
  uint8_t modeValue = 0;
  for (uint8_t i = 0; i < 3; ++i) {
    if (cJSON_IsString(mode) && strcmp(mode->valuestring, names[i]) == 0) {
      modeName = names[i];
      modeValue = values[i];
      break;
    }
  }
  cJSON_Delete(request);
  if (modeName == nullptr) {
    sendJson(400, "{\"error\":\"mode must be cool, heat, or auto\"}");
    return;
  }

  const uint8_t previousMode = daikin.getMode();
  rememberManualSettings();
  daikin.setMode(modeValue);
  daikin.setFan(modeValue == kDaikinAuto ? kDaikinFanAuto : rememberedFan);
  uint8_t raw[kDaikin216StateLength];
  std::memcpy(raw, daikin.getRaw(), sizeof(raw));
  // Reproduce this remote's Auto field; it is not a literal 48C setpoint.
  // Replace the complete byte on exit, clearing E0's high bit as well.
  raw[14] = modeValue == kDaikinAuto ? 0xE0 : (rememberedTemperature << 1);
  daikin.setRaw(raw);
  const String state = transmitAcState();
  sendJson(200, String("{\"sent\":true,\"protocol\":\"DAIKIN216\",\"power\":\"") +
      (daikin.getPower() ? "on" : "off") +
      "\",\"mode\":\"" + modeName + "\",\"modeCode\":" + String(modeValue) +
      ",\"previousModeCode\":" + String(previousMode) +
      ",\"temperature\":" + acTemperatureJson() +
      ",\"fanSpeed\":" + String(daikin.getFan()) +
      ",\"swingCode\":" + String(static_cast<uint8_t>(daikin.getRaw()[16] & 0x0F)) +
      ",\"code\":\"" + state + "\",\"bits\":216}");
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
  daikin.begin();
  daikin.setRaw(kInitialDaikinState);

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
  const char* requestHeaders[] = {"Content-Type"};
  server.collectHeaders(requestHeaders, 1);
  server.on("/ir/read",          HTTP_GET, handleIrRead);
  server.on("/ir/ac/power",      HTTP_POST, handleAcPower);
  server.on("/ir/ac/temperature", HTTP_POST, handleAcTemperature);
  server.on("/ir/ac/fan",        HTTP_POST, handleAcFan);
  server.on("/ir/ac/mode",       HTTP_POST, handleAcMode);
  server.on("/ir/send",          HTTP_GET, handleIrSend);
  server.on("/ir/send-from-api", HTTP_GET, handleSendFromApi);

  server.begin();
  Serial.println("Ready for requests");
}

void loop() {
  server.handleClient();

  // +++ continuously decode incoming IR
  if (irrecv.decode(&results)) {
    if (results.decode_type == decode_type_t::DAIKIN216 &&
        results.bits == kDaikin216Bits && !results.overflow &&
        IRDaikin216::validChecksum(results.state, kDaikin216StateLength)) {
      learnAcState(results.state);
    }
    lastProtocol = results.decode_type;
    // AC protocols use results.state; results.value is only for short codes.
    lastCode     = resultToHexidecimal(&results);
    lastBits     = results.bits;
    Serial.printf("RX %s  %s=%s  bits=%u\n",
                  typeToString(lastProtocol).c_str(),
                  lastProtocol == decode_type_t::UNKNOWN ? "hash" :
                      (hasACState(lastProtocol) ? "state" : "code"),
                  lastCode.c_str(), lastBits);
    const String acDescription = IRAcUtils::resultAcToString(&results);
    if (acDescription.length()) {
      Serial.print("AC: ");
      Serial.println(acDescription);
    }
    if (results.decode_type == decode_type_t::DAIKIN216 &&
        results.bits == kDaikin216Bits) {
      Serial.printf("Swing(V) raw code: 0x%X\n", results.state[16] & 0x0F);
    }
    irrecv.resume();   // ready for the next code
  }
}
