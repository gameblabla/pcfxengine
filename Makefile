DEBUG = 0

# jit = assembly interpreter plus translator, asm = interpreter only
CPU_CORE       = jit
# 0 = HuCard, 1 = Super CD-ROM2, 2 = that and the Arcade Card
CD_MEMORY     ?= 1
HUCARD        ?= $(wildcard src/rom/shanghai.pce)
# hle = native CD BIOS (src/bios), which needs no System Card. If there is one, it
# still does what the former lacks. card = run the card's own code.
BIOS          ?= $(if $(filter c,$(CPU_CORE)),card,hle)
ifneq ($(filter 1hle 2hle,$(CD_MEMORY)$(BIOS)),)
ifeq ($(CPU_CORE),c)
$(error BIOS=hle requires CPU_CORE=asm or jit)
endif
SYSCARD       ?= $(wildcard syscard3.pce)
CFLAGS        += -DBIOS_HLE=1
ASFLAGS       += -DBIOS_HLE=1
else
SYSCARD       ?= $(if $(filter 1,$(CD_MEMORY)),syscard3.pce)
endif
ifneq ($(HUCARD),)
ASFLAGS += -DHUCARD='"$(HUCARD)"'
endif
ifneq ($(SYSCARD),)
ifeq ($(filter 1hle 1card 2hle,$(CD_MEMORY)$(BIOS)),)
$(error System Card requires CD_MEMORY=1, or 2 with BIOS=hle)
endif
ASFLAGS += -DSYSCARD='"$(SYSCARD)"'
else ifeq ($(HUCARD)$(filter hle,$(BIOS)),)
$(error Provide a HuCard or a System Card)
endif
CFLAGS        += -DPCE_CD_MEMORY=$(CD_MEMORY)
ASFLAGS       += -DPCE_CD_MEMORY=$(CD_MEMORY)

# us = TurboGrafx-16. Most US HuCards refuse to run on a Japanese console.
REGION        ?= jp
ifeq ($(REGION),us)
ASFLAGS       += -DPCE_REGION=0
endif
# Test builds: DET=1 runs on guest time and logs state hashes (src/det.c),
# PAD_SCRIPT=1 replaces the pad with input scripted by guest frame.
DET           ?= 0
PAD_SCRIPT    ?= 0
DEFS           = -DDET=$(DET) -DPAD_SCRIPT=$(PAD_SCRIPT) $(TEST_DEFS)
CFLAGS        += $(DEFS)
ASFLAGS       += $(DEFS)

CD_OBJECTS     =
OBJECTS        = src/main.o src/emu.o src/det.o \
		src/mem.o src/memintf.o \
		src/rom/hes.o src/rom/rom.o src/rom/tmprom.o \
		src/cpu/cpu.o src/cpu/idle.o \
		src/bios/bios.o src/bios/psg.o src/bios/trap.o \
		src/io/cdrom.o src/io/arcade.o src/io/ext2.o \
			src/io/intctrl.o src/io/ioprt.o \
			src/io/psg.o src/io/tmr.o \
			src/io/vce.o src/io/backdrop.o src/io/vdc.o src/io/vdcline.o \
		src/ui/ui.o

ifeq ($(CPU_CORE),c)
CFLAGS        += -DCPUCORE_C=1
OBJECTS       += src/cpu/$(CPU_CORE)/core.o
else ifeq ($(CPU_CORE),asm)
CFLAGS        += -DCPUCORE_ASM=1
OBJECTS       += src/cpu/$(CPU_CORE)/core.o
else ifeq ($(CPU_CORE),jit)
# The assembly interpreter plus a translator
CFLAGS        += -DCPUCORE_ASM=1 -DJIT=1
ASFLAGS       += -DJIT=1
OBJECTS       += src/cpu/asm/core.o src/cpu/jit/jit.o
endif

ifeq ($(DEBUG),1)
CFLAGS        += -O0 -g
ASFLAGS       += -g
LDFLAGS       += -g
else
CFLAGS        += -O3
endif

CFLAGS        += -std=gnu99 -ffreestanding

ELF_TARGET     = fxeng.elf
BIN_TARGET     = fxeng.bin
ADD_FILES      = 
CDOUT          = fxeng_cd
CFLAGS        += -Isrc/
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

all: $(OBJECTS) $(TARGETS)

$(CD_OBJECTS): .FORCE lbas.h

# Objects of the two toolchains cannot be linked together.
$(OBJECTS): .toolchain
.toolchain: .FORCE
	@echo $(TOOLCHAIN) | cmp -s - $@ || echo $(TOOLCHAIN) > $@

src/cpu/asm/core.o: src/cpu/asm/ops.inc.S src/cpu/asm/prims.inc.S src/cpu/jit/rt.S src/cpu/jit/jit.h
# Speed comes from a small footprint in the instruction cache here.
src/cpu/jit/jit.o: CFLAGS += -O2
src/cpu/jit/jit.o: src/cpu/jit/jit.h
src/rom/tmprom.o: .FORCE
src/mem.o src/io/arcade.o: src/cdmem.h .FORCE
src/io/cdrom.o: src/io/adpcm.h src/bios/bios.h
src/bios/bios.o src/bios/psg.o: src/bios/bios.h src/bios/psgdata.h src/low.h .FORCE
src/cpu/c/core.o: src/cpu/c/core.c src/cpu/c/ops.inc.c src/cpu/c/prims.inc.c

%.o: %.S
	$(AS) $(ASFLAGS) $< -c -o $@
%.o: %.s
	$(AS) $(ASFLAGS) $< -c -o $@
%.o: %.c
	$(CC) $(CFLAGS) $< -c -o $@
$(GAMEFX_BUILD)/libgamefx.a: .FORCE
	@$(MAKE) -s -f $(LIBGAMEFX)/Makefile BUILD=$(CURDIR)/$(GAMEFX_BUILD) $(GAMEFX_TOOLS)
%.elf: $(OBJECTS) $(GAMEFX_BUILD)/libgamefx.a
	$(LD) $(LDFLAGS) $(OBJECTS) $(LIBS) -o $@
	@end=$$($(NM) $@ | awk '$$3=="__end" {print "0x"$$1}'); \
	test $$((end)) -le $$((0x1fc000)) || { echo "Image exceeds RAM with 16 KiB stack reserve. Try HUCARD="; exit 1; }
%.bin: %.elf
	$(OBJCOPY) -O binary $< $@
cd: $(TARGETS)
	bincat out.bin lbas.h $(BIN_TARGET) $(ADD_FILES)
	make cdclean -C .
	make all -C .
	bincat out.bin lbas.h $(BIN_TARGET) $(ADD_FILES)
	pcfx-cdlink cdlink.txt $(CDOUT)

lbas.h:
	bincat - lbas.h $(BIN_TARGET) $(ADD_FILES)

clean:
	rm -rf $(OBJECTS) $(TARGETS) lbas.h $(CDOUT).cue $(CDOUT).bin gamefx-llvm gamefx-gcc .toolchain

cdclean:
	rm -rf $(OBJECTS) $(TARGETS) $(CDOUT).cue $(CDOUT).bin
