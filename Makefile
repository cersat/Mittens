CC ?= gcc
EXE ?= mittens
CFLAGS ?= -O3 -march=native -flto -Wall -Wextra -std=gnu11 -pthread -Isrc/fathom
LDFLAGS ?= -lm -pthread
SRC = $(wildcard src/*.c) src/fathom/tbprobe.c

$(EXE): $(SRC) $(wildcard src/*.h) $(wildcard src/fathom/*.h)
	$(CC) $(CFLAGS) -o $(EXE) $(SRC) $(LDFLAGS)

clean:
	rm -f mittens mittens.exe

.PHONY: clean
