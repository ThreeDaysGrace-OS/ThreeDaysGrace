CC = gcc
PYTHON ?= python3
CPPFLAGS += -Isrc -D_POSIX_C_SOURCE=200809L
CFLAGS ?= -O2 -Wall -Wextra -Wpedantic -Wformat=2
BUILD = $(CC) $(CPPFLAGS) $(CFLAGS) -std=c11 -pthread
COMMON = src/common/utils.c
CORE = src/main.c src/runtime.c src/producer.c src/consumer.c src/report.c \
       src/config.c src/buffer.c src/deadlock.c src/common/output.c $(COMMON)
HEADERS = $(wildcard src/*.h src/common/*.h)
MACHINE := $(shell $(CC) -dumpmachine)
ifneq (,$(findstring mingw,$(MACHINE)))
    EXT = .exe
    LDLIBS += -lwinmm
endif
ifneq (,$(findstring cygwin,$(MACHINE)))
    EXT = .exe
endif
APP = simulasyon$(EXT)
UNIT = test_buffer$(EXT) test_config$(EXT) test_deadlock$(EXT)

.PHONY: all clean test unit verify experiments
all: $(APP)

$(APP): $(CORE) $(HEADERS) Makefile
	$(BUILD) $(CORE) $(LDFLAGS) -o $@ $(LDLIBS)

test_buffer$(EXT): tests/test_buffer.c src/buffer.c $(COMMON) $(HEADERS)
	$(BUILD) tests/test_buffer.c src/buffer.c $(COMMON) $(LDFLAGS) -o $@ $(LDLIBS)

test_config$(EXT): tests/test_config.c src/config.c $(HEADERS)
	$(BUILD) tests/test_config.c src/config.c $(LDFLAGS) -o $@ $(LDLIBS)

test_deadlock$(EXT): tests/test_deadlock.c src/deadlock.c $(HEADERS)
	$(BUILD) tests/test_deadlock.c src/deadlock.c $(LDFLAGS) -o $@ $(LDLIBS)

unit: $(UNIT)
	./test_buffer$(EXT)
	./test_config$(EXT)
	./test_deadlock$(EXT)

test: $(APP) unit
	$(PYTHON) tests/test.py ./$(APP)

verify:
	$(PYTHON) tests/test.py --verify docs/deneyler

experiments: $(APP)
	$(PYTHON) tests/deneyler.py ./$(APP) yeni_deneyler
	$(PYTHON) tests/test.py --verify yeni_deneyler

clean:
ifneq (,$(findstring mingw,$(MACHINE)))
	cmd.exe /C "del /Q $(APP) $(UNIT) 2>NUL & exit /b 0"
else
	$(RM) $(APP) $(UNIT)
endif
