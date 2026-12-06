DEVKITPRO ?= /opt/devkitpro
PORTLIBS := $(DEVKITPRO)/portlibs/switch
LIBNX := $(DEVKITPRO)/libnx
CXX := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-g++
ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft -fPIE
OUT ?= build
NAME := $(OUT)/gl-probe

.PHONY: all gles1
all: $(NAME).nro

gles1:
	$(MAKE) OUT="$(OUT)-gles1" CPPFLAGS=-DPROBE_GLES1 GL_LIBS=-lGLESv1_CM

$(OUT):
	mkdir -p $@

$(NAME).elf: main.cpp Makefile | $(OUT)
	$(CXX) $(ARCH) $(CPPFLAGS) -D__SWITCH__ -O2 -g -Wall -Wextra -I$(PORTLIBS)/include \
	  -I$(PORTLIBS)/include/SDL2 -I$(LIBNX)/include -specs=$(LIBNX)/switch.specs \
	  $< -L$(PORTLIBS)/lib -L$(LIBNX)/lib -lSDL2 $(GL_LIBS) -lEGL -lglapi -ldrm_nouveau -lnx -o $@

$(NAME).nacp: | $(OUT)
	$(DEVKITPRO)/tools/bin/nacptool --create "SDL2 GL probe" "DXX-Rebirth" 1.0 $@

$(NAME).nro: $(NAME).elf $(NAME).nacp
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --nacp=$(NAME).nacp
