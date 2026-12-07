#include <cstring>

#include "usb_host.h"
#include "descriptor_parser.h"
#include "remapper.h"
#include "platform.h"
#include "globals.h"

extern "C" {
#include "CH58x_common.h"
}
#undef min
#undef max

__attribute__((aligned(4))) static uint8_t host_rx_buf[64];
__attribute__((aligned(4))) static uint8_t host_tx_buf[64];
static uint8_t cfg_desc_buf[512];
static uint8_t raw_hid_desc[512];

static constexpr uint8_t MAX_HID_INTERFACES = 4;

struct HidInterfaceInfo {
    bool active;
    uint8_t interface_num;
    uint8_t ep_in;
    uint16_t max_packet_size;
    uint8_t interval_ms;
    uint8_t data_toggle;
    uint64_t last_poll_us;
};

static HidInterfaceInfo hid_itfs[MAX_HID_INTERFACES];
static uint8_t num_hid_itfs = 0;
static uint8_t ep0_max_pkt = 8;
static uint16_t dev_vid = 0;
static uint16_t dev_pid = 0;

enum class HostState {
    DISCONNECTED,
    DEBOUNCE,
    RESET_BUS,
    ENUMERATE,
    POLLING
};

static HostState host_state = HostState::DISCONNECTED;
static uint64_t state_timer = 0;

void usb1_host_init() {
    R16_PIN_ALTERNATE |= RB_PIN_USB_IE;
    GPIOB_ModeCfg(GPIO_Pin_10 | GPIO_Pin_11, GPIO_ModeIN_Floating);

    R8_USB_CTRL = RB_UC_HOST_MODE | RB_UC_INT_BUSY | RB_UC_DMA_EN;
    R8_USB_DEV_AD = 0x00;
    R8_UH_EP_MOD = RB_UH_EP_TX_EN | RB_UH_EP_RX_EN;
    R16_UH_RX_DMA = (uint16_t)(uint32_t)host_rx_buf;
    R16_UH_TX_DMA = (uint16_t)(uint32_t)host_tx_buf;

    R8_UH_RX_CTRL = 0x00;
    R8_UH_TX_CTRL = 0x00;
    R8_UHOST_CTRL = RB_UH_PORT_EN;
    R8_USB_INT_FG = 0xFF;
}

static uint8_t usb_host_transact(uint8_t endp_pid, uint8_t tog, uint32_t timeout_us) {
    R8_UH_RX_CTRL = tog ? RB_UH_R_TOG : 0;
    R8_UH_TX_CTRL = tog ? RB_UH_T_TOG : 0;
    R8_UH_EP_PID = endp_pid;
    R8_USB_INT_FG = RB_UIF_TRANSFER;

    while (timeout_us--) {
        if (R8_USB_INT_FG & RB_UIF_TRANSFER) {
            R8_UH_EP_PID = 0x00;
            return R8_USB_INT_ST & MASK_UIS_H_RES;
        }
        DelayUs(1);
    }
    R8_UH_EP_PID = 0x00;
    return 0xFF;
}

static bool host_control_transfer(const USB_SETUP_REQ* req, uint8_t* data_buf, uint16_t* actual_len) {
    std::memcpy(host_tx_buf, req, sizeof(USB_SETUP_REQ));
    R8_UH_TX_LEN = sizeof(USB_SETUP_REQ);

    if (usb_host_transact((USB_PID_SETUP << 4) | 0x00, 0, 3000) != USB_PID_ACK) {
        return false;
    }

    uint16_t rem = req->wLength;
    uint16_t offset = 0;
    uint8_t tog = 1;

    if (rem > 0 && (req->bRequestType & 0x80)) {
        while (rem > 0) {
            uint8_t res = usb_host_transact((USB_PID_IN << 4) | 0x00, tog, 3000);
            if (res == USB_PID_ACK) {
                uint8_t rx_len = R8_USB_RX_LEN;
                if (data_buf && (offset + rx_len <= 512)) {
                    std::memcpy(data_buf + offset, host_rx_buf, rx_len);
                }
                offset += rx_len;
                rem = (rem > rx_len) ? (rem - rx_len) : 0;
                tog ^= 1;
                if (rx_len < ep0_max_pkt) break;
            } else if (res == USB_PID_NAK) {
                DelayUs(50);
            } else {
                return false;
            }
        }
    }

    if (actual_len) *actual_len = offset;

    R8_UH_TX_LEN = 0;
    uint8_t status_pid = (req->bRequestType & 0x80) ? USB_PID_OUT : USB_PID_IN;
    for (int retry = 0; retry < 50; retry++) {
        uint8_t res = usb_host_transact((status_pid << 4) | 0x00, 1, 2000);
        if (res == USB_PID_ACK) return true;
        if (res != USB_PID_NAK) return false;
        DelayUs(50);
    }
    return false;
}

static void parse_config_descriptor(const uint8_t* buf, uint16_t len) {
    num_hid_itfs = 0;
    std::memset(hid_itfs, 0, sizeof(hid_itfs));

    uint16_t pos = 0;
    int8_t current_hid_itf = -1;

    while (pos + 2 <= len) {
        uint8_t bLength = buf[pos];
        uint8_t bDescriptorType = buf[pos + 1];
        if (bLength < 2 || pos + bLength > len) break;

        if (bDescriptorType == USB_DESCR_TYP_INTERF && bLength >= 9) {
            uint8_t itf_num = buf[pos + 2];
            uint8_t itf_class = buf[pos + 5];
            if (itf_class == 0x03 /* HID */ && num_hid_itfs < MAX_HID_INTERFACES) {
                current_hid_itf = num_hid_itfs++;
                hid_itfs[current_hid_itf].interface_num = itf_num;
                hid_itfs[current_hid_itf].active = false;
            } else {
                current_hid_itf = -1;
            }
        } else if (bDescriptorType == USB_DESCR_TYP_ENDP && bLength >= 7 && current_hid_itf >= 0) {
            uint8_t ep_addr = buf[pos + 2];
            uint8_t ep_attr = buf[pos + 3];
            if ((ep_addr & 0x80) && ((ep_attr & 0x03) == 0x03)) {
                hid_itfs[current_hid_itf].ep_in = ep_addr & 0x0F;
                hid_itfs[current_hid_itf].max_packet_size = buf[pos + 4] | (buf[pos + 5] << 8);
                hid_itfs[current_hid_itf].interval_ms = (buf[pos + 6] > 0) ? buf[pos + 6] : 1;
                hid_itfs[current_hid_itf].active = true;
                current_hid_itf = -1;
            }
        }
        pos += bLength;
    }
}
void usb1_host_task() {
    bool attached = (R8_USB_MIS_ST & RB_UMS_DEV_ATTACH) != 0;

    if (!attached) {
        if (host_state != HostState::DISCONNECTED) {
            host_state = HostState::DISCONNECTED;
            for (uint8_t i = 0; i < num_hid_itfs; i++) {
                umount_callback(1, hid_itfs[i].interface_num);
            }
            num_hid_itfs = 0;
        }
        return;
    }


    switch (host_state) {
        case HostState::DISCONNECTED:
            state_timer = get_time();
            host_state = HostState::DEBOUNCE;
            break;

        case HostState::DEBOUNCE:
            if (get_time() - state_timer >= 100000) {
                R8_UHOST_CTRL |= RB_UH_BUS_RESET;
                state_timer = get_time();
                host_state = HostState::RESET_BUS;
            }
            break;

        case HostState::RESET_BUS:
            if (get_time() - state_timer >= 25000) {
                R8_UHOST_CTRL &= ~RB_UH_BUS_RESET;
                DelayMs(15);

                if (R8_USB_MIS_ST & RB_UMS_DM_LEVEL) {
                    R8_USB_CTRL |= RB_UC_LOW_SPEED;
                    R8_UHOST_CTRL |= RB_UH_LOW_SPEED;
                    ep0_max_pkt = 8;
                } else {
                    R8_USB_CTRL &= ~RB_UC_LOW_SPEED;
                    R8_UHOST_CTRL &= ~RB_UH_LOW_SPEED;
                    ep0_max_pkt = 8;
                }
                R8_USB_DEV_AD = 0x00;
                host_state = HostState::ENUMERATE;
            }
            break;

        case HostState::ENUMERATE: {
            // 1. Read full 18-byte Device Descriptor to get bMaxPacketSize0, VID, and PID
            USB_SETUP_REQ get_dev8 = {0x80, USB_GET_DESCRIPTOR, (USB_DESCR_TYP_DEVICE << 8), 0, 8};
            uint16_t rx_len = 0;
            if (!host_control_transfer(&get_dev8, cfg_desc_buf, &rx_len) || rx_len < 8) {
                host_state = HostState::DISCONNECTED;
                break;
            }
            ep0_max_pkt = cfg_desc_buf[7];

            USB_SETUP_REQ get_dev18 = {0x80, USB_GET_DESCRIPTOR, (USB_DESCR_TYP_DEVICE << 8), 0, 18};
            if (host_control_transfer(&get_dev18, cfg_desc_buf, &rx_len) && rx_len >= 12) {
                dev_vid = cfg_desc_buf[8] | (cfg_desc_buf[9] << 8);
                dev_pid = cfg_desc_buf[10] | (cfg_desc_buf[11] << 8);
            } else {
                dev_vid = 0;
                dev_pid = 0;
            }

            // 2. Set Address = 1
            USB_SETUP_REQ set_addr = {0x00, USB_SET_ADDRESS, 1, 0, 0};
            if (!host_control_transfer(&set_addr, nullptr, nullptr)) {
                host_state = HostState::DISCONNECTED;
                break;
            }
            DelayMs(5);
            R8_USB_DEV_AD = 0x01;

            // 3. Fetch full Configuration Descriptor
            USB_SETUP_REQ get_cfg9 = {0x80, USB_GET_DESCRIPTOR, (USB_DESCR_TYP_CONFIG << 8), 0, 9};
            if (!host_control_transfer(&get_cfg9, cfg_desc_buf, &rx_len) || rx_len < 9) {
                host_state = HostState::DISCONNECTED;
                break;
            }
            uint16_t total_cfg_len = cfg_desc_buf[2] | (cfg_desc_buf[3] << 8);
            if (total_cfg_len > sizeof(cfg_desc_buf)) total_cfg_len = sizeof(cfg_desc_buf);

            USB_SETUP_REQ get_cfg_full = {0x80, USB_GET_DESCRIPTOR, (USB_DESCR_TYP_CONFIG << 8), 0, total_cfg_len};
            if (!host_control_transfer(&get_cfg_full, cfg_desc_buf, &rx_len)) {
                host_state = HostState::DISCONNECTED;
                break;
            }
            parse_config_descriptor(cfg_desc_buf, rx_len);

            // 4. Set Configuration = 1
            USB_SETUP_REQ set_cfg = {0x00, USB_SET_CONFIGURATION, 1, 0, 0};
            if (!host_control_transfer(&set_cfg, nullptr, nullptr)) {
                host_state = HostState::DISCONNECTED;
                break;
            }

            // 5. Fetch and parse HID Report Descriptor for every discovered HID interface
            bool any_parsed = false;
            for (uint8_t i = 0; i < num_hid_itfs; i++) {
                if (!hid_itfs[i].active) continue;

                USB_SETUP_REQ set_idle = {0x21, 0x0A, 0, hid_itfs[i].interface_num, 0};
                host_control_transfer(&set_idle, nullptr, nullptr);

                USB_SETUP_REQ get_hid = {
                    0x81, USB_GET_DESCRIPTOR, (USB_DESCR_TYP_REPORT << 8),
                    hid_itfs[i].interface_num, sizeof(raw_hid_desc)
                };
                uint16_t desc_len = 0;
                if (host_control_transfer(&get_hid, raw_hid_desc, &desc_len) && desc_len > 0) {
                    uint16_t itf_key = (1 << 8) | hid_itfs[i].interface_num;
                    descriptor_received_callback(dev_vid, dev_pid, raw_hid_desc, desc_len, itf_key, 0, hid_itfs[i].interface_num);
                    hid_itfs[i].data_toggle = 0;
                    hid_itfs[i].last_poll_us = get_time();
                    any_parsed = true;
                } else {
                    hid_itfs[i].active = false;
                }

            }

            host_state = any_parsed ? HostState::POLLING : HostState::DISCONNECTED;
            break;
        }

        case HostState::POLLING: {
            uint64_t now = get_time();
            for (uint8_t i = 0; i < num_hid_itfs; i++) {
                if (!hid_itfs[i].active) continue;
                uint64_t interval_us = (uint64_t)hid_itfs[i].interval_ms * 1000ULL;
                if (now - hid_itfs[i].last_poll_us >= interval_us) {
                    hid_itfs[i].last_poll_us = now;
                    uint8_t res = usb_host_transact((USB_PID_IN << 4) | hid_itfs[i].ep_in, hid_itfs[i].data_toggle, 500);
                    if (res == USB_PID_ACK) {
                        hid_itfs[i].data_toggle ^= 1;
                        uint8_t rx_len = R8_USB_RX_LEN;
                        if (rx_len > 0) {
                            uint16_t itf_key = (1 << 8) | hid_itfs[i].interface_num;
                            handle_received_report(host_rx_buf, rx_len, itf_key);
                            report_received_callback(1, hid_itfs[i].interface_num, host_rx_buf, rx_len);
                        }
                    }
                }
            }
            break;
        }
    }
}
