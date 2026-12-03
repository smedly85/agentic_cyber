# Contract tests for mkdir (coreutils/mkdir/contracts). Run inside the agent-c image:
#   make test                                  every test, both sets, against GNU (the reference)
#   make test CANDIDATE=/w/src/c_mkdir/c_mkdir.c CHECKPOINT=001
#                                              the tests checkpoint 001 selects, against a
#                                              lineage candidate (one C11 file)
#   make test SET=visible|hidden|all           one set (default all)
#   make test CHECKPOINT=000|001|002|all       selection (default all: also tests of
#                                              behaviour outside the ladder, e.g. -v)
#   make test T='test_mode_*'                  only the matching test files (.c optional)
#   make map                                   regenerate contracts/map.json from the sources
#   make list                                  what CHECKPOINT/SET/T select
#   make header CHECKPOINT=001                 print contract.h as checkpoint 001 sees it
# Results: $(OUT)/results.json (machine-readable, see contract_results.py) and the
# PASS/FAIL/XFAIL lines on stdout; exit status 1 if a selected test failed, was missing,
# did not build or run, or (GNU only) a CONTRACT_TEST_GNU_BUG test passed (xpass).
#
# GNU target: gnu/ objects compiled with the contract renames (GNU's make_dir_parents,
# mkancesdirs, mode_compile, mode_adjust become gnu_*), gnu/contract_gnu.c (which
# includes mkdir.c; its main becomes mkdir_main), libver.a and libcoreutils.a.
# Test programs of the GNU target are compiled with -DCONTRACT_TARGET_GNU: a
# CONTRACT_TEST_GNU_BUG test is then a strict expected failure (xfail; a pass is xpass).
# Candidate target: CANDIDATE compiled exactly like the lineage controller compiles it
# (cc -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pedantic -O2) plus
# -Dmain=mkdir_main and -include $(OUT)/include/contract.h, the header generated for
# CHECKPOINT by contract_header.py (only the contracts introduced up to it; nothing
# later), so a contract with a wrong signature is a compile error. GNU-bug tests are
# ordinary tests for a candidate.
# Test programs are compiled against the full contracts/contract.h (a test file may hold
# tests of later checkpoints; only the selected ones run). A test file that does not
# compile makes only its own tests build_failed.
# Every test binary is linked with contract_wrap.o and the libc wrappers below
# (contract_fault.h). Tests reference contracts weakly: a missing contract makes the
# tests that call it "missing", not a link error.

ifeq ($(origin CC),default)
CC = clang
endif
CANDIDATE_CC ?= cc
HERE := $(CURDIR)
UTIL := $(abspath $(HERE)/../../..)
PROJECT ?= $(UTIL)/gnu
P := $(abspath $(PROJECT))
CONTRACTS := $(UTIL)/contracts
MAP := $(CONTRACTS)/map.json
SET ?= all
CHECKPOINT ?= all
T ?=
CANDIDATE ?=
TARGET := $(if $(CANDIDATE),candidate,gnu)
OUT ?= /tmp/mkdir-contract-build/$(TARGET)$(if $(CANDIDATE),-$(CHECKPOINT))
PY ?= python3

SET_NAMES := $(if $(filter all,$(SET)),visible hidden,$(SET))
$(if $(filter-out visible hidden,$(SET_NAMES)),$(error SET must be visible, hidden or all))
$(if $(filter-out 000 001 002 all,$(CHECKPOINT)),$(error CHECKPOINT must be 000, 001, 002 or all))
# The header the candidate is compiled with (generated for CHECKPOINT; all: the last).
CP_HEADER := $(OUT)/include/contract.h

WRAPS := mkdir mkdirat chmod fchmod fchmodat lchmod
WRAP_LDFLAGS := $(foreach w,$(WRAPS),-Wl,--wrap=$(w))

TEST_CFLAGS := -std=gnu11 -D_GNU_SOURCE -DCONTRACT_WEAK_REFS -I$(HERE) -I$(CONTRACTS) -g -O0 -Wall -Wno-unused-function \
               $(if $(filter gnu,$(TARGET)),-DCONTRACT_TARGET_GNU)
LINEAGE_CFLAGS := -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pedantic -O2

# ---- GNU objects (as in ../unit/Makefile, plus the contract renames) ----
RENAMES := -Dmake_dir_parents=gnu_make_dir_parents -Dmkancesdirs=gnu_mkancesdirs \
           -Dmode_compile=gnu_mode_compile -Dmode_adjust=gnu_mode_adjust
GNU_CPPFLAGS := -I$(P) -I$(P)/lib -I$(P)/src
GNU_WARN := -Wno-format-extra-args -Wno-implicit-const-int-float-conversion \
            -Wno-tautological-constant-out-of-range-compare -Wno-unused-function
GNU_LIBWARN := -Wno-cast-qual -Wno-conversion -Wno-float-equal -Wno-sign-compare -Wno-undef \
  -Wno-unused-function -Wno-unused-parameter -Wno-float-conversion -Wimplicit-fallthrough \
  -Wno-pedantic -Wno-string-plus-int -Wno-tautological-constant-out-of-range-compare \
  -Wno-sign-conversion -Wno-type-limits -Wno-unused-const-variable -Wno-error
GNU_CFLAGS ?= -g -O2
GNU_SRC := prog-fprintf selinux
GNU_LIB := mkdir-p mkancesdirs savewd dirchownmod modechange
GNU_OBJS := $(foreach t,$(GNU_SRC) $(GNU_LIB),$(OUT)/gnu/$(t).o) $(OUT)/gnu/contract_gnu.o
GNU_LIBS := $(P)/src/libver.a $(P)/lib/libcoreutils.a

ifeq ($(TARGET),gnu)
IMPL_OBJS := $(GNU_OBJS)
IMPL_LIBS := $(GNU_LIBS) -Wl,--wrap=error
else
IMPL_OBJS := $(OUT)/candidate.o
IMPL_LIBS :=
endif

# ---- tests ----
CONTRACT_DIRS := $(wildcard $(foreach s,$(SET_NAMES),$(UTIL)/testcases/$(s)/contract))
TESTS := $(sort $(foreach d,$(CONTRACT_DIRS),$(wildcard $(d)/$(or $(patsubst %.c,%,$(T)),test_*).c)))
# binary of .../testcases/<set>/contract/test_x.c: $(OUT)/<set>/test_x
bin_of = $(OUT)/$(notdir $(patsubst %/contract/,%,$(dir $(1))))/$(basename $(notdir $(1)))
BINS := $(foreach t,$(TESTS),$(call bin_of,$(t)))
HELPERS := $(wildcard $(HERE)/*.h) $(CONTRACTS)/contract.h

.PHONY: test impl build map check-map list header clean FORCE
.SECONDARY:
.DELETE_ON_ERROR:

test: check-map
	@mkdir -p $(OUT)
	@rm -f $(OUT)/results.jsonl $(OUT)/results.json
	@$(PY) $(HERE)/contract_select.py --map $(MAP) --checkpoint $(CHECKPOINT) --set $(SET) \
	  $(if $(T),--files '$(T)') > $(OUT)/selection.txt
	@if ! $(MAKE) --no-print-directory impl > $(OUT)/build.log 2>&1; then \
	  cat $(OUT)/build.log; \
	  $(PY) $(HERE)/contract_results.py --jsonl $(OUT)/results.jsonl --out $(OUT)/results.json \
	    --target $(TARGET) --checkpoint $(CHECKPOINT) --set $(SET) \
	    --selection $(OUT)/selection.txt --build-failed $(OUT)/build.log; exit 1; fi
	@$(MAKE) --no-print-directory -k build >> $(OUT)/build.log 2>&1 || \
	  { echo "== some test programs did not build (see $(OUT)/build.log):"; \
	    grep -E 'error|undefined reference' $(OUT)/build.log | head -20; }
	@while read set file names; do \
	  b=$(OUT)/$$set/$${file%.c}; echo "== $$set/$$file"; \
	  if [ ! -x $$b ]; then \
	    for n in $$names; do \
	      printf '{"set": "%s", "file": "%s", "test": "%s", "status": "build_failed", "message": "%s"}\n' \
	        $$set $$file $$n "the test program did not compile or link" >> $(OUT)/results.jsonl; \
	      echo "BUILD $$n"; done; \
	    continue; fi; \
	  CONTRACT_RESULTS=$(OUT)/results.jsonl CONTRACT_SET=$$set $$b $$names; \
	done < $(OUT)/selection.txt; \
	$(PY) $(HERE)/contract_results.py --jsonl $(OUT)/results.jsonl --out $(OUT)/results.json \
	  --target $(TARGET) --checkpoint $(CHECKPOINT) --set $(SET) --selection $(OUT)/selection.txt \
	  --build-log $(OUT)/build.log

impl: $(IMPL_OBJS) $(OUT)/contract_wrap.o

build: $(BINS)

list: check-map
	@$(PY) $(HERE)/contract_select.py --map $(MAP) --checkpoint $(CHECKPOINT) --set $(SET) \
	  $(if $(T),--files '$(T)') --format json

header: check-map
	@$(PY) $(HERE)/contract_header.py header --checkpoint $(CHECKPOINT)

map:
	$(PY) $(HERE)/contract_map.py --write

check-map:
	@$(PY) $(HERE)/contract_map.py --check

$(OUT)/contract_wrap.o: $(HERE)/contract_wrap.c $(HERE)/contract_fault.h
	@mkdir -p $(dir $@)
	$(CC) -std=gnu11 -I$(HERE) -g -O2 -c -o $@ $<

# Rewritten only when its text changes.
$(CP_HEADER): $(MAP) FORCE
	@$(PY) $(HERE)/contract_header.py --map $(MAP) header --checkpoint $(CHECKPOINT) --out $@

# Always recompiled: CANDIDATE may name a different file with an older time stamp.
$(OUT)/candidate.o: $(CANDIDATE) $(CP_HEADER) FORCE
	@mkdir -p $(dir $@)
	$(CANDIDATE_CC) $(LINEAGE_CFLAGS) -Dmain=mkdir_main \
	  -include $(CP_HEADER) -c -o $@ $(abspath $(CANDIDATE))

$(OUT)/gnu/contract_gnu.o: $(P)/contract_gnu.c $(CONTRACTS)/contract.h
	@mkdir -p $(dir $@)
	$(CC) -std=gnu23 $(GNU_CPPFLAGS) -I$(CONTRACTS) $(RENAMES) $(GNU_WARN) $(GNU_CFLAGS) -c -o $@ $<

$(OUT)/gnu/%.o: $(P)/src/%.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu23 $(GNU_CPPFLAGS) $(RENAMES) $(GNU_WARN) $(GNU_CFLAGS) -c -o $@ $<

$(OUT)/gnu/%.o: $(P)/lib/%.c
	@mkdir -p $(dir $@)
	$(CC) -std=gnu23 $(GNU_CPPFLAGS) $(RENAMES) $(GNU_LIBWARN) $(GNU_CFLAGS) -c -o $@ $<

define test_rule
$(call bin_of,$(1)): $(1) $(HELPERS) $(IMPL_OBJS) $(OUT)/contract_wrap.o
	@mkdir -p $$(dir $$@)
	$$(CC) $$(TEST_CFLAGS) -o $$@ $(1) $$(IMPL_OBJS) $$(OUT)/contract_wrap.o $$(IMPL_LIBS) $$(WRAP_LDFLAGS)
endef
$(foreach t,$(TESTS),$(eval $(call test_rule,$(t))))

clean:
	rm -rf $(OUT)
