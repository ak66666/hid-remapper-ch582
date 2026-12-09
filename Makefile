PREFIX = riscv-none-elf-
CC = $(PREFIX)gcc
CXX = $(PREFIX)g++
OBJCOPY = $(PREFIX)objcopy
SIZE = $(PREFIX)size

BUILD_DIR = build
TARGET = $(BUILD_DIR)/hid-remapper-ch582f

SDK_DIR = sdk/ch583/EVT/EXAM/SRC
REMAPPER_DIR = external/hid-remapper/firmware/src

MCU_FLAGS = -march=rv32imac_zicsr_zifencei -mabi=ilp32 -mcmodel=medany -msave-restore -fno-common -ffunction-sections -fdata-sections

INCLUDES = \
	-Isrc \
	$(addprefix -I,$(shell find $(REMAPPER_DIR) -type d)) \
	-I$(SDK_DIR)/StdPeriphDriver/inc \
	-I$(SDK_DIR)/RVMSIS

DEFS = -DCH58x -DPERSISTED_CONFIG_SIZE=512


CFLAGS = $(MCU_FLAGS) $(INCLUDES) $(DEFS) -Os -Wall -include stddef.h -Wno-attributes
CXXFLAGS = $(CFLAGS) -std=c++17 -fno-exceptions -fno-rtti
ASFLAGS = $(MCU_FLAGS) -x assembler-with-cpp

LDFLAGS = $(MCU_FLAGS) -T$(SDK_DIR)/Ld/Link.ld -nostartfiles -Wl,--gc-sections -Wl,-Map=$(TARGET).map -L$(SDK_DIR)/StdPeriphDriver -lISP583

ASM_SRCS = $(SDK_DIR)/Startup/startup_CH583.S
ALL_C_SRCS = $(wildcard $(SDK_DIR)/StdPeriphDriver/*.c)
C_SRCS = \
	$(SDK_DIR)/StdPeriphDriver/CH58x_clk.c \
	$(SDK_DIR)/StdPeriphDriver/CH58x_gpio.c \
	$(SDK_DIR)/StdPeriphDriver/CH58x_sys.c \
	$(SDK_DIR)/StdPeriphDriver/CH58x_flash.c \
	$(SDK_DIR)/StdPeriphDriver/CH58x_pwr.c

ALL_REMAPPER_SRCS := $(shell grep -RL -E 'hardware/|pico/|tusb\.h|host/usbh\.h' $(REMAPPER_DIR) --include='*.cc')
REMAPPER_SRCS := $(filter-out $(REMAPPER_DIR)/main.cc $(REMAPPER_DIR)/out_report.cc $(REMAPPER_DIR)/usb_descriptors.cc $(REMAPPER_DIR)/app_driver.cc $(REMAPPER_DIR)/xbox.cc, $(ALL_REMAPPER_SRCS))

PORT_SRCS = $(wildcard src/*.cc)

OBJS = \
	$(patsubst %.S,$(BUILD_DIR)/%.o,$(ASM_SRCS)) \
	$(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS)) \
	$(patsubst %.cc,$(BUILD_DIR)/%.o,$(REMAPPER_SRCS) $(PORT_SRCS))

all: $(TARGET).bin $(TARGET).hex

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	$(CC) $(ASFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.cc
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET).elf: $(OBJS)
	$(CXX) $(OBJS) $(LDFLAGS) -o $@
	$(SIZE) $@

$(TARGET).bin: $(TARGET).elf
	$(OBJCOPY) -O binary $< $@

$(TARGET).hex: $(TARGET).elf
	$(OBJCOPY) -O ihex $< $@

clean:
	rm -rf $(BUILD_DIR)
