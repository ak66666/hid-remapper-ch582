extern "C" {
#include "CH58x_common.h"
}

#include "usb_device.h"
#include "usb_host.h"
#include "remapper.h"
#include "config.h"
#include "globals.h"
#include "platform.h"

void platform_init_timer();
void platform_load_config();

extern "C" bool send_report(uint8_t interface, const uint8_t* report, uint16_t len) {
    return usb2_send_report(interface, report, len);
}

int main() {
    SetSysClock(CLK_SOURCE_PLL_60MHz);

    platform_init_timer();
    set_mapping_from_config();
    platform_load_config();

    usb2_device_init(); // Male USB-A (PB12/PB13) -> PC
    usb1_host_init();   // Female USB-A (PB10/PB11) -> Keyboard/Mouse

    uint64_t last_sof_us = get_time();

    while (1) {
        usb1_host_task();
        usb2_device_poll();

        uint64_t now = get_time();
        if (now - last_sof_us >= 1000) {
            last_sof_us = now;
            process_mapping(true);

        }
    }
}
