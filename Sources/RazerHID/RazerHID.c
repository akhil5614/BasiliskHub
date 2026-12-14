#include "RazerHID.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/usb/IOUSBLib.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDParameter.h>
#include <pthread.h>
#include <string.h>
#include <unistd.h>

#define RAZER_REPORT_LEN           90
#define RAZER_VARSTORE             0x01
#define RAZER_HID_REQ_GET_REPORT   0x01
#define RAZER_HID_REQ_SET_REPORT   0x09
#define RAZER_USB_TYPE_CLASS       (0x01 << 5)
#define RAZER_USB_RECIP_INTERFACE  0x01
#define RAZER_USB_DIR_OUT          0x00
#define RAZER_USB_DIR_IN           0x80
#define RAZER_WAIT_US              31000

typedef struct __attribute__((packed)) {
    uint8_t status;
    uint8_t transaction_id;
    uint16_t remaining_packets;
    uint8_t protocol_type;
    uint8_t data_size;
    uint8_t command_class;
    uint8_t command_id;
    uint8_t arguments[80];
    uint8_t crc;
    uint8_t reserved;
} RazerReport;

static pthread_mutex_t g_usb_lock = PTHREAD_MUTEX_INITIALIZER;

static uint8_t calc_crc(const RazerReport *report) {
    uint8_t crc = 0;
    const uint8_t *raw = (const uint8_t *)report;
    for (int i = 2; i < 88; i++) {
        crc ^= raw[i];
    }
    return crc;
}

static RazerReport make_report(uint8_t tx_id, uint8_t cmd_class, uint8_t cmd_id, uint8_t data_size) {
    RazerReport r;
    memset(&r, 0, sizeof(r));
    r.status = 0x00;
    r.transaction_id = tx_id;
    r.remaining_packets = 0x0000;
    r.protocol_type = 0x00;
    r.data_size = data_size;
    r.command_class = cmd_class;
    r.command_id = cmd_id;
    return r;
}

// Find and open Basilisk Ultimate (prefers Wired 0x0086 if both are plugged in, otherwise Wireless Dongle 0x0088)
static IOUSBDeviceInterface **acquire_basilisk_device(uint16_t *out_pid, RazerConnectionType *out_conn) {
    if (out_pid) *out_pid = 0;
    if (out_conn) *out_conn = RAZER_CONN_NONE;

    CFMutableDictionaryRef matching = IOServiceMatching(kIOUSBDeviceClassName);
    if (!matching) return NULL;

    io_iterator_t iter = 0;
    kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iter);
    if (kr != KERN_SUCCESS || !iter) return NULL;

    IOUSBDeviceInterface **bestDev = NULL;
    uint16_t bestPid = 0;
    RazerConnectionType bestConn = RAZER_CONN_NONE;

    io_service_t service;
    while ((service = IOIteratorNext(iter)) != 0) {
        IOCFPlugInInterface **plugIn = NULL;
        SInt32 score = 0;
        kr = IOCreatePlugInInterfaceForService(service, kIOUSBDeviceUserClientTypeID,
                                               kIOCFPlugInInterfaceID, &plugIn, &score);
        IOObjectRelease(service);
        if (kr != KERN_SUCCESS || !plugIn) continue;

        IOUSBDeviceInterface **dev = NULL;
        HRESULT hr = (*plugIn)->QueryInterface(plugIn, CFUUIDGetUUIDBytes(kIOUSBDeviceInterfaceID), (LPVOID *)&dev);
        (*plugIn)->Release(plugIn);
        if (hr != 0 || !dev) continue;

        UInt16 vid = 0;
        UInt16 pid = 0;
        (*dev)->GetDeviceVendor(dev, &vid);
        (*dev)->GetDeviceProduct(dev, &pid);
        if (vid != RAZER_VENDOR_ID) {
            (*dev)->Release(dev);
            continue;
        }

        RazerConnectionType conn = RAZER_CONN_NONE;
        if (pid == RAZER_PID_BASILISK_ULTIMATE_WIRED) conn = RAZER_CONN_WIRED;
        else if (pid == RAZER_PID_BASILISK_ULTIMATE_DONGLE) conn = RAZER_CONN_WIRELESS;

        if (conn == RAZER_CONN_NONE) {
            (*dev)->Release(dev);
            continue;
        }

        // Prefer wired over dongle when plugged into USB cable
        if (!bestDev || conn == RAZER_CONN_WIRED) {
            if (bestDev) (*bestDev)->Release(bestDev);
            bestDev = dev;
            bestPid = pid;
            bestConn = conn;
            if (conn == RAZER_CONN_WIRED) break;
        } else {
            (*dev)->Release(dev);
        }
    }
    IOObjectRelease(iter);

    if (!bestDev) return NULL;

    kr = (*bestDev)->USBDeviceOpen(bestDev);
    if (kr != kIOReturnSuccess) {
        // Fallback: try non-exclusive seizure-free DeviceRequest? No, if another app holds exclusive lock, fail cleanly.
        (*bestDev)->Release(bestDev);
        return NULL;
    }

    if (out_pid) *out_pid = bestPid;
    if (out_conn) *out_conn = bestConn;
    return bestDev;
}

static void release_basilisk_device(IOUSBDeviceInterface **dev) {
    if (!dev) return;
    (*dev)->USBDeviceClose(dev);
    (*dev)->Release(dev);
}

static bool send_report(IOUSBDeviceInterface **dev, RazerReport *req, RazerReport *resp) {
    req->crc = calc_crc(req);

    for (int attempt = 0; attempt < 3; attempt++) {
        IOUSBDevRequest setReq;
        memset(&setReq, 0, sizeof(setReq));
        setReq.bmRequestType = RAZER_USB_TYPE_CLASS | RAZER_USB_RECIP_INTERFACE | RAZER_USB_DIR_OUT;
        setReq.bRequest = RAZER_HID_REQ_SET_REPORT;
        setReq.wValue = 0x0300;
        setReq.wIndex = 0x0000;
        setReq.wLength = RAZER_REPORT_LEN;
        setReq.pData = (void *)req;

        IOReturn kr = (*dev)->DeviceRequest(dev, &setReq);
        if (kr != kIOReturnSuccess) {
            usleep(20000);
            continue;
        }

        usleep(RAZER_WAIT_US);

        RazerReport tmp;
        memset(&tmp, 0, sizeof(tmp));

        IOUSBDevRequest getReq;
        memset(&getReq, 0, sizeof(getReq));
        getReq.bmRequestType = RAZER_USB_TYPE_CLASS | RAZER_USB_RECIP_INTERFACE | RAZER_USB_DIR_IN;
        getReq.bRequest = RAZER_HID_REQ_GET_REPORT;
        getReq.wValue = 0x0300;
        getReq.wIndex = 0x0000;
        getReq.wLength = RAZER_REPORT_LEN;
        getReq.pData = &tmp;

        kr = (*dev)->DeviceRequest(dev, &getReq);
        if (kr != kIOReturnSuccess) {
            usleep(20000);
            continue;
        }

        if (tmp.status == 0x01) {
            // Device busy — wait and retry
            usleep(40000);
            continue;
        }

        if (resp) *resp = tmp;
        return (tmp.status == 0x02 || tmp.status == 0x00);
    }
    return false;
}

RazerConnectionType razer_detect_connection(uint16_t *out_pid) {
    pthread_mutex_lock(&g_usb_lock);
    uint16_t pid = 0;
    RazerConnectionType conn = RAZER_CONN_NONE;
    IOUSBDeviceInterface **dev = acquire_basilisk_device(&pid, &conn);
    if (dev) {
        release_basilisk_device(dev);
    }
    pthread_mutex_unlock(&g_usb_lock);
    if (out_pid) *out_pid = pid;
    return conn;
}

bool razer_read_battery(int *out_percent, bool *out_charging, RazerConnectionType *out_conn) {
    pthread_mutex_lock(&g_usb_lock);
    uint16_t pid = 0;
    RazerConnectionType conn = RAZER_CONN_NONE;
    IOUSBDeviceInterface **dev = acquire_basilisk_device(&pid, &conn);
    if (!dev) {
        pthread_mutex_unlock(&g_usb_lock);
        if (out_conn) *out_conn = RAZER_CONN_NONE;
        if (out_percent) *out_percent = -1;
        if (out_charging) *out_charging = false;
        return false;
    }

    RazerReport req = make_report(0x1F, 0x07, 0x80, 0x02);
    RazerReport resp;
    bool okBatt = send_report(dev, &req, &resp);
    int pct = -1;
    if (okBatt && resp.status == 0x02) {
        int raw = resp.arguments[1];
        pct = (int)((raw * 100 + 127) / 255);
        if (pct > 100) pct = 100;
        if (pct < 0) pct = 0;
    }

    req = make_report(0x1F, 0x07, 0x84, 0x02);
    bool okChg = send_report(dev, &req, &resp);
    bool charging = (okChg && resp.status == 0x02 && resp.arguments[1] == 1);

    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);

    if (out_conn) *out_conn = conn;
    if (out_percent) *out_percent = pct;
    if (out_charging) *out_charging = charging;
    return okBatt;
}

bool razer_read_dpi_fast(uint16_t *out_dpi_x, uint16_t *out_dpi_y,
                         uint8_t *out_active_stage, uint8_t *out_stage_count,
                         uint16_t out_stages_x[5]) {
    pthread_mutex_lock(&g_usb_lock);
    IOUSBDeviceInterface **dev = acquire_basilisk_device(NULL, NULL);
    if (!dev) {
        pthread_mutex_unlock(&g_usb_lock);
        return false;
    }

    RazerReport req, resp;
    uint16_t dx = 0, dy = 0;

    // Live volatile active DPI (NOSTORE = 0x00)
    req = make_report(0x1F, 0x04, 0x85, 0x07);
    req.arguments[0] = 0x00;
    bool okDpi = send_report(dev, &req, &resp);
    if (okDpi && resp.status == 0x02) {
        dx = ((uint16_t)resp.arguments[1] << 8) | resp.arguments[2];
        dy = ((uint16_t)resp.arguments[3] << 8) | resp.arguments[4];
    }
    if (dx < 100) {
        req = make_report(0x1F, 0x04, 0x85, 0x07);
        req.arguments[0] = RAZER_VARSTORE;
        okDpi = send_report(dev, &req, &resp);
        if (okDpi && resp.status == 0x02) {
            dx = ((uint16_t)resp.arguments[1] << 8) | resp.arguments[2];
            dy = ((uint16_t)resp.arguments[3] << 8) | resp.arguments[4];
        }
    }

    // Active hardware DPI stage + stage table (read NOSTORE first, fallback VARSTORE)
    uint8_t active_stage = 0, count = 0;
    uint16_t stages[5] = {0};
    bool okStages = false;
    for (uint8_t store = 0; store <= 1 && !okStages; store++) {
        req = make_report(0x1F, 0x04, 0x86, 0x26);
        req.arguments[0] = store;
        if (send_report(dev, &req, &resp) && resp.status == 0x02) {
            uint8_t raw_active = resp.arguments[1];
            uint8_t raw_count = resp.arguments[2];
            if (raw_count >= 1 && raw_count <= 5) {
                count = raw_count;
                active_stage = (raw_active >= 1 && raw_active <= raw_count) ? (raw_active - 1) : 0;
                int offset = 3;
                for (uint8_t i = 0; i < raw_count; i++) {
                    stages[i] = ((uint16_t)resp.arguments[offset + 1] << 8) | resp.arguments[offset + 2];
                    offset += 7;
                }
                okStages = true;
            }
        }
    }

    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);

    if (!okDpi || dx < 100) return false;
    if (out_dpi_x) *out_dpi_x = dx;
    if (out_dpi_y) *out_dpi_y = (dy >= 100 ? dy : dx);
    if (okStages) {
        if (out_active_stage) *out_active_stage = active_stage;
        if (out_stage_count) *out_stage_count = count;
        if (out_stages_x) {
            for (int i = 0; i < 5; i++) out_stages_x[i] = stages[i];
        }
    } else {
        if (out_stage_count) *out_stage_count = 0;
    }
    return true;
}

static int read_zone_brightness(IOUSBDeviceInterface **dev, uint8_t led_id) {
    RazerReport req = make_report(0xFF, 0x0F, 0x84, 0x03);
    req.arguments[0] = RAZER_VARSTORE;
    req.arguments[1] = led_id;
    RazerReport resp;
    if (send_report(dev, &req, &resp) && resp.status == 0x02) {
        int pct = (int)((resp.arguments[2] * 100 + 127) / 255);
        return pct > 100 ? 100 : pct;
    }
    return -1;
}

bool razer_read_state(RazerDeviceState *out_state) {
    if (!out_state) return false;
    memset(out_state, 0, sizeof(*out_state));
    out_state->battery_percent = -1;
    out_state->brightness_scroll = -1;
    out_state->brightness_logo = -1;
    out_state->brightness_left = -1;
    out_state->brightness_right = -1;

    pthread_mutex_lock(&g_usb_lock);
    uint16_t pid = 0;
    RazerConnectionType conn = RAZER_CONN_NONE;
    IOUSBDeviceInterface **dev = acquire_basilisk_device(&pid, &conn);
    if (!dev) {
        pthread_mutex_unlock(&g_usb_lock);
        return false;
    }

    out_state->connected = true;
    out_state->product_id = pid;
    out_state->connection_type = conn;

    RazerReport req, resp;

    // 1. Battery level
    req = make_report(0x1F, 0x07, 0x80, 0x02);
    if (send_report(dev, &req, &resp) && resp.status == 0x02) {
        int raw = resp.arguments[1];
        out_state->battery_percent = (raw * 100 + 127) / 255;
        if (out_state->battery_percent > 100) out_state->battery_percent = 100;
    }

    // 2. Charging status
    req = make_report(0x1F, 0x07, 0x84, 0x02);
    if (send_report(dev, &req, &resp) && resp.status == 0x02) {
        out_state->is_charging = (resp.arguments[1] == 1);
    }

    // 3. Firmware version
    req = make_report(0x1F, 0x00, 0x81, 0x02);
    if (send_report(dev, &req, &resp) && resp.status == 0x02) {
        out_state->fw_major = resp.arguments[0];
        out_state->fw_minor = resp.arguments[1];
    }

    // 4. Active DPI X/Y (read live NOSTORE first, fallback to VARSTORE)
    req = make_report(0x1F, 0x04, 0x85, 0x07);
    req.arguments[0] = 0x00; // NOSTORE = live active sensor DPI
    if (send_report(dev, &req, &resp) && resp.status == 0x02) {
        out_state->dpi_x = ((uint16_t)resp.arguments[1] << 8) | resp.arguments[2];
        out_state->dpi_y = ((uint16_t)resp.arguments[3] << 8) | resp.arguments[4];
    }
    if (out_state->dpi_x < 100) {
        req = make_report(0x1F, 0x04, 0x85, 0x07);
        req.arguments[0] = RAZER_VARSTORE;
        if (send_report(dev, &req, &resp) && resp.status == 0x02) {
            out_state->dpi_x = ((uint16_t)resp.arguments[1] << 8) | resp.arguments[2];
            out_state->dpi_y = ((uint16_t)resp.arguments[3] << 8) | resp.arguments[4];
        }
    }

    // 5. On-board DPI Stages
    req = make_report(0x1F, 0x04, 0x86, 0x26);
    req.arguments[0] = RAZER_VARSTORE;
    if (send_report(dev, &req, &resp) && resp.status == 0x02) {
        uint8_t active = resp.arguments[1];
        uint8_t count = resp.arguments[2];
        if (count >= 1 && count <= 5) {
            out_state->stage_count = count;
            // Razer firmware uses 1-based active_stage (1..count)
            out_state->active_stage = (active >= 1 && active <= count) ? (active - 1) : 0;
            int offset = 3;
            for (uint8_t i = 0; i < count; i++) {
                // offset+0 is stage index
                uint16_t sx = ((uint16_t)resp.arguments[offset + 1] << 8) | resp.arguments[offset + 2];
                uint16_t sy = ((uint16_t)resp.arguments[offset + 3] << 8) | resp.arguments[offset + 4];
                out_state->stage_dpi_x[i] = sx;
                out_state->stage_dpi_y[i] = sy;
                offset += 7;
            }
        }
    }

    // 6. Polling rate
    req = make_report(0x1F, 0x00, 0x85, 0x01);
    if (send_report(dev, &req, &resp) && resp.status == 0x02) {
        switch (resp.arguments[0]) {
            case 0x01: out_state->polling_rate = 1000; break;
            case 0x02: out_state->polling_rate = 500; break;
            case 0x08: out_state->polling_rate = 125; break;
            default:   out_state->polling_rate = 1000; break;
        }
    }

    // 7. Wireless idle sleep time (seconds)
    req = make_report(0x1F, 0x07, 0x83, 0x02);
    if (send_report(dev, &req, &resp) && resp.status == 0x02) {
        out_state->idle_seconds = ((uint16_t)resp.arguments[0] << 8) | resp.arguments[1];
    }

    // 8. Low battery threshold
    req = make_report(0x1F, 0x07, 0x81, 0x01);
    if (send_report(dev, &req, &resp) && resp.status == 0x02) {
        int pct = (resp.arguments[0] * 100 + 127) / 255;
        if (pct < 5) pct = 5;
        if (pct > 25) pct = 25;
        out_state->low_battery_percent = pct;
    }

    // 9. Zone brightnesses
    out_state->brightness_scroll = read_zone_brightness(dev, RAZER_LED_SCROLL_WHEEL);
    out_state->brightness_logo   = read_zone_brightness(dev, RAZER_LED_LOGO);
    out_state->brightness_left   = read_zone_brightness(dev, RAZER_LED_LEFT_SIDE);
    out_state->brightness_right  = read_zone_brightness(dev, RAZER_LED_RIGHT_SIDE);

    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return true;
}

bool razer_set_dpi(uint16_t dpi_x, uint16_t dpi_y) {
    if (dpi_x < 100) dpi_x = 100;
    if (dpi_x > 20000) dpi_x = 20000;
    if (dpi_y < 100) dpi_y = 100;
    if (dpi_y > 20000) dpi_y = 20000;

    pthread_mutex_lock(&g_usb_lock);
    IOUSBDeviceInterface **dev = acquire_basilisk_device(NULL, NULL);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    RazerReport req = make_report(0x1F, 0x04, 0x05, 0x07);
    req.arguments[0] = RAZER_VARSTORE;
    req.arguments[1] = (dpi_x >> 8) & 0xFF;
    req.arguments[2] = dpi_x & 0xFF;
    req.arguments[3] = (dpi_y >> 8) & 0xFF;
    req.arguments[4] = dpi_y & 0xFF;
    req.arguments[5] = 0x00;
    req.arguments[6] = 0x00;

    RazerReport resp;
    bool ok = send_report(dev, &req, &resp);
    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

bool razer_set_dpi_stages(uint8_t count, uint8_t active_stage, const uint16_t *dpi_x, const uint16_t *dpi_y) {
    if (!dpi_x || !dpi_y || count < 1 || count > 5) return false;
    if (active_stage >= count) active_stage = 0;

    pthread_mutex_lock(&g_usb_lock);
    IOUSBDeviceInterface **dev = acquire_basilisk_device(NULL, NULL);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    RazerReport req = make_report(0x1F, 0x04, 0x06, 0x26);
    req.arguments[0] = RAZER_VARSTORE;
    req.arguments[1] = active_stage + 1; // Razer firmware expects 1-based active stage (1..count)
    req.arguments[2] = count;

    int offset = 3;
    for (uint8_t i = 0; i < count; i++) {
        uint16_t x = dpi_x[i] < 100 ? 100 : (dpi_x[i] > 20000 ? 20000 : dpi_x[i]);
        uint16_t y = dpi_y[i] < 100 ? 100 : (dpi_y[i] > 20000 ? 20000 : dpi_y[i]);
        req.arguments[offset++] = i;
        req.arguments[offset++] = (x >> 8) & 0xFF;
        req.arguments[offset++] = x & 0xFF;
        req.arguments[offset++] = (y >> 8) & 0xFF;
        req.arguments[offset++] = y & 0xFF;
        req.arguments[offset++] = 0x00;
        req.arguments[offset++] = 0x00;
    }

    RazerReport resp;
    bool ok = send_report(dev, &req, &resp);

    // Also set active DPI immediately so sensor matches active stage right away
    if (ok) {
        RazerReport dpiReq = make_report(0x1F, 0x04, 0x05, 0x07);
        uint16_t ax = dpi_x[active_stage];
        uint16_t ay = dpi_y[active_stage];
        dpiReq.arguments[0] = RAZER_VARSTORE;
        dpiReq.arguments[1] = (ax >> 8) & 0xFF;
        dpiReq.arguments[2] = ax & 0xFF;
        dpiReq.arguments[3] = (ay >> 8) & 0xFF;
        dpiReq.arguments[4] = ay & 0xFF;
        send_report(dev, &dpiReq, &resp);
    }

    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

bool razer_set_polling_rate(uint16_t hz) {
    uint8_t code = 0x01; // 1000Hz
    if (hz <= 125) code = 0x08;
    else if (hz <= 500) code = 0x02;
    else code = 0x01;

    pthread_mutex_lock(&g_usb_lock);
    IOUSBDeviceInterface **dev = acquire_basilisk_device(NULL, NULL);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    RazerReport req = make_report(0x1F, 0x00, 0x05, 0x01);
    req.arguments[0] = code;
    RazerReport resp;
    bool ok = send_report(dev, &req, &resp);

    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

static bool send_zone_brightness(IOUSBDeviceInterface **dev, uint8_t led_id, uint8_t raw_val) {
    RazerReport req = make_report(0xFF, 0x0F, 0x04, 0x03);
    req.arguments[0] = RAZER_VARSTORE;
    req.arguments[1] = led_id;
    req.arguments[2] = raw_val;
    RazerReport resp;
    return send_report(dev, &req, &resp);
}

bool razer_set_brightness(uint8_t led_id, uint8_t percent) {
    if (percent > 100) percent = 100;
    uint8_t raw = (uint8_t)((percent * 255 + 50) / 100);

    pthread_mutex_lock(&g_usb_lock);
    IOUSBDeviceInterface **dev = acquire_basilisk_device(NULL, NULL);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    bool ok = true;
    if (led_id == 0xFF) {
        const uint8_t zones[4] = { RAZER_LED_SCROLL_WHEEL, RAZER_LED_LOGO, RAZER_LED_LEFT_SIDE, RAZER_LED_RIGHT_SIDE };
        for (int i = 0; i < 4; i++) {
            ok = send_zone_brightness(dev, zones[i], raw) && ok;
        }
    } else {
        ok = send_zone_brightness(dev, led_id, raw);
    }

    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

static bool send_zone_effect(IOUSBDeviceInterface **dev, uint8_t led_id, RazerLightingEffect effect,
                             uint8_t r1, uint8_t g1, uint8_t b1,
                             uint8_t r2, uint8_t g2, uint8_t b2,
                             uint8_t speed_or_dir) {
    RazerReport req;
    switch (effect) {
        case RAZER_EFFECT_OFF:
            req = make_report(0xFF, 0x0F, 0x02, 0x06);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x00;
            break;

        case RAZER_EFFECT_STATIC:
            req = make_report(0xFF, 0x0F, 0x02, 0x09);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x01;
            req.arguments[5] = 0x01;
            req.arguments[6] = r1;
            req.arguments[7] = g1;
            req.arguments[8] = b1;
            break;

        case RAZER_EFFECT_SPECTRUM:
            req = make_report(0xFF, 0x0F, 0x02, 0x06);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x03;
            break;

        case RAZER_EFFECT_BREATHING_SINGLE:
            req = make_report(0xFF, 0x0F, 0x02, 0x09);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x02;
            req.arguments[3] = 0x01;
            req.arguments[5] = 0x01;
            req.arguments[6] = r1;
            req.arguments[7] = g1;
            req.arguments[8] = b1;
            break;

        case RAZER_EFFECT_BREATHING_DUAL:
            req = make_report(0xFF, 0x0F, 0x02, 0x0C);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x02;
            req.arguments[3] = 0x02;
            req.arguments[5] = 0x02;
            req.arguments[6] = r1;
            req.arguments[7] = g1;
            req.arguments[8] = b1;
            req.arguments[9] = r2;
            req.arguments[10] = g2;
            req.arguments[11] = b2;
            break;

        case RAZER_EFFECT_BREATHING_RANDOM:
            req = make_report(0xFF, 0x0F, 0x02, 0x06);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x02;
            break;

        case RAZER_EFFECT_REACTIVE: {
            uint8_t spd = speed_or_dir;
            if (spd < 1) spd = 1;
            if (spd > 4) spd = 4;
            req = make_report(0xFF, 0x0F, 0x02, 0x09);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x05;
            req.arguments[4] = spd;
            req.arguments[5] = 0x01;
            req.arguments[6] = r1;
            req.arguments[7] = g1;
            req.arguments[8] = b1;
            break;
        }

        case RAZER_EFFECT_WAVE: {
            // Wave is supported on Left/Right side strips; fallback to Spectrum on logo/scroll
            if (led_id == RAZER_LED_LEFT_SIDE || led_id == RAZER_LED_RIGHT_SIDE) {
                uint8_t dir = (speed_or_dir == 2) ? 0x02 : 0x01;
                req = make_report(0xFF, 0x0F, 0x02, 0x06);
                req.arguments[0] = RAZER_VARSTORE;
                req.arguments[1] = led_id;
                req.arguments[2] = 0x04;
                req.arguments[3] = dir;
                req.arguments[4] = 0x28;
            } else {
                req = make_report(0xFF, 0x0F, 0x02, 0x06);
                req.arguments[0] = RAZER_VARSTORE;
                req.arguments[1] = led_id;
                req.arguments[2] = 0x03; // Spectrum sync on logo & scroll
            }
            break;
        }
    }

    RazerReport resp;
    return send_report(dev, &req, &resp);
}

bool razer_set_effect(uint8_t led_id, RazerLightingEffect effect,
                      uint8_t r1, uint8_t g1, uint8_t b1,
                      uint8_t r2, uint8_t g2, uint8_t b2,
                      uint8_t speed_or_dir) {
    pthread_mutex_lock(&g_usb_lock);
    IOUSBDeviceInterface **dev = acquire_basilisk_device(NULL, NULL);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    bool ok = true;
    if (led_id == 0xFF) {
        const uint8_t zones[4] = { RAZER_LED_SCROLL_WHEEL, RAZER_LED_LOGO, RAZER_LED_LEFT_SIDE, RAZER_LED_RIGHT_SIDE };
        for (int i = 0; i < 4; i++) {
            ok = send_zone_effect(dev, zones[i], effect, r1, g1, b1, r2, g2, b2, speed_or_dir) && ok;
        }
    } else {
        ok = send_zone_effect(dev, led_id, effect, r1, g1, b1, r2, g2, b2, speed_or_dir);
    }

    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

bool razer_set_idle_time(uint16_t seconds) {
    if (seconds < 60) seconds = 60;
    if (seconds > 900) seconds = 900;

    pthread_mutex_lock(&g_usb_lock);
    IOUSBDeviceInterface **dev = acquire_basilisk_device(NULL, NULL);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    RazerReport req = make_report(0x1F, 0x07, 0x03, 0x02);
    req.arguments[0] = (seconds >> 8) & 0xFF;
    req.arguments[1] = seconds & 0xFF;
    RazerReport resp;
    bool ok = send_report(dev, &req, &resp);

    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

bool razer_set_low_battery_threshold(uint8_t percent) {
    if (percent < 5) percent = 5;
    if (percent > 25) percent = 25;
    uint8_t raw = (uint8_t)((percent * 255 + 50) / 100);
    if (raw < 0x0C) raw = 0x0C;
    if (raw > 0x3F) raw = 0x3F;

    pthread_mutex_lock(&g_usb_lock);
    IOUSBDeviceInterface **dev = acquire_basilisk_device(NULL, NULL);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    RazerReport req = make_report(0x1F, 0x07, 0x01, 0x01);
    req.arguments[0] = raw;
    RazerReport resp;
    bool ok = send_report(dev, &req, &resp);

    release_basilisk_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

// Native macOS IOHID mouse acceleration (-1.0 disables acceleration cleanly without affecting trackpad)
static io_connect_t open_hid_system(void) {
    io_service_t service = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching(kIOHIDSystemClass));
    if (!service) return 0;
    io_connect_t connect = 0;
    kern_return_t kr = IOServiceOpen(service, mach_task_self(), kIOHIDParamConnectType, &connect);
    IOObjectRelease(service);
    return (kr == KERN_SUCCESS) ? connect : 0;
}

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
bool macos_set_mouse_acceleration(double accel) {
    io_connect_t connect = open_hid_system();
    if (!connect) return false;
    kern_return_t kr = IOHIDSetAccelerationWithKey(connect, CFSTR(kIOHIDMouseAccelerationType), accel);
    IOServiceClose(connect);
    return (kr == KERN_SUCCESS);
}

bool macos_get_mouse_acceleration(double *out_accel) {
    if (!out_accel) return false;
    io_connect_t connect = open_hid_system();
    if (!connect) return false;
    double val = 0.0;
    kern_return_t kr = IOHIDGetAccelerationWithKey(connect, CFSTR(kIOHIDMouseAccelerationType), &val);
    IOServiceClose(connect);
    if (kr == KERN_SUCCESS) {
        *out_accel = val;
        return true;
    }
    return false;
}
#pragma clang diagnostic pop
