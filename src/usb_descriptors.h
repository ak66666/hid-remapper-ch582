#pragma once

#include <cstdint>
#include <cstring>
#include "our_descriptor.h"
#include "globals.h"

// Exact 2-interface layout matching upstream jfedor2/hid-remapper
enum {
    ITF_NUM_HID_MAIN = 0, // Keyboard + Mouse + Consumer Control (our_descriptors)
    ITF_NUM_WEBHID = 1,   // Config (Report ID 100) + Monitor (Report ID 101)
    ITF_NUM_TOTAL = 2
};

#define EP_HID_MAIN_IN    0x81
#define EP_HID_MAIN_OUT   0x01
#define EP_WEBHID_IN      0x82

static const uint8_t USB2_DeviceDescriptor[] = {
    0x12,       // bLength
    0x01,       // bDescriptorType (Device)
    0x00, 0x02, // bcdUSB 2.00
    0x00,       // bDeviceClass
    0x00,       // bDeviceSubClass
    0x00,       // bDeviceProtocol
    0x40,       // bMaxPacketSize0 (64 bytes)
    0xFE, 0xCA, // idVendor  (0xCAFE)
    0x02, 0x00, // idProduct (0x0002)
    0x03, 0x01, // bcdDevice 1.03 (forces fresh Windows descriptor read)
    0x01,       // iManufacturer
    0x02,       // iProduct
    0x03,       // iSerialNumber
    0x01        // bNumConfigurations
};

// Total Configuration Descriptor size: 9 + (9+9+7+7) + (9+9+7) = 66 bytes
static constexpr uint16_t CONFIG_DESC_TOTAL_LEN = 66;

static inline const uint8_t* get_usb2_config_descriptor(uint16_t* out_len) {
    static uint8_t cfg[CONFIG_DESC_TOTAL_LEN];
    uint16_t main_desc_len = our_descriptors[our_descriptor_number].descriptor_length;
    uint16_t webhid_desc_len = config_report_descriptor_length;

    const uint8_t template_cfg[CONFIG_DESC_TOTAL_LEN] = {
        // Configuration Descriptor (9 bytes)
        0x09, 0x02,
        (uint8_t)(CONFIG_DESC_TOTAL_LEN & 0xFF), (uint8_t)(CONFIG_DESC_TOTAL_LEN >> 8),
        ITF_NUM_TOTAL, // bNumInterfaces = 2
        0x01,          // bConfigurationValue
        0x00,          // iConfiguration
        0xA0,          // bmAttributes (Bus Powered, Remote Wakeup)
        0xFA,          // MaxPower (500 mA)

        // --- Interface 0: Main Composite HID (Keyboard/Mouse/Consumer) ---
        0x09, 0x04, ITF_NUM_HID_MAIN, 0x00, 0x02, 0x03, 0x00, 0x00, 0x00,
        // HID Descriptor (9 bytes) - bytes 25..26 patched below
        0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, 0x00, 0x00,
        // Endpoint 1 IN (Interrupt)
        0x07, 0x05, EP_HID_MAIN_IN, 0x03, 0x40, 0x00, 0x01,
        // Endpoint 1 OUT (Interrupt)
        0x07, 0x05, EP_HID_MAIN_OUT, 0x03, 0x40, 0x00, 0x01,

        // --- Interface 1: WebHID Config & Monitor ---
        0x09, 0x04, ITF_NUM_WEBHID, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00,
        // HID Descriptor (9 bytes) - bytes 57..58 patched below
        0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, 0x00, 0x00,
        // Endpoint 2 IN (Interrupt - Monitor reports)
        0x07, 0x05, EP_WEBHID_IN, 0x03, 0x40, 0x00, 0x01
    };

    std::memcpy(cfg, template_cfg, CONFIG_DESC_TOTAL_LEN);

    cfg[25] = main_desc_len & 0xFF;
    cfg[26] = (main_desc_len >> 8) & 0xFF;

    cfg[57] = webhid_desc_len & 0xFF;
    cfg[58] = (webhid_desc_len >> 8) & 0xFF;

    *out_len = CONFIG_DESC_TOTAL_LEN;
    return cfg;
}

static const uint8_t USB_StringLangID[] = { 0x04, 0x03, 0x09, 0x04 };
static const uint8_t USB_StringManufacturer[] = {
    16, 0x03, 'j',0, 'f',0, 'e',0, 'd',0, 'o',0, 'r',0, '2',0
};
static const uint8_t USB_StringProduct[] = {
    38, 0x03, 'H',0, 'I',0, 'D',0, ' ',0, 'R',0, 'e',0, 'm',0, 'a',0, 'p',0, 'p',0, 'e',0, 'r',0, ' ',0, 'C',0, 'H',0, '5',0, '8',0, '2',0
};
static const uint8_t USB_StringSerial[] = {
    18, 0x03, 'C',0, 'H',0, '5',0, '8',0, '2',0, 'F',0, '0',0, '1',0
};
