DEBUG = 0

# jit = assembly interpreter plus translator, asm = interpreter only
CPU_CORE       = jit
# 0 = HuCard, 1 = Super CD-ROM2, 2 = that and the Arcade Card, both = a disc with 1 and 2, see src/disc.S
CD_MEMORY     ?= both
# Where objects go, and which of the two programs this is. Only for the builds that "both" starts.
O             ?=
DISC_PART     ?= 0
# Where the first keeps the second, up to the end of the RAM
KEPT           = 0x1d0000
# HuCard support needs the card in the build: HUCARD=game.pce. CD builds go without it by
# default, which leaves more room and shorter code for CD games.
ifeq ($(CD_MEMORY),0)
HUCARD        ?= $(wildcard src/rom/shanghai.pce)
ifeq ($(HUCARD),)
$(error CD_MEMORY=0 needs a HuCard: HUCARD=game.pce)
endif
else ifeq ($(CPU_CORE),c)
$(error CDs require CPU_CORE=asm or jit)
endif
ifneq ($(HUCARD),)
ASFLAGS       += -DHUCARD='"$(HUCARD)"' -DHUCARD_GAMES=1
CFLAGS        += -DHUCARD_GAMES=1
else
ASFLAGS       += -DHUCARD_GAMES=0
CFLAGS        += -DHUCARD_GAMES=0
endif
# For tests: start the HuCard without a menu, with the CD RAM in place
BOOT_HUCARD   ?= 0
ifeq ($(BOOT_HUCARD)$(HUCARD),1)
$(error BOOT_HUCARD=1 needs HUCARD=game.pce)
endif
CFLAGS        += -DBOOT_HUCARD=$(BOOT_HUCARD)
ASFLAGS       += -DBOOT_HUCARD=$(BOOT_HUCARD)
CFLAGS        += -DPCE_CD_MEMORY=$(CD_MEMORY)
ASFLAGS       += -DPCE_CD_MEMORY=$(CD_MEMORY)
CFLAGS        += -DDISC_PART=$(DISC_PART) -DKEPT=$(KEPT)
ASFLAGS       += -DDISC_PART=$(DISC_PART) -DKEPT=$(KEPT)

# us = TurboGrafx-16. Most US HuCards refuse to run on a Japanese console.
REGION        ?= jp
ifeq ($(REGION),us)
ASFLAGS       += -DPCE_REGION=0
endif
# Test builds: DET=1 runs on guest time and logs state hashes (src/det.c),
# PAD_SCRIPT=1 replaces the pad with input scripted by guest frame.
DET           ?= 0
PAD_SCRIPT    ?= 0
# The MODE switches show the registers of the guest and stop it, instead of going back to the menu
DEBUGGER      ?= 0
# 1: hardware tests in the menu and on the disc (src/hwtest), and a screen with the registers if the program stops (src/stop.c)
HWTESTS       ?= 0
DEFS           = -DHWTESTS=$(HWTESTS) -DDEBUGGER=$(DEBUGGER) -DDET=$(DET) -DPAD_SCRIPT=$(PAD_SCRIPT) $(TEST_DEFS)
CFLAGS        += $(DEFS)
ASFLAGS       += $(DEFS)

CD_OBJECTS     =
ifeq ($(HWTESTS),1)
STOP_OBJECTS   = src/stop.o src/stopc.o
endif
OBJECTS        = src/main.o src/emu.o src/save.o src/det.o $(STOP_OBJECTS) \
		src/mem.o src/memintf.o \
		src/rom/hes.o src/rom/rom.o src/rom/tmprom.o \
		src/cpu/cpu.o src/cpu/idle.o \
		src/bios/bios.o src/bios/psg.o src/bios/trap.o src/bios/fsys.o \
		src/io/cdrom.o src/io/disc.o src/io/arcade.o src/io/ext2.o \
			src/io/intctrl.o src/io/ioprt.o \
			src/io/psg.o src/io/tmr.o \
			src/io/vce.o src/io/backdrop.o src/io/vdc.o src/io/vdcline.o \
		src/ui/ui.o

# Fit the copy routines in alignment padding before the assembly core in the Arcade build.
ifeq ($(CD_MEMORY),2)
OBJECTS       += src/copy.o
endif

ifeq ($(CPU_CORE),c)
CFLAGS        += -DCPUCORE_C=1
OBJECTS       += src/cpu/$(CPU_CORE)/core.o
else ifeq ($(CPU_CORE),asm)
CFLAGS        += -DCPUCORE_ASM=1
OBJECTS       += src/cpu/$(CPU_CORE)/core.o src/cpu/asm/late.o
else ifeq ($(CPU_CORE),jit)
# The assembly interpreter plus a translator
CFLAGS        += -DCPUCORE_ASM=1 -DJIT=1
ASFLAGS       += -DJIT=1
OBJECTS       += src/cpu/asm/core.o src/cpu/jit/jit.o src/cpu/jit/rt2.o src/cpu/jit/loops.o src/cpu/asm/late.o
endif

ifeq ($(DEBUG),1)
CFLAGS        += -O0 -g
ASFLAGS       += -g
LDFLAGS       += -g
else
CFLAGS        += -O3
endif

CFLAGS        += -std=gnu99 -ffreestanding

# Otherwise link last, see src/copy.S
ifneq ($(CD_MEMORY),2)
OBJECTS       += src/copy.o
endif
OBJECTS       := $(addprefix $(O),$(OBJECTS))

ELF_TARGET     = $(O)fxeng.elf
BIN_TARGET     = $(O)fxeng.bin
ADD_FILES      = 
CDOUT          = fxeng_cd
CFLAGS        += -Isrc/ -I$(or $(O),./)
ASFLAGS       += -Isrc/

TARGETS       += $(ELF_TARGET) $(BIN_TARGET)
# llvm = https://github.com/gameblabla/v810-llvm-pcfx, gcc = v810-gcc 4.9 in PATH, to compare with
TOOLCHAIN     ?= llvm
V810_LLVM     ?= $(HOME)/Documents/DEV/v810-llvm/pcfx-v810-llvm/install
LIBGAMEFX     ?= $(HOME)/Documents/DEV/FE_game/pcfx/libgamefx
GAMEFX_BUILD   = gamefx-$(TOOLCHAIN)
ifeq ($(TOOLCHAIN),llvm)
CC             = $(V810_LLVM)/bin/clang --target=v810-unknown-pcfx
AS             = $(CC)
LD             = $(V810_LLVM)/bin/ld.lld
NM             = $(V810_LLVM)/bin/llvm-nm
OBJCOPY        = $(V810_LLVM)/bin/llvm-objcopy
CFLAGS        += -Wno-deprecated-non-prototype -Wno-constant-conversion
GAMEFX_TOOLS   = V810_LLVM=$(V810_LLVM)
# An undefined name in #if is 0, which would leave things out without a word.
CFLAGS        += -Wundef-prefix=CD_,PCE_,BOOT_,HUCARD_,DISC_ -Werror=undef-prefix
ASFLAGS       += -Wundef-prefix=CD_,PCE_,BOOT_,HUCARD_,DISC_ -Werror=undef-prefix
else
CC             = v810-gcc
AS             = v810-gcc
LD             = v810-ld
NM             = v810-nm
OBJCOPY        = v810-objcopy
CFLAGS        += -mno-prolog-function -mbig-switch -mv810
GAMEFX_TOOLS   = V810_LLVM=
endif
CFLAGS        += -I$(LIBGAMEFX)/include -nostdlib
LIBS           = -L$(GAMEFX_BUILD) -lgamefx
LDFLAGS       += -T$(LIBGAMEFX)/ldscripts/v810.x $(GAMEFX_BUILD)/crt0.o --as-needed --gc-sections

.PHONY: all cd clean install .FORCE

ifeq ($(CD_MEMORY),both)
ifeq ($(BOOT_HUCARD),1)
$(error BOOT_HUCARD=1 needs CD_MEMORY=1 or 2)
endif
all: $(TARGETS)
obj/super/fxeng.bin: .FORCE $(GAMEFX_BUILD)/libgamefx.a
	@$(MAKE) CD_MEMORY=1 DISC_PART=1 O=obj/super/ obj/super/fxeng.bin
# This one does without the HuCard, and uses its RAM.
obj/arcade/fxeng.bin: .FORCE $(GAMEFX_BUILD)/libgamefx.a
	@$(MAKE) CD_MEMORY=2 DISC_PART=2 HUCARD= O=obj/arcade/ obj/arcade/fxeng.bin
$(BIN_TARGET): src/disc.S src/disc.ld src/cdmem.h obj/super/fxeng.bin obj/arcade/fxeng.bin
	$(AS) $(ASFLAGS) -DFIRST='"obj/super/fxeng.bin"' -DSECOND='"obj/arcade/fxeng.bin"' $< -c -o obj/disc.o
	$(LD) -T src/disc.ld obj/disc.o -o obj/disc.elf
	@set -- $$($(NM) obj/disc.elf | awk '$$3=="_kept" || $$3=="_kept_end" {print "0x"$$1}' | sort); \
	test $$(($$2 - $$1)) -le $$((0x200000 - $(KEPT))) || { echo "The Arcade build does not fit behind KEPT"; exit 1; }
	$(OBJCOPY) -O binary obj/disc.elf $@
# For its symbols
$(ELF_TARGET): obj/super/fxeng.bin
	cp obj/super/fxeng.elf $@
else
all: $(OBJECTS) $(TARGETS)
endif

$(CD_OBJECTS): .FORCE lbas.h

# Objects of the two toolchains, or of other options, cannot be linked together.
OPTIONS = $(TOOLCHAIN) $(CPU_CORE) $(CD_MEMORY) $(DISC_PART) $(HUCARD) $(BOOT_HUCARD) $(REGION) $(DEBUG) $(DEFS)
$(OBJECTS): $(O).toolchain
$(O).toolchain: .FORCE
	@mkdir -p $(@D)
	@echo '$(OPTIONS)' | cmp -s - $@ || echo '$(OPTIONS)' > $@

$(O)src/cpu/asm/core.o: src/cpu/asm/ops.inc.S src/cpu/asm/prims.inc.S src/cpu/asm/regs.h src/cpu/jit/rt.S src/cpu/jit/jit.h
$(O)src/cpu/asm/late.o: src/cpu/asm/regs.h
$(O)src/cpu/jit/rt2.o: src/cpu/asm/regs.h src/cpu/jit/jit.h
# Speed comes from a small footprint in the instruction cache here.
$(O)src/cpu/jit/jit.o: CFLAGS += -O2
$(O)src/cpu/jit/loops.o: CFLAGS += -O2
$(O)src/cpu/jit/jit.o $(O)src/cpu/jit/loops.o: src/cpu/jit/jit.h
$(O)src/rom/tmprom.o: .FORCE
$(O)src/mem.o $(O)src/io/arcade.o: src/cdmem.h .FORCE
$(O)src/save.o: src/save.h src/low.h
$(O)src/ui/ui.o $(O)src/stopc.o: $(O)revision.h src/stop.h src/low.h
$(O)src/stop.o $(O)src/io/vce.o $(O)src/cpu/asm/core.o: src/low.h
$(O)src/main.o $(O)src/ui/ui.o: src/io/vce.h
$(O)src/stopc.o: src/stop.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $< -c -o $@
# Shown by the menu: when the source is from, and a + if it was changed since
REVISION := $(shell git log -1 --date=format:%Y-%m-%d --format='Rev %cd %h' -- . 2>/dev/null && { git diff --quiet HEAD -- src Makefile || echo +; })
$(O)revision.h: .FORCE
	@mkdir -p $(@D)
	@echo '#define REVISION "$(or $(subst $() +,+,$(REVISION)),Rev unknown)"' > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@
# Nothing here has to be fast, and the Arcade build needs the room.
$(O)src/save.o $(O)src/stopc.o $(O)src/ui/ui.o $(O)src/main.o $(O)src/io/disc.o $(O)src/bios/bios.o: CFLAGS += -Os
$(O)src/mem.o: CFLAGS += -O2
ifeq ($(CD_MEMORY)$(TOOLCHAIN),2llvm)
# Room for JIT_CHUNKS. The last two do run in a game, but these are not what it waits for.
$(O)src/save.o $(O)src/ui/ui.o $(O)src/io/disc.o $(O)src/bios/bios.o $(O)src/io/cdrom.o $(O)src/bios/psg.o $(O)src/cpu/jit/jit.o: CFLAGS += -Oz
$(O)src/io/vdcline.o: CFLAGS += -Os
endif
$(O)src/io/disc.o: src/io/disc.h src/cdmem.h
$(O)src/io/cdrom.o: src/io/disc.h src/io/adpcm.h src/bios/bios.h
$(O)src/bios/bios.o $(O)src/bios/psg.o: src/bios/bios.h src/bios/psgdata.h src/low.h .FORCE
$(O)src/cpu/c/core.o: src/cpu/c/core.c src/cpu/c/ops.inc.c src/cpu/c/prims.inc.c

$(O)%.o: %.S
	@mkdir -p $(@D)
	$(AS) $(ASFLAGS) $< -c -o $@
$(O)%.o: %.s
	@mkdir -p $(@D)
	$(AS) $(ASFLAGS) $< -c -o $@
$(O)%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $< -c -o $@
$(GAMEFX_BUILD)/libgamefx.a: .FORCE
	@$(MAKE) -s -f $(LIBGAMEFX)/Makefile BUILD=$(CURDIR)/$(GAMEFX_BUILD) $(GAMEFX_TOOLS)
ifneq ($(CD_MEMORY),both)
ifeq ($(DISC_PART),1)
LDFLAGS       += --defsym __stack=$(KEPT)
RAM_END        = $(KEPT) - 0x4000
else
ifeq ($(CD_MEMORY),2)
# Sapphire needs 1 KiB of stack.
RAM_END        = 0x1fe000
else
RAM_END        = 0x1fc000
endif
endif
$(ELF_TARGET): $(OBJECTS) $(GAMEFX_BUILD)/libgamefx.a
	$(LD) $(LDFLAGS) $(OBJECTS) $(LIBS) -o $@
	@end=$$($(NM) $@ | awk '$$3=="__end" {print "0x"$$1}'); \
	test $$((end)) -le $$(($(RAM_END))) || { echo "Image exceeds RAM with the stack reserve. Leave HUCARD out"; exit 1; }
$(BIN_TARGET): $(ELF_TARGET)
	$(OBJCOPY) -O binary $< $@
endif
cd: $(TARGETS)
	bincat out.bin lbas.h $(BIN_TARGET) $(ADD_FILES)
	make cdclean -C .
	make all -C .
	bincat out.bin lbas.h $(BIN_TARGET) $(ADD_FILES)
	pcfx-cdlink cdlink.txt $(CDOUT)
ifeq ($(CD_MEMORY)$(HWTESTS),both1)
	$(MAKE) obj/hwtest.bin
	@test $$(wc -c < out.bin) -le $$((198 * 2048)) || { echo "The program reaches the hardware tests on the disc"; exit 1; }
	@test $$(wc -c < obj/hwtest.bin) -le $$((32 * 2048)) || { echo "The hardware tests are too large"; exit 1; }
	dd if=obj/hwtest.bin of=$(CDOUT).bin bs=2048 seek=200 conv=notrunc status=none
endif

# The hardware tests, see src/hwtest/hwtest.c. They use the code for the drive that the games run on.
HW_OBJECTS = $(addprefix obj/hw/,hwtest.o drive.o stop.o stopc.o disc.o)
HW_CFLAGS  = $(filter-out -DDISC_PART=% -DPCE_CD_MEMORY=%,$(CFLAGS)) -DDISC_PART=0 -DPCE_CD_MEMORY=1 -DHWTEST=1 -Os
obj/hw/hwtest.o: src/hwtest/hwtest.c
obj/hw/drive.o: src/hwtest/drive.c
obj/hw/disc.o: src/io/disc.c
obj/hw/stopc.o: src/stop.c
$(filter-out obj/hw/stop.o,$(HW_OBJECTS)): $(O)revision.h .FORCE
	@mkdir -p $(@D)
	$(CC) $(HW_CFLAGS) $(filter src/%.c,$^) -c -o $@
obj/hw/stop.o: src/stop.S src/low.h
	@mkdir -p $(@D)
	$(AS) $(ASFLAGS) $< -c -o $@
obj/hwtest.elf: $(HW_OBJECTS) $(GAMEFX_BUILD)/libgamefx.a
	$(LD) $(LDFLAGS) $(HW_OBJECTS) $(LIBS) -o $@
obj/hwtest.bin: obj/hwtest.elf src/hwtest/boot.S
	$(OBJCOPY) -O binary $< obj/hw/program.bin
	$(AS) $(ASFLAGS) -DPROGRAM='"obj/hw/program.bin"' src/hwtest/boot.S -c -o obj/hw/boot.o
	$(LD) -T src/disc.ld obj/hw/boot.o -o obj/hw/boot.elf
	$(OBJCOPY) -O binary obj/hw/boot.elf $@

lbas.h:
	bincat - lbas.h $(BIN_TARGET) $(ADD_FILES)

clean:
	rm -rf $(OBJECTS) $(TARGETS) lbas.h $(CDOUT).cue $(CDOUT).bin gamefx-llvm gamefx-gcc .toolchain

cdclean:
	rm -rf $(OBJECTS) $(TARGETS) $(CDOUT).cue $(CDOUT).bin
