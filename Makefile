CC ?= gcc
EXE ?= mittens
CFLAGS ?= -O3 -march=native -flto -Wall -Wextra -std=gnu11 -pthread -Isrc/fathom
LDFLAGS ?= -lm -pthread
SRC = $(wildcard src/*.c) src/fathom/tbprobe.c

BOOK_URL ?= https://raw.githubusercontent.com/michaeldv/donna_opening_books/master/gm2001.bin
SYZYGY_URL ?= https://tablebase.lichess.ovh/tables/standard

# make        - собрать движок
# make full   - движок + книга дебютов + таблицы Syzygy (около 940 МБ)
# make book   - скачать книгу дебютов в book.bin
# make syzygy - скачать таблицы Syzygy на 3-5 фигур в папку syzygy
$(EXE): $(SRC) $(wildcard src/*.h) $(wildcard src/fathom/*.h)
	$(CC) $(CFLAGS) -o $(EXE) $(SRC) $(LDFLAGS)

full: $(EXE) book syzygy

book: book.bin

book.bin:
	curl -fL --retry 3 -o book.bin.part $(BOOK_URL)
	mv book.bin.part book.bin

syzygy:
	mkdir -p syzygy
	for d in 3-4-5-wdl 3-4-5-dtz; do \
		curl -fsL $(SYZYGY_URL)/$$d/ | grep -o 'href="[^"]*\.rtb[wz]"' | sed 's/href="//; s/"$$//' | while read f; do \
			if [ ! -s syzygy/$$f ]; then \
				curl -fL --retry 3 -o syzygy/$$f.part $(SYZYGY_URL)/$$d/$$f && mv syzygy/$$f.part syzygy/$$f || exit 1; \
			fi; \
		done; \
	done

clean:
	rm -f mittens mittens.exe

.PHONY: clean full book syzygy
