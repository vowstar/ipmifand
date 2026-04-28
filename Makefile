# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>

VERSION    ?= 0.2.0

PREFIX     ?= /usr/local
BINDIR     ?= $(PREFIX)/bin
SYSCONFDIR ?= /etc
UNITDIR    ?= $(PREFIX)/lib/systemd/system
DESTDIR    ?=

CC         ?= cc
CSTD       ?= -std=c11
WARN        = -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes \
              -Wmissing-prototypes -Wno-unused-parameter
OPT        ?= -O2
CPPFLAGS   += -D_POSIX_C_SOURCE=200809L -D_GNU_SOURCE \
              -DIPMIFAND_VERSION=\"$(VERSION)\" \
              -DIPMIFAND_DEFAULT_CONF=\"$(SYSCONFDIR)/ipmifand/ipmifand.conf\"
CFLAGS     += $(CSTD) $(OPT) $(WARN)
LDFLAGS    +=
LDLIBS     +=

INSTALL    ?= install

SRC_DIR     = src
TP_DIR      = third_party

SRCS = $(SRC_DIR)/main.c \
       $(SRC_DIR)/log.c \
       $(SRC_DIR)/curve.c \
       $(SRC_DIR)/cpu_temp.c \
       $(SRC_DIR)/disk_temp.c \
       $(SRC_DIR)/fan.c \
       $(SRC_DIR)/config.c \
       $(TP_DIR)/inih/ini.c \
       $(TP_DIR)/argparse/argparse.c

OBJS = $(SRCS:.c=.o)

BIN  = ipmifand
UNIT = systemd/ipmifand.service

.PHONY: all clean install uninstall

all: $(BIN) $(UNIT)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

%.o: %.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -c -o $@ $<

$(UNIT): $(UNIT).in
	sed -e 's|@BINDIR@|$(BINDIR)|g' \
	    -e 's|@SYSCONFDIR@|$(SYSCONFDIR)|g' \
	    $< > $@

clean:
	rm -f $(OBJS) $(BIN) $(UNIT)

install: all
	$(INSTALL) -Dm755 $(BIN) $(DESTDIR)$(BINDIR)/$(BIN)
	$(INSTALL) -Dm644 $(UNIT) $(DESTDIR)$(UNITDIR)/ipmifand.service
	$(INSTALL) -d $(DESTDIR)$(SYSCONFDIR)/ipmifand
	@if [ ! -f $(DESTDIR)$(SYSCONFDIR)/ipmifand/ipmifand.conf ]; then \
	    $(INSTALL) -Dm644 conf/ipmifand.conf \
	        $(DESTDIR)$(SYSCONFDIR)/ipmifand/ipmifand.conf; \
	    echo "installed config: $(DESTDIR)$(SYSCONFDIR)/ipmifand/ipmifand.conf"; \
	else \
	    $(INSTALL) -Dm644 conf/ipmifand.conf \
	        $(DESTDIR)$(SYSCONFDIR)/ipmifand/ipmifand.conf.new; \
	    echo "kept existing config; new sample at .conf.new"; \
	fi
	@echo
	@echo "Run 'systemctl daemon-reload && systemctl enable --now ipmifand'"
	@echo "to activate the service."

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(BIN)
	rm -f $(DESTDIR)$(UNITDIR)/ipmifand.service
	@echo "Config at $(DESTDIR)$(SYSCONFDIR)/ipmifand/ left in place."
