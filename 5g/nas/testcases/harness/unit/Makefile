# Unit tests for the Open5GS lib/nas functions (the nas reference). Run in the nas-oracle
# image (it holds gcc, meson and talloc; see README.md):
#   make test                         build the PROJECT tree, every test_*.c (both sets), run them
#   make test PROJECT=/some/tree      same tests against another lib/nas tree (e.g. a depth rewrite)
#   make test T='test_5gs-ies_*.c'    only the matching test files
#   make test SET=visible             only ../../visible/unit (SET=hidden: ../../hidden/unit)
#   make coverage                     per-function line coverage of lib/nas
# test_<tu>_<topic>.c includes lib/nas/<group>/<file>.c itself (tu = <group>-<file>); it is
# compiled with the flags meson used for that source (flags.py; -std=gnu11 replaces upstream's gnu89
# so the tests can use C99, and gnu89 code compiles unchanged) and linked with every OTHER
# object of lib/nas/common and of its group, plus the core, crypt, ipfw and proto libraries.
PROJECT ?= ../../../open5gs
P := $(abspath $(PROJECT))
# TEST_XFAIL (a documented reference bug) is an expected failure only when PROJECT is the
# vendored tree (REFERENCE=open5gs, which defines UNIT_REFERENCE_OPEN5GS); against any other
# tree the test must pass. Detected from PROJECT.
REF_TREE := $(abspath $(CURDIR)/../../../open5gs)
REFERENCE ?= $(if $(filter $(or $(realpath $(REF_TREE)),$(REF_TREE)),$(or $(realpath $(P)),$(P))),open5gs,other)
$(if $(filter-out open5gs other,$(REFERENCE)),$(error REFERENCE must be open5gs or other))
OUT ?= /tmp/nas-unit-build
$(if $(strip $(OUT)),,$(error OUT must not be empty))
B := $(OUT)/ref
CC = gcc
CFLAGS ?= -g -O0
COV =
TUS = common-types common-conv common-security \
      5gs-types 5gs-conv 5gs-ies 5gs-decoder 5gs-encoder \
      eps-types eps-conv eps-ies eps-decoder eps-encoder
HELPERS = unit.h $(wildcard test_*.h)

SET ?= all
SET_NAMES = $(if $(filter all,$(SET)),visible hidden,$(SET))
$(if $(filter-out visible hidden,$(SET_NAMES)),$(error SET must be visible, hidden or all))
UNIT_DIRS = $(wildcard $(foreach s,$(SET_NAMES),$(abspath $(CURDIR)/../../$(s)/unit)))
vpath test_%.c $(UNIT_DIRS)
TESTS = $(sort $(foreach d,$(UNIT_DIRS),$(wildcard $(d)/$(or $(T),test_*.c))))
DUPS = $(strip $(foreach n,$(sort $(notdir $(TESTS))),$(if $(word 2,$(filter %/$(n),$(TESTS))),$(n))))
$(if $(DUPS),$(error test files in both visible/unit and hidden/unit: $(DUPS)))
BINS = $(patsubst %.c,$(OUT)/%,$(sort $(notdir $(TESTS))))

tu_of = $(firstword $(foreach t,$(TUS),$(if $(filter test_$(t)_%,$(notdir $(1))),$(t))))
group_of = $(firstword $(subst -, ,$(1)))
file_of = $(word 2,$(subst -, ,$(1)))
src_of = $(B)/src/lib/nas/$(call group_of,$(1))/$(call file_of,$(1)).c
# Objects meson built for lib/nas/common and the TU's group, all but the TU's own. Expanded by
# the shell in the recipe (they exist only after the reference build).
objdirs = $(B)/lib/nas/common/libogsnas-common.so.*.p $(if $(filter common,$(call group_of,$(1))),,\
          $(B)/lib/nas/$(call group_of,$(1))/libogsnas-$(call group_of,$(1)).so.*.p)
others = $$(for f in $(foreach d,$(call objdirs,$(1)),$(d)/*.o); do case $$f in \
         */nas/$(call group_of,$(1))/libogsnas-*.p/$(call file_of,$(1)).c.o) ;; *) echo $$f;; esac; done)
LIBS = -L$(B)/lib/core -L$(B)/lib/crypt -L$(B)/lib/ipfw -L$(B)/lib/proto \
       -logscore -logscrypt -logsipfw -logsproto -ltalloc -lpthread \
       -Wl,-rpath,$(B)/lib/core:$(B)/lib/crypt:$(B)/lib/ipfw:$(B)/lib/proto
REFDEF = $(if $(filter open5gs,$(REFERENCE)),-DUNIT_REFERENCE_OPEN5GS)

.PHONY: test coverage clean check-names
.SECONDARY:
test: check-names $(BINS)
	@echo "== reference: $(REFERENCE) (TEST_XFAIL $(if $(filter open5gs,$(REFERENCE)),is an expected failure: PROJECT is the vendored tree,must pass: PROJECT is not the vendored tree))"
	@rc=0; for b in $(BINS); do echo "== $$(basename $$b)"; $$b || rc=1; done; exit $$rc

check-names:
	@bad=0; for f in $(notdir $(TESTS)); do ok=; for t in $(TUS); do \
	  case $$f in test_$${t}_*.c) ok=1;; esac; done; \
	  [ -n "$$ok" ] || { echo "$$f: not test_<tu>_<topic>.c with <tu> in: $(TUS)" >&2; bad=1; }; \
	done; exit $$bad

# The reference build: a copy of PROJECT (it may be read-only), built with meson. A copy left
# by an interrupted build is not reused or removed: remove $(B) and run again.
$(B)/build.ninja:
	@if [ -e $(B)/src ]; then echo "$(B)/src exists without a finished build; remove $(B) first" >&2; exit 1; fi
	@mkdir -p $(B)
	cp -r $(P) $(B)/src
	@if [ -e $(B)/src/build ]; then echo "$(P) holds a build/ directory; build from a clean tree" >&2; exit 1; fi
	cd $(B)/src && meson setup --buildtype=debug $(B) >$(B)/setup.log
	ninja -C $(B) >$(B)/ninja.log

.SECONDEXPANSION:
$(OUT)/test_%: test_%.c $(HELPERS) $(B)/build.ninja
	@mkdir -p $(OUT)
	$(CC) $$(python3 flags.py $(B) $(call src_of,$(call tu_of,$<))) -std=gnu11 -I$(B)/src/lib/nas -I$(CURDIR) \
	  $(REFDEF) -Wno-unused-function $(CFLAGS) $(COV) -o $@ $(abspath $<) $(call others,$(call tu_of,$<)) $(LIBS)

coverage:
	$(MAKE) test OUT=$(OUT)-cov COV="--coverage -DUNIT_COVERAGE" || true
	python3 coverage.py $(OUT)-cov $(OUT)-cov/ref/src

clean:
	$(if $(strip $(OUT)),rm -rf $(OUT) $(OUT)-cov)
