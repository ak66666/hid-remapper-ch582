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
    R16_PIN_ALTERNATE |= RB_PIN_USB_IE;
    GPIOB_ModeCfg(GPIO_Pin_10 | GPIO_Pin_11, GPIO_ModeIN_Floating);

    // Reset USB SIE and clear FIFOs before configuring endpoints
    R8_USB_CTRL = RB_UC_RESET_SIE | RB_UC_CLR_ALL;
    DelayUs(10);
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
    uint8_t int_fg = R8_USB_INT_FG;
    if (int_fg == 0) return;
    uint8_t int_st = R8_USB_INT_ST;

    if (int_fg & RB_UIF_TRANSFER) {
        uint8_t token = int_st & MASK_UIS_TOKEN;
        uint8_t ep = int_st & MASK_UIS_ENDP;

        if (ep == 0) {
            if (token == UIS_TOKEN_SETUP) {
                auto* setup = reinterpret_cast<USB_SETUP_REQ*>(ep0_buf);
                setup_req = setup->bRequest;
                setup_type = setup->bRequestType;
                setup_value = setup->wValue;
                setup_len = setup->wLength;
                setup_index = setup->wIndex;

                uint16_t len = 0;
                bool stall = false;

                if ((setup_type & USB_REQ_TYP_MASK) == USB_REQ_TYP_STANDARD) {
                    switch (setup_req) {
                        case USB_GET_DESCRIPTOR: {
                            uint8_t desc_type = setup_value >> 8;
                            uint8_t desc_idx = setup_value & 0xFF;
                            desc_ptr = nullptr;

                            if (desc_type == USB_DESCR_TYP_DEVICE) {
                                desc_ptr = USB2_DeviceDescriptor;
                                len = sizeof(USB2_DeviceDescriptor);
                            } else if (desc_type == USB_DESCR_TYP_CONFIG) {
                                desc_ptr = get_usb2_config_descriptor(&len);
                            } else if (desc_type == USB_DESCR_TYP_STRING) {
                                switch (desc_idx) {
                                    case 0: desc_ptr = USB_StringLangID; len = sizeof(USB_StringLangID); break;
                                    case 1: desc_ptr = USB_StringManufacturer; len = sizeof(USB_StringManufacturer); break;
                                    case 2: desc_ptr = USB_StringProduct; len = sizeof(USB_StringProduct); break;
                                    default: desc_ptr = USB_StringSerial; len = sizeof(USB_StringSerial); break;
                                }
                            } else if (desc_type == USB_DESCR_TYP_HID) {
                                uint16_t cfg_len = 0;
                                const uint8_t* cfg = get_usb2_config_descriptor(&cfg_len);
                                if (setup_index == ITF_NUM_HID_MAIN) { desc_ptr = cfg + 18; len = 9; }
                                else if (setup_index == ITF_NUM_HID_EXTRA) { desc_ptr = cfg + 50; len = 9; }
                                else if (setup_index == ITF_NUM_WEBHID) { desc_ptr = cfg + 75; len = 9; }
                            } else if (desc_type == USB_DESCR_TYP_REPORT) {
                                if (setup_index == ITF_NUM_HID_MAIN) {
                                    desc_ptr = our_descriptors[our_descriptor_number].descriptor;
                                    len = our_descriptors[our_descriptor_number].descriptor_length;
                                } else if (setup_index == ITF_NUM_HID_EXTRA) {
                                    desc_ptr = ExtraHID_ReportDescriptor;
                                    len = sizeof(ExtraHID_ReportDescriptor);
                                } else if (setup_index == ITF_NUM_WEBHID) {
                                    desc_ptr = WebHID_ReportDescriptor;
                                    len = sizeof(WebHID_ReportDescriptor);
                                }
                            }

                            if (desc_ptr == nullptr) {
                                stall = true;
                            } else {
                                if (setup_len > len) setup_len = len;
                                len = (setup_len >= 64) ? 64 : setup_len;
                                std::memcpy(ep0_buf, desc_ptr, len);
                                setup_len -= len;
                                desc_ptr += len;
                            }
                            break;
                        }
                        case USB_SET_ADDRESS:
                            dev_addr = setup_value & 0x7F;
                            len = 0;
                            break;
                        case USB_GET_CONFIGURATION:
                            ep0_buf[0] = 1;
                            len = (setup_len >= 1) ? 1 : 0;
                            break;
                        case USB_SET_CONFIGURATION:
                            ep1_busy = false;
                            ep2_busy = false;
                            R8_UEP1_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
                            R8_UEP2_CTRL = UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
                            R8_UEP3_CTRL = UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
                            len = 0;
                            break;
                        case USB_GET_INTERFACE:
                            ep0_buf[0] = 0;
                            len = 1;
                            break;
                        case USB_SET_INTERFACE:
                        case USB_CLEAR_FEATURE:
                        case USB_SET_FEATURE:
                            len = 0;
                            break;
                        case USB_GET_STATUS:
                            ep0_buf[0] = 0;
                            ep0_buf[1] = 0;
                            len = 2;
                            break;
                        default:
                            stall = true;
                            break;
                    }
                } else if ((setup_type & USB_REQ_TYP_MASK) == USB_REQ_TYP_CLASS) {
                    uint8_t report_id = setup_value & 0xFF;
                    if (setup_index == ITF_NUM_WEBHID && setup_req == 0x01 /* GET_REPORT */) {
                        uint8_t resp[64] = {0};
                        uint16_t ret_len = handle_get_report1(report_id, resp, setup_len);
                        if (ret_len > 64) ret_len = 64;
                        std::memcpy(ep0_buf, resp, ret_len);
                        len = ret_len;
                    } else if (setup_index == ITF_NUM_WEBHID && setup_req == 0x09 /* SET_REPORT */) {
                        len = 0; // OUT data stage follows
                    } else {
                        len = 0;
                    }
                } else {
                    stall = true;
                }

                if (stall) {
                    R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG | UEP_R_RES_STALL | UEP_T_RES_STALL;
                } else if (setup_type & 0x80) {
                    // Control IN (Device -> Host): arm DATA1 IN with `len` bytes, and DATA1 OUT for status
                    R8_UEP0_T_LEN = len;
                    R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;
                } else {
                    // Control OUT (Host -> Device): arm DATA1 OUT if wLength > 0, and DATA1 IN (0 bytes) for status
                    R8_UEP0_T_LEN = 0;
                    R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;
                }
            } else if (token == UIS_TOKEN_IN) {
                switch (setup_req) {
                    case USB_GET_DESCRIPTOR: {
                        if (desc_ptr && setup_len > 0) {
                            uint8_t len = (setup_len >= 64) ? 64 : setup_len;
                            std::memcpy(ep0_buf, desc_ptr, len);
                            setup_len -= len;
                            desc_ptr += len;
                            R8_UEP0_T_LEN = len;
                            R8_UEP0_CTRL ^= RB_UEP_T_TOG;
                            R8_UEP0_CTRL = (R8_UEP0_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_ACK;
                        } else {
                            // All descriptor bytes sent; wait for host OUT status stage
                            R8_UEP0_T_LEN = 0;
                            R8_UEP0_CTRL = (R8_UEP0_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
                        }
                        break;
                    }
                    case USB_SET_ADDRESS:
                        R8_USB_DEV_AD = (R8_USB_DEV_AD & RB_UDA_GP_BIT) | dev_addr;
                        R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
                        break;
                    default:
                        R8_UEP0_T_LEN = 0;
                        R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
                        break;
                }
            } else if (token == UIS_TOKEN_OUT) {
                if ((setup_type & USB_REQ_TYP_MASK) == USB_REQ_TYP_CLASS &&
                    setup_index == ITF_NUM_WEBHID && setup_req == 0x09 /* SET_REPORT */) {
                    uint8_t report_id = setup_value & 0xFF;
                    handle_set_report1(report_id, ep0_buf, R8_USB_RX_LEN);
                }
                // Status stage complete: return EP0 to idle (ACK SETUP/OUT, NAK IN)
                R8_UEP0_T_LEN = 0;
                R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
            }
        } else if (ep == 1 && token == UIS_TOKEN_IN) {
            ep1_busy = false;
            R8_UEP1_CTRL = (R8_UEP1_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
        } else if (ep == 2 && token == UIS_TOKEN_IN) {
            ep2_busy = false;
            R8_UEP2_CTRL = (R8_UEP2_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
        }
        R8_USB_INT_FG = RB_UIF_TRANSFER;
    } else if (int_fg & RB_UIF_BUS_RST) {
        R8_USB_DEV_AD = 0;
        ep1_busy = false;
        ep2_busy = false;
        R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
        R8_UEP1_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
        R8_UEP2_CTRL = UEP_T_RES_NAK | RB_UEP_AUTO_TOG;
        R8_USB_INT_FG = RB_UIF_BUS_RST;
    } else if (int_fg & RB_UIF_SUSPEND) {
        R8_USB_INT_FG = RB_UIF_SUSPEND;
    } else {
        R8_USB_INT_FG = int_fg;
    }
}

void usb2_device_poll() {
    usb1_device_service_events();
    if (need_to_persist_config) {
        need_to_persist_config = false;
        persist_config_return_code = persist_config();
    }
}
