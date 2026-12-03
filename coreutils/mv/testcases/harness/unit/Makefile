# Unit tests for GNU mv's functions. Run inside the agent-c image (see README.md):
#   make test                     build every test_*.c (both sets) against PROJECT, run it
#   make test PROJECT=/some/mv    same tests against another mv tree (e.g. a depth rewrite)
#   make test T='test_remove_*.c' only the matching test files
#   make test SET=visible         only ../../visible/unit (SET=hidden: ../../hidden/unit)
#   make shared                   cp's copy-layer unit tests (CP_UNIT: cp's visible/unit
#                                 and hidden/unit, per SET) built against PROJECT's copy
#                                 layer and linked with mv's objects
#   make coverage                 per-function line coverage of mv's sources (this
#                                 directory's tests, plus the shared ones if CP_UNIT exists
#                                 and no T= selects files)
# test_<tu>_*.c includes src/<tu>.c itself; it is linked with every other mv object,
# gnulib (lib/libcoreutils.a) and libver.a. Shared helpers go in test_<area>_util.h
# (any test_*.h here is a dependency of every test binary).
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
OUT ?= /tmp/mv-unit-build
# mv's translation units: its own (mv, remove) and the copy layer it shares with cp.
TUS = mv remove copy copy-file-data cp-hash force-link selinux
CPPFLAGS = -I$(CURDIR) -I$(P) -I$(P)/lib -I$(P)/src
CPPFLAGS += $(if $(filter gnu,$(REFERENCE)),-DUNIT_REFERENCE_GNU)
WARN = -Wno-format-extra-args -Wno-implicit-const-int-float-conversion \
       -Wno-tautological-constant-out-of-range-compare -Wno-unused-function
CFLAGS ?= -g -O0
COV =
LIBS = $(P)/src/libver.a $(P)/lib/libcoreutils.a
HELPERS = unit.h $(wildcard test_*.h)

# The tests are test_*.c in ../../visible/unit and ../../hidden/unit (whichever exist);
# SET=visible or SET=hidden builds one set only (default SET=all). unit.h and the
# test_*.h helpers stay in this directory, shared by both sets.
SET ?= all
SET_NAMES = $(if $(filter all,$(SET)),visible hidden,$(SET))
$(if $(filter-out visible hidden,$(SET_NAMES)),$(error SET must be visible, hidden or all))
UNIT_DIRS = $(wildcard $(foreach s,$(SET_NAMES),$(abspath $(CURDIR)/../../$(s)/unit)))
vpath test_%.c $(UNIT_DIRS)
TESTS = $(sort $(foreach d,$(UNIT_DIRS),$(wildcard $(d)/$(or $(T),test_*.c))))   # T='test_remove_*.c' selects tests
# A test file name must be unique across the sets (binaries are named after it).
DUPS = $(strip $(foreach n,$(sort $(notdir $(TESTS))),$(if $(word 2,$(filter %/$(n),$(TESTS))),$(n))))
$(if $(DUPS),$(error test files in both visible/unit and hidden/unit: $(DUPS)))
BINS = $(patsubst %.c,$(OUT)/%,$(sort $(notdir $(TESTS))))
# test_copy-file-data_x.c -> copy-file-data, test_copy_x.c -> copy: the TU whose name,
# followed by '_', prefixes the file (TU names never prefix one another that way).
tu_of = $(firstword $(foreach t,$(TUS),$(if $(filter test_$(t)_%,$(notdir $(1))),$(t))))
others = $(foreach t,$(filter-out $(call tu_of,$(1)),$(TUS)),$(OUT)/obj/$(t).o)

# cp's unit tests for the copy layer, which mv shares with cp file for file. They are
# compiled unchanged (with cp's unit.h and helper headers, from CP_HELPERS) against
# PROJECT's sources and linked with mv's objects instead of cp's.
CP_TESTCASES ?= $(abspath $(CURDIR)/../../../../cp/testcases)
CP_UNIT ?= $(wildcard $(foreach s,$(SET_NAMES),$(CP_TESTCASES)/$(s)/unit))
CP_HELPERS ?= $(CP_TESTCASES)/harness/unit
SHARED_TUS = copy copy-file-data cp-hash force-link selinux
SHARED_TESTS = $(sort $(foreach d,$(CP_UNIT),$(foreach t,$(SHARED_TUS),$(wildcard $(d)/test_$(t)_*.c))))
SHARED_BINS = $(patsubst %.c,$(OUT)/shared/%,$(sort $(notdir $(SHARED_TESTS))))
shared_src = $(firstword $(filter %/test_$(1).c,$(SHARED_TESTS)))

$(OUT)/.reference-%:
	@mkdir -p $(dir $@); rm -f $(OUT)/.reference-*; touch $@

.PHONY: test shared coverage clean check-names
# Keep the shared objects between runs (they are otherwise intermediate files).
.SECONDARY:
test: check-names $(BINS)
	@echo "== reference: $(REFERENCE) (TEST_XFAIL $(if $(filter gnu,$(REFERENCE)),is an expected failure: PROJECT is the GNU tree,must pass: PROJECT is not the GNU tree))"
	@rc=0; for b in $(BINS); do echo "== $$(basename $$b)"; $$b || rc=1; done; exit $$rc

shared: $(SHARED_BINS)
	@[ -n "$(SHARED_BINS)" ] || { echo "no cp unit tests in CP_UNIT=$(CP_UNIT)" >&2; exit 1; }
	@rc=0; for b in $(SHARED_BINS); do echo "== shared/$$(basename $$b)"; $$b || rc=1; done; exit $$rc

# Every test file must name a known TU.
check-names:
	@bad=0; for f in $(notdir $(TESTS)); do ok=; for t in $(TUS); do \
	  case $$f in test_$${t}_*.c) ok=1;; esac; done; \
	  [ -n "$$ok" ] || { echo "$$f: not test_<tu>_<topic>.c with <tu> in: $(TUS)" >&2; bad=1; }; \
	done; exit $$bad

# mv.o is linked into the other TUs' tests, so its main is renamed out of the way.
$(OUT)/obj/%.o: $(P)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) $(COV) $(if $(filter mv,$*),-Dmain=mv_main) -c -o $@ $<

.SECONDEXPANSION:
$(OUT)/test_%: test_%.c $(REFSTAMP) $(HELPERS) $$(call others,$$<)
	@mkdir -p $(OUT)
	$(CC) -std=gnu23 $(CPPFLAGS) $(WARN) $(CFLAGS) $(COV) -o $@ $(abspath $<) \
	  $(call others,$<) $(LIBS)

$(OUT)/shared/test_%: $$(call shared_src,$$*) $(REFSTAMP) $(wildcard $(CP_HELPERS)/*.h) $$(call others,test_$$*.c)
	@mkdir -p $(OUT)/shared
	$(CC) -std=gnu23 -I$(CP_HELPERS) $(CPPFLAGS) $(WARN) $(CFLAGS) $(COV) -o $@ $< \
	  $(call others,$<) $(LIBS)

coverage:
	$(if $(COVERAGE_KEEP),,rm -rf $(OUT)-cov)
	$(MAKE) test OUT=$(OUT)-cov COV="--coverage -DUNIT_COVERAGE" || true
	if [ -n "$(SHARED_TESTS)" ] && [ -z "$(T)" ]; then \
	  $(MAKE) shared OUT=$(OUT)-cov COV="--coverage -DUNIT_COVERAGE" || true; fi
	python3 coverage.py $(OUT)-cov $(P)

clean:
	rm -rf $(OUT) $(OUT)-cov
