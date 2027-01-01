#include <WiFi.h>
#include "esp_camera.h"
#include <WebServer.h>
#include "esp_http_server.h"

// Wi-Fi hotspot credentials live in credentials.h (git-ignored).
// Copy credentials.example.h to credentials.h and set your own values.
#include "credentials.h"
#include "led_state.h"
#define SSID WIFI_SSID
#define PWD  WIFI_PASSWORD
#define LED_GPIO 4

// AI-Thinker Camera Pins
#define PWDN_GPIO_NUM     32
#define RESET_GPIO_NUM    -1
#define XCLK_GPIO_NUM      0
#define SIOD_GPIO_NUM     26
#define SIOC_GPIO_NUM     27
#define Y9_GPIO_NUM       35
#define Y8_GPIO_NUM       34
#define Y7_GPIO_NUM       39
#define Y6_GPIO_NUM       36
#define Y5_GPIO_NUM       21
#define Y4_GPIO_NUM       19
#define Y3_GPIO_NUM       18
#define Y2_GPIO_NUM        5
#define VSYNC_GPIO_NUM    25
#define HREF_GPIO_NUM     23
#define PCLK_GPIO_NUM     22

WebServer server(80);
bool ledState = false;
bool cameraReady = false;

void setupWiFi() {
  WiFi.softAP(SSID, PWD);
  Serial.print("Hotspot IP: ");
  Serial.println(WiFi.softAPIP());
}

void setupCamera() {
  // Zero the whole struct first. The driver reads fb_location, grab_mode, sccb_i2c_port and
  // jpeg_buffer_size too, and this sketch never set them, so they used to hold whatever was
  // on the stack: a garbage fb_location can put an SVGA frame buffer in DRAM instead of PSRAM
  // and a garbage sccb_i2c_port can point the sensor bus at a port that does not exist.
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer   = LEDC_TIMER_0;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;

  config.frame_size = FRAMESIZE_SVGA;      // 800x600 (clearer)
  config.jpeg_quality = 8;                 // Better quality
  config.fb_count = 2;
  config.fb_location = CAMERA_FB_IN_PSRAM; // SVGA JPEG frames do not fit in internal DRAM
  config.grab_mode = CAMERA_GRAB_WHEN_EMPTY;
  config.sccb_i2c_port = 0;                // 0 = the camera's own SCCB bus
  config.jpeg_buffer_size = 0;             // 0 = the driver default

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init failed 0x%x", err);
    cameraReady = false;
    return;
  }
  cameraReady = true;
}

void handleRoot() {
  String html = R"rawliteral(
    <html>
      <head>
        <title>ESP32-CAM Security Cam</title>
        <style>
          body {
            background: #111;
            color: white;
            text-align: center;
            font-family: Arial;
          }
          img {
            width: 95%;
            max-width: 480px;
            border-radius: 10px;
            box-shadow: 0 0 20px #000;
          }
          button {
            padding: 14px 30px;
            font-size: 18px;
            background: #00c853;
            color: white;
            border: none;
            border-radius: 8px;
            margin-top: 20px;
            cursor: pointer;
            transition: 0.2s;
          }
          button:hover {
            background: #009624;
          }
        </style>
      </head>
      <body>
        <h1>ESP32-CAM Live</h1>
        <img id="cam"><br>
        <button onclick="toggleLED()">Toggle Light</button>
        <script>
          // Stream runs on the concurrent httpd server on port 81, so this
          // page (port 80) stays responsive while the video is playing.
          document.getElementById('cam').src = 'http://' + location.hostname + ':81/stream';
          function toggleLED() {
            fetch('/led', { method: 'POST' });
          }
        </script>
      </body>
    </html>
  )rawliteral";
  server.send(200, "text/html", html);
}

// MJPEG stream on esp_http_server (own task per connection), so an open
// stream no longer blocks the WebServer on port 80: the LED button and page
// reloads keep working while watching, and a dropped client is detected on
// the next failed chunk write instead of freezing the whole camera.
static esp_err_t streamHandler(httpd_req_t *req) {
  if (!cameraReady) {
    return httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Camera unavailable");
  }

  esp_err_t res = httpd_resp_set_type(req, "multipart/x-mixed-replace;boundary=frame");
  if (res != ESP_OK) return res;

  static const char *PART_HEADER = "--frame\r\nContent-Type: image/jpeg\r\n\r\n";
  int failures = 0;
  while (true) {
    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      Serial.println("Camera capture failed");
      if (++failures >= 10) break;  // give up instead of spinning forever
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    failures = 0;
    res = httpd_resp_send_chunk(req, PART_HEADER, strlen(PART_HEADER));
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, (const char *)fb->buf, fb->len);
    if (res == ESP_OK) res = httpd_resp_send_chunk(req, "\r\n", 2);
    esp_camera_fb_return(fb);
    if (res != ESP_OK) break;  // client disconnected
  }
  return res;
}

void startStreamServer() {
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.server_port = 81;

  httpd_handle_t streamServer = NULL;
  if (httpd_start(&streamServer, &config) == ESP_OK) {
    httpd_uri_t streamUri = {};
    streamUri.uri = "/stream";
    streamUri.method = HTTP_GET;
    streamUri.handler = streamHandler;
    streamUri.user_ctx = NULL;
    httpd_register_uri_handler(streamServer, &streamUri);
    Serial.println("Stream server started on port 81");
  } else {
    Serial.println("Stream server failed to start");
  }
}

// The rover controller page is served from a different origin (the rover's own AP), so any
// response its JavaScript reads needs an explicit CORS header. Without one the browser rejects
// the fetch and the UI silently falls back, which is how both the flash button and the AI
// detect loop failed even when the request itself reached this sketch.
static void sendCorsHeaders() {
  server.sendHeader("Access-Control-Allow-Origin", "*");
  server.sendHeader("Access-Control-Allow-Methods", "GET, POST, OPTIONS");
  server.sendHeader("Access-Control-Allow-Headers", "Content-Type");
}

// One JPEG for the rover's AI detect loop, which fetches /capture every frame it analyses.
void handleCapture() {
  if (!cameraReady) {
    sendCorsHeaders();
    server.send(503, "text/plain", "camera unavailable");
    return;
  }
  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    sendCorsHeaders();
    server.send(503, "text/plain", "capture failed");
    return;
  }
  sendCorsHeaders();
  server.sendHeader("Cache-Control", "no-store");
  server.send_P(200, "image/jpeg", (const char *)fb->buf, fb->len);
  esp_camera_fb_return(fb);
}

void handleLED() {
  // The rover controller calls GET /led?state=0|1 and parses {"flash":true|false}, so the
  // endpoint answers in JSON and honours an explicit state. A call with no state (this page's
  // own button, or a plain curl) still toggles.
  const bool hasState = server.hasArg("state");
  const long stateParam = hasState ? server.arg("state").toInt() : 0;
  ledState = led::nextLedState(ledState, hasState, stateParam);
  digitalWrite(LED_GPIO, ledState ? HIGH : LOW);
  Serial.println(ledState ? "LED ON" : "LED OFF");
  sendCorsHeaders();
  server.send(200, "application/json", led::jsonBody(ledState));
}

void setup() {
  Serial.begin(115200);
  setupWiFi();
  setupCamera();

  pinMode(LED_GPIO, OUTPUT);
  digitalWrite(LED_GPIO, LOW);

  server.on("/", handleRoot);
  server.on("/led", HTTP_GET, handleLED);
  server.on("/led", HTTP_POST, handleLED);
  server.on("/capture", HTTP_GET, handleCapture);

  server.begin();
  startStreamServer();
}

void loop() {
  server.handleClient();
}
