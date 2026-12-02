# GNU coreutils 9.11 sort, cut out of the full source tree for depth mode (see README.md).
# Same compiler flags as the upstream build. sort's own translation unit is in src/;
# the gnulib modules that carry sort's comparison and input behaviour (strnumcmp,
# filevercmp, memcoll, xmemcoll, heap, readtokens0) are vendored as source in lib/ and
# removed from the prebuilt lib/libcoreutils.a, so the vendored objects are the only
# definitions that get linked. In this build every extra library sort may link
# (LIB_CRYPTO, LIB_DL, LIBPMULTITHREAD, PTHREAD_SIGMASK_LIB, CLOCK_TIME_LIB,
# NANOSLEEP_LIB) is empty: pthreads and dlopen are in glibc, and there is no OpenSSL,
# so -R uses gnulib's md5 from libcoreutils.a.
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
SRC_OBJS = src/sort.o
LIB_OBJS = lib/strnumcmp.o lib/filevercmp.o lib/memcoll.o lib/xmemcoll.o lib/heap.o lib/readtokens0.o
OBJS = $(SRC_OBJS) $(LIB_OBJS)

sort: $(OBJS) src/libver.a lib/libcoreutils.a
	$(CC) -std=gnu23 $(WARN) $(CFLAGS) -Wl,--as-needed -o $@ $(OBJS) src/libver.a lib/libcoreutils.a

src/%.o: src/%.c
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) -c -o $@ $<

lib/%.o: lib/%.c
	$(CC) -std=gnu23 $(CPPFLAGS) $(LIBWARN) $(CFLAGS) -c -o $@ $<

clean:
	rm -f sort $(OBJS)
