# STM32F407 firmware build with STM32CubeCLT or another Arm GNU toolchain.

.DEFAULT_GOAL := all
.DELETE_ON_ERROR:

TARGET ?= zhenjing3
BUILD_DIR ?= build
DEBUG ?= 1
OPT ?= -Og

TOOL_PREFIX := $(if $(GCC_PATH),$(GCC_PATH)/)arm-none-eabi-
CC := "$(TOOL_PREFIX)gcc"
OBJCOPY := "$(TOOL_PREFIX)objcopy"
SIZE := "$(TOOL_PREFIX)size"

HAL_DIR := Drivers/STM32F4xx_HAL_Driver
HAL_MODULES := rcc rcc_ex flash flash_ex flash_ramfunc gpio dma_ex dma \
               pwr pwr_ex cortex
HAL_SOURCES := $(addprefix $(HAL_DIR)/Src/stm32f4xx_hal_,$(addsuffix .c,$(HAL_MODULES))) \
               $(HAL_DIR)/Src/stm32f4xx_hal.c \
               $(addprefix $(HAL_DIR)/Src/stm32f4xx_hal_,exti.c uart.c rtc.c rtc_ex.c iwdg.c)

CORE_DIR := APP/Core
CORE_SOURCES := $(CORE_DIR)/Src/main.c $(CORE_DIR)/Src/app_dma.c \
                $(CORE_DIR)/Src/stm32f4xx_it.c $(CORE_DIR)/Src/stm32f4xx_hal_msp.c \
                $(HAL_SOURCES) \
                $(CORE_DIR)/Src/system_stm32f4xx.c $(CORE_DIR)/Src/sysmem.c $(CORE_DIR)/Src/syscalls.c

# Discover application and framework components for the FAL-only build.
# APP is scanned one level deeper (e.g. APP/task/encoder/) but APP/Core is
# excluded because it is handled through CORE_SOURCES above.
APP_SUBDIRS := $(filter-out APP/Core/%,$(wildcard APP/*/ APP/*/*/))
COMPONENT_DIRS := APP $(APP_SUBDIRS) $(wildcard framework/bsp/*/ framework/lib/*/ framework/component/*/) framework/bsp
COMPONENT_DIRS := $(filter-out framework/lib/flashdb,$(patsubst %/,%,$(COMPONENT_DIRS)))
COMPONENT_SOURCES := $(foreach dir,$(COMPONENT_DIRS),$(wildcard $(dir)/*.c))
COMPONENT_HEADERS := $(foreach dir,$(COMPONENT_DIRS),$(wildcard $(dir)/*.h))

# FreeRTOS kernel: the seven top-level .c files are picked up by COMPONENT_SOURCES
# above; the port layer and the chosen heap (heap_4) are added explicitly here.
FREERTOS_DIR := framework/component/freertos
FREERTOS_PORT_DIR := $(FREERTOS_DIR)/portable/GCC/ARM_CM4F
FREERTOS_SOURCES := $(FREERTOS_PORT_DIR)/port.c \
                    $(FREERTOS_DIR)/portable/MemMang/heap_4.c
FREERTOS_INCLUDE_DIRS := $(FREERTOS_DIR)/include $(FREERTOS_PORT_DIR)

C_SOURCES := $(CORE_SOURCES) $(COMPONENT_SOURCES) $(FREERTOS_SOURCES)
STARTUP := startup_stm32f407xx.s
LDSCRIPT := STM32F407XX_FLASH.ld

MCU_FLAGS := -mcpu=cortex-m4 -mthumb -mfpu=fpv4-sp-d16 -mfloat-abi=hard
INCLUDE_DIRS := $(CORE_DIR)/Inc framework $(HAL_DIR)/Inc $(HAL_DIR)/Inc/Legacy \
                Drivers/CMSIS/Device/ST/STM32F4xx/Include Drivers/CMSIS/Include \
                $(sort $(dir $(COMPONENT_HEADERS))) $(FREERTOS_INCLUDE_DIRS)

CPPFLAGS += -DUSE_HAL_DRIVER -DSTM32F407xx $(addprefix -I,$(INCLUDE_DIRS))
CFLAGS += $(OPT) -Wall -fdata-sections -ffunction-sections
ASFLAGS += $(OPT)
ifeq ($(DEBUG),1)
CFLAGS += -g -gdwarf-2
ASFLAGS += -g -gdwarf-2
endif
LDFLAGS += -specs=nano.specs -T$(LDSCRIPT) -Wl,-Map=$(BUILD_DIR)/$(TARGET).map,--cref -Wl,--gc-sections
LDLIBS += -lc -lm -lnosys

# Keep source-relative paths so files with the same name get separate objects.
OBJ_DIR := $(BUILD_DIR)/obj
# Keep the output ISR and its data path optimized in the default debug build.
ifeq ($(OPT),-Og)
$(addprefix $(OBJ_DIR)/,APP/Core/Src/app_dma.o APP/message/message.o framework/lib/loopbuf/loopbuf.o framework/bsp/dma/drvp_dma.o framework/bsp/dma/drv_dma.o): CFLAGS += -O2
endif
OBJECTS := $(addprefix $(OBJ_DIR)/,$(C_SOURCES:.c=.o) $(STARTUP:.s=.o))
ELF := $(BUILD_DIR)/$(TARGET).elf
HEX := $(BUILD_DIR)/$(TARGET).hex
BIN := $(BUILD_DIR)/$(TARGET).bin
DEPFLAGS = -MMD -MP -MF "$(@:.o=.d)" -MT "$@"

.PHONY: all clean
all: $(ELF) $(HEX) $(BIN)

$(OBJ_DIR)/%.o: %.c Makefile
	@mkdir -p "$(@D)"
	$(CC) $(MCU_FLAGS) $(CPPFLAGS) $(CFLAGS) $(DEPFLAGS) \
		-Wa,-a,-ad,-alms="$(@:.o=.lst)" -c "$<" -o "$@"

$(OBJ_DIR)/%.o: %.s Makefile
	@mkdir -p "$(@D)"
	$(CC) $(MCU_FLAGS) $(CPPFLAGS) $(ASFLAGS) $(DEPFLAGS) \
		-x assembler-with-cpp -c "$<" -o "$@"

$(ELF): $(OBJECTS) $(LDSCRIPT) Makefile
	$(CC) $(MCU_FLAGS) $(LDFLAGS) $(OBJECTS) $(LDLIBS) -o "$@"
	$(SIZE) "$@"

$(HEX): $(ELF)
	$(OBJCOPY) -O ihex "$<" "$@"

$(BIN): $(ELF)
	$(OBJCOPY) -O binary -S "$<" "$@"

clean:
	rm -rf -- "$(BUILD_DIR)"

-include $(OBJECTS:.o=.d)
