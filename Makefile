CC      ?= gcc
CFLAGS  ?= -O2
override CFLAGS += -std=c11 -Wall -Wextra -Werror $(shell pkg-config --cflags libsystemd)
LDFLAGS += $(shell pkg-config --libs libsystemd)

PREFIX  ?= /usr
BINDIR  ?= $(PREFIX)/bin
DATADIR ?= $(PREFIX)/share/kde-oled-zero-brightness
UNITDIR ?= $(PREFIX)/lib/systemd/user

USER_BINDIR  ?= $(HOME)/.local/bin
USER_DATADIR ?= $(HOME)/.local/share/kde-oled-zero-brightness
USER_UNITDIR ?= $(HOME)/.config/systemd/user

BIN := kde-oled-zero-brightness

.PHONY: all clean test install uninstall install-user uninstall-user icc

all: $(BIN)

$(BIN): src/kde-oled-zero-brightness.c
	$(CC) $(CFLAGS) $< -o $@ $(LDFLAGS)

icc:
	python3 scripts/generate-black-icc.py data/black.icc

test: $(BIN) data/black.icc
	./$(BIN) --version | grep -q '^kde-oled-zero-brightness '
	./$(BIN) --help >/dev/null
	python3 -c 'import struct; b=open("data/black.icc","rb").read(); assert len(b)==struct.unpack(">I",b[:4])[0] and b[36:40]==b"acsp"; off=b.index(b"vcgt",128); _,o,l=struct.unpack(">4sII",b[off:off+12]); assert b[o+18:o+18+1536]==b"\x00"*1536; print("OK: binary & zero-VCGT black.icc verified")'

install: $(BIN) data/black.icc
	install -Dm755 $(BIN) $(DESTDIR)$(BINDIR)/$(BIN)
	install -Dm644 data/black.icc $(DESTDIR)$(DATADIR)/black.icc
	sed 's|@BINDIR@|$(BINDIR)|g' systemd/kde-oled-zero-brightness.service.in > $(BIN).service.tmp
	install -Dm644 $(BIN).service.tmp $(DESTDIR)$(UNITDIR)/$(BIN).service
	rm -f $(BIN).service.tmp

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/$(BIN)
	rm -f $(DESTDIR)$(DATADIR)/black.icc
	rmdir $(DESTDIR)$(DATADIR) 2>/dev/null || true
	rm -f $(DESTDIR)$(UNITDIR)/$(BIN).service

install-user: $(BIN) data/black.icc
	install -Dm755 $(BIN) $(USER_BINDIR)/$(BIN)
	install -Dm644 data/black.icc $(USER_DATADIR)/black.icc
	sed 's|@BINDIR@|$(USER_BINDIR)|g' systemd/kde-oled-zero-brightness.service.in > $(BIN).service.tmp
	install -Dm644 $(BIN).service.tmp $(USER_UNITDIR)/$(BIN).service
	rm -f $(BIN).service.tmp
	systemctl --user daemon-reload
	systemctl --user enable --now $(BIN).service

uninstall-user:
	systemctl --user disable --now $(BIN).service 2>/dev/null || true
	rm -f $(USER_BINDIR)/$(BIN)
	rm -f $(USER_DATADIR)/black.icc
	rmdir $(USER_DATADIR) 2>/dev/null || true
	rm -f $(USER_UNITDIR)/$(BIN).service
	systemctl --user daemon-reload

clean:
	rm -f $(BIN) $(BIN).service.tmp
