# GTA San Andreas (Xbox recomp) for the PlayStation 5 - the installer payload.
#   make PS5_PAYLOAD_SDK=<sdk> [OUT=<dir>]
# ps5/tools/build.sh builds it into build-ps5/payloads/ and link-title.sh puts it
# in the title folder as payloads/gtasa-installer.elf.
# SPDX-License-Identifier: MIT
ifndef PS5_PAYLOAD_SDK
$(error PS5_PAYLOAD_SDK is undefined)
endif
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

OUT ?= .
ELF := $(OUT)/gtasa-installer.elf
SRC := installer.c ../../src/install.c ../common/launch.c
CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror -I../../src -I../common
LDLIBS := -lSceSystemService -lSceUserService

all: $(ELF)

$(ELF): $(SRC) ../../src/install.h ../common/launch.h
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -o $@ $(SRC) $(LDLIBS)
	$(STRIP) --strip-debug $@ 2>/dev/null || true

clean:
	rm -f $(ELF)

.PHONY: all clean
