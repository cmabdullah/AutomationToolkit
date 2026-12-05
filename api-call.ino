#include <WiFi.h>
#include <WebServer.h>

const char* ssid = "Abdullah_2.4G";
const char* pass = "Sabdullah95";

#define RGB_PIN 48     // internal (onboard) RGB LED

WebServer server(80);
bool ledOn = false;

void setLed(bool on) {
  ledOn = on;
  if (on) rgbLedWrite(RGB_PIN, 0, 40, 0);   // green
  else    rgbLedWrite(RGB_PIN, 0, 0, 0);    // off
}

void sendJson(int code, String body) {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.send(code, "application/json", body + "\n");
}

void setup() {
  Serial.begin(115200);
  delay(2000);

  setLed(false);   // start with LED off

  WiFi.mode(WIFI_STA);
  WiFi.setSleep(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, pass);

  Serial.print("Connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) { delay(500); Serial.print("."); }
  Serial.println();
  Serial.print("ESP32 IP address: ");
  Serial.println(WiFi.localIP());

  // GET /status
  server.on("/status", HTTP_GET, []() {
    sendJson(200, "{\"led\":" + String(ledOn ? "true" : "false") + "}");
  });

  // GET /led?state=on  or  /led?state=off  -> internal LED
  server.on("/led", HTTP_GET, []() {
    String s = server.arg("state");
    Serial.print("State is: "+ s);
    if (s == "on")       setLed(true);
    else if (s == "off") setLed(false);
    else { sendJson(400, "{\"error\":\"use state=on or off\"}"); return; }
    sendJson(200, "{\"ok\":true,\"led\":" + String(ledOn ? "true" : "false") + "}");
  });

  server.begin();
  Serial.println("Ready for requests");
}

void loop() {
  server.handleClient();
}
