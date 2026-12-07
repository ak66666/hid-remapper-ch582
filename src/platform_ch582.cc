#include <cstdint>
#include <cstring>

extern "C" {
#include "CH58x_common.h"
}

#include "platform.h"
#include "config.h"
#include "globals.h"

// DataFlash (EEPROM) starts at 0x00070000 in physical memory;
// WCH's EEPROM_READ / EEPROM_WRITE / EEPROM_ERASE take offsets from 0x0000.
static constexpr uint32_t CONFIG_EEPROM_OFFSET = 0x0000;
static constexpr uint32_t CONFIG_MAGIC = 0x524D5031; // "RMP1"

struct persisted_blob_t {
    uint32_t magic;
    uint32_t size;
    uint8_t data[PERSISTED_CONFIG_SIZE];
};

static volatile uint64_t sys_ticks_overflow = 0;

void platform_init_timer() {
    // Configure SysTick as a free-running 64-bit down-counter at FREQ_SYS (60 MHz)
    SysTick->CTLR = 0;
    SysTick->CMP = 0xFFFFFFFFFFFFFFFFULL;
    SysTick->CNT = 0;
    SysTick->CTLR = (1 << 0) | (1 << 2); // Enable SysTick, HCLK clock source
}

extern "C" uint64_t get_time() {
    // Returns time in microseconds (us) as expected by hid-remapper
    uint64_t ticks = SysTick->CNT;
    return ticks / (FREQ_SYS / 1000000ULL);
}

extern "C" void my_mutex_enter(MutexId id) {
    (void)id;
    __disable_irq();
}

extern "C" void my_mutex_exit(MutexId id) {
    (void)id;
    __enable_irq();
}

extern "C" void do_persist_config(const uint8_t* buffer, uint16_t size) {
    if (size > PERSISTED_CONFIG_SIZE) {
        return;
    }

    static persisted_blob_t blob;
    blob.magic = CONFIG_MAGIC;
    blob.size = size;
    std::memset(blob.data, 0, sizeof(blob.data));
    std::memcpy(blob.data, buffer, size);

    uint32_t total_bytes = sizeof(blob.magic) + sizeof(blob.size) + size;
    // Align erase length to 256-byte DataFlash page boundary
    uint32_t erase_len = (total_bytes + 255) & ~255U;

    __disable_irq();
    EEPROM_ERASE(CONFIG_EEPROM_OFFSET, erase_len);
    EEPROM_WRITE(CONFIG_EEPROM_OFFSET, &blob, total_bytes);
    __enable_irq();
}

void platform_load_config() {
    persisted_blob_t header;
    EEPROM_READ(CONFIG_EEPROM_OFFSET, &header, sizeof(header.magic) + sizeof(header.size));

    if (header.magic == CONFIG_MAGIC && header.size > 0 && header.size <= PERSISTED_CONFIG_SIZE) {
        static uint8_t cfg_buf[PERSISTED_CONFIG_SIZE];
        std::memset(cfg_buf, 0, sizeof(cfg_buf));
        EEPROM_READ(CONFIG_EEPROM_OFFSET + sizeof(header.magic) + sizeof(header.size), cfg_buf, header.size);
        load_config(cfg_buf);
    }
}

extern "C" void reset_to_bootloader() {
    // Jump directly to WCH factory ISP bootloader in ROM (0x00078000)
    __disable_irq();
    R16_INT32K_TUNE = 0xFFFF;
    sys_safe_access_enable();
    R8_RST_WDOG_CTRL |= RB_SOFTWARE_RESET;
    sys_safe_access_disable();
    while (1) {}
}

extern "C" void do_queue_out_report(const uint8_t* report, uint16_t len, uint8_t report_id, uint8_t dev_addr, uint8_t interface) {
    (void)report; (void)len; (void)report_id; (void)dev_addr; (void)interface;
}
