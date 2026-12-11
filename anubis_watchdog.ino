#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <ArduinoOTA.h>

#include "secrets.h"

int RELAY_PIN = 4;
unsigned long last_check = 0;
unsigned long state_start_ms = 0;
int consecutive_failures = 0;
int recovery_attempts = 0;

enum State { BOOT, CONNECTING, CONFIG, HEALTHY, SUSPECT, UNHEALTHY, FORCE_OFF, POWER_ON, VERIFY, COOLDOWN, LOCKOUT };
State current_state = BOOT;

struct {
  char url[200] = "http://anubis.taile76228.ts.net";
  int relay_pin = 4;
  int pulse_ms = 100;
  int long_press_ms = 3000;
  int fail_threshold = 3;
  int cooldown_sec = 300;
  int retry_limit = 3;
  bool auto_enabled = false;
} config;

char last_event[128] = "Starting";

WebServer server(80);
WiFiClient client;

void log_event(const char* msg) {
  strlcpy(last_event, msg, sizeof(last_event));
  Serial.printf("[LOG] %s\n", msg);
}

void relay_off() {
  digitalWrite(RELAY_PIN, LOW);
}

void relay_pulse(int ms) {
  if (ms <= 0 || ms > 10000) return;
  digitalWrite(RELAY_PIN, HIGH);
  delay(ms);
  digitalWrite(RELAY_PIN, LOW);
  char buf[64];
  snprintf(buf, sizeof(buf), "Relay pulse: %dms", ms);
  log_event(buf);
}

void send_telegram(const char* text) {
  String url = "http://api.telegram.org/bot";
  url += BOT_TOKEN;
  url += "/sendMessage?chat_id=";
  url += String(CHAT_ID);
  url += "&text=";
  url += text;

  HTTPClient http;
  if (http.begin(client, url)) {
    int code = http.GET();
    Serial.printf("Telegram: %d\n", code);
    http.end();
  }
}

bool check_heartbeat() {
  if (strlen(config.url) == 0) return false;

  HTTPClient http;
  if (!http.begin(client, config.url)) return false;

  int code = http.GET();
  http.end();

  return (code == 200);
}

void handle_root() {
  String html = R"(
<!DOCTYPE html>
<html>
<head><title>Watchdog Config</title><style>
body{font-family:sans-serif;margin:20px}
input,select,textarea{width:100%;padding:8px;margin:5px 0;box-sizing:border-box}
button{padding:10px;background:#007bff;color:white;border:0;border-radius:3px;cursor:pointer}
button:hover{background:#0056b3}
</style></head>
<body>
<h2>Anubis Watchdog Config (ESP32-C3)</h2>
<form method="POST" action="/save">
<label>Heartbeat URL:</label>
<input type="text" name="url" value=")";
  html += config.url;
  html += R"(" required>

<label>Relay GPIO (default 4):</label>
<input type="number" name="pin" value=")";
  html += String(config.relay_pin);
  html += R"(" min="0" max="21">

<label>Pulse Duration (ms):</label>
<input type="number" name="pulse" value=")";
  html += String(config.pulse_ms);
  html += R"(" min="10" max="1000">

<label>Long Press (ms):</label>
<input type="number" name="long_press" value=")";
  html += String(config.long_press_ms);
  html += R"(" min="100" max="10000">

<label>Fail Threshold:</label>
<input type="number" name="threshold" value=")";
  html += String(config.fail_threshold);
  html += R"(" min="1" max="10">

<label>Cooldown (sec):</label>
<input type="number" name="cooldown" value=")";
  html += String(config.cooldown_sec);
  html += R"(" min="30" max="3600">

<label>Retry Limit:</label>
<input type="number" name="retry" value=")";
  html += String(config.retry_limit);
  html += R"(" min="1" max="10">

<label><input type="checkbox" name="auto" )";
  html += (config.auto_enabled ? "checked" : "");
  html += R"(> Enable Auto-Recovery</label>

<button type="submit">Save &amp; Reboot</button>
</form>
<h3>Status</h3>
<p>State: )";
  html += String((int)current_state);
  html += R"(<br>Last Event: )";
  html += last_event;
  html += R"(<br>Failures: )";
  html += String(consecutive_failures);
  html += R"(<br>Recovery Attempts: )";
  html += String(recovery_attempts);
  html += R"(</p>
</body>
</html>
  )";

  server.send(200, "text/html", html);
}

void handle_save() {
  if (server.hasArg("url")) {
    strlcpy(config.url, server.arg("url").c_str(), sizeof(config.url));
  }
  if (server.hasArg("pin")) {
    config.relay_pin = server.arg("pin").toInt();
    RELAY_PIN = config.relay_pin;
    pinMode(RELAY_PIN, OUTPUT);
    relay_off();
  }
  if (server.hasArg("pulse")) {
    config.pulse_ms = server.arg("pulse").toInt();
  }
  if (server.hasArg("long_press")) {
    config.long_press_ms = server.arg("long_press").toInt();
  }
  if (server.hasArg("threshold")) {
    config.fail_threshold = server.arg("threshold").toInt();
  }
  if (server.hasArg("cooldown")) {
    config.cooldown_sec = server.arg("cooldown").toInt();
  }
  if (server.hasArg("retry")) {
    config.retry_limit = server.arg("retry").toInt();
  }
  config.auto_enabled = server.hasArg("auto");

  log_event("Config saved, rebooting...");
  server.send(200, "text/html", "<h1>Saved! Rebooting...</h1>");
  delay(1000);
  ESP.restart();
}

void set_state(State s) {
  if (s != current_state) {
    current_state = s;
    state_start_ms = millis();
    char buf[32];
    snprintf(buf, sizeof(buf), "State: %d", (int)s);
    log_event(buf);
  }
}

void update_state() {
  unsigned long now = millis();
  unsigned long elapsed = now - state_start_ms;

  switch (current_state) {
    case BOOT:
      RELAY_PIN = config.relay_pin;
      pinMode(RELAY_PIN, OUTPUT);
      relay_off();
      set_state(CONNECTING);
      break;

    case CONNECTING:
      if (WiFi.status() == WL_CONNECTED) {
        log_event("WiFi OK");
        consecutive_failures = 0;
        recovery_attempts = 0;
        set_state(HEALTHY);
      }
      if (elapsed > 15000) {
        set_state(CONNECTING);
        state_start_ms = now;
      }
      break;

    case HEALTHY:
      if ((now - last_check) > 10000) {
        if (check_heartbeat()) {
          consecutive_failures = 0;
        } else {
          consecutive_failures++;
          if (consecutive_failures >= config.fail_threshold) {
            set_state(UNHEALTHY);
            send_telegram("Anubis HEARTBEAT FAILED");
          } else {
            set_state(SUSPECT);
          }
        }
        last_check = now;
      }
      break;

    case SUSPECT:
      if ((now - last_check) > 5000) {
        if (check_heartbeat()) {
          consecutive_failures = 0;
          set_state(HEALTHY);
        }
        last_check = now;
      }
      if (elapsed > 15000) {
        set_state(UNHEALTHY);
        send_telegram("Anubis UNHEALTHY - recovery starting");
      }
      break;

    case UNHEALTHY:
      if (!config.auto_enabled) break;
      if (recovery_attempts >= config.retry_limit) {
        set_state(LOCKOUT);
        send_telegram("RECOVERY LIMIT REACHED - manual intervention needed");
        break;
      }
      recovery_attempts++;
      log_event("Recovery attempt started");
      set_state(FORCE_OFF);
      break;

    case FORCE_OFF:
      log_event("Forcing power off");
      relay_pulse(config.long_press_ms);
      set_state(POWER_ON);
      break;

    case POWER_ON:
      if (elapsed > 5000) {
        log_event("Power-on pulse");
        relay_pulse(config.pulse_ms);
        set_state(VERIFY);
      }
      break;

    case VERIFY:
      if (elapsed > 30000) {
        if (check_heartbeat()) {
          log_event("Recovery SUCCESS!");
          send_telegram("Anubis recovered!");
          set_state(COOLDOWN);
        } else {
          set_state(UNHEALTHY);
        }
      }
      break;

    case COOLDOWN:
      if (elapsed > (config.cooldown_sec * 1000)) {
        consecutive_failures = 0;
        recovery_attempts = 0;
        set_state(HEALTHY);
      }
      break;

    case LOCKOUT:
      log_event("Locked - manual reset needed");
      break;
  }
}

void setup() {
  Serial.begin(115200);
  delay(1000);
  Serial.println("\n\nAnubis Watchdog ESP32-C3\n");

  pinMode(RELAY_PIN, OUTPUT);
  relay_off();

  WiFi.mode(WIFI_STA);
  WiFi.begin(SSID, PASS);

  server.on("/", handle_root);
  server.on("/save", HTTP_POST, handle_save);
  server.begin();

  set_state(BOOT);
}

void loop() {
  if (WiFi.status() == WL_CONNECTED) {
    static bool ota_ready = false;
    if (!ota_ready) {
      ArduinoOTA.setHostname("anubis-watchdog");
      ArduinoOTA.setPassword(OTA_PASSWORD);
      ArduinoOTA.onStart([]() { log_event("OTA update started"); relay_off(); });
      ArduinoOTA.onEnd([]() { log_event("OTA update finished"); });
      ArduinoOTA.onError([](ota_error_t e) { log_event("OTA error"); });
      ArduinoOTA.begin();
      ota_ready = true;
    }
    ArduinoOTA.handle();
    server.handleClient();
    update_state();
  } else {
    static unsigned long last_retry = 0;
    if (millis() - last_retry > 15000) {
      last_retry = millis();
      WiFi.disconnect();
      WiFi.begin(SSID, PASS);
    }
  }

  delay(10);
}
