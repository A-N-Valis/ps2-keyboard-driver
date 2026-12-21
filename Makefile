.PHONY: all modules compile_commands clean

obj-m := ps2kbd.o

KDIR := /lib/modules/$(shell uname -r)/build
BUILD_DIR := $(CURDIR)/build
KBUILD := $(MAKE) -C $(KDIR) M=$(CURDIR) MO=$(BUILD_DIR)

all: modules compile_commands

modules:
	$(KBUILD) modules
compile_commands:
	$(KBUILD) compile_commands.json
clean:
	$(KBUILD) clean