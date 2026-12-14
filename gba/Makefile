# gba/Makefile -- the Generation 3 save editor, as a GBA multiboot program.
#
#   make test                        the portable core, on the host
#   make test ROM=x.gba SYM=x.sym    also against a ROM and pret's symbols
#   make                             editor.mb (arm-none-eabi-gcc)
#   make font                        src/font_data.c from tools/font.txt
CORE := src/g3save.c src/mon.c src/g3text.c src/growth.c src/romdata.c src/edit.c src/fields.c src/sav3.c src/slots.c src/mem.c src/legal.c src/xfer.c src/rtc.c
HOSTCC ?= cc

.PHONY: all test font clean mgba oracle mgba-oracle fields-oracle sav-oracle legal-oracle legal-judge no-assets broker-e2e
all: build/editor.mb

CROSS ?= arm-none-eabi-
GBA_CFLAGS := -mcpu=arm7tdmi -mthumb -mthumb-interwork -O2 -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns \
              -std=c11 -Wall -Wextra -ffunction-sections -fdata-sections
GBA_SRC := $(CORE) gba/main.c gba/hw.c gba/flash.c gba/link.c gba/libc_min.c src/font_data.c

build/editor.elf: gba/crt0.s gba/editor.ld $(GBA_SRC) src/*.h gba/*.h | build
	$(CROSS)gcc $(GBA_CFLAGS) -nostdlib -nostartfiles -T gba/editor.ld -Wl,--gc-sections \
	    -Wl,-Map,build/editor.map -o $@ gba/crt0.s $(GBA_SRC) -lgcc

# The image: everything up to the footer (.bss and the status block are not sent)
build/editor.mb: build/editor.elf
	$(CROSS)objcopy -O binary -j .text -j .data -j .iwram -j .mbfoot $< $@
	@size=$$(stat -c %s $@); echo "editor.mb: $$size bytes"; \
	    test $$size -le 262144 || { echo "too big for multiboot"; exit 1; }

build:
	mkdir -p build

build/test_core: test/test_core.c $(CORE) src/*.h | build
	$(HOSTCC) -std=gnu11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -o $@ test/test_core.c $(CORE)

build/test_flash: test/test_flash.c gba/flash.c gba/flash.h src/g3save.c src/mem.c src/*.h | build
	$(HOSTCC) -std=gnu11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -DFLASH_HOST -o $@ \
	    test/test_flash.c gba/flash.c src/g3save.c src/mem.c

build/test_fields: test/test_fields.c src/fields.c src/mon.c src/g3text.c src/mem.c src/*.h | build
	$(HOSTCC) -std=gnu11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -o $@ \
	    test/test_fields.c src/fields.c src/mon.c src/g3text.c src/mem.c

build/test_xfer: test/test_xfer.c src/xfer.c src/xfer.h | build
	$(HOSTCC) -std=gnu11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -o $@ test/test_xfer.c src/xfer.c

# the editor's link core as a library, for the broker's test
build/libxfer.so: test/xfer_shim.c src/xfer.c src/xfer.h | build
	$(HOSTCC) -std=gnu11 -O1 -g -Wall -Wextra -shared -fPIC -o $@ test/xfer_shim.c src/xfer.c

test: build/test_core build/test_flash build/test_fields build/test_legal build/test_xfer build/test_rtc build/libxfer.so $(if $(ROM),no-assets)
	./build/test_core $(if $(ROM),"$(ROM)" "$(SYM)")
	./build/test_xfer
	./build/test_rtc
	python3 -I test/test_broker.py build/libxfer.so
	./build/test_flash
	./build/test_fields
	mkdir -p build/legal
	./build/test_legal build/legal

# The cartridge clock's driver against a model of the chip and pret's siirtc.c
# (fetched, pinned, into build/ref: test/fetch_siirtc.py)
build/ref/siirtc_host.c: test/fetch_siirtc.py
	python3 -I test/fetch_siirtc.py build/ref

build/test_rtc: test/test_rtc.c test/siirtc_shim.h src/rtc.c src/rtc.h build/ref/siirtc_host.c | build
	$(HOSTCC) -std=gnu11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -Wno-unused-variable -Wno-unused-const-variable -Itest -Ibuild/ref -o $@ \
	    test/test_rtc.c src/rtc.c build/ref/siirtc_host.c

TEST_LEGAL_SRC := test/test_legal.c src/legal.c src/mon.c src/growth.c src/mem.c src/romdata.c src/g3text.c
build/test_legal: $(TEST_LEGAL_SRC) src/*.h | build
	$(HOSTCC) -std=gnu11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -o $@ $(TEST_LEGAL_SRC)

# The legality checker's verdicts, each compared with PKHeX's LegalityAnalysis
legal-oracle: build/test_legal build/oracle/Oracle.dll
	rm -rf build/legal && mkdir -p build/legal
	./build/test_legal build/legal $(if $(ROM),"$(ROM)")
	python3 -I test/test_legal.py build/legal dotnet build/oracle/Oracle.dll

# PKHeX makes up to two legal Emerald Pokemon per species; ours must report no
# error on any of them. Needs the ROM (its learnsets), so not run in CI.
legal-judge: build/test_legal build/oracle/Oracle.dll
	test -n "$(ROM)"
	rm -rf build/judge && mkdir -p build/judge
	dotnet build/oracle/Oracle.dll gen-legal build/judge
	./build/test_legal judge build/judge "$(ROM)"

TEST_SAV_SRC := test/test_sav.c src/sav3.c src/fields.c src/g3save.c src/g3text.c src/mon.c src/slots.c \
                src/edit.c src/growth.c src/mem.c
build/test_sav: $(TEST_SAV_SRC) src/*.h | build
	$(HOSTCC) -std=gnu11 -O1 -g -Wall -Wextra -fsanitize=address,undefined -o $@ $(TEST_SAV_SRC)

# The trainer and bag editors on a blank Emerald save PKHeX makes, the result
# read back by PKHeX (no ROM needed)
sav-oracle: build/test_sav build/oracle/Oracle.dll
	dotnet build/oracle/Oracle.dll blank-e build/blank-e.sav
	./build/test_sav build/blank-e.sav build/sav-out.sav
	python3 -I test/test_sav.py build/sav-out.sav dotnet build/oracle/Oracle.dll

# Sprites are read from the cartridge at run time: none of the ROM's artwork
# may be packed into the image (with a ROM; make test runs it then)
no-assets: build/editor.mb
	python3 -I test/no_assets.py build/editor.mb "$(ROM)" "$(SYM)"

# Every PK3 field the editor writes, read back by PKHeX itself (no ROM needed)
fields-oracle: build/test_fields build/oracle/Oracle.dll
	rm -rf build/fields && mkdir -p build/fields
	./build/test_fields build/fields > /dev/null
	python3 -I test/test_fields.py build/fields dotnet build/oracle/Oracle.dll

font:
	python3 tools/mkfont.py tools/font.txt src/font_data.c

clean:
	rm -rf build

# The editor on a real Emerald save in mGBA, then Emerald loading the result.
# Needs gbagate's mGBA harness built (GBAGATE=path) and a ROM you own.
mgba: build/editor.mb
	GBAGATE=$(GBAGATE) python3 -I test/mgba/editor_emerald.py "$(ROM)" build/editor.mb build/editor-shots

# PKHeX.Core as the test oracle: it reads the saves the mGBA test leaves and
# says what they hold (test/oracle). Needs the .NET 10 SDK.
# rebuilt when PKHeX.Core changes too, not only the oracle's own files: some
# of its paths have spaces, which make cannot take as prerequisites, so ask
# find whether any source is newer than the oracle
ORACLE_STALE := $(shell [ -f build/oracle/Oracle.dll ] && find ../PKHeX.Core \( -name '*.cs' -o -name '*.csproj' \) -newer build/oracle/Oracle.dll -print -quit 2>/dev/null)
build/oracle/Oracle.dll: test/oracle/Program.cs test/oracle/Oracle.csproj $(if $(ORACLE_STALE),FORCE)
	dotnet build test/oracle/Oracle.csproj -c Release -v q -o build/oracle
FORCE:

oracle: build/oracle/Oracle.dll

# the mGBA test, with PKHeX's reading of its saves checked too
# Export and Import end to end: the editor in mGBA on gbagate's simulated
# cable to its GB-Link simulator (GBLINK_SIM: a 2.2.7 or a 3.0 build), driven
# by tools/pk3broker.py. Needs the ROM and gbagate's harness: not in CI.
broker-e2e: build/editor.mb build/oracle/Oracle.dll
	ORACLE="dotnet build/oracle/Oracle.dll" GBAGATE=$(GBAGATE) $(if $(GBLINK_SIM),GBLINK_SIM=$(GBLINK_SIM)) \
	    python3 -I test/mgba/broker_e2e.py "$(ROM)" build/editor.mb build/broker-shots

mgba-oracle: build/editor.mb build/oracle/Oracle.dll
	ORACLE="dotnet build/oracle/Oracle.dll" GBAGATE=$(GBAGATE) python3 -I test/mgba/editor_emerald.py "$(ROM)" build/editor.mb build/editor-shots
