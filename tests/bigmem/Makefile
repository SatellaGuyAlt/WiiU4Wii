DEVKITPRO ?= /opt/devkitpro
export PATH := $(DEVKITPRO)/devkitPPC/bin:$(DEVKITPRO)/tools/bin:$(PATH)
W := $(DEVKITPRO)/wut
bigmem.rpx: main.c
	powerpc-eabi-gcc -O2 -Wall -mcpu=750 -meabi -mhard-float -D__WIIU__ -D__WUT__ -DESPRESSO -I$(W)/include $< -specs=$(W)/share/wut.specs -L$(W)/lib -lwut -lm -o bigmem.elf
	elf2rpl bigmem.elf $@
clean: ; rm -f bigmem.elf bigmem.rpx
