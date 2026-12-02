# GNU coreutils 9.11 mv, cut out of the full source tree for depth mode (see README.md).
# Same compiler flags as the upstream build; gnulib comes prebuilt as lib/libcoreutils.a.
ifeq ($(origin CC),default)
CC = clang
endif
CFLAGS ?= -g -O2
CPPFLAGS = -I. -Ilib -Isrc
WARN = -Wno-format-extra-args -Wno-implicit-const-int-float-conversion -Wno-tautological-constant-out-of-range-compare
OBJS = src/mv.o src/remove.o src/copy.o src/copy-file-data.o src/cp-hash.o src/force-link.o src/selinux.o

mv: $(OBJS) src/libver.a lib/libcoreutils.a
	$(CC) -std=gnu23 $(CFLAGS) -o $@ $(OBJS) src/libver.a lib/libcoreutils.a

src/%.o: src/%.c
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) -c -o $@ $<

clean:
	rm -f mv $(OBJS)
