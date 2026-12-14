#include "RazerHID.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/IOCFPlugIn.h>
#include <IOKit/usb/IOUSBLib.h>
#include <IOKit/hidsystem/IOHIDLib.h>
#include <IOKit/hidsystem/IOHIDParameter.h>
#include <pthread.h>
#include <stdio.h>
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

typedef struct {
    uint16_t pid;
    const char *name;
    RazerConnectionType conn;
    uint8_t tx_ctrl;      // Transaction ID for DPI / Poll / Battery / Power
    uint8_t tx_led;       // Transaction ID for Extended Matrix LED commands
    uint32_t wait_us;     // Inter-transfer wait microseconds
    uint16_t max_dpi;
    uint16_t max_poll_rate;
    uint32_t caps;
} RazerMouseSpec;

// Convenience capability combinations
#define CAPS_WIRELESS_RECHARGE (RAZER_CAP_BATTERY | RAZER_CAP_CHARGING | RAZER_CAP_IDLE_TIME | RAZER_CAP_LOW_BATT)
#define CAPS_WIRELESS_AA       (RAZER_CAP_BATTERY | RAZER_CAP_IDLE_TIME | RAZER_CAP_LOW_BATT)
#define CAPS_4ZONE_RGB         (RAZER_CAP_LED_SCROLL | RAZER_CAP_LED_LOGO | RAZER_CAP_LED_LEFT | RAZER_CAP_LED_RIGHT | RAZER_CAP_LED_WAVE)
#define CAPS_3ZONE_UNDERGLOW   (RAZER_CAP_LED_SCROLL | RAZER_CAP_LED_LOGO | RAZER_CAP_LED_BACKLIGHT | RAZER_CAP_LED_WAVE)
#define CAPS_LOGO_BACKLIGHT    (RAZER_CAP_LED_LOGO | RAZER_CAP_LED_BACKLIGHT | RAZER_CAP_LED_WAVE)
#define CAPS_LOGO_SCROLL       (RAZER_CAP_LED_LOGO | RAZER_CAP_LED_SCROLL)

// Verified 44-PID OpenRazer Mouse Catalog (Basilisk, DeathAdder, Viper, Orochi, Cobra, Naga, Pro Click)
static const RazerMouseSpec kCatalog[] = {
    // --- Basilisk Series ---
    { 0x0086, "Razer Basilisk Ultimate",        RAZER_CONN_WIRED,    0x1F, 0xFF, 31000, 20000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_4ZONE_RGB },
    { 0x0088, "Razer Basilisk Ultimate",        RAZER_CONN_WIRELESS, 0x1F, 0xFF, 31000, 20000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_4ZONE_RGB },
    { 0x0085, "Razer Basilisk V2",              RAZER_CONN_WIRED,    0x1F, 0x1F,  1000, 20000, 1000, RAZER_CAP_DPI_STAGES | CAPS_LOGO_SCROLL },
    { 0x0099, "Razer Basilisk V3",              RAZER_CONN_WIRED,    0x1F, 0x1F,  1000, 26000, 1000, RAZER_CAP_DPI_STAGES | CAPS_3ZONE_UNDERGLOW },
    { 0x00AA, "Razer Basilisk V3 Pro",          RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_3ZONE_UNDERGLOW },
    { 0x00AB, "Razer Basilisk V3 Pro",          RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_3ZONE_UNDERGLOW },
    { 0x00CC, "Razer Basilisk V3 Pro 35K",      RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 35000, 8000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | RAZER_CAP_POLL_V2 | CAPS_3ZONE_UNDERGLOW },
    { 0x00CD, "Razer Basilisk V3 Pro 35K",      RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 35000, 8000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | RAZER_CAP_POLL_V2 | CAPS_3ZONE_UNDERGLOW },
    { 0x0083, "Razer Basilisk X HyperSpeed",    RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 16000, 1000, CAPS_WIRELESS_AA | RAZER_CAP_DPI_STAGES },
    { 0x00B9, "Razer Basilisk V3 X HyperSpeed", RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 18000, 1000, CAPS_WIRELESS_AA | RAZER_CAP_DPI_STAGES | RAZER_CAP_LED_SCROLL },
    { 0x0065, "Razer Basilisk Essential",       RAZER_CONN_WIRED,    0x3F, 0xFF,  1000,  6400, 1000, RAZER_CAP_LED_LOGO },

    // --- DeathAdder Series ---
    { 0x0084, "Razer DeathAdder V2",            RAZER_CONN_WIRED,    0x3F, 0xFF,  1000, 20000, 1000, RAZER_CAP_DPI_STAGES | CAPS_LOGO_SCROLL },
    { 0x008C, "Razer DeathAdder V2 Mini",       RAZER_CONN_WIRED,    0x3F, 0xFF,  1000,  8500, 1000, RAZER_CAP_DPI_STAGES | RAZER_CAP_LED_LOGO },
    { 0x007C, "Razer DeathAdder V2 Pro",        RAZER_CONN_WIRED,    0x3F, 0xFF, 31000, 20000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | RAZER_CAP_LED_LOGO },
    { 0x007D, "Razer DeathAdder V2 Pro",        RAZER_CONN_WIRELESS, 0x3F, 0xFF, 31000, 20000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | RAZER_CAP_LED_LOGO },
    { 0x009C, "Razer DeathAdder V2 X HyperSpeed", RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 14000, 1000, CAPS_WIRELESS_AA | RAZER_CAP_DPI_STAGES },
    { 0x00B2, "Razer DeathAdder V3",            RAZER_CONN_WIRED,    0x1F, 0x1F,  1000, 30000, 8000, RAZER_CAP_DPI_STAGES | RAZER_CAP_POLL_V2 },
    { 0x00B6, "Razer DeathAdder V3 Pro",        RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES },
    { 0x00B7, "Razer DeathAdder V3 Pro",        RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES },
    { 0x00C4, "Razer DeathAdder V3 HyperSpeed", RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 26000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES },
    { 0x00C5, "Razer DeathAdder V3 HyperSpeed", RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 26000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES },
    { 0x0071, "Razer DeathAdder Essential White", RAZER_CONN_WIRED,  0xFF, 0xFF,  1000,  6400, 1000, CAPS_LOGO_SCROLL },
    { 0x0098, "Razer DeathAdder Essential",     RAZER_CONN_WIRED,    0xFF, 0xFF,  1000,  6400, 1000, RAZER_CAP_LED_LOGO },

    // --- Viper Series ---
    { 0x0078, "Razer Viper",                    RAZER_CONN_WIRED,    0x3F, 0xFF,  1000, 16000, 1000, RAZER_CAP_DPI_STAGES | RAZER_CAP_LED_LOGO },
    { 0x008A, "Razer Viper Mini",               RAZER_CONN_WIRED,    0x1F, 0x1F,  1000,  8500, 1000, RAZER_CAP_DPI_STAGES | CAPS_LOGO_BACKLIGHT },
    { 0x0091, "Razer Viper 8KHz",               RAZER_CONN_WIRED,    0x1F, 0x1F,  1000, 20000, 8000, RAZER_CAP_DPI_STAGES | RAZER_CAP_POLL_V2 | RAZER_CAP_LED_LOGO },
    { 0x007A, "Razer Viper Ultimate",           RAZER_CONN_WIRED,    0x3F, 0xFF, 31000, 20000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | RAZER_CAP_LED_LOGO },
    { 0x007B, "Razer Viper Ultimate",           RAZER_CONN_WIRELESS, 0x3F, 0xFF, 31000, 20000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | RAZER_CAP_LED_LOGO },
    { 0x00A5, "Razer Viper V2 Pro",             RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES },
    { 0x00A6, "Razer Viper V2 Pro",             RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES },
    { 0x00B8, "Razer Viper V3 HyperSpeed",      RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_AA | RAZER_CAP_DPI_STAGES },
    { 0x00C0, "Razer Viper V3 Pro",             RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 35000, 8000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | RAZER_CAP_POLL_V2 },
    { 0x00C1, "Razer Viper V3 Pro",             RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 35000, 8000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | RAZER_CAP_POLL_V2 },

    // --- Orochi, Cobra, Naga & Pro Click ---
    { 0x0094, "Razer Orochi V2",                RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 18000, 1000, CAPS_WIRELESS_AA | RAZER_CAP_DPI_STAGES },
    { 0x00A3, "Razer Cobra",                    RAZER_CONN_WIRED,    0x1F, 0x1F,  1000,  8500, 1000, RAZER_CAP_DPI_STAGES | CAPS_LOGO_BACKLIGHT },
    { 0x00AF, "Razer Cobra Pro",                RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_3ZONE_UNDERGLOW },
    { 0x00B0, "Razer Cobra Pro",                RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_3ZONE_UNDERGLOW },
    { 0x0096, "Razer Naga X",                   RAZER_CONN_WIRED,    0x1F, 0x1F,  1000, 18000, 1000, RAZER_CAP_DPI_STAGES | RAZER_CAP_LED_SCROLL | RAZER_CAP_LED_LEFT },
    { 0x008F, "Razer Naga Pro",                 RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 20000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_LOGO_SCROLL },
    { 0x0090, "Razer Naga Pro",                 RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 20000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_LOGO_SCROLL },
    { 0x00A7, "Razer Naga V2 Pro",              RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_LOGO_SCROLL },
    { 0x00A8, "Razer Naga V2 Pro",              RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 30000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES | CAPS_LOGO_SCROLL },
    { 0x0080, "Razer Pro Click",                RAZER_CONN_WIRED,    0x1F, 0x1F, 31000, 16000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES },
    { 0x0077, "Razer Pro Click",                RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 16000, 1000, CAPS_WIRELESS_RECHARGE | RAZER_CAP_DPI_STAGES },
    { 0x009A, "Razer Pro Click Mini",           RAZER_CONN_WIRELESS, 0x1F, 0x1F, 31000, 12000, 1000, CAPS_WIRELESS_AA | RAZER_CAP_DPI_STAGES }
};

static const int kCatalogCount = (int)(sizeof(kCatalog) / sizeof(kCatalog[0]));

// Known non-mouse Razer peripherals (docks, mats, keyboards, headsets) to ignore during generic fallback
static bool is_known_non_mouse_pid(uint16_t pid) {
    if (pid == 0x007E || pid == 0x00A4) return true; // Mouse Dock Chroma / Mouse Dock Pro
    if (pid >= 0x0200 && pid <= 0x02FF) return true; // Keyboards
    if (pid >= 0x0500 && pid <= 0x05FF) return true; // Headsets / Audio
    if (pid >= 0x0C00 && pid <= 0x0CFF) return true; // Mats / Accessories / Webcams
    return false;
}

static const RazerMouseSpec *find_catalog_spec(uint16_t pid) {
    for (int i = 0; i < kCatalogCount; i++) {
        if (kCatalog[i].pid == pid) return &kCatalog[i];
    }
    return NULL;
}

static void read_usb_product_name(io_service_t service, char *buf, size_t buf_len) {
    buf[0] = '\0';
    CFTypeRef prop = IORegistryEntryCreateCFProperty(service, CFSTR(kUSBProductString), kCFAllocatorDefault, 0);
    if (prop && CFGetTypeID(prop) == CFStringGetTypeID()) {
        CFStringGetCString((CFStringRef)prop, buf, (CFIndex)buf_len, kCFStringEncodingUTF8);
    }
    if (prop) CFRelease(prop);
    if (buf[0] == '\0') {
        snprintf(buf, buf_len, "Razer Mouse");
    }
}

static RazerMouseSpec make_spec_for_device(uint16_t pid, const char *usb_name, char *name_out, size_t name_len) {
    const RazerMouseSpec *known = find_catalog_spec(pid);
    if (known) {
        snprintf(name_out, name_len, "%s", known->name);
        return *known;
    }

    // Safe modern Razer mouse fallback (PIDs in 0x0001..0x00FF)
    snprintf(name_out, name_len, "%s", (usb_name && usb_name[0]) ? usb_name : "Razer Mouse");
    bool looks_wireless = (usb_name && (strstr(usb_name, "Dongle") || strstr(usb_name, "Wireless") || strstr(usb_name, "Receiver")));
    RazerMouseSpec fb;
    fb.pid = pid;
    fb.name = name_out;
    fb.conn = looks_wireless ? RAZER_CONN_WIRELESS : RAZER_CONN_WIRED;
    fb.tx_ctrl = 0x1F;
    fb.tx_led = 0x1F;
    fb.wait_us = 31000;
    fb.max_dpi = 20000;
    fb.max_poll_rate = 1000;
    fb.caps = RAZER_CAP_DPI_STAGES | CAPS_LOGO_SCROLL | (looks_wireless ? CAPS_WIRELESS_RECHARGE : 0);
    return fb;
}

static pthread_mutex_t g_usb_lock = PTHREAD_MUTEX_INITIALIZER;
static uint16_t g_preferred_pid = 0;

int razer_catalog_count(void) {
    return kCatalogCount;
}

void razer_set_preferred_pid(uint16_t pid) {
    pthread_mutex_lock(&g_usb_lock);
    g_preferred_pid = pid;
    pthread_mutex_unlock(&g_usb_lock);
}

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

int razer_list_devices(RazerDeviceInfo *out_list, int max_count) {
    if (!out_list || max_count <= 0) return 0;

    CFMutableDictionaryRef matching = IOServiceMatching(kIOUSBDeviceClassName);
    if (!matching) return 0;

    io_iterator_t iter = 0;
    kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iter);
    if (kr != KERN_SUCCESS || !iter) return 0;

    int found = 0;
    io_service_t service;
    while ((service = IOIteratorNext(iter)) != 0 && found < max_count) {
        char usbName[96] = {0};
        read_usb_product_name(service, usbName, sizeof(usbName));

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

        UInt16 vid = 0, pid = 0;
        (*dev)->GetDeviceVendor(dev, &vid);
        (*dev)->GetDeviceProduct(dev, &pid);
        (*dev)->Release(dev);

        if (vid != RAZER_VENDOR_ID) continue;
        if (is_known_non_mouse_pid(pid)) continue;
        // Accept catalog PIDs OR generic Razer mouse PID range (0x0001..0x00FF)
        if (!find_catalog_spec(pid) && (pid == 0 || pid > 0x00FF)) continue;

        RazerDeviceInfo info;
        memset(&info, 0, sizeof(info));
        RazerMouseSpec spec = make_spec_for_device(pid, usbName, info.name, sizeof(info.name));
        info.product_id = pid;
        info.connection_type = spec.conn;
        info.max_dpi = spec.max_dpi;
        info.max_poll_rate = spec.max_poll_rate;
        info.capabilities = spec.caps;
        out_list[found++] = info;
    }
    IOObjectRelease(iter);
    return found;
}

static IOUSBDeviceInterface **acquire_razer_device(RazerMouseSpec *out_spec, char *out_name, size_t name_len) {
    CFMutableDictionaryRef matching = IOServiceMatching(kIOUSBDeviceClassName);
    if (!matching) return NULL;

    io_iterator_t iter = 0;
    kern_return_t kr = IOServiceGetMatchingServices(kIOMainPortDefault, matching, &iter);
    if (kr != KERN_SUCCESS || !iter) return NULL;

    IOUSBDeviceInterface **bestDev = NULL;
    RazerMouseSpec bestSpec;
    memset(&bestSpec, 0, sizeof(bestSpec));
    char bestName[96] = {0};

    io_service_t service;
    while ((service = IOIteratorNext(iter)) != 0) {
        char usbName[96] = {0};
        read_usb_product_name(service, usbName, sizeof(usbName));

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

        UInt16 vid = 0, pid = 0;
        (*dev)->GetDeviceVendor(dev, &vid);
        (*dev)->GetDeviceProduct(dev, &pid);

        if (vid != RAZER_VENDOR_ID || is_known_non_mouse_pid(pid) || (!find_catalog_spec(pid) && (pid == 0 || pid > 0x00FF))) {
            (*dev)->Release(dev);
            continue;
        }

        char candidateName[96] = {0};
        RazerMouseSpec spec = make_spec_for_device(pid, usbName, candidateName, sizeof(candidateName));

        bool isPreferred = (g_preferred_pid != 0 && pid == g_preferred_pid);
        bool take = false;
        if (!bestDev) {
            take = true;
        } else if (isPreferred) {
            take = true;
        } else if (g_preferred_pid == 0 && spec.conn == RAZER_CONN_WIRED && bestSpec.conn != RAZER_CONN_WIRED) {
            // Auto-prefer wired USB cable over wireless dongle when both are plugged in
            take = true;
        }

        if (take) {
            if (bestDev) (*bestDev)->Release(bestDev);
            bestDev = dev;
            bestSpec = spec;
            snprintf(bestName, sizeof(bestName), "%s", candidateName);
            if (isPreferred) break;
        } else {
            (*dev)->Release(dev);
        }
    }
    IOObjectRelease(iter);

    if (!bestDev) return NULL;

    kr = (*bestDev)->USBDeviceOpen(bestDev);
    if (kr != kIOReturnSuccess) {
        (*bestDev)->Release(bestDev);
        return NULL;
    }

    if (out_spec) *out_spec = bestSpec;
    if (out_name && name_len > 0) snprintf(out_name, name_len, "%s", bestName);
    return bestDev;
}

static void release_razer_device(IOUSBDeviceInterface **dev) {
    if (!dev) return;
    (*dev)->USBDeviceClose(dev);
    (*dev)->Release(dev);
}

static bool send_report(IOUSBDeviceInterface **dev, uint32_t wait_us, RazerReport *req, RazerReport *resp) {
    req->crc = calc_crc(req);
    uint32_t delay = (wait_us < 1000) ? 1000 : wait_us;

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

        usleep(delay);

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
            usleep(40000);
            continue;
        }

        if (resp) *resp = tmp;
        return (tmp.status == 0x02 || tmp.status == 0x00);
    }
    return false;
}

static int read_zone_brightness(IOUSBDeviceInterface **dev, const RazerMouseSpec *spec, uint8_t led_id) {
    RazerReport req = make_report(spec->tx_led, 0x0F, 0x84, 0x03);
    req.arguments[0] = RAZER_VARSTORE;
    req.arguments[1] = led_id;
    RazerReport resp;
    if (send_report(dev, spec->wait_us, &req, &resp) && resp.status == 0x02) {
        int pct = (int)((resp.arguments[2] * 100 + 127) / 255);
        return pct > 100 ? 100 : pct;
    }
    return -1;
}

static uint16_t decode_poll_v1(uint8_t code) {
    switch (code) {
        case 0x01: return 1000;
        case 0x02: return 500;
        case 0x08: return 125;
        default:   return 1000;
    }
}

static uint16_t decode_poll_v2(uint8_t code) {
    switch (code) {
        case 0x01: return 8000;
        case 0x02: return 4000;
        case 0x04: return 2000;
        case 0x08: return 1000;
        case 0x10: return 500;
        case 0x40: return 125;
        default:   return 1000;
    }
}

bool razer_read_battery(int *out_percent, bool *out_charging, RazerConnectionType *out_conn) {
    pthread_mutex_lock(&g_usb_lock);
    RazerMouseSpec spec;
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, NULL, 0);
    if (!dev) {
        pthread_mutex_unlock(&g_usb_lock);
        if (out_conn) *out_conn = RAZER_CONN_NONE;
        if (out_percent) *out_percent = -1;
        if (out_charging) *out_charging = false;
        return false;
    }

    if (!(spec.caps & RAZER_CAP_BATTERY)) {
        release_razer_device(dev);
        pthread_mutex_unlock(&g_usb_lock);
        if (out_conn) *out_conn = spec.conn;
        if (out_percent) *out_percent = -1;
        if (out_charging) *out_charging = false;
        return true;
    }

    RazerReport req = make_report(spec.tx_ctrl, 0x07, 0x80, 0x02);
    RazerReport resp;
    bool okBatt = send_report(dev, spec.wait_us, &req, &resp);
    int pct = -1;
    if (okBatt && resp.status == 0x02) {
        int raw = resp.arguments[1];
        pct = (int)((raw * 100 + 127) / 255);
        if (pct > 100) pct = 100;
        if (pct < 0) pct = 0;
    }

    bool charging = false;
    if (spec.caps & RAZER_CAP_CHARGING) {
        req = make_report(spec.tx_ctrl, 0x07, 0x84, 0x02);
        if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
            charging = (resp.arguments[1] == 1);
        }
    }

    release_razer_device(dev);
    pthread_mutex_unlock(&g_usb_lock);

    if (out_conn) *out_conn = spec.conn;
    if (out_percent) *out_percent = pct;
    if (out_charging) *out_charging = charging;
    return okBatt;
}

bool razer_read_dpi_fast(uint16_t *out_dpi_x, uint16_t *out_dpi_y,
                         uint8_t *out_active_stage, uint8_t *out_stage_count,
                         uint16_t out_stages_x[5]) {
    pthread_mutex_lock(&g_usb_lock);
    RazerMouseSpec spec;
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, NULL, 0);
    if (!dev) {
        pthread_mutex_unlock(&g_usb_lock);
        return false;
    }

    RazerReport req, resp;
    uint16_t dx = 0, dy = 0;

    req = make_report(spec.tx_ctrl, 0x04, 0x85, 0x07);
    req.arguments[0] = 0x00; // NOSTORE = live active sensor DPI
    bool okDpi = send_report(dev, spec.wait_us, &req, &resp);
    if (okDpi && resp.status == 0x02) {
        dx = ((uint16_t)resp.arguments[1] << 8) | resp.arguments[2];
        dy = ((uint16_t)resp.arguments[3] << 8) | resp.arguments[4];
    }
    if (dx < 100) {
        req = make_report(spec.tx_ctrl, 0x04, 0x85, 0x07);
        req.arguments[0] = RAZER_VARSTORE;
        okDpi = send_report(dev, spec.wait_us, &req, &resp);
        if (okDpi && resp.status == 0x02) {
            dx = ((uint16_t)resp.arguments[1] << 8) | resp.arguments[2];
            dy = ((uint16_t)resp.arguments[3] << 8) | resp.arguments[4];
        }
    }

    uint8_t active_stage = 0, count = 0;
    uint16_t stages[5] = {0};
    bool okStages = false;
    if (spec.caps & RAZER_CAP_DPI_STAGES) {
        for (uint8_t store = 0; store <= 1 && !okStages; store++) {
            req = make_report(spec.tx_ctrl, 0x04, 0x86, 0x26);
            req.arguments[0] = store;
            if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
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
    }

    release_razer_device(dev);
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

bool razer_read_state(RazerDeviceState *out_state) {
    if (!out_state) return false;
    memset(out_state, 0, sizeof(*out_state));
    out_state->battery_percent = -1;
    out_state->brightness_scroll = -1;
    out_state->brightness_logo = -1;
    out_state->brightness_backlight = -1;
    out_state->brightness_left = -1;
    out_state->brightness_right = -1;

    pthread_mutex_lock(&g_usb_lock);
    RazerMouseSpec spec;
    char devName[96] = {0};
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, devName, sizeof(devName));
    if (!dev) {
        pthread_mutex_unlock(&g_usb_lock);
        return false;
    }

    out_state->connected = true;
    out_state->info.product_id = spec.pid;
    snprintf(out_state->info.name, sizeof(out_state->info.name), "%s", devName);
    out_state->info.connection_type = spec.conn;
    out_state->info.max_dpi = spec.max_dpi;
    out_state->info.max_poll_rate = spec.max_poll_rate;
    out_state->info.capabilities = spec.caps;

    RazerReport req, resp;

    // 1. Battery & Charging (wireless models only)
    if (spec.caps & RAZER_CAP_BATTERY) {
        req = make_report(spec.tx_ctrl, 0x07, 0x80, 0x02);
        if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
            int raw = resp.arguments[1];
            out_state->battery_percent = (raw * 100 + 127) / 255;
            if (out_state->battery_percent > 100) out_state->battery_percent = 100;
        }
    }
    if (spec.caps & RAZER_CAP_CHARGING) {
        req = make_report(spec.tx_ctrl, 0x07, 0x84, 0x02);
        if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
            out_state->is_charging = (resp.arguments[1] == 1);
        }
    }

    // 2. Firmware version
    req = make_report(spec.tx_ctrl, 0x00, 0x81, 0x02);
    if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
        out_state->fw_major = resp.arguments[0];
        out_state->fw_minor = resp.arguments[1];
    }

    // 3. Active DPI X/Y (NOSTORE first, fallback VARSTORE)
    req = make_report(spec.tx_ctrl, 0x04, 0x85, 0x07);
    req.arguments[0] = 0x00;
    if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
        out_state->dpi_x = ((uint16_t)resp.arguments[1] << 8) | resp.arguments[2];
        out_state->dpi_y = ((uint16_t)resp.arguments[3] << 8) | resp.arguments[4];
    }
    if (out_state->dpi_x < 100) {
        req = make_report(spec.tx_ctrl, 0x04, 0x85, 0x07);
        req.arguments[0] = RAZER_VARSTORE;
        if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
            out_state->dpi_x = ((uint16_t)resp.arguments[1] << 8) | resp.arguments[2];
            out_state->dpi_y = ((uint16_t)resp.arguments[3] << 8) | resp.arguments[4];
        }
    }

    // 4. On-board DPI Stages
    if (spec.caps & RAZER_CAP_DPI_STAGES) {
        req = make_report(spec.tx_ctrl, 0x04, 0x86, 0x26);
        req.arguments[0] = RAZER_VARSTORE;
        if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
            uint8_t active = resp.arguments[1];
            uint8_t count = resp.arguments[2];
            if (count >= 1 && count <= 5) {
                out_state->stage_count = count;
                out_state->active_stage = (active >= 1 && active <= count) ? (active - 1) : 0;
                int offset = 3;
                for (uint8_t i = 0; i < count; i++) {
                    out_state->stage_dpi_x[i] = ((uint16_t)resp.arguments[offset + 1] << 8) | resp.arguments[offset + 2];
                    out_state->stage_dpi_y[i] = ((uint16_t)resp.arguments[offset + 3] << 8) | resp.arguments[offset + 4];
                    offset += 7;
                }
            }
        }
    }

    // 5. Polling rate (v2 for 8K/4K/2K models, v1 for standard 1000Hz models)
    if (spec.caps & RAZER_CAP_POLL_V2) {
        req = make_report(spec.tx_ctrl, 0x00, 0xC0, 0x01);
        if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
            out_state->polling_rate = decode_poll_v2(resp.arguments[1]);
        }
    } else {
        req = make_report(spec.tx_ctrl, 0x00, 0x85, 0x01);
        if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
            out_state->polling_rate = decode_poll_v1(resp.arguments[0]);
        }
    }

    // 6. Wireless idle sleep & low-battery threshold
    if (spec.caps & RAZER_CAP_IDLE_TIME) {
        req = make_report(spec.tx_ctrl, 0x07, 0x83, 0x02);
        if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
            out_state->idle_seconds = ((uint16_t)resp.arguments[0] << 8) | resp.arguments[1];
        }
    }
    if (spec.caps & RAZER_CAP_LOW_BATT) {
        req = make_report(spec.tx_ctrl, 0x07, 0x81, 0x01);
        if (send_report(dev, spec.wait_us, &req, &resp) && resp.status == 0x02) {
            int pct = (resp.arguments[0] * 100 + 127) / 255;
            if (pct < 5) pct = 5;
            if (pct > 25) pct = 25;
            out_state->low_battery_percent = pct;
        }
    }

    // 7. Zone brightnesses (only poll zones physically present on this model)
    if (spec.caps & RAZER_CAP_LED_SCROLL)    out_state->brightness_scroll    = read_zone_brightness(dev, &spec, RAZER_LED_SCROLL_WHEEL);
    if (spec.caps & RAZER_CAP_LED_LOGO)      out_state->brightness_logo      = read_zone_brightness(dev, &spec, RAZER_LED_LOGO);
    if (spec.caps & RAZER_CAP_LED_BACKLIGHT) out_state->brightness_backlight = read_zone_brightness(dev, &spec, RAZER_LED_BACKLIGHT);
    if (spec.caps & RAZER_CAP_LED_LEFT)      out_state->brightness_left      = read_zone_brightness(dev, &spec, RAZER_LED_LEFT_SIDE);
    if (spec.caps & RAZER_CAP_LED_RIGHT)     out_state->brightness_right     = read_zone_brightness(dev, &spec, RAZER_LED_RIGHT_SIDE);

    release_razer_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return true;
}

bool razer_set_dpi(uint16_t dpi_x, uint16_t dpi_y) {
    pthread_mutex_lock(&g_usb_lock);
    RazerMouseSpec spec;
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, NULL, 0);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    if (dpi_x < 100) dpi_x = 100;
    if (dpi_x > spec.max_dpi) dpi_x = spec.max_dpi;
    if (dpi_y < 100) dpi_y = 100;
    if (dpi_y > spec.max_dpi) dpi_y = spec.max_dpi;

    RazerReport req = make_report(spec.tx_ctrl, 0x04, 0x05, 0x07);
    req.arguments[0] = RAZER_VARSTORE;
    req.arguments[1] = (dpi_x >> 8) & 0xFF;
    req.arguments[2] = dpi_x & 0xFF;
    req.arguments[3] = (dpi_y >> 8) & 0xFF;
    req.arguments[4] = dpi_y & 0xFF;
    req.arguments[5] = 0x00;
    req.arguments[6] = 0x00;

    RazerReport resp;
    bool ok = send_report(dev, spec.wait_us, &req, &resp);
    release_razer_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

bool razer_set_dpi_stages(uint8_t count, uint8_t active_stage, const uint16_t *dpi_x, const uint16_t *dpi_y) {
    if (!dpi_x || !dpi_y || count < 1 || count > 5) return false;
    if (active_stage >= count) active_stage = 0;

    pthread_mutex_lock(&g_usb_lock);
    RazerMouseSpec spec;
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, NULL, 0);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    bool ok = true;
    if (spec.caps & RAZER_CAP_DPI_STAGES) {
        RazerReport req = make_report(spec.tx_ctrl, 0x04, 0x06, 0x26);
        req.arguments[0] = RAZER_VARSTORE;
        req.arguments[1] = active_stage + 1; // 1-based in Razer firmware
        req.arguments[2] = count;

        int offset = 3;
        for (uint8_t i = 0; i < count; i++) {
            uint16_t x = dpi_x[i] < 100 ? 100 : (dpi_x[i] > spec.max_dpi ? spec.max_dpi : dpi_x[i]);
            uint16_t y = dpi_y[i] < 100 ? 100 : (dpi_y[i] > spec.max_dpi ? spec.max_dpi : dpi_y[i]);
            req.arguments[offset++] = i;
            req.arguments[offset++] = (x >> 8) & 0xFF;
            req.arguments[offset++] = x & 0xFF;
            req.arguments[offset++] = (y >> 8) & 0xFF;
            req.arguments[offset++] = y & 0xFF;
            req.arguments[offset++] = 0x00;
            req.arguments[offset++] = 0x00;
        }
        RazerReport resp;
        ok = send_report(dev, spec.wait_us, &req, &resp);
    }

    // Apply active DPI immediately
    RazerReport dpiReq = make_report(spec.tx_ctrl, 0x04, 0x05, 0x07);
    uint16_t ax = dpi_x[active_stage] > spec.max_dpi ? spec.max_dpi : dpi_x[active_stage];
    uint16_t ay = dpi_y[active_stage] > spec.max_dpi ? spec.max_dpi : dpi_y[active_stage];
    dpiReq.arguments[0] = RAZER_VARSTORE;
    dpiReq.arguments[1] = (ax >> 8) & 0xFF;
    dpiReq.arguments[2] = ax & 0xFF;
    dpiReq.arguments[3] = (ay >> 8) & 0xFF;
    dpiReq.arguments[4] = ay & 0xFF;
    RazerReport resp;
    send_report(dev, spec.wait_us, &dpiReq, &resp);

    release_razer_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

bool razer_set_polling_rate(uint16_t hz) {
    pthread_mutex_lock(&g_usb_lock);
    RazerMouseSpec spec;
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, NULL, 0);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    RazerReport req, resp;
    bool ok = false;
    if (spec.caps & RAZER_CAP_POLL_V2) {
        uint8_t code = 0x08; // 1000Hz
        if (hz >= 8000) code = 0x01;
        else if (hz >= 4000) code = 0x02;
        else if (hz >= 2000) code = 0x04;
        else if (hz >= 1000) code = 0x08;
        else if (hz >= 500)  code = 0x10;
        else code = 0x40;
        // OpenRazer sends poll_rate2 with both 0x00 (live) and 0x01 (varstore)
        req = make_report(spec.tx_ctrl, 0x00, 0x40, 0x02);
        req.arguments[0] = 0x00;
        req.arguments[1] = code;
        ok = send_report(dev, spec.wait_us, &req, &resp);

        req = make_report(spec.tx_ctrl, 0x00, 0x40, 0x02);
        req.arguments[0] = RAZER_VARSTORE;
        req.arguments[1] = code;
        ok = send_report(dev, spec.wait_us, &req, &resp) || ok;
    } else {
        uint8_t code = 0x01; // 1000Hz
        if (hz <= 125) code = 0x08;
        else if (hz <= 500) code = 0x02;
        else code = 0x01;
        req = make_report(spec.tx_ctrl, 0x00, 0x05, 0x01);
        req.arguments[0] = code;
        ok = send_report(dev, spec.wait_us, &req, &resp);
    }

    release_razer_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

static int collect_model_led_zones(const RazerMouseSpec *spec, uint8_t out_zones[5]) {
    int n = 0;
    if (spec->caps & RAZER_CAP_LED_SCROLL)    out_zones[n++] = RAZER_LED_SCROLL_WHEEL;
    if (spec->caps & RAZER_CAP_LED_LOGO)      out_zones[n++] = RAZER_LED_LOGO;
    if (spec->caps & RAZER_CAP_LED_BACKLIGHT) out_zones[n++] = RAZER_LED_BACKLIGHT;
    if (spec->caps & RAZER_CAP_LED_LEFT)      out_zones[n++] = RAZER_LED_LEFT_SIDE;
    if (spec->caps & RAZER_CAP_LED_RIGHT)     out_zones[n++] = RAZER_LED_RIGHT_SIDE;
    return n;
}

static bool send_zone_brightness(IOUSBDeviceInterface **dev, const RazerMouseSpec *spec, uint8_t led_id, uint8_t raw_val) {
    RazerReport req = make_report(spec->tx_led, 0x0F, 0x04, 0x03);
    req.arguments[0] = RAZER_VARSTORE;
    req.arguments[1] = led_id;
    req.arguments[2] = raw_val;
    RazerReport resp;
    return send_report(dev, spec->wait_us, &req, &resp);
}

bool razer_set_brightness(uint8_t led_id, uint8_t percent) {
    if (percent > 100) percent = 100;
    uint8_t raw = (uint8_t)((percent * 255 + 50) / 100);

    pthread_mutex_lock(&g_usb_lock);
    RazerMouseSpec spec;
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, NULL, 0);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    bool ok = true;
    if (led_id == RAZER_LED_ALL_ZONES) {
        uint8_t zones[5];
        int count = collect_model_led_zones(&spec, zones);
        for (int i = 0; i < count; i++) {
            ok = send_zone_brightness(dev, &spec, zones[i], raw) && ok;
        }
    } else {
        ok = send_zone_brightness(dev, &spec, led_id, raw);
    }

    release_razer_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

static bool send_zone_effect(IOUSBDeviceInterface **dev, const RazerMouseSpec *spec, uint8_t led_id,
                             RazerLightingEffect effect,
                             uint8_t r1, uint8_t g1, uint8_t b1,
                             uint8_t r2, uint8_t g2, uint8_t b2,
                             uint8_t speed_or_dir) {
    RazerReport req;
    switch (effect) {
        case RAZER_EFFECT_OFF:
            req = make_report(spec->tx_led, 0x0F, 0x02, 0x06);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x00;
            break;

        case RAZER_EFFECT_STATIC:
            req = make_report(spec->tx_led, 0x0F, 0x02, 0x09);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x01;
            req.arguments[5] = 0x01;
            req.arguments[6] = r1;
            req.arguments[7] = g1;
            req.arguments[8] = b1;
            break;

        case RAZER_EFFECT_SPECTRUM:
            req = make_report(spec->tx_led, 0x0F, 0x02, 0x06);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x03;
            break;

        case RAZER_EFFECT_BREATHING_SINGLE:
            req = make_report(spec->tx_led, 0x0F, 0x02, 0x09);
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
            req = make_report(spec->tx_led, 0x0F, 0x02, 0x0C);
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
            req = make_report(spec->tx_led, 0x0F, 0x02, 0x06);
            req.arguments[0] = RAZER_VARSTORE;
            req.arguments[1] = led_id;
            req.arguments[2] = 0x02;
            break;

        case RAZER_EFFECT_REACTIVE: {
            uint8_t spd = speed_or_dir;
            if (spd < 1) spd = 1;
            if (spd > 4) spd = 4;
            req = make_report(spec->tx_led, 0x0F, 0x02, 0x09);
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
            if (led_id == RAZER_LED_LEFT_SIDE || led_id == RAZER_LED_RIGHT_SIDE || led_id == RAZER_LED_BACKLIGHT) {
                uint8_t dir = (speed_or_dir == 2) ? 0x02 : 0x01;
                req = make_report(spec->tx_led, 0x0F, 0x02, 0x06);
                req.arguments[0] = RAZER_VARSTORE;
                req.arguments[1] = led_id;
                req.arguments[2] = 0x04;
                req.arguments[3] = dir;
                req.arguments[4] = 0x28;
            } else {
                req = make_report(spec->tx_led, 0x0F, 0x02, 0x06);
                req.arguments[0] = RAZER_VARSTORE;
                req.arguments[1] = led_id;
                req.arguments[2] = 0x03; // Spectrum sync on single-LED zones
            }
            break;
        }
    }

    RazerReport resp;
    return send_report(dev, spec->wait_us, &req, &resp);
}

bool razer_set_effect(uint8_t led_id, RazerLightingEffect effect,
                      uint8_t r1, uint8_t g1, uint8_t b1,
                      uint8_t r2, uint8_t g2, uint8_t b2,
                      uint8_t speed_or_dir) {
    pthread_mutex_lock(&g_usb_lock);
    RazerMouseSpec spec;
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, NULL, 0);
    if (!dev) { pthread_mutex_unlock(&g_usb_lock); return false; }

    bool ok = true;
    if (led_id == RAZER_LED_ALL_ZONES) {
        uint8_t zones[5];
        int count = collect_model_led_zones(&spec, zones);
        for (int i = 0; i < count; i++) {
            ok = send_zone_effect(dev, &spec, zones[i], effect, r1, g1, b1, r2, g2, b2, speed_or_dir) && ok;
        }
    } else {
        ok = send_zone_effect(dev, &spec, led_id, effect, r1, g1, b1, r2, g2, b2, speed_or_dir);
    }

    release_razer_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

bool razer_set_idle_time(uint16_t seconds) {
    if (seconds < 60) seconds = 60;
    if (seconds > 900) seconds = 900;

    pthread_mutex_lock(&g_usb_lock);
    RazerMouseSpec spec;
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, NULL, 0);
    if (!dev || !(spec.caps & RAZER_CAP_IDLE_TIME)) {
        if (dev) release_razer_device(dev);
        pthread_mutex_unlock(&g_usb_lock);
        return false;
    }

    RazerReport req = make_report(spec.tx_ctrl, 0x07, 0x03, 0x02);
    req.arguments[0] = (seconds >> 8) & 0xFF;
    req.arguments[1] = seconds & 0xFF;
    RazerReport resp;
    bool ok = send_report(dev, spec.wait_us, &req, &resp);

    release_razer_device(dev);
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
    RazerMouseSpec spec;
    IOUSBDeviceInterface **dev = acquire_razer_device(&spec, NULL, 0);
    if (!dev || !(spec.caps & RAZER_CAP_LOW_BATT)) {
        if (dev) release_razer_device(dev);
        pthread_mutex_unlock(&g_usb_lock);
        return false;
    }

    RazerReport req = make_report(spec.tx_ctrl, 0x07, 0x01, 0x01);
    req.arguments[0] = raw;
    RazerReport resp;
    bool ok = send_report(dev, spec.wait_us, &req, &resp);

    release_razer_device(dev);
    pthread_mutex_unlock(&g_usb_lock);
    return ok;
}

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
