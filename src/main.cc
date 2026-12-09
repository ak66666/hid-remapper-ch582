#include "usb_device.h"
#include "usb_host.h"
#include "remapper.h"
#include "config.h"
#include "globals.h"
#include "platform.h"

extern "C" {
#include "CH58x_common.h"
}
#undef min
#undef max

void platform_init_timer();
void platform_load_config();

static bool do_send_report(uint8_t interface, const uint8_t* report_with_id, uint8_t len) {
    return usb2_send_report(interface, report_with_id, len);
}

int main() {
    SetSysClock(CLK_SOURCE_PLL_60MHz);
    __asm__ volatile("csrci 0x804, 0x04");


    // Set descriptor index BEFORE usb2_device_init() so Config & Report descriptor lengths always match!
    our_descriptor_number = 1;
    usb2_device_init();
    platform_init_timer();

    // Let Windows finish USB enumeration immediately
    uint64_t t0 = get_time();
    while (get_time() - t0 < 500000) {
        usb2_device_poll();
    }

    our_descriptor_number = 1;
    parse_our_descriptor();
    usb2_device_poll();
    set_mapping_from_config();
    usb2_device_poll();
    platform_load_config();
    usb2_device_poll();
    parse_our_descriptor();
    usb2_device_poll();
    set_mapping_from_config();

    usb1_host_init();

    uint64_t last_sof_us = get_time();

    while (1) {
        usb1_host_task();
        usb2_device_poll();

        uint64_t now = get_time();
        if (now - last_sof_us >= 1000) {
            last_sof_us = now;
            sof_callback();
        }

        bool new_report = false;
        bool tick = false;
        read_report(&new_report, &tick);
        if (new_report || tick) {
            process_mapping(tick);
        }

        send_report(do_send_report);
        send_monitor_report(do_send_report);
    }
}
