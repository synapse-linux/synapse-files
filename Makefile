# SPDX-License-Identifier: GPL-3.0-or-later
CC ?= cc
PREFIX ?= /usr
BINDIR ?= $(PREFIX)/bin
LIBDIR ?= $(PREFIX)/lib
DATADIR ?= $(PREFIX)/share
BUILD_DIR ?= build
VERSION := 0.1.0-alpha.1
CPPFLAGS ?= -D_FORTIFY_SOURCE=3
CFLAGS ?= -O2 -g -std=c11 -Wall -Wextra -Wpedantic -Werror -fstack-protector-strong -fPIE -march=x86-64 -mtune=generic
LDFLAGS ?= -Wl,-z,relro,-z,now -pie
PKG_CONFIG ?= pkg-config
CORE_ROOT ?=
PACKAGES := ncursesw libarchive
ifeq ($(strip $(CORE_ROOT)),)
CORE_CFLAGS := $(shell $(PKG_CONFIG) --cflags synapse-core)
CORE_LIBS := $(shell $(PKG_CONFIG) --libs synapse-core)
TEST_ENV :=
else
CORE_CFLAGS := -I$(CORE_ROOT)$(PREFIX)/include
CORE_LIBS := -L$(CORE_ROOT)$(LIBDIR) -lsynapse-core
TEST_ENV := LD_LIBRARY_PATH=$(CORE_ROOT)$(LIBDIR)
endif
SOURCES := src/synapse_files.c src/synapse_files_ops.c src/synapse_files_archive.c
HEADERS := src/synapse_files_ops.h src/synapse_files_archive.h
BINARY := $(BUILD_DIR)/synapse-files

.PHONY: all clean test install
all: $(BINARY)

$(BUILD_DIR):
	install -d -m 0755 "$@"

$(BINARY): $(SOURCES) $(HEADERS) | $(BUILD_DIR)
	$(CC) $(CPPFLAGS) -DSYNAPSE_FILES_VERSION='"$(VERSION)"' $(CFLAGS) \
		$(CORE_CFLAGS) $$( $(PKG_CONFIG) --cflags $(PACKAGES) ) -o "$@" $(SOURCES) \
		$(LDFLAGS) $(CORE_LIBS) $$( $(PKG_CONFIG) --libs $(PACKAGES) )

test: $(BINARY)
	$(TEST_ENV) ./tests/run.sh "$(abspath $(BINARY))"

install: $(BINARY)
	install -D -m 0755 "$(BINARY)" "$(DESTDIR)$(BINDIR)/synapse-files"
	install -D -m 0644 data/org.synapse.Files.desktop \
		"$(DESTDIR)$(DATADIR)/applications/org.synapse.Files.desktop"

clean:
	rm -rf "$(BUILD_DIR)"
