# GTA San Andreas (Xbox recomp) for the PlayStation 5 - the bundle payload: the
# whole port in one ELF (gtasa-ps5.elf).
#   make PS5_PAYLOAD_SDK=<sdk> BUNDLE=<archive from make_bundle.py> [OUT=<dir>]
# ps5/tools/package.sh builds it for a release.
# SPDX-License-Identifier: MIT
ifndef PS5_PAYLOAD_SDK
$(error PS5_PAYLOAD_SDK is undefined)
endif
ifndef BUNDLE
$(error BUNDLE (the archive ps5/tools/make_bundle.py makes) is undefined)
endif
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

OUT ?= .
ELF := $(OUT)/gtasa-ps5.elf
SRC := bundle.c inflate.c ../../src/install.c ../common/launch.c
HDR := inflate.h ../../src/install.h ../common/launch.h
CFLAGS := -std=c11 -O2 -Wall -Wextra -Werror -I../../src -I../common $(EXTRA_CFLAGS)
LDLIBS := -lSceSystemService -lSceUserService

all: $(ELF)

$(OUT)/bundle_data.o: bundle_data.S $(BUNDLE)
	mkdir -p $(OUT)
	$(CC) -c -DBUNDLE_FILE='"$(abspath $(BUNDLE))"' -o $@ bundle_data.S

$(ELF): $(SRC) $(HDR) $(OUT)/bundle_data.o
	$(CC) $(CFLAGS) -o $@ $(SRC) $(OUT)/bundle_data.o $(LDLIBS)
	$(STRIP) --strip-debug $@ 2>/dev/null || true

clean:
	rm -f $(ELF) $(OUT)/bundle_data.o

.PHONY: all clean
