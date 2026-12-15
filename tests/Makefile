CC ?= cc
CFLAGS ?= -O2 -Wall -Wextra -Werror -std=c99

all: test_charge_logic

test_charge_logic: test_charge_logic.c ../charge_logic.c ../charge_logic.h
	$(CC) $(CFLAGS) -I.. test_charge_logic.c ../charge_logic.c -o $@

clean:
	rm -f test_charge_logic
