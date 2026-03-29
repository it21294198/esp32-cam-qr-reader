#include "esp_camera.h"
#include "quirc.h"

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

#define CAM_WIDTH  320
#define CAM_HEIGHT 240

struct quirc *qr = NULL;
static struct quirc_code qr_code;
static struct quirc_data qr_data;

// ---- QR scan task — runs with large stack ----
void qrTask(void *pvParameters) {
  for (;;) {
    yield();

    camera_fb_t *fb = esp_camera_fb_get();
    if (!fb) {
      delay(100);
      continue;
    }

    int w, h;
    uint8_t *buf = quirc_begin(qr, &w, &h);

    if (fb->width != (size_t)w || fb->height != (size_t)h) {
      Serial.printf("Size mismatch: %dx%d vs %dx%d\n",
                    fb->width, fb->height, w, h);
      Serial.flush();
      esp_camera_fb_return(fb);
      delay(100);
      continue;
    }

    memcpy(buf, fb->buf, fb->len);
    quirc_end(qr);
    esp_camera_fb_return(fb); // free ASAP
    yield();

    int count = quirc_count(qr);
    if (count == 0) {
      delay(200);
      continue;
    }

    Serial.printf("Found %d QR code(s)\n", count);
    Serial.flush();

    for (int i = 0; i < count; i++) {
      memset(&qr_code, 0, sizeof(qr_code));
      memset(&qr_data, 0, sizeof(qr_data));

      quirc_extract(qr, i, &qr_code);
      yield();

      quirc_decode_error_t decode_err = quirc_decode(&qr_code, &qr_data);
      yield();

      if (decode_err == QUIRC_SUCCESS) {
        int len = (int)qr_data.payload_len;

        if (len < 1 || len > 200) {
          Serial.printf("  Bad length %d — skipping\n", len);
          Serial.flush();
          continue;
        }

        qr_data.payload[len] = '\0';

        Serial.print("  QR: ");
        for (int j = 0; j < len; j++) {
          char c = (char)qr_data.payload[j];
          Serial.print((c >= 0x20 && c <= 0x7E) ? c : '?');
        }
        Serial.println();
        Serial.flush();

      } else {
        Serial.print("  Error: ");
        Serial.println(quirc_strerror(decode_err));
        Serial.flush();
      }

      delay(10);
      yield();
    }

    delay(200);
  }
}

void setup() {
  Serial.begin(115200);
  delay(2000);
  Serial.println("=== Setup started ===");
  Serial.flush();

  camera_config_t config;
  config.pin_pwdn     = PWDN_GPIO_NUM;
  config.pin_reset    = RESET_GPIO_NUM;
  config.pin_xclk     = XCLK_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_d7       = Y9_GPIO_NUM;
  config.pin_d6       = Y8_GPIO_NUM;
  config.pin_d5       = Y7_GPIO_NUM;
  config.pin_d4       = Y6_GPIO_NUM;
  config.pin_d3       = Y5_GPIO_NUM;
  config.pin_d2       = Y4_GPIO_NUM;
  config.pin_d1       = Y3_GPIO_NUM;
  config.pin_d0       = Y2_GPIO_NUM;
  config.pin_vsync    = VSYNC_GPIO_NUM;
  config.pin_href     = HREF_GPIO_NUM;
  config.pin_pclk     = PCLK_GPIO_NUM;
  config.xclk_freq_hz = 20000000;
  config.ledc_timer   = LEDC_TIMER_0;
  config.ledc_channel = LEDC_CHANNEL_0;
  config.pixel_format = PIXFORMAT_GRAYSCALE;
  config.frame_size   = FRAMESIZE_QVGA;
  config.jpeg_quality = 12;
  config.fb_count     = 1;

  if (psramFound()) {
    Serial.println("PSRAM found");
    config.fb_location = CAMERA_FB_IN_PSRAM;
  } else {
    Serial.println("No PSRAM");
    config.fb_location = CAMERA_FB_IN_DRAM;
  }
  Serial.flush();

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("Camera init FAILED: 0x%x\n", err);
    Serial.flush();
    while (1) delay(1000);
  }
  Serial.println("Camera init OK");
  Serial.flush();

  qr = quirc_new();
  if (!qr) {
    Serial.println("quirc_new() FAILED");
    Serial.flush();
    while (1) delay(1000);
  }

  if (quirc_resize(qr, CAM_WIDTH, CAM_HEIGHT) < 0) {
    Serial.println("quirc_resize() FAILED");
    Serial.flush();
    while (1) delay(1000);
  }

  Serial.println("quirc init OK");
  Serial.flush();

  // ---- Launch QR task with 16KB stack ----
  xTaskCreatePinnedToCore(
    qrTask,       // task function
    "qrTask",     // name
    16384,        // stack size in bytes — 16KB
    NULL,         // parameters
    1,            // priority
    NULL,         // handle
    1             // core (1 = app core, 0 = protocol core)
  );

  Serial.println("=== Ready to scan ===");
  Serial.flush();
}

void loop() {
  // Empty — everything runs in qrTask
  delay(1000);
}