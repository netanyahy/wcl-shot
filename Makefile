CXXFLAGS ?= -O3
PREFIX ?= /usr/local
SYSCONFDIR ?= /etc
wcl-shot: shot.cpp pixels.S
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Wall -Wextra -Wpedantic $^ $(LDFLAGS) -o $@ -lX11 -lpng
.PHONY: install test clean
install: wcl-shot
	install -Dm755 wcl-shot $(DESTDIR)$(PREFIX)/bin/wcl-shot
	install -Dm644 LICENSE $(DESTDIR)$(PREFIX)/share/doc/wcl-shot/LICENSE
	install -Dm644 wcl-shot.rasi $(DESTDIR)$(SYSCONFDIR)/skel/.config/rofi/wcl-shot.rasi
test: wcl-shot
	python3 test.py
clean:
	$(RM) wcl-shot
