#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>

// ======================================
// WIFI CONFIGURATION
// ======================================
#include "secrets.h"

const char* ssid = WIFI_SSID;
const char* password = WIFI_PASSWORD;

ESP8266WebServer server(80);

// ======================================
// PIN CONFIGURATION
// ======================================

// BC550 transistor controlling motherboard PWR_SW
const int powerButtonPin = 4; // D2 / GPIO4

// Motherboard PLED status input
const int statusPin = 5; // D1 / GPIO5

// ======================================
// POWER BUTTON SETTINGS
// ======================================

const unsigned long pulseShortDuration = 500; // Short tap
const unsigned long pulseLongDuration = 5000; // Long press to force shutdown
const unsigned long cooldown = 2000;

bool pulseShortActive = false;
bool pulseLongActive = false;
bool hasPressed = false;

unsigned long pulseStart = 0;
unsigned long lastPress = 0;

// ======================================
// SERVER STATUS SETTINGS
// ======================================

bool serverOnline = false;
bool statusKnown = false;

unsigned long lastStatusRead = 0;

const unsigned long statusInterval = 50;
const int requiredSamples = 5;

bool candidateState = false;
int stableCount = 0;

// ======================================
// WEBPAGE
// ======================================

const char webpage[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>

<head>

  <meta name="viewport" content="width=device-width, initial-scale=1">

  <title>Server Power Control</title>

  <style>
    body {
      background: #20242c;
      color: white;
      font-family: Arial, sans-serif;
      text-align: center;
      margin-top: 60px;
    }

    h1 {
      font-size: 30px;
    }

    #status {
      font-size: 32px;
      font-weight: bold;
      margin: 35px;
    }

    button {
      background: #2878d0;
      color: white;
      border: none;
      padding: 22px 55px;
      font-size: 24px;
      border-radius: 12px;
      cursor: pointer;
    }

    button:disabled {
      opacity: 0.5;
    }

    .info {
      color: #aaa;
      margin-top: 30px;
    }
  </style>
</head>

<body>

  <h1>Server Control</h1>

  <div id="status">CHECKING...</div>

  <button id="powerButtonShort" onclick="pressPowerShort()">
    POWER
  </button>

  <button id="powerButtonLong" onclick="pressPowerLong()">
    FORCE POWER
  </button>

  <div class="info" id="message">
    Reading motherboard status...
  </div>

  <script>
    function updateStatus() {
      fetch("/status")
        .then(response => response.json())
        .then(data => {
          let status = document.getElementById("status");

          if (!data.known) {
            status.innerHTML = "CHECKING...";
            status.style.color = "#f0ad4e";
          } else if (data.online) {
            status.innerHTML = "SERVER ON";
            status.style.color = "#28a745";
          } else {
            status.innerHTML = "SERVER OFF";
            status.style.color = "#dc3545";
          }
        })
        .catch(() => {
          document.getElementById("status").innerHTML =
            "ESP8266 OFFLINE";
        });
    }

    function pressPowerShort() {
      let button = document.getElementById("powerButtonShort");
      let message = document.getElementById("message");
      button.disabled = true;
      message.innerHTML = "Sending power button signal...";

      fetch("/short-press", {method: "POST"})
        .then(response => {
          if (!response.ok) throw new Error("Busy");
          return response.text();
        })
        .then(data => {
          message.innerHTML = data;
        })
        .catch(() => {
          message.innerHTML = "Please wait or check connection";
        })
        .finally(() => {
          setTimeout(() => {
            button.disabled = false;
          }, 2000);
        });
    }

    function pressPowerLong() {
      let button = document.getElementById("powerButtonLong");
      let message = document.getElementById("message");
      button.disabled = true;
      message.innerHTML = "Sending power button signal...";

      fetch("/long-press", {method: "POST"})
        .then(response => {
          if (!response.ok) throw new Error("Busy");
          return response.text();
        })
        .then(data => {
          message.innerHTML = data;
        })
        .catch(() => {
          message.innerHTML = "Please wait or check connection";
        })
        .finally(() => {
          setTimeout(() => {
            button.disabled = false;
          }, 6500);
        });
    }

    updateStatus();
    setInterval(updateStatus, 1000);
  </script>

</body>

</html>
)rawliteral";

// ======================================
// WEBPAGE HANDLER
// ======================================

void handleRoot()
{
  server.send_P(200, "text/html", webpage);
}

// ======================================
// STATUS HANDLER
// ======================================

void handleStatus()
{
  String json = "{\"known\":";
  json += statusKnown ? "true" : "false";
  json += ",\"online\":";
  json += serverOnline ? "true" : "false";
  json += "}";
  server.send(200, "application/json", json);
}

// ======================================
// POWER BUTTON HANDLER
// ======================================

void handlePrePress()
{
  unsigned long now = millis();

  if (pulseShortActive || pulseLongActive || (hasPressed && now - lastPress < cooldown))
  {
    server.send(429, "text/plain", "Please wait...");
    return;
  }

  pulseStart = now;
  lastPress = now;
}

void handleShortPress()
{
  handlePrePress();
  pulseShortActive = true;
  handlePress();
}

void handleLongPress()
{
  handlePrePress();
  pulseLongActive = true;
  handlePress();
}

void handlePress()
{
  digitalWrite(powerButtonPin, HIGH);
  hasPressed = true;
  server.send(200, "text/plain", "Power button pressed!");
}

// ======================================
// PLED STATUS READING
// ======================================

void readMotherboardStatus()
{
  if (millis() - lastStatusRead < statusInterval)
  {
    return;
  }

  lastStatusRead = millis();

  // Assumes HIGH = PLED active
  // Change to LOW if your interface is inverted
  bool reading = (digitalRead(statusPin) == HIGH);

  if (reading == candidateState)
  {
    stableCount++;
  }
  else
  {
    candidateState = reading;
    stableCount = 1;
  }

  if (stableCount >= requiredSamples)
  {
    serverOnline = candidateState;
    statusKnown = true;
  }
}

// ======================================
// SETUP
// ======================================

void setup()
{
  Serial.begin(115200);

  // Power button output
  pinMode(powerButtonPin, OUTPUT);
  digitalWrite(powerButtonPin, LOW);

  // PLED status input
  pinMode(statusPin, INPUT);

  // Connect WiFi
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  Serial.print("Connecting to WiFi");

  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    Serial.print(".");
  }

  Serial.println();
  Serial.println("WiFi connected!");

  Serial.print("ESP8266 IP: ");
  Serial.println(WiFi.localIP());

  // Web server routes
  server.on("/", HTTP_GET, handleRoot);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/short-press", HTTP_POST, handleShortPress);
  server.on("/long-press", HTTP_POST, handleLongPress);

  server.begin();

  Serial.println("Web server started!");
}

// ======================================
// MAIN LOOP
// ======================================

void loop()
{
  server.handleClient();

  // Release power button after 500 ms
  if (pulseShortActive && millis() - pulseStart >= pulseShortDuration)
  {

    digitalWrite(powerButtonPin, LOW);
    pulseShortActive = false;
  }
  else if (pulseLongActive && millis() - pulseStart >= pulseLongDuration)
  {

    digitalWrite(powerButtonPin, LOW);
    pulseLongActive = false;
  }

  // Read actual motherboard PLED status
  readMotherboardStatus();
}
