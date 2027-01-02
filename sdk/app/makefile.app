OBJDIR = ./obj
EXPORTDIR = ./data/export

HTTP_PORT ?= 443
API_PORT ?= 8082
Q ?= @

PNGS     = $(wildcard ./data/import/*.png)
PNGS_EXPORT_CPP = $(patsubst ./data/import/%.png,./data/export/%.png.cpp,$(PNGS))
PNG_OBJS = $(patsubst %.cpp,%.o,$(PNGS_EXPORT_CPP))
OBJS += $(PNG_OBJS)
OBJS_SORTED = $(sort $(OBJS))

#C_SRC = $(wildcard *.c)
C_SRC = $(foreach src,$(wildcard *.c),$(realpath $(src)))
OBJS += $(patsubst %.c,$(OBJDIR)/%.o,$(C_SRC))

CPP_SRC = $(wildcard *.cpp)
OBJS += $(patsubst %.cpp,$(OBJDIR)/%.o,$(CPP_SRC))

TOP = $(abspath ../../../)

ifeq ($(OS),Windows_NT)
  DRIVE_LETTERS := A B C D E F G H I J K L M N O P Q R S T U V W X Y Z

  define check_drive_letter
  ifeq ($$(findstring $1:,$$(TOP)), $1:)
  TOP := $$(subst $1:,,$$(TOP))
  endif
  endef

  $(foreach letter,$(DRIVE_LETTERS),$(eval $(call check_drive_letter,$(letter))))
endif

B8ROM_IMAGE = $(abspath $(OBJDIR)/$(PROJECT).bin)
B8LIB_TOP   = $(abspath ../../b8lib)
B8HELPER_TOP= $(abspath ../../b8helper)
TOOL_TOP    = $(TOP)/tool

# png2c
PNG2C = $(TOOL_TOP)/png2c/$(OS)/$(HW)/png2c

# bin2c
BIN2C = $(TOOL_TOP)/bin2c_py/bin2c.py


# genb8rom
GENB8ROM=$(TOOL_TOP)/genb8rom/$(OS)/$(HW)/genb8rom
ifeq ($(OS),Windows_NT)
	EXE_GENB8ROM = cd ./romfs & $(GENB8ROM) -i "*" -o $(abspath $(OBJDIR)/romfs.bin)
else
	EXE_GENB8ROM = cd ./romfs ; $(GENB8ROM) -i "*" -o $(abspath $(OBJDIR)/romfs.bin)
endif

# relb8rom
RELB8ROM = $(TOOL_TOP)/relb8rom/$(OS)/$(HW)/relb8rom

ifeq ($(OS),Windows_NT)
BUSYBOX     = $(TOOL_TOP)/busybox/busybox.exe
endif

B8LIB_INC = $(B8LIB_TOP)/include
B8LIB_LIB = $(B8LIB_TOP)/lib
B8LIB_SRC = $(B8LIB_TOP)/src

B8HELPER_INC = $(B8HELPER_TOP)/include
B8HELPER_LIB = $(B8HELPER_TOP)/lib
B8HELPER_SRC = $(B8HELPER_TOP)/src

B8LIB_CRT	= $(B8LIB_SRC)/crt
B8LDSCRIPT= $(B8LIB_CRT)/beep8.ld
GNUARM_TOP = $(TOP)/gnuarm

OBJS += $(OBJDIR)/bootloader.o $(OBJDIR)/crt0.o

DEPS = $(OBJS_SORTED:.o=.d)
LST_FILE = $(abspath $(OBJDIR)/$(PROJECT).lst)
ELF = $(abspath $(OBJDIR)/$(PROJECT).out)
B8  = $(abspath $(OBJDIR)/$(PROJECT).b8)

INCLUDES += $(B8LIB_INC)
INCLUDES += $(B8HELPER_INC)

include	$(B8LIB_TOP)/makefile.top

# Captured here, before the .d files are included at the end.
BUILD_MAKEFILES := $(MAKEFILE_LIST)

LIBDIR=
LIBS += -lm

# Static archives resolve left to right, so b8helper -- which calls into b8lib --
# must be listed FIRST: an object pulled out of libb8helper.a can only satisfy its
# own b8lib references from an archive the linker has not walked past yet.
# This stayed invisible while every b8lib object a helper needed (ppu.o etc.) was
# already being pulled in by crt0; sound.o was the first to need one that nothing
# else references (apu.o), which is when it surfaced. libb8.a has no symbol
# dependency in the other direction, so this order is unambiguous.
LIBS += -L$(B8HELPER_TOP)/lib
LIBS += -lb8helper

LIBS += -L$(B8LIB_TOP)/lib
LIBS += -lb8

B8LIB_AFILE    = $(B8LIB_LIB)/libb8.a
B8HELPER_AFILE = $(B8HELPER_LIB)/libb8helper.a

# Commands the objects / the ELF were last built with. mtimes cannot see a flag
# changed on the command line or a source file that was removed, so the text is
# compared instead; a mismatch adds FORCE to whatever depends on it.
# cfg_text drops the characters that echo would not pass through unchanged.
COMPILE_CFG = $(OBJDIR)/compile.cfg
LINK_CFG    = $(OBJDIR)/link.cfg
cfg_text = $(strip $(subst ",~,$(subst ',~,$(subst `,~,$(subst \,~,$(subst %,~,$(subst !,~,$(subst $$,~,$(1)))))))))
cfg_read = $(if $(wildcard $(1)),$(strip $(subst ",,$(shell $(CAT) $(1)))))

COMPILE_CFG_TEXT := $(call cfg_text,$(CC) $(CXX) $(AS) $(CFLAGS) $(CXXFLAGS))
LINK_CFG_TEXT    := $(call cfg_text,$(LD) $(B8LDSCRIPT) $(LDFLAGS) $(OBJS_SORTED) $(LIBDIR) $(LIBS))
COMPILE_CFG_STALE :=
LINK_CFG_STALE :=
ifneq ($(call cfg_read,$(COMPILE_CFG)),$(COMPILE_CFG_TEXT))
COMPILE_CFG_STALE := FORCE
endif
ifneq ($(call cfg_read,$(LINK_CFG)),$(LINK_CFG_TEXT))
LINK_CFG_STALE := FORCE
endif

define MAKEB8LIB
	@$(MAKE) -f $(B8LIB_SRC)/b8/Makefile -C $(B8LIB_SRC)/b8 --no-print-directory
endef

define B8PLAYER
	$(EXEC_B8PLAYER)
endef

define CLEANB8LIB
	@$(MAKE) clean -f $(B8LIB_SRC)/b8/Makefile -C $(B8LIB_SRC)/b8 --no-print-directory
endef

define MAKEB8HELPER
	@$(MAKE) -f $(B8HELPER_SRC)/Makefile -C $(B8HELPER_SRC) --no-print-directory
endef

define CLEANB8HELPER
	@$(MAKE) clean -f $(B8HELPER_SRC)/Makefile -C $(B8HELPER_SRC) --no-print-directory
endef

.PHONY: all clean mostlyclean lib helper info FORCE

# A tool that fails halfway must not leave a file that looks up to date.
.DELETE_ON_ERROR:

all: $(B8)

FORCE:

# The sub-makes decide whether the archives need work; only an archive whose
# mtime really moved triggers a relink.
$(B8LIB_AFILE): FORCE
	+$(call MAKEB8LIB)

$(B8HELPER_AFILE): FORCE
	+$(call MAKEB8HELPER)

$(COMPILE_CFG): $(BUILD_MAKEFILES) $(COMPILE_CFG_STALE)
	@$(MKDIR) $(OBJDIR)
	@echo "$(COMPILE_CFG_TEXT)" > $@

$(LINK_CFG): $(BUILD_MAKEFILES) $(LINK_CFG_STALE)
	@$(MKDIR) $(OBJDIR)
	@echo "$(LINK_CFG_TEXT)" > $@

$(OBJS_SORTED): $(COMPILE_CFG) $(COMPILE_CFG_STALE)

$(ELF): $(B8LIB_AFILE) $(B8HELPER_AFILE) $(OBJS_SORTED) $(B8LDSCRIPT) $(LINK_CFG) $(LINK_CFG_STALE)
	@echo $(ESC_INFO)linking $(ELF) $(ESC_RESET)
	$(Q)$(LD) -T$(B8LDSCRIPT) $(LDFLAGS) $(OBJS_SORTED) $(LIBDIR) $(LIBS) -o $@
	$(Q)@$(SIZE) --totals --common $(sort $(OBJS_SORTED))

$(B8ROM_IMAGE): $(ELF)
	$(Q)$(OCOPY) -R .noinit -R .comment --strip-debug -O binary $< $@

$(LST_FILE): $(ELF)
	$(ODUMP) -Mreg-names-std -d -C $< > $@
	@echo $(ESC_INFO) BEEP-8 ROM LISTING FILE:
	$(LS) $@

ifeq ($(EXPORT_LIST),1)
$(B8): $(LST_FILE)
endif

# Always repacked: mtimes cannot tell that a romfs/ file was removed, or replaced
# by an older one, and packing takes only a few milliseconds.
$(B8): $(B8ROM_IMAGE) FORCE
	@echo $(ESC_RESET)
	@echo $(ESC_INFO) BEEP-8 PROGRAM ROM:
	$(LS) $(B8ROM_IMAGE)
	@echo $(ESC_RESET)
	@echo making BEEP-8 RELEASE ROM IMAGE
	$(MKDIR) romfs
	@echo $(ESC_ASM)
	$(EXE_GENB8ROM)
	$(RELB8ROM) -i $(B8ROM_IMAGE) -r $(OBJDIR)/romfs.bin -o $(B8);
	@echo $(ESC_RESET)
	@echo $(ESC_INFO) BEEP-8 RELEASE ROM IMAGE:
	$(LS) $(B8)
	$(call ON_AFTER_BUILD)
	@echo $(ESC_RESET)

run: all
ifeq ($(OS),Windows_NT)
	$(TOOL_TOP)/scripts/upload.bat $(B8) $(HTTP_PORT) $(API_PORT)

else
	$(TOOL_TOP)/scripts/upload.sh $(B8) $(HTTP_PORT) $(API_PORT)
endif

runp: all
	$(call B8PLAYER)

lib: $(B8LIB_AFILE)

cleanlib:
	$(call CLEANB8LIB)

helper: $(B8HELPER_AFILE)

cleanhelper:
	$(call CLEANB8HELPER)

$(OBJDIR)/bootloader.o: $(B8LIB_CRT)/bootloader.S
	$(call ASM)

$(OBJDIR)/crt0.o: $(B8LIB_CRT)/crt0.c
	$(call COMPILE_C)

$(OBJDIR)/%.o: %.S
	$(call ASM)

$(OBJDIR)/%.o: %.cpp
	$(call COMPILE_CPP)

$(EXPORTDIR)/%.o: $(EXPORTDIR)/%.cpp
	$(call COMPILE_CPP)

$(OBJDIR)/%.o: %.c
	$(call COMPILE_C)

# A static pattern rule: with an implicit one make treats the .cpp as an
# intermediate file, deletes it, and rebuilds it on the next run.
$(PNGS_EXPORT_CPP): ./data/export/%.png.cpp: ./data/import/%.png
	$(MKDIR) $(dir $@)
	@echo $(ESC_INFO)
	@echo png2c $< to $@
	$(PNG2C) $< > $@
	@echo $(ESC_RESET)

clean:
	$(call CLEAN)
	$(TOUCH) Makefile $(PNGS)
	@$(RM) $(OBJS_SORTED) $(OBJDIR) ./data/export/*.d

mostlyclean: clean

.PHONY: info
info:
	@echo "OS     = $(OS)"
	@echo "HW     = $(HW)"
	@echo "CROSS  = $(CROSS)"
	@echo "CCACHE = $(CCACHE)"
	@echo "CC     = $(CC)"
	@echo "CXX    = $(CXX)"
	@echo "AS     = $(AS)"
	@echo "LD     = $(LD)"
	@echo "SIZE     = $(SIZE)"
	@echo "GCCVER = $(GCCVER)"
	@echo "TOUCH  = $(TOUCH)"
	@echo "MKDIR  = $(MKDIR)"
	@echo "CP     = $(CP)"
	@echo "RM     = $(RM)"
	@echo "WHICH  = $(WHICH)"
	@echo "CAT    = $(CAT)"
	@echo "BUSYBOX= $(BUSYBOX)"
	@echo "PYTHON = $(PYTHON)"
	@echo "TOP      = $(TOP)"
	@echo "TOOL_TOP = $(TOOL_TOP)"
	@echo "PNG2C    = $(PNG2C)"
	@echo "PNGS     = $(PNGS)"
	@echo "GENB8ROM = $(GENB8ROM)"
	@echo "RELB8ROM = $(RELB8ROM)" 
ifdef CCACHE
ifneq ($(CCACHE),)
	$(CCACHE) -sv
endif
endif

ifeq ($(filter $(MAKECMDGOALS), clean), )
ifeq ($(filter $(MAKECMDGOALS), mostlyclean), )
-include $(DEPS)
endif
endif
