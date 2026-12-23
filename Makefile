# worklog - build, test and check targets.
#
# Everything lands in $(BUILD) so that the sanitizer, valgrind and Windows
# builds never share object files with the normal one.

CC	 = gcc
BUILD	 = build
EXE	 =
OPT	 = -O2 -g
EXTRA	 =
VGFLAGS	 = --leak-check=full --errors-for-leak-kinds=all --error-exitcode=1 -q

WARN	 = -std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wconversion \
	   -Wstrict-prototypes -Werror
CFLAGS	+= $(WARN) $(OPT) $(EXTRA) -Iinclude
LDFLAGS	+= $(EXTRA)

LIB_SRC	 = $(filter-out src/main.c,$(wildcard src/*.c))
LIB_OBJ	 = $(LIB_SRC:src/%.c=$(BUILD)/%.o)
TEST_SRC = $(wildcard tests/*.c)
TEST_OBJ = $(TEST_SRC:tests/%.c=$(BUILD)/t_%.o)
ALL_SRC	 = $(wildcard src/*.c include/*.h tests/*.c tests/*.h)

.PHONY: all tests test asan valgrind windows install format style-check check \
	clean

all: $(BUILD)/worklog$(EXE)

tests: $(BUILD)/test_runner$(EXE)

$(BUILD):
	mkdir -p $@

$(BUILD)/%.o: src/%.c | $(BUILD)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/t_%.o: tests/%.c | $(BUILD)
	$(CC) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/worklog$(EXE): $(BUILD)/main.o $(LIB_OBJ)
	$(CC) -o $@ $^ $(LDFLAGS)

$(BUILD)/test_runner$(EXE): $(TEST_OBJ) $(LIB_OBJ)
	$(CC) -o $@ $^ $(LDFLAGS)

# Unit tests, then the end-to-end script against the real binary.
test: all tests
	$(BUILD)/test_runner$(EXE)
	WL=$(BUILD)/worklog sh tests/e2e.sh

asan:
	$(MAKE) BUILD=build-asan OPT="-O1 -g" \
		EXTRA="-fsanitize=address,undefined -fno-omit-frame-pointer" \
		test

valgrind:
	$(MAKE) BUILD=build-vg OPT='-O0 -g' all tests
	valgrind $(VGFLAGS) build-vg/test_runner
	WL="valgrind $(VGFLAGS) build-vg/worklog" sh tests/e2e.sh

# Cross-compile for Windows with MinGW-w64 (static, so it runs anywhere).
windows:
	$(MAKE) CC=x86_64-w64-mingw32-gcc BUILD=build-win EXE=.exe \
		EXTRA="-static -D__USE_MINGW_ANSI_STDIO=1" all tests

PREFIX	 = /usr/local

# Install the binary (DESTDIR is for packagers).
install: all
	install -d $(DESTDIR)$(PREFIX)/bin
	install -m 755 $(BUILD)/worklog$(EXE) $(DESTDIR)$(PREFIX)/bin/worklog

format:
	clang-format -i $(ALL_SRC)

style-check:
	clang-format --dry-run --Werror $(ALL_SRC)

check: style-check test asan valgrind

clean:
	rm -rf build build-asan build-vg build-win tests_tmp*

-include $(wildcard $(BUILD)/*.d)
