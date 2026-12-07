extern "C" {
#include "CH58x_common.h"
}

#include "usb_device.h"
#include "usb_host.h"
#include "remapper.h"
#include "config.h"
#include "globals.h"

// Forward declarations from platform_ch582.cc
void platform_init_timer();
void platform_load_config();

// Callback invoked by remapper.cc when a transformed HID report is ready to send to PC
extern "C" bool send_report(uint8_t interface, const uint8_t* report, uint16_t len) {
    return usb2_send_report(interface, report, len);
}

int main() {
    // Configure CH582F system clock to 60 MHz PLL
    SetSysClock(CLK_SOURCE_PLL_60MHz);

    platform_init_timer();
    set_mapping_from_config();
    platform_load_config();

    usb2_device_init(); // Male USB-A (PB12/PB13) -> PC
    usb1_host_init();   // Female USB-A (PB10/PB11) -> Keyboard/Mouse

    while (1) {
        usb1_host_task();
        usb2_device_poll();
        remapper_task();
    }
}
