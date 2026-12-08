#pragma once

#include <cstdint>
#include <cstring>
#include "our_descriptor.h"
#include "globals.h"

// Interface numbers on USB2 Device (PB12/PB13 -> PC)
enum {
    ITF_NUM_HID_MAIN = 0,   // Primary Mouse/Keyboard/Gamepad
    ITF_NUM_HID_EXTRA = 1,  // Consumer Control / System Power
    ITF_NUM_WEBHID = 2,     // WebHID Configurator Channel
    ITF_NUM_TOTAL = 3
};

// Endpoint assignments on USB2 Device
#define EP_HID_MAIN_IN    0x81
#define EP_HID_MAIN_OUT   0x01
#define EP_HID_EXTRA_IN   0x82
#define EP_WEBHID_IN      0x83

static const uint8_t USB2_DeviceDescriptor[] = {
    0x12,       // bLength
    0x01,       // bDescriptorType (Device)
    0x00, 0x02, // bcdUSB 2.00
    0x00,       // bDeviceClass
    0x00,       // bDeviceSubClass
    0x00,       // bDeviceProtocol
    0x40,       // bMaxPacketSize0 (64 bytes)
    0xFE, 0xCA, // idVendor  (0xCAFE)
    0x02, 0x00, // idProduct (0x0002 - HID Remapper)
    0x00, 0x01, // bcdDevice 1.00
    0x01,       // iManufacturer
    0x02,       // iProduct
    0x03,       // iSerialNumber
    0x01        // bNumConfigurations
};

// Consumer Control / System Control Descriptor for Interface 1
static const uint8_t ExtraHID_ReportDescriptor[] = {
    0x05, 0x0C,       // Usage Page (Consumer)
    0x09, 0x01,       // Usage (Consumer Control)
    0xA1, 0x01,       // Collection (Application)
    0x85, 0x01,       //   Report ID (1)
    0x19, 0x00,       //   Usage Minimum (0)
    0x2A, 0xFF, 0x03, //   Usage Maximum (0x03FF)
    0x15, 0x00,       //   Logical Minimum (0)
    0x26, 0xFF, 0x03, //   Logical Maximum (0x03FF)
    0x95, 0x01,       //   Report Count (1)
    0x75, 0x10,       //   Report Size (16)
    0x81, 0x00,       //   Input (Data, Array, Abs)
    0xC0              // End Collection
};

// WebHID Vendor Report Descriptor matching jfedor2/hid-remapper (Usage Page 0xFF00, Usage 0x20)
static const uint8_t WebHID_ReportDescriptor[] = {
    0x06, 0x00, 0xFF, // Usage Page (Vendor Defined 0xFF00)
    0x09, 0x20,       // Usage (0x20)
    0xA1, 0x01,       // Collection (Application)
    0x85, 0x01,       //   Report ID (1)
    0x09, 0x21,       //   Usage (0x21)
    0x15, 0x00,       //   Logical Minimum (0)
    0x26, 0xFF, 0x00, //   Logical Maximum (255)
    0x75, 0x08,       //   Report Size (8)
    0x95, 0x20,       //   Report Count (32)
    0xB1, 0x02,       //   Feature (Data, Var, Abs)
    0xC0              // End Collection
};

// Total Configuration Descriptor size: 9 + (9+9+7+7) + (9+9+7) + (9+9+7) = 91 bytes
static constexpr uint16_t CONFIG_DESC_TOTAL_LEN = 91;

static inline const uint8_t* get_usb2_config_descriptor(uint16_t* out_len) {
    static uint8_t cfg[CONFIG_DESC_TOTAL_LEN];
    uint16_t main_desc_len = our_descriptors[our_descriptor_number].descriptor_length;
    uint16_t extra_desc_len = sizeof(ExtraHID_ReportDescriptor);
    uint16_t webhid_desc_len = sizeof(WebHID_ReportDescriptor);

    const uint8_t template_cfg[CONFIG_DESC_TOTAL_LEN] = {
        // Configuration Descriptor (9 bytes)
        0x09, 0x02,
        (uint8_t)(CONFIG_DESC_TOTAL_LEN & 0xFF), (uint8_t)(CONFIG_DESC_TOTAL_LEN >> 8),
        ITF_NUM_TOTAL, // bNumInterfaces = 3
        0x01,          // bConfigurationValue
        0x00,          // iConfiguration
        0xA0,          // bmAttributes (Bus Powered, Remote Wakeup)
        0xFA,          // MaxPower (500 mA)

        // --- Interface 0: Main Composite HID (Keyboard/Mouse/Gamepad) ---
        0x09, 0x04, ITF_NUM_HID_MAIN, 0x00, 0x02, 0x03, 0x00, 0x00, 0x00,
        // HID Descriptor (9 bytes) - bytes 25..26 patched below
        0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, 0x00, 0x00,
        // Endpoint 1 IN (Interrupt)
        0x07, 0x05, EP_HID_MAIN_IN, 0x03, 0x40, 0x00, 0x01,
        // Endpoint 1 OUT (Interrupt - LEDs/Output reports)
        0x07, 0x05, EP_HID_MAIN_OUT, 0x03, 0x40, 0x00, 0x01,

        // --- Interface 1: Extra HID (Consumer Control) ---
        0x09, 0x04, ITF_NUM_HID_EXTRA, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00,
        // HID Descriptor (9 bytes) - bytes 57..58 patched below
        0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, 0x00, 0x00,
        // Endpoint 2 IN (Interrupt)
        0x07, 0x05, EP_HID_EXTRA_IN, 0x03, 0x40, 0x00, 0x01,

        // --- Interface 2: WebHID Configurator ---
        0x09, 0x04, ITF_NUM_WEBHID, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00,
        // HID Descriptor (9 bytes) - bytes 82..83 patched below
        0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, 0x00, 0x00,
        // Endpoint 3 IN (Interrupt)
        0x07, 0x05, EP_WEBHID_IN, 0x03, 0x40, 0x00, 0x0A
    };

    std::memcpy(cfg, template_cfg, CONFIG_DESC_TOTAL_LEN);

    // Patch wDescriptorLength fields in each HID descriptor
    cfg[25] = main_desc_len & 0xFF;
    cfg[26] = (main_desc_len >> 8) & 0xFF;

    cfg[57] = extra_desc_len & 0xFF;
    cfg[58] = (extra_desc_len >> 8) & 0xFF;

    cfg[82] = webhid_desc_len & 0xFF;
    cfg[83] = (webhid_desc_len >> 8) & 0xFF;

    *out_len = CONFIG_DESC_TOTAL_LEN;
    return cfg;
}

// USB String Descriptors (UTF-16LE)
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
