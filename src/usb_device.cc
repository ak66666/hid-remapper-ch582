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

#define DevEP0SIZE 0x40

__attribute__((aligned(4))) static uint8_t ep0_buf[64 + 64 + 64];
__attribute__((aligned(4))) static uint8_t ep1_buf[64 + 64];
__attribute__((aligned(4))) static uint8_t ep2_buf[64 + 64];
__attribute__((aligned(4))) static uint8_t ep3_buf[64 + 64];

static volatile bool ep1_busy = false;
static volatile bool ep2_busy = false;
static uint8_t dev_config = 0;
static uint8_t setup_req = 0;
static uint8_t setup_type = 0;
static uint16_t setup_value = 0;
static uint16_t setup_len = 0;
static uint16_t setup_index = 0;
static const uint8_t* desc_ptr = nullptr;
static uint8_t idle_value[ITF_NUM_TOTAL] = {0};
static uint8_t report_proto[ITF_NUM_TOTAL] = {1, 1, 1};

void usb2_device_init() {
    R8_USB_CTRL = 0x00;

    R8_UEP4_1_MOD = RB_UEP4_RX_EN | RB_UEP4_TX_EN | RB_UEP1_RX_EN | RB_UEP1_TX_EN;
    R8_U2EP2_3_MOD = RB_UEP2_RX_EN | RB_UEP2_TX_EN | RB_UEP3_RX_EN | RB_UEP3_TX_EN;

    R16_UEP0_DMA = (uint16_t)(uint32_t)ep0_buf;
    R16_UEP1_DMA = (uint16_t)(uint32_t)ep1_buf;
    R16_UEP2_DMA = (uint16_t)(uint32_t)ep2_buf;
    R16_UEP3_DMA = (uint16_t)(uint32_t)ep3_buf;

    R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
    R8_UEP1_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
    R8_UEP2_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
    R8_UEP3_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
    R8_UEP4_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;

    R8_USB_DEV_AD = 0x00;
    R8_USB_CTRL = RB_UC_DEV_PU_EN | RB_UC_INT_BUSY | RB_UC_DMA_EN;
    R16_PIN_ANALOG_IE |= RB_PIN_USB_IE | RB_PIN_USB_DP_PU;
    R8_USB_INT_FG = 0xFF;
    R8_UDEV_CTRL = RB_UD_PD_DIS | RB_UD_PORT_EN;
    R8_USB_INT_EN = RB_UIE_SUSPEND | RB_UIE_BUS_RST | RB_UIE_TRANSFER;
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
        std::memcpy(ep2_buf + 64, report, len);
        R8_UEP2_T_LEN = len;
        R8_UEP2_CTRL = (R8_UEP2_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_ACK;
        return true;
    }
    return false;
}

static void usb1_device_service_events() {
    uint8_t len = 0;
    uint8_t errflag = 0;
    uint8_t intflag = R8_USB_INT_FG;
    if (intflag == 0) return;

    if (intflag & RB_UIF_TRANSFER) {
        if ((R8_USB_INT_ST & MASK_UIS_TOKEN) != MASK_UIS_TOKEN) {
            switch (R8_USB_INT_ST & (MASK_UIS_TOKEN | MASK_UIS_ENDP)) {
                case UIS_TOKEN_IN: {
                    switch (setup_req) {
                        case USB_GET_DESCRIPTOR:
                            len = setup_len >= DevEP0SIZE ? DevEP0SIZE : setup_len;
                            if (desc_ptr && len > 0) {
                                std::memcpy(ep0_buf, desc_ptr, len);
                                setup_len -= len;
                                desc_ptr += len;
                            }
                            R8_UEP0_T_LEN = len;
                            R8_UEP0_CTRL ^= RB_UEP_T_TOG;
                            break;
                        case USB_SET_ADDRESS:
                            R8_USB_DEV_AD = (R8_USB_DEV_AD & RB_UDA_GP_BIT) | setup_len;
                            R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
                            break;
                        default:
                            R8_UEP0_T_LEN = 0;
                            R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
                            break;
                    }
                    break;
                }
                case UIS_TOKEN_OUT: {
                    len = R8_USB_RX_LEN;
                    if ((setup_type & USB_REQ_TYP_MASK) == USB_REQ_TYP_CLASS &&
                        setup_index == ITF_NUM_WEBHID && setup_req == 0x09 /* SET_REPORT */) {
                        uint8_t report_id = setup_value & 0xFF;
                        // Windows includes the 1-byte Report ID prefix when len == 33
                        if (len == 33 && ep0_buf[0] == report_id) {
                            handle_set_report1(report_id, ep0_buf + 1, 32);
                        } else {
                            handle_set_report1(report_id, ep0_buf, len);
                        }
                        // Arm 0-byte DATA1 IN for Control Write Status Stage
                        R8_UEP0_T_LEN = 0;
                        R8_UEP0_CTRL = RB_UEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;
                    } else {
                        R8_UEP0_T_LEN = 0;
                        R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
                    }
                    break;
                }
                case UIS_TOKEN_IN | 1:
                    ep1_busy = false;
                    R8_UEP1_CTRL ^= RB_UEP_T_TOG;
                    R8_UEP1_CTRL = (R8_UEP1_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
                    break;
                case UIS_TOKEN_OUT | 1:
                    if (R8_USB_INT_ST & RB_UIS_TOG_OK) {
                        R8_UEP1_CTRL ^= RB_UEP_R_TOG;
                    }
                    break;
                case UIS_TOKEN_IN | 2:
                    ep2_busy = false;
                    R8_UEP2_CTRL ^= RB_UEP_T_TOG;
                    R8_UEP2_CTRL = (R8_UEP2_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
                    break;
                case UIS_TOKEN_IN | 3:
                    R8_UEP3_CTRL ^= RB_UEP_T_TOG;
                    R8_UEP3_CTRL = (R8_UEP3_CTRL & ~MASK_UEP_T_RES) | UEP_T_RES_NAK;
                    break;
                default:
                    break;
            }
            R8_USB_INT_FG = RB_UIF_TRANSFER;
        }

        if (R8_USB_INT_ST & RB_UIS_SETUP_ACT) {
            R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_NAK;
            auto* setup = reinterpret_cast<USB_SETUP_REQ*>(ep0_buf);
            setup_len = setup->wLength;
            setup_req = setup->bRequest;
            setup_type = setup->bRequestType;
            setup_value = setup->wValue;
            setup_index = setup->wIndex;

            len = 0;
            errflag = 0;

            if ((setup_type & USB_REQ_TYP_MASK) != USB_REQ_TYP_STANDARD) {
                if ((setup_type & USB_REQ_TYP_MASK) == USB_REQ_TYP_CLASS) {
                    switch (setup_req) {
                        case 0x0A:
                            if (setup_index < ITF_NUM_TOTAL) idle_value[setup_index] = setup_value >> 8;
                            break;
                        case 0x09:
                            break;
                        case 0x0B:
                            if (setup_index < ITF_NUM_TOTAL) report_proto[setup_index] = setup_value & 0xFF;
                            break;
                        case 0x02:
                            ep0_buf[0] = (setup_index < ITF_NUM_TOTAL) ? idle_value[setup_index] : 0;
                            len = 1;
                            break;
                        case 0x03:
                            ep0_buf[0] = (setup_index < ITF_NUM_TOTAL) ? report_proto[setup_index] : 1;
                            len = 1;
                            break;
                        case 0x01: { // GET_REPORT (WebHID Feature Report)
                            if (setup_index == ITF_NUM_WEBHID) {
                                uint8_t report_id = setup_value & 0xFF;
                                uint8_t resp[64] = {0};
                                uint16_t ret_len = handle_get_report1(report_id, resp, 32);
                                if (ret_len > 32) ret_len = 32;
                                if (setup_len >= 33) {
                                    ep0_buf[0] = report_id;
                                    std::memcpy(ep0_buf + 1, resp, ret_len);
                                    setup_len = ret_len + 1;
                                } else {
                                    std::memcpy(ep0_buf, resp, ret_len);
                                    setup_len = ret_len;
                                }
                            } else {
                                errflag = 0xFF;
                            }
                            break;
                        }
                        default:
                            errflag = 0xFF;
                            break;
                    }
                } else {
                    errflag = 0xFF;
                }
            } else {
                switch (setup_req) {
                    case USB_GET_DESCRIPTOR: {
                        uint16_t desc_len = 0;
                        desc_ptr = nullptr;
                        switch (setup_value >> 8) {
                            case USB_DESCR_TYP_DEVICE:
                                desc_ptr = USB2_DeviceDescriptor;
                                desc_len = sizeof(USB2_DeviceDescriptor);
                                break;
                            case USB_DESCR_TYP_CONFIG:
                                desc_ptr = get_usb2_config_descriptor(&desc_len);
                                break;
                            case USB_DESCR_TYP_HID: {
                                uint16_t cfg_len = 0;
                                const uint8_t* cfg = get_usb2_config_descriptor(&cfg_len);
                                if (setup_index == ITF_NUM_HID_MAIN) { desc_ptr = cfg + 18; desc_len = 9; }
                                else if (setup_index == ITF_NUM_HID_EXTRA) { desc_ptr = cfg + 50; desc_len = 9; }
                                else if (setup_index == ITF_NUM_WEBHID) { desc_ptr = cfg + 75; desc_len = 9; }
                                else errflag = 0xFF;
                                break;
                            }
                            case USB_DESCR_TYP_REPORT:
                                if (setup_index == ITF_NUM_HID_MAIN) {
                                    desc_ptr = our_descriptors[our_descriptor_number].descriptor;
                                    desc_len = our_descriptors[our_descriptor_number].descriptor_length;
                                } else if (setup_index == ITF_NUM_HID_EXTRA) {
                                    desc_ptr = ExtraHID_ReportDescriptor;
                                    desc_len = sizeof(ExtraHID_ReportDescriptor);
                                } else if (setup_index == ITF_NUM_WEBHID) {
                                    desc_ptr = WebHID_ReportDescriptor;
                                    desc_len = sizeof(WebHID_ReportDescriptor);
                                } else {
                                    errflag = 0xFF;
                                }
                                break;
                            case USB_DESCR_TYP_STRING:
                                switch (setup_value & 0xFF) {
                                    case 0: desc_ptr = USB_StringLangID; desc_len = sizeof(USB_StringLangID); break;
                                    case 1: desc_ptr = USB_StringManufacturer; desc_len = sizeof(USB_StringManufacturer); break;
                                    case 2: desc_ptr = USB_StringProduct; desc_len = sizeof(USB_StringProduct); break;
                                    case 3: desc_ptr = USB_StringSerial; desc_len = sizeof(USB_StringSerial); break;
                                    default: errflag = 0xFF; break;
                                }
                                break;
                            default:
                                errflag = 0xFF;
                                break;
                        }
                        if (errflag == 0 && desc_ptr != nullptr) {
                            if (setup_len > desc_len) setup_len = desc_len;
                            len = (setup_len >= DevEP0SIZE) ? DevEP0SIZE : setup_len;
                            std::memcpy(ep0_buf, desc_ptr, len);
                            desc_ptr += len;
                        }
                        break;
                    }
                    case USB_SET_ADDRESS:
                        setup_len = setup_value & 0xFF;
                        break;
                    case USB_GET_CONFIGURATION:
                        ep0_buf[0] = dev_config;
                        if (setup_len > 1) setup_len = 1;
                        break;
                    case USB_SET_CONFIGURATION:
                        dev_config = setup_value & 0xFF;
                        ep1_busy = false;
                        ep2_busy = false;
                        break;
                    case USB_CLEAR_FEATURE:
                    case USB_SET_FEATURE:
                    case USB_SET_INTERFACE:
                        break;
                    case USB_GET_INTERFACE:
                        ep0_buf[0] = 0;
                        if (setup_len > 1) setup_len = 1;
                        break;
                    case USB_GET_STATUS:
                        ep0_buf[0] = 0;
                        ep0_buf[1] = 0;
                        if (setup_len >= 2) setup_len = 2;
                        break;
                    default:
                        errflag = 0xFF;
                        break;
                }
            }
            if (errflag == 0xFF) {
                R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG | UEP_R_RES_STALL | UEP_T_RES_STALL;
             } else {
                if (setup_type & 0x80) {
                    // Control IN: send DATA1 IN, and allow DATA1 OUT for status stage
                    len = (setup_len > DevEP0SIZE) ? DevEP0SIZE : setup_len;
                    setup_len -= len;
                    R8_UEP0_T_LEN = len;
                    R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;
                } else if (setup_len > 0) {
                    // Control OUT with data stage (e.g. SET_REPORT): receive DATA1 OUT first, NAK IN until OUT finishes
                    R8_UEP0_T_LEN = 0;
                    R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_NAK;
                } else {
                    // Control OUT with no data stage (e.g. SET_ADDRESS, SET_CONFIGURATION): send 0-byte DATA1 IN status
                    R8_UEP0_T_LEN = 0;
                    R8_UEP0_CTRL = RB_UEP_R_TOG | RB_UEP_T_TOG | UEP_R_RES_ACK | UEP_T_RES_ACK;
                }
            }
            R8_USB_INT_FG = RB_UIF_TRANSFER;
        }
    } else if (intflag & RB_UIF_BUS_RST) {
        R8_USB_DEV_AD = 0;
        ep1_busy = false;
        ep2_busy = false;
        R8_UEP0_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
        R8_UEP1_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
        R8_UEP2_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
        R8_UEP3_CTRL = UEP_R_RES_ACK | UEP_T_RES_NAK;
        R8_USB_INT_FG = RB_UIF_BUS_RST;
    } else if (intflag & RB_UIF_SUSPEND) {
        R8_USB_INT_FG = RB_UIF_SUSPEND;
    } else {
        R8_USB_INT_FG = intflag;
    }
}

void usb2_device_poll() {
    usb1_device_service_events();
    if (need_to_persist_config) {
        need_to_persist_config = false;
        persist_config_return_code = persist_config();
    }
}
