# Unit tests for GNU cp's functions. Run inside the agent-c image (see README.md):
#   make test                      build every test_*.c against PROJECT and run it
#   make test PROJECT=/some/cp     same tests against another cp tree (e.g. a depth rewrite)
#   make test T='test_copy_*.c'    only the matching test files
#   make coverage                  per-function line coverage of cp's sources
# test_<tu>_*.c includes src/<tu>.c itself; it is linked with every other cp
# object, gnulib (lib/libcoreutils.a) and libver.a.
ifeq ($(origin CC),default)
CC = clang
endif
PROJECT ?= ../gnu
P := $(abspath $(PROJECT))
OUT ?= /tmp/cp-unit-build
TUS = cp copy copy-file-data cp-hash force-link selinux
CPPFLAGS = -I$(CURDIR) -I$(P) -I$(P)/lib -I$(P)/src
WARN = -Wno-format-extra-args -Wno-implicit-const-int-float-conversion \
       -Wno-tautological-constant-out-of-range-compare -Wno-unused-function
CFLAGS ?= -g -O0
COV =
LIBS = $(P)/src/libver.a $(P)/lib/libcoreutils.a

TESTS = $(sort $(wildcard $(or $(T),test_*.c)))   # T='test_copy_*.c' selects tests
BINS = $(patsubst %.c,$(OUT)/%,$(TESTS))
# test_copy-file-data_x.c -> copy-file-data (longest TU name that prefixes the file)
tu_of = $(lastword $(foreach t,$(TUS),$(if $(filter test_$(t)_%,$(notdir $(1))),$(t))))

.PHONY: test coverage clean
test: $(BINS)
	@rc=0; for b in $(BINS); do echo "== $$(basename $$b)"; $$b || rc=1; done; exit $$rc

# cp.o is linked into the other TUs' tests, so its main is renamed out of the way.
$(OUT)/obj/%.o: $(P)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) $(COV) $(if $(filter cp,$*),-Dmain=cp_main) -c -o $@ $<

.SECONDEXPANSION:
$(OUT)/test_%: test_%.c unit.h $$(foreach t,$$(filter-out $$(call tu_of,$$<),$$(TUS)),$(OUT)/obj/$$(t).o)
	@mkdir -p $(OUT)
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) $(COV) -o $@ $(CURDIR)/$< \
	  $(foreach t,$(filter-out $(call tu_of,$<),$(TUS)),$(OUT)/obj/$(t).o) $(LIBS)

coverage:
	rm -rf $(OUT)-cov
	$(MAKE) test OUT=$(OUT)-cov COV="--coverage -DUNIT_COVERAGE" || true
	python3 coverage.py $(OUT)-cov $(P)

clean:
	rm -rf $(OUT) $(OUT)-cov
