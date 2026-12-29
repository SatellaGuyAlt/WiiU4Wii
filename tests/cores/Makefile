DEVKITPRO ?= /opt/devkitpro
export PATH := $(DEVKITPRO)/devkitPPC/bin:$(DEVKITPRO)/tools/bin:$(PATH)
W := $(DEVKITPRO)/wut
cores.rpx: main.c
	powerpc-eabi-gcc -O2 -Wall -mcpu=750 -meabi -mhard-float -D__WIIU__ -D__WUT__ -DESPRESSO -I$(W)/include $< -specs=$(W)/share/wut.specs -L$(W)/lib -lwut -lm -o cores.elf
	elf2rpl cores.elf $@
clean: ; rm -f cores.elf cores.rpx
