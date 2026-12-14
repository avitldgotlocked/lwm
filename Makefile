# lwm - light window manager

VERSION   = 0.1.0
PREFIX   ?= /usr/local
BINDIR   ?= $(PREFIX)/bin
DATADIR  ?= $(PREFIX)/share/lwm
# The system-wide default init.lua goes in $(XDGCONFDIR)/lwm (XDG_CONFIG_DIRS).
SYSCONFDIR ?= /etc
XDGCONFDIR ?= $(SYSCONFDIR)/xdg
MANDIR   ?= $(PREFIX)/share/man
XSESSIONS ?= $(PREFIX)/share/xsessions

# DBUS=0 builds without the notification daemon (lwm.notify() popups still work).
DBUS     ?= 1
PKGS      = x11 xext xrandr xcursor lua cairo cairo-xlib pangocairo librsvg-2.0 gdk-pixbuf-2.0 \
            $(if $(filter 1,$(DBUS)),dbus-1)
CC       ?= cc
CFLAGS   ?= -O2
# Flags lwm always needs; kept separate so CFLAGS can be overridden freely.
LWM_CFLAGS = -std=c99 -Wall -Wextra -Wno-unused-parameter \
             -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L \
             -DLWM_VERSION=\"$(VERSION)\" -DLWM_DATADIR=\"$(DATADIR)\" \
             -DLWM_SYSCONFDIR=\"$(XDGCONFDIR)\" \
             $(if $(filter 1,$(DBUS)),-DLWM_DBUS) \
             $(shell pkg-config --cflags $(PKGS))
LWM_LIBS   = $(shell pkg-config --libs $(PKGS))

SRC   = $(wildcard src/*.c)
HDR   = $(wildcard src/*.h)
BUILD ?= build
OBJ   = $(SRC:src/%.c=$(BUILD)/%.o)
BIN  ?= lwm

# Use ASan/UBSan when the toolchain has their runtimes (libasan, libubsan).
SANITIZE   ?= $(shell echo 'int main(void){return 0;}' | \
                $(CC) -x c -fsanitize=address,undefined -o /dev/null - 2>/dev/null && \
                echo address,undefined)
SAN_FLAGS   = $(if $(SANITIZE),-fsanitize=$(SANITIZE))
DEBUG_FLAGS = -g -O0 -fno-omit-frame-pointer $(SAN_FLAGS)

all: $(BIN)

$(BIN): $(OBJ)
	$(CC) $(LDFLAGS) -o $@ $(OBJ) $(LWM_LIBS) $(LDLIBS) -lm
	ln -sf $(BIN) $(BIN:lwm%=lwm-msg%)

$(BUILD)/%.o: src/%.c $(HDR) | $(BUILD)
	$(CC) $(LWM_CFLAGS) -I$(BUILD) $(CPPFLAGS) $(CFLAGS) -c -o $@ $<

# Built-in Lua (bar widget library) compiled in as a C string.
$(BUILD)/script.o: $(BUILD)/widgets_lua.h
$(BUILD)/widgets_lua.h: src/widgets.lua | $(BUILD)
	{ echo 'static const char widgets_lua[] ='; \
	  sed -e 's/\\/\\\\/g' -e 's/"/\\"/g' -e 's/^/"/' -e 's/$$/\\n"/' $<; \
	  echo ';'; } > $@

$(BUILD):
	mkdir -p $@

# Debug build (with sanitizers if available): produces ./lwm-debug
debug:
	@$(if $(SANITIZE),echo "sanitizers: $(SANITIZE)",echo "sanitizers: none (install libasan/libubsan to enable)")
	$(MAKE) BUILD=build/debug BIN=lwm-debug SANITIZE="$(SANITIZE)" CFLAGS="$(DEBUG_FLAGS)" LDFLAGS="$(SAN_FLAGS)"

# Run inside a nested Xephyr server
run: $(BIN)
	./scripts/xephyr.sh

clean:
	rm -rf build lwm lwm-debug lwm-msg lwm-msg-debug

# System-wide: the binary, themes in $(DATADIR)/themes, the default config
# in $(XDGCONFDIR)/lwm/init.lua and an X session entry.
install: $(BIN)
	install -Dm755 $(BIN) $(DESTDIR)$(BINDIR)/lwm
	ln -sf lwm $(DESTDIR)$(BINDIR)/lwm-msg
	install -d $(DESTDIR)$(DATADIR)/themes
	install -m644 data/themes/*.lua $(DESTDIR)$(DATADIR)/themes/
	install -Dm644 data/init.lua $(DESTDIR)$(XDGCONFDIR)/lwm/init.lua
	install -Dm644 lwm.desktop $(DESTDIR)$(XSESSIONS)/lwm.desktop

uninstall:
	rm -f $(DESTDIR)$(BINDIR)/lwm $(DESTDIR)$(BINDIR)/lwm-msg $(DESTDIR)$(XSESSIONS)/lwm.desktop
	rm -f $(DESTDIR)$(XDGCONFDIR)/lwm/init.lua
	-rmdir $(DESTDIR)$(XDGCONFDIR)/lwm 2>/dev/null
	rm -rf $(DESTDIR)$(DATADIR)

# Per user (run without sudo): your own editable ~/.config/lwm/init.lua and a
# themes/ folder for your themes. Existing files are never overwritten.
USERCONF = $${XDG_CONFIG_HOME:-$$HOME/.config}/lwm
install-config:
	@if [ "$$(id -u)" = 0 ] && [ -n "$$SUDO_USER" ]; then \
		echo "run 'make install-config' without sudo: it installs into your home"; exit 1; fi
	@mkdir -p "$(USERCONF)/themes"
	@if [ -e "$(USERCONF)/init.lua" ]; then \
		echo "kept your existing $(USERCONF)/init.lua (the new default is data/init.lua)"; \
	else \
		cp data/init.lua "$(USERCONF)/init.lua" && echo "installed $(USERCONF)/init.lua"; \
	fi
	@echo "custom themes go in $(USERCONF)/themes/ (copy one from data/themes/ to start)"

.PHONY: all debug run clean install uninstall install-config

# Editor support (clangd)
compile_flags.txt: Makefile
	printf '%s\n' -xc -std=c99 -D_DEFAULT_SOURCE -D_POSIX_C_SOURCE=200809L $(shell pkg-config --cflags $(PKGS)) > $@
