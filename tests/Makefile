CC     ?= gcc
CFLAGS ?= -O2 -g -Wall -Wextra -pthread
TESTS  := t_basic t_block t_atomic t_fault t_poll t_stress

all: $(TESTS)

%: %.c common.h
	$(CC) $(CFLAGS) -o $@ $<

clean:
	rm -f $(TESTS)
