# 📷 ESP32-CAM QR Code Reader

A fully offline QR code scanner running on the **AI Thinker ESP32-CAM** using the `quirc` library — no WiFi, no server, no external dependencies. Decoded QR data prints directly to the Serial Monitor.

---

## 🧰 Hardware

- AI Thinker ESP32-CAM (OV2640 camera, 4MB PSRAM)
- FTDI USB-to-Serial adapter (for flashing & serial monitor)
- 5V power supply

---

## 📦 Libraries

- [`esp32-camera`](https://github.com/espressif/esp32-camera) — included in the ESP32 Arduino core
- [`quirc`](https://github.com/dlbeer/quirc) — lightweight QR decoder (via [alvarowolfx/esp32-qr-code-scanner](https://github.com/alvarowolfx/esp32-qr-code-scanner))

---

## ⚙️ Configuration

| Parameter | Value |
|---|---|
| Frame size | QVGA (320×240) |
| Pixel format | Grayscale |
| Frame buffer | PSRAM (auto-detected) |
| QR task stack | 16KB |
| Serial baud | 115200 |

---

## 🚀 How It Works

1. ESP32-CAM captures a grayscale QVGA frame
2. Frame is fed into the `quirc` QR decoder
3. Decoded payload is printed to Serial Monitor
4. Runs in a dedicated FreeRTOS task with a 16KB stack

---

## 🔌 Pinout (AI Thinker ESP32-CAM)

```
PWDN  → GPIO 32      VSYNC → GPIO 25
RESET → -1           HREF  → GPIO 23
XCLK  → GPIO 0       PCLK  → GPIO 22
SIOD  → GPIO 26      Y9    → GPIO 35
SIOC  → GPIO 27      Y8    → GPIO 34
                     Y7    → GPIO 39
                     Y6    → GPIO 36
                     Y5    → GPIO 21
                     Y4    → GPIO 19
                     Y3    → GPIO 18
                     Y2    → GPIO 5
```

---

## 🐛 The Journey — Bugs & Fixes

This project went through several iterations before working correctly. Here's every problem encountered and how it was solved.

---

### Bug 1 — Wrong camera API function names

**Error:**
```
'esp_camera_get' was not declared in this scope; did you mean 'esp_camera_init'?
'esp_camera_return' was not declared in this scope; did you mean 'esp_camera_fb_return'?
```

**Cause:** Wrong function names used in the initial code.

**Fix:**
```cpp
// ❌ Wrong
camera_fb_t *fb = esp_camera_get();
esp_camera_return(fb);

// ✅ Correct
camera_fb_t *fb = esp_camera_fb_get();
esp_camera_fb_return(fb);
```

---

### Bug 2 — Boot loop (`SW_CPU_RESET`)

**Error:**
```
rst:0xc (SW_CPU_RESET),boot:0x13 (SPI_FAST_FLASH_BOOT)
```
Device was resetting before any serial output appeared.

**Cause:** Missing or incomplete camera pin configuration causing the camera driver to crash silently during init.

**Fix:** Filled in all 17 camera pin assignments explicitly and added error checking:
```cpp
esp_err_t err = esp_camera_init(&config);
if (err != ESP_OK) {
  Serial.printf("Camera init FAILED: 0x%x\n", err);
  while (1) delay(1000); // halt instead of crash-loop
}
```

---

### Bug 3 — Watchdog reset after finding QR (`TG1WDT_SYS_RESET`)

**Error:**
```
Found 1 QR code(s):
ets Jun  8 2016 00:22:57   ← reset here
```

**Cause:** `Serial.printf("%s", data.payload)` was walking into garbage memory because the payload buffer wasn't null-terminated. This caused the CPU to stall, triggering the watchdog timer.

**Fix:** Safe null-termination + byte-by-byte print + `Serial.flush()` checkpoints:
```cpp
data.payload[data.payload_len] = '\0';
for (int j = 0; j < data.payload_len; j++) {
  Serial.print((char)data.payload[j]);
}
Serial.flush();
```

---

### Bug 4 — `esp_task_wdt_init()` API change

**Error:**
```
invalid conversion from 'int' to 'const esp_task_wdt_config_t*'
too many arguments to function 'esp_err_t esp_task_wdt_init(...)'
```

**Cause:** ESP32 Arduino core v3.x changed the watchdog API to use a config struct instead of plain arguments.

**Fix:**
```cpp
// ❌ Old API (core v2.x)
esp_task_wdt_init(8, true);

// ✅ New API (core v3.x)
esp_task_wdt_config_t wdt_config = {
  .timeout_ms    = 8000,
  .idle_core_mask = (1 << 0),
  .trigger_panic  = true
};
esp_task_wdt_init(&wdt_config);
```

---

### Bug 5 — Stack canary watchpoint triggered (`loopTask`)

**Error:**
```
Guru Meditation Error: Core 1 panic'ed (Unhandled debug exception).
Debug exception reason: Stack canary watchpoint triggered (loopTask)
```

**Cause:** `quirc_code` (~2KB) and `quirc_data` (~900B) were allocated on the stack inside `loop()`. Combined with `quirc_decode()`'s deep internal recursion, this blew the default 8KB `loopTask` stack.

**Fix (two parts):**

1. Move structs to global scope so they're never on the stack:
```cpp
// ✅ Global — allocated once, never on stack
static struct quirc_code qr_code;
static struct quirc_data qr_data;
```

2. Run all QR processing in a dedicated FreeRTOS task with a 16KB stack:
```cpp
xTaskCreatePinnedToCore(
  qrTask,   // function
  "qrTask", // name
  16384,    // 16KB stack
  NULL,
  1,
  NULL,
  1         // pin to core 1
);
```

---

## ✅ Final Working Code Structure

```
setup()
  ├── esp_camera_init()
  ├── quirc_new() + quirc_resize()
  └── xTaskCreatePinnedToCore(qrTask, 16KB stack)

qrTask() [16KB FreeRTOS task on core 1]
  ├── esp_camera_fb_get()
  ├── quirc_begin() → memcpy → quirc_end()
  ├── esp_camera_fb_return()   ← freed ASAP
  ├── quirc_count()
  ├── quirc_extract()
  ├── quirc_decode()
  └── Serial.print() char by char

loop()
  └── delay(1000)              ← intentionally empty
```

---

## 💡 Key Lessons Learned

- **Always check return values** from `esp_camera_init()`, `quirc_new()`, and `quirc_resize()` — silent failures cause mysterious boot loops
- **`quirc_code` and `quirc_data` are large structs** — never put them on the stack inside `loop()`
- **`quirc_decode()` uses deep recursion** — the default 8KB loopTask stack is not enough; use a dedicated FreeRTOS task with at least 16KB
- **Null-terminate before printing** — `data.payload` is not guaranteed to be null-terminated
- **ESP32 Arduino core v3.x changed several APIs** — watchdog init, camera fb location, and others differ from v2.x examples online
- **PSRAM is your friend** — always call `psramFound()` and use `CAMERA_FB_IN_PSRAM` when available

### Test with this "test"

![test](/qrcode.png)