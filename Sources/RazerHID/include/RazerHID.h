#ifndef RAZER_HID_H
#define RAZER_HID_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RAZER_VENDOR_ID           0x1532

// LED zone IDs (OpenRazer standard)
#define RAZER_LED_SCROLL_WHEEL    0x01
#define RAZER_LED_LOGO            0x04
#define RAZER_LED_BACKLIGHT       0x05
#define RAZER_LED_RIGHT_SIDE      0x10
#define RAZER_LED_LEFT_SIDE       0x11
#define RAZER_LED_ALL_ZONES       0xFF

// Device capability bitmask
#define RAZER_CAP_BATTERY         (1u << 0)
#define RAZER_CAP_CHARGING        (1u << 1)
#define RAZER_CAP_IDLE_TIME       (1u << 2)
#define RAZER_CAP_LOW_BATT        (1u << 3)
#define RAZER_CAP_DPI_STAGES      (1u << 4)
#define RAZER_CAP_POLL_V2         (1u << 5)  // Supports 2000/4000/8000 Hz (0x00/0x40 & 0xC0)
#define RAZER_CAP_LED_SCROLL      (1u << 6)
#define RAZER_CAP_LED_LOGO        (1u << 7)
#define RAZER_CAP_LED_BACKLIGHT   (1u << 8)
#define RAZER_CAP_LED_LEFT        (1u << 9)
#define RAZER_CAP_LED_RIGHT       (1u << 10)
#define RAZER_CAP_LED_WAVE        (1u << 11)

#define RAZER_CAP_ANY_LED (RAZER_CAP_LED_SCROLL | RAZER_CAP_LED_LOGO | RAZER_CAP_LED_BACKLIGHT | RAZER_CAP_LED_LEFT | RAZER_CAP_LED_RIGHT)

typedef enum {
    RAZER_CONN_NONE = 0,
    RAZER_CONN_WIRELESS = 1,
    RAZER_CONN_WIRED = 2
} RazerConnectionType;

typedef enum {
    RAZER_EFFECT_OFF = 0,
    RAZER_EFFECT_STATIC = 1,
    RAZER_EFFECT_SPECTRUM = 2,
    RAZER_EFFECT_BREATHING_SINGLE = 3,
    RAZER_EFFECT_BREATHING_DUAL = 4,
    RAZER_EFFECT_BREATHING_RANDOM = 5,
    RAZER_EFFECT_REACTIVE = 6,
    RAZER_EFFECT_WAVE = 7
} RazerLightingEffect;

typedef struct {
    uint16_t product_id;
    char name[96];
    RazerConnectionType connection_type;
    uint16_t max_dpi;
    uint16_t max_poll_rate;
    uint32_t capabilities;
} RazerDeviceInfo;

typedef struct {
    bool connected;
    RazerDeviceInfo info;
    int battery_percent;      // 0..100, or -1 if unavailable / wired-only
    bool is_charging;
    uint16_t dpi_x;
    uint16_t dpi_y;
    uint16_t polling_rate;    // 125..8000 Hz
    uint16_t idle_seconds;    // 60..900
    int low_battery_percent;  // 5..25
    int brightness_scroll;    // 0..100, or -1
    int brightness_logo;      // 0..100, or -1
    int brightness_backlight; // 0..100, or -1
    int brightness_left;      // 0..100, or -1
    int brightness_right;     // 0..100, or -1
    uint8_t fw_major;
    uint8_t fw_minor;
    uint8_t stage_count;      // 1..5
    uint8_t active_stage;     // 0..4 (0-based)
    uint16_t stage_dpi_x[5];
    uint16_t stage_dpi_y[5];
} RazerDeviceState;

// Enumerate all currently attached supported Razer mice (returns count written, up to max_count)
int razer_list_devices(RazerDeviceInfo *out_list, int max_count);

// Optional preferred PID (0 = auto-select, prefers wired over wireless receiver)
void razer_set_preferred_pid(uint16_t pid);

// Read full state snapshot from active Razer mouse
bool razer_read_state(RazerDeviceState *out_state);

// Fast lightweight read for periodic 60s menu bar poll (battery + charging only)
bool razer_read_battery(int *out_percent, bool *out_charging, RazerConnectionType *out_conn);

// Fast live DPI + stage sync (detects physical mouse DPI Up/Down button presses)
bool razer_read_dpi_fast(uint16_t *out_dpi_x, uint16_t *out_dpi_y,
                         uint8_t *out_active_stage, uint8_t *out_stage_count,
                         uint16_t out_stages_x[5]);

// Performance controls
bool razer_set_dpi(uint16_t dpi_x, uint16_t dpi_y);
bool razer_set_dpi_stages(uint8_t count, uint8_t active_stage, const uint16_t *dpi_x, const uint16_t *dpi_y);
bool razer_set_polling_rate(uint16_t hz);

// Lighting controls (pass led_id = RAZER_LED_ALL_ZONES to apply to all LEDs supported by connected model)
bool razer_set_brightness(uint8_t led_id, uint8_t percent);
bool razer_set_effect(uint8_t led_id, RazerLightingEffect effect,
                      uint8_t r1, uint8_t g1, uint8_t b1,
                      uint8_t r2, uint8_t g2, uint8_t b2,
                      uint8_t speed_or_dir);

// Power controls
bool razer_set_idle_time(uint16_t seconds);
bool razer_set_low_battery_threshold(uint8_t percent);

// Catalog count for diagnostics/UI
int razer_catalog_count(void);

// Native macOS mouse acceleration helper
bool macos_set_mouse_acceleration(double accel);
bool macos_get_mouse_acceleration(double *out_accel);

#ifdef __cplusplus
}
#endif

#endif // RAZER_HID_H
