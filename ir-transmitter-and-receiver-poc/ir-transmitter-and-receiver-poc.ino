#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>          // +++ for fetching codes from an external API

// +++ IR libraries
#include <IRremoteESP8266.h>
#include <IRrecv.h>
#include <IRsend.h>
#include <IRutils.h>
#include <IRac.h>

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
    irrecv.resume();   // ready for the next code
  }
}
