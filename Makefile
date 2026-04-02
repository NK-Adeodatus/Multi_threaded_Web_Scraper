# ============================================================
#  Makefile — Multi-threaded Web Scraper
#  Compiler : gcc (Apple Clang also works)
#  Flags    : C11, strict warnings, pthreads, libcurl
# ============================================================

CC      := gcc
TARGET  := scraper
SRCS    := main.c scraper.c
OBJS    := $(SRCS:.c=.o)

# ----- Compiler flags -----
CFLAGS  := -std=c11 -Wall -Wextra -Wpedantic -Wformat=2 \
           -Wshadow -Wconversion -g

# ----- Linker flags -----
#   libcurl  — HTTP transfer library
#   pthread  — POSIX thread library (already in libc on macOS, explicit on Linux)
LDFLAGS := -lcurl -lpthread

# ============================================================
#  Primary targets
# ============================================================

.PHONY: all clean run help check-deps

all: check-deps $(TARGET)

## Link step
$(TARGET): $(OBJS)
	$(CC) $(CFLAGS) -o $@ $^ $(LDFLAGS)
	@echo "Build successful → ./$(TARGET)"

## Compile step (pattern rule)
%.o: %.c scraper.h
	$(CC) $(CFLAGS) -c -o $@ $<

# ============================================================
#  Utility targets
# ============================================================

## Run with the default URL list
run: all
	./$(TARGET) urls.txt

## Remove build artefacts (keeps output/ and urls.txt)
clean:
	rm -f $(OBJS) $(TARGET)
	@echo "Cleaned build artefacts."

## Remove everything including downloaded output
distclean: clean
	rm -rf output/
	@echo "Cleaned output directory."

## Verify that the required libraries are present
check-deps:
	@command -v curl-config >/dev/null 2>&1 || \
		(echo "ERROR: libcurl not found.  Install with: brew install curl  (macOS) or  apt install libcurl4-openssl-dev  (Debian/Ubuntu)"; exit 1)
	@echo "Dependencies OK (libcurl found)."

## Show this help
help:
	@echo "Targets:"
	@echo "  make           — build the scraper binary"
	@echo "  make run       — build and run with urls.txt"
	@echo "  make clean     — remove *.o and the binary"
	@echo "  make distclean — also remove the output/ directory"
	@echo "  make help      — show this message"
