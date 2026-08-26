# SPDX-License-Identifier: MIT
# SPDX-FileCopyrightText: 2026 Huang Rui <vowstar@gmail.com>

VERSION    ?= 0.4.1

PREFIX     ?= /usr/local
BINDIR     ?= $(PREFIX)/bin
SYSCONFDIR ?= /etc
UNITDIR    ?= $(PREFIX)/lib/systemd/system
DESTDIR    ?=

CC         ?= cc
CSTD       ?= -std=c11
WARN        = -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes \
              -Wmissing-prototypes -Wno-unused-parameter -Werror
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
       $(SRC_DIR)/command.c \
       $(SRC_DIR)/ipmi.c \
       $(SRC_DIR)/curve.c \
       $(SRC_DIR)/cpu_temp.c \
       $(SRC_DIR)/disk_temp.c \
       $(SRC_DIR)/fan.c \
       $(SRC_DIR)/runtime_profile.c \
       $(SRC_DIR)/profile.c \
       $(SRC_DIR)/hardware.c \
       $(SRC_DIR)/config.c \
       $(TP_DIR)/inih/ini.c \
       $(TP_DIR)/argparse/argparse.c

OBJS = $(SRCS:.c=.o)

BIN  = ipmifand
UNIT = systemd/ipmifand.service
TEST_BIN = tests/test_core

.PHONY: all clean check install uninstall

all: $(BIN) $(UNIT)

$(BIN): $(OBJS)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(LDLIBS)

%.o: %.c
	$(CC) $(CFLAGS) $(CPPFLAGS) -c -o $@ $<

$(UNIT): $(UNIT).in
	sed -e 's|@BINDIR@|$(BINDIR)|g' \
	    -e 's|@SYSCONFDIR@|$(SYSCONFDIR)|g' \
	    $< > $@

$(TEST_BIN): tests/test_core.c $(SRC_DIR)/curve.o $(SRC_DIR)/command.o \
             $(SRC_DIR)/ipmi.o \
             $(SRC_DIR)/cpu_temp.o $(SRC_DIR)/disk_temp.o \
             $(SRC_DIR)/fan.o $(SRC_DIR)/runtime_profile.o \
             $(SRC_DIR)/profile.o $(SRC_DIR)/hardware.o $(SRC_DIR)/log.o
	$(CC) $(CFLAGS) $(CPPFLAGS) -I$(SRC_DIR) -o $@ $^ $(LDLIBS)

check: all $(TEST_BIN)
	./tests/test_systemd_unit.sh $(UNIT) \
		"$(SYSCONFDIR)/ipmifand/ipmifand.conf"
	./tests/test_systemd_transaction.sh $(UNIT)
	chmod 755 tests/fake-bin/ipmitool tests/fake-bin/smartctl
	PATH="$(CURDIR)/tests/fake-bin:$$PATH" ./$(TEST_BIN)
	./$(BIN) --check-config -c conf/ipmifand.conf
	./$(BIN) --check-config -c conf/asrockrack_x570d4u-2l2t.conf
	./$(BIN) --check-config -c tests/v0.2-no-profile.conf
	./$(BIN) --check-config -c tests/supermicro-x10drc.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-command.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-device.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-descending-curve.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-fan-command.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-peri-command.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-restore-command.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-restore-policy.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-source.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-no-full.conf
	! ./$(BIN) --check-config -c tests/reject-x10dru-unreachable-curve.conf
	! ./$(BIN) --check-config -c tests/reject-asrock-duty-floor.conf
	! ./$(BIN) --check-config -c tests/reject-asrock-command-timeout.conf
	! ./$(BIN) --check-config -c tests/reject-asrock-command-timeout-high.conf
	! ./$(BIN) --check-config -c tests/reject-asrock-fan-count.conf
	! ./$(BIN) --check-config -c tests/reject-asrock-sensor-count.conf
	./$(BIN) -n -c conf/ipmifand.conf
	./$(BIN) -n -c conf/asrockrack_x570d4u-2l2t.conf
	./$(BIN) -n -c tests/v0.2-no-profile.conf
	./$(BIN) -n -c tests/supermicro-x10drc.conf
	@output="$$(./$(BIN) -n --service-cleanup success 2>&1)"; \
	    ! printf '%s\n' "$$output" | grep -Eq 'modprobe|ipmitool raw'

clean:
	rm -f $(OBJS) $(BIN) $(UNIT) $(TEST_BIN)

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
	@echo "Run 'systemctl daemon-reload && systemctl enable --now ipmifand.service'"
	@echo "after reviewing the selected profile in ipmifand.conf."

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(BIN)
	rm -f $(DESTDIR)$(UNITDIR)/ipmifand.service
	@echo "Config at $(DESTDIR)$(SYSCONFDIR)/ipmifand/ left in place."
