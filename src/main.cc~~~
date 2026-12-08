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

    usb2_device_init(); // Male USB-A (PB10/PB11) -> PC
    platform_init_timer();

    while (1) {
        usb2_device_poll();
    }
}
