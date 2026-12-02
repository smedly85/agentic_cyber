# GNU coreutils 9.11 mkdir, cut out of the full source tree for depth mode (see README.md).
# Same compiler flags as the upstream build. mkdir's own translation units are in src/;
# the gnulib modules that carry mkdir's behaviour (mkdir-p, mkancesdirs, savewd,
# dirchownmod, modechange) are vendored as source in lib/ and removed from the prebuilt
# lib/libcoreutils.a, so the vendored objects are the only definitions that get linked.
ifeq ($(origin CC),default)
CC = clang
endif
CFLAGS ?= -g -O2
CPPFLAGS = -I. -Ilib -Isrc
WARN = -Wno-format-extra-args -Wno-implicit-const-int-float-conversion -Wno-tautological-constant-out-of-range-compare
# Upstream's lib_libcoreutils_a_CFLAGS (warnings only; no effect on code generation).
LIBWARN = -Wno-cast-qual -Wno-conversion -Wno-float-equal -Wno-sign-compare -Wno-undef \
  -Wno-unused-function -Wno-unused-parameter -Wno-float-conversion -Wimplicit-fallthrough \
  -Wno-pedantic -Wno-string-plus-int -Wno-tautological-constant-out-of-range-compare \
  -Wno-sign-conversion -Wno-type-limits -Wno-unused-const-variable -Wno-error
SRC_OBJS = src/mkdir.o src/prog-fprintf.o src/selinux.o
LIB_OBJS = lib/mkdir-p.o lib/mkancesdirs.o lib/savewd.o lib/dirchownmod.o lib/modechange.o
OBJS = $(SRC_OBJS) $(LIB_OBJS)

mkdir: $(OBJS) src/libver.a lib/libcoreutils.a
	$(CC) -std=gnu23 $(CFLAGS) -o $@ $(OBJS) src/libver.a lib/libcoreutils.a

src/%.o: src/%.c
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) -c -o $@ $<

lib/%.o: lib/%.c
	$(CC) -std=gnu23 $(CPPFLAGS) $(LIBWARN) $(CFLAGS) -c -o $@ $<

clean:
	rm -f mkdir $(OBJS)
