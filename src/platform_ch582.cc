#include <cstdint>
#include <cstring>

#include "platform.h"
#include "config.h"
#include "globals.h"

extern "C" {
#include "CH58x_common.h"
}
#undef min
#undef max

static constexpr uint32_t CONFIG_EEPROM_OFFSET = 0x0000;
static constexpr uint32_t CONFIG_MAGIC = 0x524D5031; // "RMP1"

struct persisted_blob_t {
    uint32_t magic;
    uint32_t size;
    uint8_t data[PERSISTED_CONFIG_SIZE];
};

void platform_init_timer() {
    SysTick->CTLR = 0;
    SysTick->CMP = 0xFFFFFFFFFFFFFFFFULL;
    SysTick->CNT = 0;
    SysTick->CTLR = (1 << 0) | (1 << 2);
}

uint64_t get_time() {
    uint64_t ticks = SysTick->CNT;
    return ticks / (FREQ_SYS / 1000000ULL);
}

void my_mutex_enter(MutexId id) {
    (void)id;
    PFIC_DisableAllIRQ();
}

void my_mutex_exit(MutexId id) {
    (void)id;
    PFIC_EnableAllIRQ();
}

void do_persist_config(uint8_t* buffer) {
    uint32_t header[2] = { CONFIG_MAGIC, PERSISTED_CONFIG_SIZE };
    uint32_t total_bytes = sizeof(header) + PERSISTED_CONFIG_SIZE;
    uint32_t erase_len = (total_bytes + 255) & ~255U;

    PFIC_DisableAllIRQ();
    EEPROM_ERASE(CONFIG_EEPROM_OFFSET, erase_len);
    EEPROM_WRITE(CONFIG_EEPROM_OFFSET, header, sizeof(header));
    EEPROM_WRITE(CONFIG_EEPROM_OFFSET + sizeof(header), buffer, PERSISTED_CONFIG_SIZE);
    PFIC_EnableAllIRQ();
}

void platform_load_config() {
    uint32_t header[2] = { 0, 0 };
    EEPROM_READ(CONFIG_EEPROM_OFFSET, header, sizeof(header));

    if (header[0] == CONFIG_MAGIC && header[1] == PERSISTED_CONFIG_SIZE) {
        uint8_t cfg_buf[PERSISTED_CONFIG_SIZE];
        EEPROM_READ(CONFIG_EEPROM_OFFSET + sizeof(header), cfg_buf, PERSISTED_CONFIG_SIZE);
        load_config(cfg_buf);
    }
}

void reset_to_bootloader() {
    PFIC_DisableAllIRQ();
    R16_INT32K_TUNE = 0xFFFF;
    sys_safe_access_enable();
    R8_RST_WDOG_CTRL |= RB_SOFTWARE_RESET;
    sys_safe_access_disable();
    while (1) {}
}

void do_queue_out_report(const uint8_t* report, uint16_t len, uint8_t report_id, uint8_t dev_addr, uint8_t interface) {
    (void)report; (void)len; (void)report_id; (void)dev_addr; (void)interface;
}


void extra_init() {}
void queue_out_report(uint16_t interface, uint8_t report_id, const uint8_t* buffer, uint8_t len) {
    (void)interface; (void)report_id; (void)buffer; (void)len;
}
void queue_set_feature_report(uint16_t interface, uint8_t report_id, const uint8_t* buffer, uint8_t len) {
    (void)interface; (void)report_id; (void)buffer; (void)len;
}
void queue_get_feature_report(uint16_t interface, uint8_t report_id, uint8_t len) {
    (void)interface; (void)report_id; (void)len;
}
void send_out_report() {}
uint8_t get_hub_port(uint8_t dev_addr) {
    (void)dev_addr;
    return 0;
}

#include <deque>
#include <vector>
#include "remapper.h"
#include "descriptor_parser.h"

extern "C" void* __dso_handle = nullptr;

struct QueuedReport {
    std::vector<uint8_t> data;
    uint16_t interface;
};

static std::deque<QueuedReport> report_queue;
static volatile bool sof_flag = false;

void sof_callback() {
    sof_flag = true;
}

void report_received_callback(uint8_t dev_addr, uint8_t instance, uint8_t const* report, uint16_t len) {
    uint16_t interface = (dev_addr << 8) | instance;
    QueuedReport qr;
    qr.data.assign(report, report + len);
    qr.interface = interface;
    report_queue.push_back(std::move(qr));
}

void read_report(bool* new_report, bool* tick) {
    *tick = sof_flag;
    sof_flag = false;

    if (!report_queue.empty()) {
        QueuedReport qr = std::move(report_queue.front());
        report_queue.pop_front();
        handle_received_report(qr.data.data(), qr.data.size(), qr.interface);
        *new_report = true;
    } else {
        *new_report = false;
    }
}

void descriptor_received_callback(uint16_t vendor_id, uint16_t product_id, const uint8_t* report_descriptor, int len, uint16_t interface, uint8_t hub_port, uint8_t itf_num) {
    parse_descriptor(vendor_id, product_id, report_descriptor, len, interface, itf_num);
    update_their_descriptor_derivates();
    device_connected_callback(interface, vendor_id, product_id, hub_port);
}

void umount_callback(uint8_t dev_addr, uint8_t instance) {
    uint16_t interface = (dev_addr << 8) | instance;
    clear_descriptor_data(interface);
    update_their_descriptor_derivates();
    device_disconnected_callback(dev_addr);
}

void interval_override_updated() {}
void pair_new_device() {}
void clear_bonds() {}
void flash_b_side() {}
void set_gpio_inout_masks(uint32_t in_mask, uint32_t out_mask) {
    (void)in_mask;
    (void)out_mask;
}

extern "C" void* _sbrk(ptrdiff_t incr) {
    extern char _end;
    static char* heap_end = &_end;
    char* prev = heap_end;
    // Allow heap up to 0x20007C00 (reserving 1 KB at top of 32 KB SRAM for stack)
    if (reinterpret_cast<uintptr_t>(heap_end + incr) > 0x20007C00UL) {
        return reinterpret_cast<void*>(-1);
    }
    heap_end += incr;
    return prev;
}
