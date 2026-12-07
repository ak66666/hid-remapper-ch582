// src/usb_device.h
#pragma once
#include <cstdint>

void usb2_device_init();
void usb2_device_poll();
bool usb2_send_report(uint8_t interface, const uint8_t* report, uint16_t len);
