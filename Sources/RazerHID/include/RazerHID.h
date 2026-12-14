#ifndef RAZER_HID_H
#define RAZER_HID_H

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RAZER_VENDOR_ID                     0x1532
#define RAZER_PID_BASILISK_ULTIMATE_WIRED   0x0086
#define RAZER_PID_BASILISK_ULTIMATE_DONGLE  0x0088
#define RAZER_PID_MOUSE_DOCK                0x007E

#define RAZER_LED_SCROLL_WHEEL              0x01
#define RAZER_LED_LOGO                      0x04
#define RAZER_LED_RIGHT_SIDE                0x10
#define RAZER_LED_LEFT_SIDE                 0x11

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
    bool connected;
    RazerConnectionType connection_type;
    uint16_t product_id;
    int battery_percent;      // 0..100, or -1 if unavailable
    bool is_charging;
    uint16_t dpi_x;
    uint16_t dpi_y;
    uint16_t polling_rate;    // 125, 500, or 1000
    uint16_t idle_seconds;    // 60..900
    int low_battery_percent;  // 5..25
    int brightness_scroll;    // 0..100
    int brightness_logo;      // 0..100
    int brightness_left;      // 0..100
    int brightness_right;     // 0..100
    uint8_t fw_major;
    uint8_t fw_minor;
    uint8_t stage_count;      // 1..5
    uint8_t active_stage;     // 0..4
    uint16_t stage_dpi_x[5];
    uint16_t stage_dpi_y[5];
} RazerDeviceState;

// Probe whether a Basilisk Ultimate (wired or wireless dongle) is currently attached
RazerConnectionType razer_detect_connection(uint16_t *out_pid);

// Read full state snapshot from the hardware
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

// Lighting controls (pass led_id = 0xFF to apply to all 4 Basilisk Ultimate zones)
bool razer_set_brightness(uint8_t led_id, uint8_t percent);
bool razer_set_effect(uint8_t led_id, RazerLightingEffect effect,
                      uint8_t r1, uint8_t g1, uint8_t b1,
                      uint8_t r2, uint8_t g2, uint8_t b2,
                      uint8_t speed_or_dir);

// Power controls
bool razer_set_idle_time(uint16_t seconds);
bool razer_set_low_battery_threshold(uint8_t percent);

// Native macOS mouse acceleration helper (returns false on failure)
bool macos_set_mouse_acceleration(double accel);
bool macos_get_mouse_acceleration(double *out_accel);

#ifdef __cplusplus
}
#endif

#endif // RAZER_HID_H
