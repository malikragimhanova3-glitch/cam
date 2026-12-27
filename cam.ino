#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ArduinoJson.h>
#include "esp_camera.h"
#include "mbedtls/base64.h"

// ================= ВПИШИ СВОИ ДАННЫЕ СЮДА =================
const char* ssid = "TP-Link_20E4";
const char* password = "46493316";
const char* apiKey = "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";

// Бесплатная модель распознавания фото на Hugging Face:
const char* modelName = "Qwen/Qwen2.5-VL-7B-Instruct";
// ==========================================================

// Пины OLED дисплея (I2C)
#define OLED_SDA 47
#define OLED_SCL 21
#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);

// Пины кнопок (второй контакт кнопок на GND / R1)
#define BTN_SNAP 1   // Кнопка 1: Снимок и отправка
#define BTN_DOWN 2   // Кнопка 2: Листать вниз
#define BTN_UP   38  // Кнопка 3: Листать вверх

// Распиновка камеры для ESP32-S3-WROOM-1 CAM (OV3660)
#define PWDN_GPIO_NUM  -1
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM  15
#define SIOD_GPIO_NUM  4
#define SIOC_GPIO_NUM  5
#define Y9_GPIO_NUM    16
#define Y8_GPIO_NUM    17
#define Y7_GPIO_NUM    18
#define Y6_GPIO_NUM    12
#define Y5_GPIO_NUM    10
#define Y4_GPIO_NUM    8
#define Y3_GPIO_NUM    9
#define Y2_GPIO_NUM    11
#define VSYNC_GPIO_NUM 6
#define HREF_GPIO_NUM  7
#define PCLK_GPIO_NUM  13

String responseText = "Готов к работе.\nНажми кнопку 1\nдля фото.";
int scrollOffset = 0;

String utf8rus(String source) {
  int i, k;
  String target;
  unsigned char n;
  char m[2] = { '0', '\0' };
  k = source.length(); i = 0;
  while (i < k) {
    n = source[i]; i++;
    if (n >= 0xC0) {
      switch (n) {
        case 0xD0: {
          n = source[i]; i++;
          if (n == 0x81) { n = 0xF0; break; }
          if (n >= 0x90 && n <= 0xBF) n = n - 0x10;
          break;
        }
        case 0xD1: {
          n = source[i]; i++;
          if (n == 0x91) { n = 0xF1; break; }
          if (n >= 0x80 && n <= 0x8F) n = n + 0x60;
          break;
        }
      }
    }
    m[0] = n; target = target + String(m);
  }
  return target;
}

void drawText(String text, int offset) {
  display.clearDisplay();
  display.setTextSize(1);
  display.setTextColor(SSD1306_WHITE);
  display.setCursor(0, -offset * 8);
  display.print(utf8rus(text));
  display.display();
}

bool initCamera() {
  camera_config_t config;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sccb_sda = SIOD_GPIO_NUM;
  config.pin_sccb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.pixel_format = PIXFORMAT_JPEG;
  config.frame_size = FRAMESIZE_SVGA;
  config.jpeg_quality = 12;
  config.fb_count = 2;
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_LATEST;

  return (esp_camera_init(&config) == ESP_OK);
}

String sendPhotoToAI(camera_fb_t* fb) {
  size_t out_len = 0;
  mbedtls_base64_encode(NULL, 0, &out_len, fb->buf, fb->len);
  unsigned char* base64_buf = (unsigned char*)ps_malloc(out_len + 1);
  if (!base64_buf) return "Ошибка памяти PSRAM";

  mbedtls_base64_encode(base64_buf, out_len, &out_len, fb->buf, fb->len);
  base64_buf[out_len] = '\0';

  String payload = "{\"model\":\"" + String(modelName) + "\",\"max_tokens\":500,\"messages\":[{\"role\":\"user\",\"content\":[{\"type\":\"text\",\"text\":\"Реши задачу или ответь на вопрос с фото. Пиши максимально кратко, без лишних слов и markdown-символов, только суть и ответ на русском языке.\"},{\"type\":\"image_url\",\"image_url\":{\"url\":\"data:image/jpeg;base64,";
  payload += (char*)base64_buf;
  payload += "\"}}]}]}";
  free(base64_buf);

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;

  http.begin(client, 
  "https://router.huggingface.co/v1/chat/completions");
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + String(apiKey));
  http.setTimeout(25000);

  int httpCode = http.POST(payload);
  String result = "";

  if (httpCode > 0) {
    String resp = http.getString();
    JsonDocument doc;
    DeserializationError error = deserializeJson(doc, resp);
    if (!error) {
      const char* text = doc["choices"][0]["message"]["content"];
      if (text) {
        result = String(text);
      } else {
        result = "Ошибка API: " + resp.substring(0, 80);
      }
    } else {
      result = "Ошибка JSON";
    }
  } else {
    result = "Ошибка сети: " + String(httpCode);
  }

  http.end();
  return result;
}

void setup() {
  Serial.begin(115200);

  pinMode(BTN_SNAP, INPUT_PULLUP);
  pinMode(BTN_DOWN, INPUT_PULLUP);
  pinMode(BTN_UP, INPUT_PULLUP);

  Wire.begin(OLED_SDA, OLED_SCL);
  if (!display.begin(SSD1306_SWITCHCAPVCC, 0x3C)) {
    Serial.println("OLED не найден");
    while (true);
  }
  display.cp437(true);
  drawText("Запуск камеры...", 0);

  if (!initCamera()) {
    drawText("Ошибка камеры!\nПроверь шлейф.", 0);
    while (true);
  }

  drawText("Подключение Wi-Fi...", 0);
  WiFi.begin(ssid, password);
  while (WiFi.status() != WL_CONNECTED) {
    delay(300);
  }

  drawText(responseText, 0);
}

void loop() {
  if (digitalRead(BTN_SNAP) == LOW) {
    delay(50);
    drawText("Съемка и отправка\nнейросети...", 0);

    camera_fb_t* fb = esp_camera_fb_get();
    if (fb) esp_camera_fb_return(fb);
    fb = esp_camera_fb_get();

    if (fb) {
      responseText = sendPhotoToAI(fb);
      esp_camera_fb_return(fb);
      scrollOffset = 0;
      drawText(responseText, scrollOffset);
    } else {
      drawText("Сбой захвата кадра", 0);
    }
    while (digitalRead(BTN_SNAP) == LOW) delay(10);
  }

  if (digitalRead(BTN_DOWN) == LOW) {
    delay(120);
    scrollOffset++;
    drawText(responseText, scrollOffset);
  }

  if (digitalRead(BTN_UP) == LOW) {
    delay(120);
    if (scrollOffset > 0) scrollOffset--;
    drawText(responseText, scrollOffset);
  }
}
