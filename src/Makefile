KDIR ?= /lib/modules/$(shell uname -r)/build
SRC  := $(CURDIR)/src

.PHONY: all bug-nolock bug-sleep clean tests
all: clean
	$(MAKE) -C $(KDIR) M=$(SRC) W=1 modules

bug-nolock: clean
	$(MAKE) -C $(KDIR) M=$(SRC) W=1 SBPIPE_DEFS=-DBUG_NOLOCK modules

bug-sleep: clean
	$(MAKE) -C $(KDIR) M=$(SRC) W=1 SBPIPE_DEFS=-DBUG_SLEEP_IN_LOCK modules

clean:
	$(MAKE) -C $(KDIR) M=$(SRC) clean

tests:
	$(MAKE) -C tests
