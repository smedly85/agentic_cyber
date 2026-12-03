# Unit tests for GNU cp's functions. Run inside the agent-c image (see README.md):
#   make test                      build every test_*.c (both sets) against PROJECT, run it
#   make test PROJECT=/some/cp     same tests against another cp tree (e.g. a depth rewrite)
#   make test T='test_copy_*.c'    only the matching test files
#   make test SET=visible          only ../../visible/unit (SET=hidden: ../../hidden/unit)
#   make coverage                  per-function line coverage of cp's sources
# test_<tu>_*.c includes src/<tu>.c itself; it is linked with every other cp
# object, gnulib (lib/libcoreutils.a) and libver.a.
ifeq ($(origin CC),default)
CC = clang
endif
PROJECT ?= ../../../gnu
P := $(abspath $(PROJECT))
# TEST_XFAIL (a documented GNU bug) is an expected failure only when PROJECT is this
# utility's own GNU tree (REFERENCE=gnu, which defines UNIT_REFERENCE_GNU); against any
# other tree (REFERENCE=other, e.g. a depth rewrite) the test must pass. Detected from
# PROJECT; set REFERENCE=gnu for a pristine copy of the GNU tree mounted elsewhere.
GNU_TREE := $(abspath $(CURDIR)/../../../gnu)
REFERENCE ?= $(if $(filter $(or $(realpath $(GNU_TREE)),$(GNU_TREE)),$(or $(realpath $(P)),$(P))),gnu,other)
$(if $(filter-out gnu other,$(REFERENCE)),$(error REFERENCE must be gnu or other))
# Test binaries depend on this stamp, so switching REFERENCE rebuilds them.
REFSTAMP = $(OUT)/.reference-$(REFERENCE)
OUT ?= /tmp/cp-unit-build
TUS = cp copy copy-file-data cp-hash force-link selinux
CPPFLAGS = -I$(CURDIR) -I$(P) -I$(P)/lib -I$(P)/src
CPPFLAGS += $(if $(filter gnu,$(REFERENCE)),-DUNIT_REFERENCE_GNU)
WARN = -Wno-format-extra-args -Wno-implicit-const-int-float-conversion \
       -Wno-tautological-constant-out-of-range-compare -Wno-unused-function
CFLAGS ?= -g -O0
COV =
LIBS = $(P)/src/libver.a $(P)/lib/libcoreutils.a

# The tests are test_*.c in ../../visible/unit and ../../hidden/unit (whichever exist);
# SET=visible or SET=hidden builds one set only (default SET=all). unit.h and the
# test_*.h helpers stay in this directory, shared by both sets.
SET ?= all
SET_NAMES = $(if $(filter all,$(SET)),visible hidden,$(SET))
$(if $(filter-out visible hidden,$(SET_NAMES)),$(error SET must be visible, hidden or all))
UNIT_DIRS = $(wildcard $(foreach s,$(SET_NAMES),$(abspath $(CURDIR)/../../$(s)/unit)))
vpath test_%.c $(UNIT_DIRS)
TESTS = $(sort $(foreach d,$(UNIT_DIRS),$(wildcard $(d)/$(or $(T),test_*.c))))   # T='test_copy_*.c' selects tests
# A test file name must be unique across the sets (binaries are named after it).
DUPS = $(strip $(foreach n,$(sort $(notdir $(TESTS))),$(if $(word 2,$(filter %/$(n),$(TESTS))),$(n))))
$(if $(DUPS),$(error test files in both visible/unit and hidden/unit: $(DUPS)))
BINS = $(patsubst %.c,$(OUT)/%,$(sort $(notdir $(TESTS))))
# test_copy-file-data_x.c -> copy-file-data (longest TU name that prefixes the file)
tu_of = $(lastword $(foreach t,$(TUS),$(if $(filter test_$(t)_%,$(notdir $(1))),$(t))))

$(OUT)/.reference-%:
	@mkdir -p $(dir $@); rm -f $(OUT)/.reference-*; touch $@

.PHONY: test coverage clean
test: $(BINS)
	@echo "== reference: $(REFERENCE) (TEST_XFAIL $(if $(filter gnu,$(REFERENCE)),is an expected failure: PROJECT is the GNU tree,must pass: PROJECT is not the GNU tree))"
	@rc=0; for b in $(BINS); do echo "== $$(basename $$b)"; $$b || rc=1; done; exit $$rc

# cp.o is linked into the other TUs' tests, so its main is renamed out of the way.
$(OUT)/obj/%.o: $(P)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) $(COV) $(if $(filter cp,$*),-Dmain=cp_main) -c -o $@ $<

.SECONDEXPANSION:
$(OUT)/test_%: test_%.c $(REFSTAMP) unit.h $$(foreach t,$$(filter-out $$(call tu_of,$$<),$$(TUS)),$(OUT)/obj/$$(t).o)
	@mkdir -p $(OUT)
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) $(COV) -o $@ $(abspath $<) \
	  $(foreach t,$(filter-out $(call tu_of,$<),$(TUS)),$(OUT)/obj/$(t).o) $(LIBS)

coverage:
	$(if $(COVERAGE_KEEP),,rm -rf $(OUT)-cov)
	$(MAKE) test OUT=$(OUT)-cov COV="--coverage -DUNIT_COVERAGE" || true
	python3 coverage.py $(OUT)-cov $(P)

clean:
	rm -rf $(OUT) $(OUT)-cov
