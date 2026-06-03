KDIR ?= /home/fh8862/resource/FH8862_IPC_V1.0.0_20221111/board_support/kernel/linux-4.9
ARCH ?= arm
CROSS_COMPILE ?= arm-fullhanv3-linux-uclibcgnueabi-
PWD := $(shell pwd)

obj-m += fh_gpio_lab.o

APP := key_led_app

.PHONY: all modules app clean

all: modules app

modules:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) modules

app:
	$(CROSS_COMPILE)gcc -Wall -Wextra -o $(APP) key_led_app.c

clean:
	$(MAKE) -C $(KDIR) M=$(PWD) ARCH=$(ARCH) CROSS_COMPILE=$(CROSS_COMPILE) clean
	rm -f $(APP)
