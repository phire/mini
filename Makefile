include starlet.mk

# enabled usbgecko support
CFLAGS += -DCAN_HAZ_USBGECKO

# Disable hardware we don't want
# 	This includes NAND, CRYPTO, MMC, SD, EEPROM
#   as all file systems are now disabled, the fat32 driver is also disabled
#
# This saves a lot of memory and makes things slightly safer.
CFLAGS += -DDISABLE_UNNEDDED_HARDWARE

ASFLAGS += -D_LANGUAGE_ASSEMBLY
CFLAGS += -DCAN_HAZ_IRQ -DCAN_HAZ_IPC -fcallgraph-info=su,da
LDSCRIPT = mini.ld

ELFLOADER = elfloader/elfloader.bin
MAKEBIN = $(CURDIR)/makebin.py

TARGET = armboot-sym.elf
TARGET_STRIPPED = armboot.elf
TARGET_BIN = armboot.bin
OBJS = start.o main.o ipc.o vsprintf.o string.o gecko.o memory.o memory_asm.o \
	utils_asm.o utils.o ff.o diskio.o sdhc.o powerpc_elf.o powerpc.o panic.o \
	irq.o irq_asm.o exception.o exception_asm.o seeprom.o crypto.o nand.o \
	boot2.o ldhack.o sdmmc.o thread.o thread_asm.o aeabi_divmod.o aeabi_divmod_asm.o \
	mutex.o channel.o rpc.o

include common.mk

all: $(TARGET_BIN)

$(OBJDIR)/main.o: main.c git_version.h

$(TARGET_STRIPPED): $(TARGET)
	@echo  "STRIP	$@"
	@$(STRIP) $< -o $@

$(TARGET_BIN): $(TARGET_STRIPPED) $(ELFLOADER)
	@echo  "MAKEBIN	$@"
	@$(MAKEBIN) $(ELFLOADER) $< $@

upload: $(TARGET_BIN)
	@$(WIIDEV)/bin/bootmii -a $<

git_version.h: describesimple.sh
	@echo "  GITVER    $@"
	@echo 'const char git_version[] = "'`./describesimple.sh`'";' > git_version.h

clean: myclean

$(ELFLOADER):
	@$(MAKE) -C elfloader

myclean:
	-rm -f $(TARGET) $(TARGET_STRIPPED) $(TARGET_BIN) git_version.h
	@$(MAKE) -C elfloader clean

