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

void do_persist_config(const uint8_t* buffer) {
    static persisted_blob_t blob;
    blob.magic = CONFIG_MAGIC;
    blob.size = PERSISTED_CONFIG_SIZE;
    std::memcpy(blob.data, buffer, PERSISTED_CONFIG_SIZE);

    uint32_t total_bytes = sizeof(blob.magic) + sizeof(blob.size) + PERSISTED_CONFIG_SIZE;
    uint32_t erase_len = (total_bytes + 255) & ~255U;

    PFIC_DisableAllIRQ();
    EEPROM_ERASE(CONFIG_EEPROM_OFFSET, erase_len);
    EEPROM_WRITE(CONFIG_EEPROM_OFFSET, &blob, total_bytes);
    PFIC_EnableAllIRQ();
}

void platform_load_config() {
    persisted_blob_t header;
    EEPROM_READ(CONFIG_EEPROM_OFFSET, &header, sizeof(header.magic) + sizeof(header.size));

    if (header.magic == CONFIG_MAGIC && header.size == PERSISTED_CONFIG_SIZE) {
        static uint8_t cfg_buf[PERSISTED_CONFIG_SIZE];
        EEPROM_READ(CONFIG_EEPROM_OFFSET + sizeof(header.magic) + sizeof(header.size), cfg_buf, PERSISTED_CONFIG_SIZE);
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
