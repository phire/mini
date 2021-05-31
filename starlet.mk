ifeq ($(strip $(WIIDEV)),)
$(error "Set WIIDEV in your environment.")
endif

PREFIX = $(WIIDEV)/bin/armeb-eabi-

CFLAGS = -mbig-endian -mcpu=arm926ej-s
CFLAGS += -ffreestanding -fomit-frame-pointer -ffunction-sections -fno-delete-null-pointer-checks
CFLAGS += -nostdinc -isystem $(shell $(CC) -print-file-name=include) -isystem sysinc
CFLAGS += -Wall -Wextra -Os -pipe
ASFLAGS =
LDFLAGS = -mbig-endian -n -nostartfiles -nodefaultlibs -Wl,-gc-sections

