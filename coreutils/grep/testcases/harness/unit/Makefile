# Unit tests for GNU grep's functions. Run inside the agent-c image (see README.md):
#   make test                       build every test_*.c (both sets) against PROJECT, run it
#   make test PROJECT=/some/grep    same tests against another grep tree (e.g. a depth rewrite)
#   make test T='test_dfa_*.c'      only the matching test files
#   make test SET=visible           only ../../visible/unit (SET=hidden: ../../hidden/unit)
#   make coverage                   per-function line coverage of the vendored sources
# test_<tu>_*.c includes <tu>.c itself (from src/ or lib/); it is linked with every
# other vendored object, the rest of gnulib (lib/libgreputils.a, which no longer
# contains the vendored modules; linked twice, as upstream's LDADD does) and PCRE2
# (lib/pcre2/libpcre2-8.a). Shared helpers go in test_<area>_util.h (any test_*.h
# here is a dependency of every test binary).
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
OUT ?= /tmp/grep-unit-build
# grep's own translation units (src/) and the vendored library sources (lib/).
SRC_TUS = grep dfasearch kwsearch kwset pcresearch searchutils
LIB_TUS = dfa localeinfo exclude colorize
TUS = $(SRC_TUS) $(LIB_TUS)
CPPFLAGS = -DHAVE_CONFIG_H -I$(CURDIR) -I$(P) -I$(P)/lib -I$(P)/src -I$(P)/lib/pcre2
CPPFLAGS += $(if $(filter gnu,$(REFERENCE)),-DUNIT_REFERENCE_GNU)
WARN = -Wno-bitwise-conditional-parentheses -Wno-unused-function
# Upstream's libgreputils_a_CFLAGS warning switches, for the lib/ sources.
LIBWARN = -Wno-cast-qual -Wno-conversion -Wno-float-equal -Wno-sign-compare -Wno-undef \
  -Wno-unused-function -Wno-unused-parameter -Wno-float-conversion -Wimplicit-fallthrough \
  -Wno-pedantic -Wno-tautological-constant-out-of-range-compare -Wno-sign-conversion \
  -Wno-type-limits -Wno-unused-const-variable -Wno-error
CFLAGS ?= -g -O0
COV =
LIBS = $(P)/lib/libgreputils.a $(P)/lib/libgreputils.a $(P)/lib/pcre2/libpcre2-8.a
HELPERS = unit.h $(wildcard test_*.h)
# Sources a TU #includes besides headers (colorize.c is a wrapper around colorize-posix.c).
EXTRA_SRC = $(wildcard $(P)/lib/colorize-posix.c)

# The tests are test_*.c in ../../visible/unit and ../../hidden/unit (whichever exist);
# SET=visible or SET=hidden builds one set only (default SET=all). unit.h and the
# test_*.h helpers stay in this directory, shared by both sets.
SET ?= all
SET_NAMES = $(if $(filter all,$(SET)),visible hidden,$(SET))
$(if $(filter-out visible hidden,$(SET_NAMES)),$(error SET must be visible, hidden or all))
UNIT_DIRS = $(wildcard $(foreach s,$(SET_NAMES),$(abspath $(CURDIR)/../../$(s)/unit)))
vpath test_%.c $(UNIT_DIRS)
TESTS = $(sort $(foreach d,$(UNIT_DIRS),$(wildcard $(d)/$(or $(T),test_*.c))))   # T='test_dfa_*.c' selects tests
# A test file name must be unique across the sets (binaries are named after it).
DUPS = $(strip $(foreach n,$(sort $(notdir $(TESTS))),$(if $(word 2,$(filter %/$(n),$(TESTS))),$(n))))
$(if $(DUPS),$(error test files in both visible/unit and hidden/unit: $(DUPS)))
BINS = $(patsubst %.c,$(OUT)/%,$(sort $(notdir $(TESTS))))
# test_dfasearch_x.c -> dfasearch, test_dfa_x.c -> dfa: the TU whose name, followed by
# '_', prefixes the file (TU names never prefix one another that way).
tu_of = $(firstword $(foreach t,$(TUS),$(if $(filter test_$(t)_%,$(notdir $(1))),$(t))))
src_of = $(firstword $(wildcard $(P)/src/$(1).c $(P)/lib/$(1).c))
others = $(foreach t,$(filter-out $(call tu_of,$(1)),$(TUS)),$(OUT)/obj/$(t).o)

$(OUT)/.reference-%:
	@mkdir -p $(dir $@); rm -f $(OUT)/.reference-*; touch $@

.PHONY: test coverage clean check-names
# Keep the shared objects between runs (they are otherwise intermediate files).
.SECONDARY:
test: check-names $(BINS)
	@echo "== reference: $(REFERENCE) (TEST_XFAIL $(if $(filter gnu,$(REFERENCE)),is an expected failure: PROJECT is the GNU tree,must pass: PROJECT is not the GNU tree))"
	@rc=0; for b in $(BINS); do echo "== $$(basename $$b)"; $$b || rc=1; done; exit $$rc

# Every test file must name a known TU.
check-names:
	@bad=0; for f in $(notdir $(TESTS)); do ok=; for t in $(TUS); do \
	  case $$f in test_$${t}_*.c) ok=1;; esac; done; \
	  [ -n "$$ok" ] || { echo "$$f: not test_<tu>_<topic>.c with <tu> in: $(TUS)" >&2; bad=1; }; \
	done; exit $$bad

.SECONDEXPANSION:
# grep.o is linked into the other TUs' tests, so its main is renamed out of the way.
$(OUT)/obj/%.o: $$(call src_of,$$*) $(EXTRA_SRC)
	@mkdir -p $(dir $@)
	$(CC) -std=gnu23 $(CPPFLAGS) $(if $(filter $*,$(LIB_TUS)),$(LIBWARN),$(WARN)) $(CFLAGS) $(COV) \
	  $(if $(filter grep,$*),-Dmain=grep_main) -c -o $@ $<

# The test file includes a lib/ TU itself, so it gets that TU's warning switches.
$(OUT)/test_%: test_%.c $(REFSTAMP) $(HELPERS) $(EXTRA_SRC) $$(call others,$$<)
	@mkdir -p $(OUT)
	$(CC) -std=gnu23 $(CPPFLAGS) $(if $(filter $(call tu_of,$<),$(LIB_TUS)),$(LIBWARN),$(WARN)) \
	  $(CFLAGS) $(COV) -o $@ $(abspath $<) $(call others,$<) $(LIBS)

coverage:
	$(if $(COVERAGE_KEEP),,rm -rf $(OUT)-cov)
	$(MAKE) test OUT=$(OUT)-cov COV="--coverage -DUNIT_COVERAGE" || true
	python3 coverage.py $(OUT)-cov $(P)

clean:
	rm -rf $(OUT) $(OUT)-cov
