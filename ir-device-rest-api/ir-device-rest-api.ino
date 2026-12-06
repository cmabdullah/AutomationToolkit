#include <WiFi.h>
#include <WebServer.h>
#include <IRsend.h>
#include <IRutils.h>
#include <IRac.h>
#include "device_state.h"
#include "wifi_config.h"

constexpr uint16_t kRecvPin = 4;
constexpr uint16_t kIrLedPin = 5;
constexpr uint8_t kRgbPin = 48;

WebServer server(80);
IRrecv irrecv(kRecvPin, 1024, 50, true);
IRsend irsend(kIrLedPin);
IRDaikin216 daikin(kIrLedPin);
decode_results results;
DeviceState device;
ReceivedIr lastReceived;

void writeLed(bool on) {
  rgbLedWrite(kRgbPin, 0, on ? 40 : 0, 0);
}

void sendJson(int status, const String& body) {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(status, "application/json", body);
}

// BEGIN HTTP HANDLERS (also compiled by the host integration tests).
void sendError(int status, const char* message) {
  // Error text is selected from fixed literals, never interpolated from input.
  sendJson(status, String("{\"error\":\"") + message + "\"}");
}

void handleGetDeviceState() {
  char* body = serializeDeviceState(device, lastReceived, false);
  if (!body) { sendError(500, "unable to allocate response"); return; }
  sendJson(200, body);
  cJSON_free(body);
}

void transmitDeviceState() {
  daikin.setRaw(device.raw);
  irrecv.disableIRIn();
  daikin.send();
  irrecv.enableIRIn();
  Serial.print("TX DAIKIN216 AC: ");
  Serial.println(daikin.toString());
  Serial.printf("Swing(V) raw code: 0x%X\n", device.raw[16] & 0xF);
}

void handlePatchDeviceState() {
  String contentType = server.header("Content-Type");
  const int separator = contentType.indexOf(';');
  if (separator >= 0) contentType = contentType.substring(0, separator);
  contentType.trim();
  if (!contentType.equalsIgnoreCase("application/json")) {
    sendError(415, "use Content-Type: application/json");
    return;
  }
  const String body = server.arg("plain");
  if (body.length() > kMaxPatchBytes) {
    sendError(413, "request body too large");
    return;
  }
  cJSON* patch = cJSON_ParseWithLengthOpts(body.c_str(), body.length() + 1, nullptr, true);
  DeviceState next;
  const PatchResult result = stageDevicePatch(device, patch, next);
  cJSON_Delete(patch);
  if (result.status != 200) { sendError(result.status, result.error); return; }

  // Allocate the entire response before committing any state or hardware effects.
  char* response = serializeDeviceState(next, lastReceived, result.acUpdate);
  if (!response) { sendError(500, "unable to allocate response"); return; }
  const bool ledChanged = next.led != device.led;
  device = next;
  if (result.acUpdate) transmitDeviceState();  // Exactly one send for all provided AC fields.
  if (ledChanged) writeLed(device.led);
  sendJson(200, response);
  cJSON_free(response);
}

// Retain generic short-integer transmission independently of the AC resource.
void handleIrSend() {
  const String protocolText = server.arg("protocol");
  const String codeText = server.arg("code");
  const String bitsText = server.arg("bits");
  if (!codeText.length()) { sendError(400, "missing code"); return; }
  const decode_type_t protocol = protocolText.length() ? strToDecodeType(protocolText.c_str()) : NEC;
  const uint64_t code = strtoull(codeText.c_str(), nullptr, 0);
  const uint16_t bits = bitsText.length() ? bitsText.toInt() : 32;
  const bool ok = !hasACState(protocol) && irsend.send(protocol, code, bits);
  device.led = ok;  // Preserve the existing generic-send LED behavior.
  writeLed(device.led);
  sendJson(ok ? 200 : 400, String("{\"sent\":") + (ok ? "true" : "false") +
      ",\"protocol\":\"" + typeToString(protocol) +
      "\",\"code\":\"0x" + uint64ToString(code, 16) + "\",\"bits\":" + String(bits) + "}");
}
// END HTTP HANDLERS

void setup() {
  Serial.begin(115200);
  delay(2000);
  initializeDeviceState(device);
  writeLed(device.led);
  irrecv.enableIRIn();
  irsend.begin();
  daikin.begin();
  daikin.setRaw(device.raw);

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, pass);
  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print('.'); }
  Serial.println();
  Serial.print("ESP32 IP address: ");
  Serial.println(WiFi.localIP());

  const char* headers[] = {"Content-Type"};
  server.collectHeaders(headers, 1);
  server.on("/api/v1/device/state", HTTP_GET, handleGetDeviceState);
  server.on("/api/v1/device/state", HTTP_PATCH, handlePatchDeviceState);
  server.on("/api/v1/device/state", HTTP_OPTIONS, []() {
    server.sendHeader("Access-Control-Allow-Origin", "*");
    server.sendHeader("Access-Control-Allow-Methods", "GET, PATCH, OPTIONS");
    server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
    server.send(204);
  });
  server.on("/ir/send", HTTP_GET, handleIrSend);
  server.onNotFound([]() { sendError(404, "route not found"); });
  server.begin();
  Serial.println("Ready for device state requests");
}

void loop() {
  // Apply any completed remote capture before handling the next HTTP request.
  if (irrecv.decode(&results)) {
    recordReceivedIr(device, lastReceived, results);
    Serial.printf("RX %s %s=%s bits=%u\n", typeToString(lastReceived.protocol).c_str(),
        lastReceived.protocol == UNKNOWN ? "hash" : "code", lastReceived.code.c_str(), lastReceived.bits);
    const String description = IRAcUtils::resultAcToString(&results);
    if (description.length()) { Serial.print("AC: "); Serial.println(description); }
    if (results.decode_type == DAIKIN216 && results.bits == kDaikin216Bits)
      Serial.printf("Swing(V) raw code: 0x%X\n", results.state[16] & 0xF);
    irrecv.resume();
  }
  server.handleClient();
}
