# GNU grep 3.12, cut out of the full source tree for depth mode (see README.md).
# Same compiler flags as the upstream build. grep's own translation units are in src/;
# the library modules that carry grep's matching and file-selection behaviour (dfa,
# localeinfo, exclude, and grep's own colorize) are vendored as source in lib/ and
# removed from the prebuilt lib/libgreputils.a, so the vendored objects are the only
# definitions that get linked. -P uses PCRE2 10.42 from lib/pcre2/ (the oracle's own
# Debian libpcre2-8 build, linked statically).
ifeq ($(origin CC),default)
CC = clang
endif
CFLAGS ?= -g -O2
# -Ilib/pcre2 is upstream's PCRE_CFLAGS (where pcre2.h is).
CPPFLAGS = -DHAVE_CONFIG_H -I. -Ilib -Isrc -Ilib/pcre2
# Upstream builds src/ with no warning switches; this only quiets a clang default.
WARN = -Wno-bitwise-conditional-parentheses
# Upstream's libgreputils_a_CFLAGS (warnings only; no effect on code generation).
LIBWARN = -Wno-cast-qual -Wno-conversion -Wno-float-equal -Wno-sign-compare -Wno-undef \
  -Wno-unused-function -Wno-unused-parameter -Wno-float-conversion -Wimplicit-fallthrough \
  -Wno-pedantic -Wno-tautological-constant-out-of-range-compare -Wno-sign-conversion \
  -Wno-type-limits -Wno-unused-const-variable -Wno-error
SRC_OBJS = src/dfasearch.o src/grep.o src/kwsearch.o src/kwset.o src/pcresearch.o \
  src/searchutils.o
LIB_OBJS = lib/dfa.o lib/localeinfo.o lib/exclude.o lib/colorize.o
OBJS = $(SRC_OBJS) $(LIB_OBJS)
# Upstream's grep_LDADD: libgreputils.a twice, then PCRE_LIBS.
LIBS = lib/libgreputils.a lib/libgreputils.a lib/pcre2/libpcre2-8.a

grep: $(OBJS) lib/libgreputils.a lib/pcre2/libpcre2-8.a
	$(CC) -std=gnu23 $(CFLAGS) -o $@ $(OBJS) $(LIBS)

src/%.o: src/%.c
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) -c -o $@ $<

# colorize.c #includes colorize-posix.c, as upstream.
lib/colorize.o: lib/colorize-posix.c

lib/%.o: lib/%.c
	$(CC) -std=gnu23 $(CPPFLAGS) $(LIBWARN) $(CFLAGS) -c -o $@ $<

clean:
	rm -f grep $(OBJS)
