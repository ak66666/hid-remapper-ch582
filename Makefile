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

LDFLAGS = $(MCU_FLAGS) -T$(SDK_DIR)/Ld/Link.ld -nostartfiles -Wl,--gc-sections -Wl,-Map=$(TARGET).map -L$(SDK_DIR)/StdPeriphDriver -lISP583

# Upstream HID Remapper Platform-Agnostic Core (exclude Pico/TinyUSB-specific main.cc & out_report.cc)
ALL_REMAPPER_SRCS = $(wildcard $(REMAPPER_DIR)/*.cc)
REMAPPER_SRCS = $(filter-out $(REMAPPER_DIR)/main.cc $(REMAPPER_DIR)/out_report.cc $(REMAPPER_DIR)/usb_descriptors.cc, $(ALL_REMAPPER_SRCS))


INCLUDES = \
	-Isrc \
	-I$(REMAPPER_DIR) \
	-I$(SDK_DIR)/StdPeriphDriver/inc \
	-I$(SDK_DIR)/RVMSIS

DEFS = -DCH58x -DPERSISTED_CONFIG_SIZE=4096

CFLAGS = $(MCU_FLAGS) $(INCLUDES) $(DEFS) -Os -Wall -include stddef.h -Wno-attributes
CXXFLAGS = $(CFLAGS) -std=c++17 -fno-exceptions -fno-rtti
ASFLAGS = $(MCU_FLAGS) -x assembler-with-cpp


# SDK Startup & Peripheral Sources
ASM_SRCS = $(SDK_DIR)/Startup/startup_CH583.S
C_SRCS = $(wildcard $(SDK_DIR)/StdPeriphDriver/*.c)

# Upstream HID Remapper Platform-Agnostic Core
REMAPPER_SRCS = \
	$(REMAPPER_DIR)/remapper.cc \
	$(REMAPPER_DIR)/descriptor_parser.cc \
	$(REMAPPER_DIR)/config.cc \
	$(REMAPPER_DIR)/our_descriptor.cc \
	$(REMAPPER_DIR)/interval_override.cc \
	$(REMAPPER_DIR)/globals.cc \
	$(REMAPPER_DIR)/crc.cc \
	$(REMAPPER_DIR)/ps4.cc \
	$(REMAPPER_DIR)/stadia.cc


# Local CH582F Port Sources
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

