#include <cstring>

#include "usb_device.h"
#include "usb_descriptors.h"
#include "our_descriptor.h"
#include "config.h"
#include "globals.h"

extern "C" {
#include "CH58x_common.h"
}
#undef min
#undef max

__attribute__((aligned(4))) static uint8_t ep0_buf[64 + 64];
__attribute__((aligned(4))) static uint8_t ep1_buf[64 + 64];
__attribute__((aligned(4))) static uint8_t ep2_buf[64];
__attribute__((aligned(4))) static uint8_t ep3_buf[64];

static volatile bool ep1_busy = false;
static volatile bool ep2_busy = false;
static uint8_t dev_addr = 0;
static uint8_t setup_req = 0;
static uint8_t setup_type = 0;
static uint16_t setup_value = 0;
static uint16_t setup_len = 0;
static uint16_t setup_index = 0;
static const uint8_t* desc_ptr = nullptr;

void usb2_device_init() {
    // Route primary USB transceiver to PB10 (UD-) and PB11 (UD+)
    R16_PIN_ALTERNATE |= RB_PIN_USB_IE;
    GPIOB_ModeCfg(GPIO_Pin_10 | GPIO_Pin_11, GPIO_ModeIN_Floating);

    R8_USB_CTRL = 0x00;
    R8_UEP4_1_MOD = RB_UEP1_TX_EN | RB_UEP1_RX_EN;
    R8_UEP2_3_MOD = RB_UEP2_TX_EN | RB_UEP3_TX_EN;

    R16_UEP0_DMA = (uint16_t)(uint32_t)ep0_buf;
    R16_UEP1_DMA = (uint16_t)(uint32_t)ep1_buf;
    R16_UEP2_DMA = (uint16_t)(uint32_t)ep2_buf;
    R16_UEP3_DMA = (uint16_t)(uint32_t)ep3_buf;

    R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
    R8_UEP1_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
    R8_UEP2_CTRL = UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
    R8_UEP3_CTRL = UEP_T_RES_NAK | RB_UEP_AUTO_TOG;

    R8_USB_DEV_AD = 0x00;
    R8_USB_CTRL = RB_UC_DEV_PU_EN | RB_UC_INT_BUSY | RB_UC_DMA_EN;
    R8_UDEV_CTRL = RB_UD_PD_DIS | RB_UD_PORT_EN;
    R8_USB_INT_FG = 0xFF;
    R8_USB_INT_EN = RB_UIE_SUSPEND | RB_UIE_TRANSFER | RB_UIE_BUS_RST;

}

bool usb2_send_report(uint8_t interface, const uint8_t* report, uint16_t len) {
    if (len > 64) return false;

    if (interface == ITF_NUM_HID_MAIN) {
        if (ep1_busy) return false;
        ep1_busy = true;
        std::memcpy(ep1_buf + 64, report, len);
        R8_UEP1_T_LEN = len;
        R8_UEP1_CTRL = (R8_UEP1_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_ACK;
        return true;
    } else if (interface == ITF_NUM_HID_EXTRA) {
        if (ep2_busy) return false;
        ep2_busy = true;
        std::memcpy(ep2_buf, report, len);
        R8_UEP2_T_LEN = len;
        R8_UEP2_CTRL = (R8_UEP2_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_ACK;
        return true;
    }
    return false;
}

static void usb1_device_service_events() {