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

    our_descriptor_number = 2;
    usb2_device_init();
    platform_init_timer();

    // Stage 1 (0.0s - 1.0s): Pure USB enumeration (proves USB2_DeviceInit works)
    uint64_t t0 = get_time();
    while (get_time() - t0 < 1000000) {
        usb2_device_poll();
    }

    // Stage 2: parse_our_descriptor()
    parse_our_descriptor();

    // Stage 3: set_mapping_from_config()
    set_mapping_from_config();

    uint64_t last_sof_us = get_time();

    while (1) {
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
