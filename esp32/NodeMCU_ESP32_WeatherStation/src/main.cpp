#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_Sensor.h>
#include <Adafruit_BME280.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <WebServer.h>
#include <ArduinoJson.h>

class StatusLED {
private:
  const int LED_PIN = 2; // Built-in LED
  
  enum class Pattern {
    NORMAL,           // 1x 600ms on, 3s off
    WIFI_CONNECTING,  // 2x 300ms on, 1s off
    MQTT_ERROR,       // 2x 150ms on, 1s off
    BME_ERROR,        // 3x 150ms on, 1s off
    WIFI_ERROR        // 4x 150ms on, 1s off
  };
  
  Pattern currentPattern = Pattern::NORMAL;
  unsigned long lastChange = 0;
  int blinkCount = 0;
  bool ledState = false;
  
  struct BlinkPattern {
    int pulses;
    int onTime;
    int offTimeBetweenPulses;
    int offTimeAfterSequence;
  };
  
  BlinkPattern getPattern(Pattern p) {
    switch(p) {
      case Pattern::NORMAL:
        return {1, 600, 0, 3000};
      case Pattern::WIFI_CONNECTING:
        return {2, 300, 200, 1000};
      case Pattern::MQTT_ERROR:
        return {2, 150, 200, 1000};
      case Pattern::BME_ERROR:
        return {3, 150, 200, 1000};
      case Pattern::WIFI_ERROR:
        return {4, 150, 200, 1000};
    }
    return {1, 100, 0, 1000};
  }
  
public:
  void begin() {
    pinMode(LED_PIN, OUTPUT);
    digitalWrite(LED_PIN, LOW);
  }
  
  void setNormal() { currentPattern = Pattern::NORMAL; reset(); }
  void setWiFiConnecting() { currentPattern = Pattern::WIFI_CONNECTING; reset(); }
  void setMQTTError() { currentPattern = Pattern::MQTT_ERROR; reset(); }
  void setBMEError() { currentPattern = Pattern::BME_ERROR; reset(); }
  void setWiFiError() { currentPattern = Pattern::WIFI_ERROR; reset(); }
  
  void reset() {
    blinkCount = 0;
    ledState = false;
    digitalWrite(LED_PIN, LOW);
    lastChange = millis();
  }
  
  void update() {
    unsigned long now = millis();
    BlinkPattern pattern = getPattern(currentPattern);
    
    if (ledState) {
      // LED is ON - check if it's time to turn OFF
      if (now - lastChange >= pattern.onTime) {
        digitalWrite(LED_PIN, LOW);
        ledState = false;
        lastChange = now;
        blinkCount++;
      }
    } else {
      // LED is OFF - check what to do next
      if (blinkCount < pattern.pulses) {
        // More pulses in this sequence
        if (now - lastChange >= pattern.offTimeBetweenPulses) {
          digitalWrite(LED_PIN, HIGH);
          ledState = true;
          lastChange = now;
        }
      } else {
        // Sequence complete, wait before repeating
        if (now - lastChange >= pattern.offTimeAfterSequence) {
          blinkCount = 0;
          digitalWrite(LED_PIN, HIGH);
          ledState = true;
          lastChange = now;
        }
      }
    }
  }
};

StatusLED statusLED;

Adafruit_BME280 bme;

// Wifi settings
char ssid[] = "*****";
char pass[] = "*****";

// MQTT Broker settings
// const char* mqtt_server = "192.168.1.X";
// const int mqtt_port = 1883;
// const char* mqtt_topic = "sensors/esp32/environment";
const char* client_id = "esp32_sensor_01";

WiFiClient espClient;
PubSubClient mqttClient(espClient);
WebServer httpServer(80);

unsigned long lastMsg = 0;
const long interval = 5000; // Send data every 5 seconds - 60000 for 1 minute

// Store latest sensor readings
struct SensorData {
  float temperature;
  float pressure;
  float humidity;
  unsigned long timestamp;
  bool valid;
} latestData = {0, 0, 0, 0, false};

float batteryLevel = 0.0f;

void setup_wifi() {
  statusLED.setWiFiConnecting();
  delay(100);
  Serial.println();
  Serial.print("Connecting to ");
  Serial.println(ssid);

  WiFi.begin(ssid, pass);

  while (WiFi.status() != WL_CONNECTED) {
    delay(10);
    Serial.print(".");
    statusLED.update();
  }

  statusLED.setNormal();

  Serial.println();
  Serial.println("WiFi connected");
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());
  Serial.print("Access sensor at: http://");
  Serial.print(WiFi.localIP());
  Serial.println("/");
}

/*void reconnect_mqtt()
{
  // Only try to reconnect every 5 seconds to avoid blocking
  static unsigned long lastReconnectAttempt = 0;
  unsigned long now = millis();

  if (now - lastReconnectAttempt > 5000)
  {
    lastReconnectAttempt = now;

    if (!mqttClient.connected())
    {
      Serial.print("Attempting MQTT connection...");

      if (mqttClient.connect(client_id))
      {
        Serial.println("connected");
      }
      else
      {
        Serial.print("failed, rc=");
        Serial.print(mqttClient.state());
        Serial.println(" (HTTP server still available)");
      }
    }
  }
}*/

// HTTP endpoint handlers
void handleRoot() {
  String html = "<!DOCTYPE html><html><head>";
  html += "<meta charset='UTF-8'>";
  html += "<meta name='viewport' content='width=device-width, initial-scale=1.0'>";
  html += "<title>ESP32 Sensor</title>";
  html += "<style>";
  html += "body { font-family: Arial, sans-serif; max-width: 600px; margin: 50px auto; padding: 20px; background: #f0f0f0; }";
  html += ".card { background: white; padding: 20px; border-radius: 10px; box-shadow: 0 2px 10px rgba(0,0,0,0.1); }";
  html += "h1 { color: #333; margin-top: 0; }";
  html += ".reading { font-size: 24px; margin: 20px 0; padding: 15px; background: #e3f2fd; border-radius: 5px; }";
  html += ".label { font-size: 14px; color: #666; }";
  html += ".value { font-weight: bold; color: #1976d2; }";
  html += ".status { padding: 10px; margin: 10px 0; border-radius: 5px; }";
  html += ".connected { background: #c8e6c9; color: #2e7d32; }";
  html += ".disconnected { background: #ffcdd2; color: #c62828; }";
  html += "button { background: #1976d2; color: white; border: none; padding: 10px 20px; border-radius: 5px; cursor: pointer; font-size: 16px; }";
  html += "button:hover { background: #1565c0; }";
  html += "</style>";
  html += "<script>";
  html += "function refreshData() { location.reload(); }";
  html += "setInterval(refreshData, 5000);"; // Auto-refresh every 5 seconds
  html += "</script>";
  html += "</head><body>";
  html += "<div class='card'>";
  html += "<h1>🌡️ ESP32 Sensor Monitor</h1>";

  if (latestData.valid) {
    html += "<div class='reading'>";
    html += "<div class='label'>Temperature</div>";
    html += "<div class='value'>" + String(latestData.temperature, 2) + " °C</div>";
    html += "</div>";

    html += "<div class='reading'>";
    html += "<div class='label'>Humidity</div>";
    html += "<div class='value'>" + String(latestData.humidity, 2) + " %</div>";
    html += "</div>";

    html += "<div class='reading'>";
    html += "<div class='label'>Pressure</div>";
    html += "<div class='value'>" + String(latestData.pressure, 2) + " hPa</div>";
    html += "</div>";

    html += "<div class='reading'>";
    html += "<div class='label'>Last Update</div>";
    html += "<div class='value'>" + String((millis() - latestData.timestamp) / 1000) + " seconds ago</div>";
    html += "</div>";

    html += "<div class='reading'>";
    html += "<div class='label'>Battery Level</div>";
    html += "<div class='value'>" + String(batteryLevel, 2) + " %</div>";
    html += "</div>";
  }
  else {
    html += "<p>No sensor data available yet...</p>";
  }

  // MQTT status
  // if (mqttClient.connected()) {
  //   html += "<div class='status connected'>✓ Connected to MQTT Server</div>";
  // }
  // else {
  //   html += "<div class='status disconnected'>✗ MQTT Server Unavailable (Fallback Mode)</div>";
  // }

  html += "<button onclick='refreshData()'>Refresh Now</button>";
  html += "<p style='color: #666; font-size: 12px; margin-top: 20px;'>Auto-refreshing every 5 seconds</p>";
  html += "</div></body></html>";

  httpServer.send(200, "text/html", html);
}

void handleJson() {
  // Enable CORS for web app access
  httpServer.sendHeader("Access-Control-Allow-Origin", "*");
  httpServer.sendHeader("Access-Control-Allow-Methods", "GET, OPTIONS");
  httpServer.sendHeader("Access-Control-Allow-Headers", "Content-Type");

  if (!latestData.valid) {
    httpServer.send(503, "application/json", "{\"error\":\"No data available\"}");
    return;
  }

  JsonDocument doc;
  doc["device_id"] = client_id;
  doc["temperature"] = round(latestData.temperature * 100) / 100.0;
  doc["humidity"] = round(latestData.humidity * 100) / 100.0;
  doc["pressure"] = round(latestData.pressure * 100) / 100.0;
  doc["timestamp"] = latestData.timestamp;
  //doc["mqtt_connected"] = mqttClient.connected();
  doc["uptime"] = millis() / 1000;

  String jsonResponse;
  serializeJson(doc, jsonResponse);

  httpServer.send(200, "application/json", jsonResponse);
}

void handleNotFound() {
  httpServer.send(404, "text/plain", "Not Found");
}

void handleOptions() {
  // Handle CORS preflight
  httpServer.sendHeader("Access-Control-Allow-Origin", "*");
  httpServer.sendHeader("Access-Control-Allow-Methods", "GET, OPTIONS");
  httpServer.sendHeader("Access-Control-Allow-Headers", "Content-Type");
  httpServer.send(204);
}

void setup() {
  Serial.begin(115200);
  
  statusLED.begin();
  statusLED.setBMEError();
  statusLED.update();

  // Initialize sensor
  // Try address 0x76 first, then 0x77
  if (!bme.begin(0x76)) {
    statusLED.setBMEError();
    statusLED.update();
    Serial.println("Could not find BME280 sensor at 0x76, trying 0x77...");
    if (!bme.begin(0x77)) {
      statusLED.setBMEError();
      statusLED.update();
      Serial.println("Could not find BME280 sensor at 0x77 either!");
      Serial.println("Check wiring and I2C address.");
      while (1) {
        delay(10);
        statusLED.update();
      }
    }
  }
  

  Serial.println("BME280 sensor found!");

  Serial.println("-- Weather Station Scenario --");
  Serial.println("forced mode, 1x temperature / 1x humidity / 1x pressure oversampling,");
  Serial.println("filter off");
  bme.setSampling(Adafruit_BME280::MODE_FORCED,
                  Adafruit_BME280::SAMPLING_X1, // temperature
                  Adafruit_BME280::SAMPLING_X1, // pressure
                  Adafruit_BME280::SAMPLING_X1, // humidity
                  Adafruit_BME280::FILTER_OFF);
                
  setup_wifi();

  // Setup MQTT
  //mqttClient.setServer(mqtt_server, mqtt_port);
  
  // Setup HTTP server routes
  httpServer.on("/", handleRoot);
  httpServer.on("/api/current", handleJson);
  httpServer.on("/api/current", HTTP_OPTIONS, handleOptions);
  httpServer.onNotFound(handleNotFound);
  
  // Start HTTP server
  httpServer.begin();
  Serial.println("HTTP server started");
  
  Serial.println("Setup complete!");
}

void loop() {
  // Handle HTTP requests (non-blocking)
  httpServer.handleClient();
  
  // Try to maintain MQTT connection (non-blocking)
  // if (mqttClient.connected()) {
  //   mqttClient.loop();
  // } else {
  //   reconnect_mqtt();
  // }

  unsigned long now = millis();
  if (now - lastMsg > interval) {
    lastMsg = now;
    
    bme.takeForcedMeasurement();
    
    // Read sensor data
    float temperature = bme.readTemperature();
    float humidity = bme.readHumidity();
    float pressure = bme.readPressure() / 100.0F; // Convert to hPa
    
    // Update latest data (always available via HTTP)
    latestData.temperature = temperature;
    latestData.humidity = humidity;
    latestData.pressure = pressure;
    latestData.timestamp = now;
    latestData.valid = true;
    
    // Create JSON document
    JsonDocument doc;
    doc["device_id"] = client_id;
    doc["temperature"] = round(temperature * 100) / 100.0;
    doc["humidity"] = round(humidity * 100) / 100.0;
    doc["pressure"] = round(pressure * 100) / 100.0;
    doc["timestamp"] = now;
    
    char jsonBuffer[250];
    serializeJson(doc, jsonBuffer);
    
    // Publish to MQTT if connected
    // if (mqttClient.connected()) {
    //   mqtt_ok = true;
    //   Serial.print("Publishing to MQTT: ");
    //   Serial.println(jsonBuffer);
    //   mqttClient.publish(mqtt_topic, jsonBuffer);
    // } else {
    //   mqtt_ok = false;
    //   Serial.println("MQTT unavailable - data available via HTTP");
    // }
    
    // Print to Serial
    Serial.print("Temperature: ");
    Serial.print(temperature);
    Serial.print(" °C, Humidity: ");
    Serial.print(humidity);
    Serial.print(" %, Pressure: ");
    Serial.print(pressure);
    Serial.println(" hPa");       
    
    batteryLevel = map(analogRead(33), 0.0f, 4095.0f, 0, 100);
    Serial.print("Battery Level: ");
    Serial.print(batteryLevel);
    Serial.print(" %");

    
    Serial.println("");
  }
  statusLED.update();
}