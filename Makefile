#
# Copyright (c) 2026 Joe Abley
#
# Permission to use, copy, modify, and distribute this software for any
# purpose with or without fee is hereby granted, provided that the above
# copyright notice and this permission notice appear in all copies.
#
# THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
# WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
# MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
# ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
# WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
# ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
# OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
#
# Where any part of this software is not protected by copyright, the
# author claims no rights in it, and anyone may use, copy, modify and
# distribute it for any purpose without restriction. The disclaimer
# above applies to it too.
#

# POSIX make. No GNU make features and no BSD make extensions, so that
# this builds the same everywhere.

PREFIX=		/usr/local
BINDIR=		$(PREFIX)/bin
MANDIR=		$(PREFIX)/man/man1
CFLAGS=		-O2 -Wall -Wextra
LDLIBS=		-lcrypto
AWK=		awk
SH=		/bin/sh

all: tui

tui: tui.o words.o
	$(CC) $(LDFLAGS) -o $@ tui.o words.o $(LDLIBS)

tui.o: tui.c words.h
	$(CC) $(CFLAGS) -c tui.c

words.o: words.c words.h
	$(CC) $(CFLAGS) -c words.c

words.c: mkwords.awk words/names words/nouns
	$(AWK) -f mkwords.awk words/names words/nouns > $@.tmp
	mv $@.tmp $@

# A build with one-word lists, so that the tests can force collisions.
regress/tui-tiny: tui.o regress/tiny.o
	$(CC) $(LDFLAGS) -o $@ tui.o regress/tiny.o $(LDLIBS)

regress/tiny.o: regress/tiny.c words.h
	$(CC) $(CFLAGS) -I. -c regress/tiny.c -o $@

regress/tiny.c: mkwords.awk regress/tiny-names regress/tiny-nouns
	$(AWK) -f mkwords.awk regress/tiny-names regress/tiny-nouns > $@.tmp
	mv $@.tmp $@

test: tui regress/tui-tiny
	$(SH) regress/run.sh ./tui regress/tui-tiny

regress: test

install: tui
	mkdir -p $(DESTDIR)$(BINDIR) $(DESTDIR)$(MANDIR)
	cp tui $(DESTDIR)$(BINDIR)/tui
	chmod 555 $(DESTDIR)$(BINDIR)/tui
	cp tui.1 $(DESTDIR)$(MANDIR)/tui.1
	chmod 444 $(DESTDIR)$(MANDIR)/tui.1

lint:
	mandoc -T lint -W warning tui.1

clean:
	rm -f tui *.o words.c words.c.tmp regress/tui-tiny regress/*.o \
	    regress/tiny.c regress/tiny.c.tmp

.PHONY: all test regress install lint clean
