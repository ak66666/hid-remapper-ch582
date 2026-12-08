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
extern "C" {
#include "CH58x_common.h"
}

int main() {
    SetSysClock(CLK_SOURCE_PLL_60MHz);

    // Enable USB2 clock & internal 1.5k pull-up on PB13 (U2D+)
    sys_safe_access_enable();
    R8_SLP_CLK_OFF1 &= ~RB_SLP_CLK_USB2;
    sys_safe_access_disable();

    R16_PIN_ALTERNATE |= RB_PIN_USB2_IE;
    GPIOB_ModeCfg(GPIO_Pin_12 | GPIO_Pin_13, GPIO_ModeIN_Floating);

    R8_USB2_CTRL = RB_UC_DEV_PU_EN | RB_UC_INT_BUSY | RB_UC_DMA_EN;
    R8_U2DEV_CTRL = RB_UD_PD_DIS | RB_UD_PORT_EN;

    while (1) {
        DelayMs(100);
    }
}
