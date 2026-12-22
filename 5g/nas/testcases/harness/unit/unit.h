/* Minimal unit-test harness for the Open5GS lib/nas functions (no external dependencies).
   Adapted from coreutils/mkdir/testcases/harness/unit/unit.h: the same runner, assertions
   and conventions, with the reference being the vendored Open5GS tree instead of GNU, plus
   hex and packet-buffer helpers.

   Conventions (see README.md):
   - A test file is named test_<tu>_<topic>.c, where <tu> is the translation unit it tests:
     common-types, common-conv, common-security, 5gs-types, 5gs-conv, 5gs-ies,
     5gs-decoder, 5gs-encoder, eps-types, eps-conv, eps-ies, eps-decoder, eps-encoder
     (lib/nas/<group>/<file>.c). It must `#include "<group>/<file>.c"` itself, so static
     functions are reachable; the Makefile links every OTHER object of the tree.
   - Include "unit.h" after the translation unit.
   - Every test runs in its own forked child, inside a fresh temporary directory, so global
     state, exit(), aborts (ogs_assert) and crashes cannot leak between tests.
   - TEST_XFAIL documents a real bug in the Open5GS reference (an expected failure only
     against the vendored tree itself, where it is strict: passing unexpectedly fails). */

#ifndef NAS_UNIT_H
#define NAS_UNIT_H

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

/* Tests end their forked processes with _exit(), which skips the coverage writer;
   coverage builds (-DUNIT_COVERAGE) dump the counters first. */
#ifdef UNIT_COVERAGE
extern void __gcov_dump (void);
# define UNIT_EXIT(code) (__gcov_dump (), _exit (code))
#else
# define UNIT_EXIT(code) _exit (code)
#endif

typedef void (*unit_fn) (void);
struct unit_test { char const *name; unit_fn fn; char const *xfail; char const *file;
                   char const *pin; };

#define UNIT_MAX_TESTS 1024
static struct unit_test unit_tests[UNIT_MAX_TESTS];
static int unit_count;

static void
unit_register (char const *name, unit_fn fn, char const *xfail, char const *file,
               char const *pin)
{
  if (unit_count == UNIT_MAX_TESTS)
    abort ();
  unit_tests[unit_count++] = (struct unit_test) { name, fn, xfail, file, pin };
}

#define UNIT_DEFINE(name, xfail) UNIT_DEFINE_PIN (name, xfail, NULL)
#define UNIT_DEFINE_PIN(name, xfail, pin)                                   \
  static void unit_test_##name (void);                                      \
  __attribute__ ((constructor)) static void unit_reg_##name (void)          \
  { unit_register (#name, unit_test_##name, xfail, __FILE__, pin); }        \
  static void unit_test_##name (void)

#define TEST(name) UNIT_DEFINE (name, NULL)
/* TEST_XFAIL(name, "reason") documents a real bug in the Open5GS reference: the test
   asserts the CORRECT behaviour, which the reference gets wrong. It is an expected failure
   (strict: an unexpected pass fails) only when the tests are built against the vendored
   tree, for which the Makefile defines UNIT_REFERENCE_OPEN5GS. Against any other tree
   (e.g. a depth rewrite) it is an ordinary test that must pass. */
#ifdef UNIT_REFERENCE_OPEN5GS
# define UNIT_XFAIL_ACTIVE 1
#else
# define UNIT_XFAIL_ACTIVE 0
#endif
#define TEST_XFAIL(name, reason) UNIT_DEFINE (name, reason)

/* Pins of the reference's actual, buggy behaviour, each going with a TEST_XFAIL:
   - TEST_REF_PIN(name, "xfail_test"): run against the vendored tree only; elsewhere SKIP.
   - UNIT_IS_REF: 1 against the vendored tree, else 0. */
#define UNIT_IS_REF UNIT_XFAIL_ACTIVE
#define TEST_REF_PIN(name, xfail_test) UNIT_DEFINE_PIN (name, NULL, xfail_test)

/* SIGNATURE(fn, ret, params...) fails to COMPILE if fn's type is not exactly ret (params...). */
#define SIGNATURE(fn, ret, ...)                                             \
  _Static_assert (__builtin_types_compatible_p (__typeof__ (&fn),           \
                                                ret (*) (__VA_ARGS__)),     \
                  "signature of " #fn " changed")

/* ---- assertions: report and exit the test's child process ---- */

#define UNIT_FAIL(...)                                                      \
  do { fprintf (stderr, "    %s:%d: ", __FILE__, __LINE__);                 \
       fprintf (stderr, __VA_ARGS__); fputc ('\n', stderr); UNIT_EXIT (1); } while (0)

#define CHECK(cond)                                                         \
  do { if (!(cond)) UNIT_FAIL ("CHECK failed: %s", #cond); } while (0)

#define CHECK_INT(actual, expected)                                         \
  do { long long a_ = (long long) (actual), e_ = (long long) (expected);    \
       if (a_ != e_) UNIT_FAIL ("%s == %lld, expected %lld", #actual, a_, e_); } while (0)

#define CHECK_U64(actual, expected)                                         \
  do { unsigned long long a_ = (actual), e_ = (expected);                   \
       if (a_ != e_) UNIT_FAIL ("%s == %llu, expected %llu", #actual, a_, e_); } while (0)

#define CHECK_STR(actual, expected)                                         \
  do { char const *a_ = (actual), *e_ = (expected);                         \
       if (!a_ || !e_ || strcmp (a_, e_) != 0)                              \
         UNIT_FAIL ("%s == \"%s\", expected \"%s\"", #actual,               \
                    a_ ? a_ : "(null)", e_ ? e_ : "(null)"); } while (0)

/* SKIP("reason"): the test cannot run here; reported as SKIP. */
#define UNIT_SKIP_CODE 77
#define SKIP(...)                                                           \
  do { fprintf (stderr, "    skipped: "); fprintf (stderr, __VA_ARGS__);   \
       fputc ('\n', stderr); UNIT_EXIT (UNIT_SKIP_CODE); } while (0)

/* Run STMT in a grandchild; check that it ended normally (CHECK_RETURNS) or by a signal
   such as the SIGABRT of a failed ogs_assert (CHECK_ABORTS). */
#define UNIT_RUN_CHILD(stmt, w_)                                            \
  int w_; do { fflush (NULL); pid_t p_ = fork ();                           \
       if (p_ == 0) { stmt; UNIT_EXIT (0); }                                \
       waitpid (p_, &w_, 0); } while (0)
#define CHECK_RETURNS(stmt)                                                 \
  do { UNIT_RUN_CHILD (stmt, w_);                                           \
       if (!WIFEXITED (w_) || WEXITSTATUS (w_) != 0)                        \
         UNIT_FAIL ("%s: expected to return, got %s %d", #stmt,             \
                    WIFEXITED (w_) ? "exit" : "signal",                     \
                    WIFEXITED (w_) ? WEXITSTATUS (w_) : WTERMSIG (w_)); } while (0)
#define CHECK_ABORTS(stmt)                                                  \
  do { UNIT_RUN_CHILD (stmt, w_);                                           \
       if (!WIFSIGNALED (w_))                                               \
         UNIT_FAIL ("%s: expected an abort, it returned", #stmt); } while (0)

/* ---- bytes ---- */

/* HEX into a static buffer; *len gets the byte count. Aborts the test on bad hex. */
static uint8_t *
unhex (char const *hex, size_t *len)
{
  static uint8_t buf[8][4096];
  static int slot;
  uint8_t *out = buf[slot++ % 8];
  size_t n = strlen (hex);
  if (n % 2 || n / 2 > sizeof buf[0])
    UNIT_FAIL ("unhex: bad length %zu", n);
  for (size_t i = 0; i < n; i += 2)
    {
      unsigned v;
      if (sscanf (hex + i, "%2x", &v) != 1)
        UNIT_FAIL ("unhex: bad digit at %zu", i);
      out[i / 2] = (uint8_t) v;
    }
  *len = n / 2;
  return out;
}

static char const *
tohex (void const *data, size_t len)
{
  static char buf[8][8193];
  static int slot;
  char *out = buf[slot++ % 8];
  uint8_t const *p = data;
  if (len > 4096)
    UNIT_FAIL ("tohex: too long");
  for (size_t i = 0; i < len; i++)
    sprintf (out + 2 * i, "%02x", p[i]);
  out[2 * len] = '\0';
  return out;
}

#define CHECK_HEX(data, len, expected)                                      \
  do { char const *a_ = tohex ((data), (len)), *e_ = (expected);            \
       if (strcmp (a_, e_) != 0)                                            \
         UNIT_FAIL ("%s == %s, expected %s", #data, a_, e_); } while (0)

/* A packet buffer holding HEX, with lib/nas's headroom (security code pushes into it). */
static ogs_pkbuf_t *
pkbuf_hex (char const *hex)
{
  size_t n;
  uint8_t *bytes = unhex (hex, &n);
  ogs_pkbuf_t *pk = ogs_pkbuf_alloc (NULL, (unsigned) (OGS_NAS_HEADROOM + n + 1));
  CHECK (pk);
  ogs_pkbuf_reserve (pk, OGS_NAS_HEADROOM);
  ogs_pkbuf_put_data (pk, bytes, (unsigned) n);
  return pk;
}

/* An empty buffer for an IE encoder, which writes by pulling (as lib/nas's message
   encoders set up theirs); the bytes written are [pkbuf_start, pk->data). */
static ogs_pkbuf_t *
pkbuf_out (uint8_t **start)
{
  ogs_pkbuf_t *pk = ogs_pkbuf_alloc (NULL, OGS_MAX_SDU_LEN);
  CHECK (pk);
  ogs_pkbuf_reserve (pk, OGS_NAS_HEADROOM);
  ogs_pkbuf_put (pk, OGS_MAX_SDU_LEN - OGS_NAS_HEADROOM);
  *start = pk->data;
  return pk;
}

/* ---- runner ---- */

static int
unit_run_one (struct unit_test const *t, char const *base)
{
  char dir[4096];
  snprintf (dir, sizeof dir, "%s/%s", base, t->name);
  if (mkdir (dir, 0700) != 0)
    return -1;
  fflush (NULL);
  pid_t pid = fork ();
  if (pid == 0)
    {
      if (chdir (dir) != 0)
        UNIT_EXIT (2);
      alarm (20);
      t->fn ();
      fflush (NULL);
      UNIT_EXIT (0);
    }
  int status;
  waitpid (pid, &status, 0);
  return WIFEXITED (status) ? WEXITSTATUS (status) : 128 + WTERMSIG (status);
}

int
main (int argc, char **argv)
{
  /* As the nas driver and the AMF do: core pools, the "nas" log domain, nothing printed. */
  ogs_core ()->log.level = OGS_LOG_NONE;
  ogs_core_initialize ();
  ogs_log_install_domain (&__ogs_nas_domain, "nas", OGS_LOG_NONE);

  char base[] = "/tmp/nas-unit-XXXXXX";
  if (!mkdtemp (base))
    return 2;
  char const *only = argc > 1 ? argv[1] : NULL;
  int failed = 0, passed = 0, xfailed = 0, skipped = 0, run = 0;
  for (int i = 0; i < unit_count; i++)
    {
      struct unit_test const *t = &unit_tests[i];
      if (only && !strstr (t->name, only))
        continue;
      run++;
      if (t->pin && !UNIT_IS_REF)
        {
          printf ("SKIP  %s  (reference-only: pins the bug that %s asserts fixed)\n",
                  t->name, t->pin);
          skipped++;
          fflush (stdout);
          continue;
        }
      int rc = unit_run_one (t, base);
      bool ok = rc == 0;
      if (rc == UNIT_SKIP_CODE)
        { printf ("SKIP  %s\n", t->name); skipped++; }
      else if (t->xfail && UNIT_XFAIL_ACTIVE)
        {
          if (ok)
            { printf ("XPASS %s  (strict xfail: %s)\n", t->name, t->xfail); failed++; }
          else
            { printf ("XFAIL %s  (%s)\n", t->name, t->xfail); xfailed++; }
        }
      else if (ok)
        { printf ("PASS  %s\n", t->name); passed++; }
      else if (t->xfail)
        { printf ("FAIL  %s  (%s; a reference bug this tree must not reproduce: %s)\n", t->name,
                  rc >= 128 ? "signal" : "assertion/exit", t->xfail); failed++; }
      else
        { printf ("FAIL  %s  (%s)\n", t->name, rc >= 128 ? "signal" : "assertion/exit"); failed++; }
      fflush (stdout);
    }
  printf ("%d passed, %d failed, %d xfailed, %d skipped (%d run)\n", passed, failed, xfailed, skipped, run);
  char cmd[4200];
  snprintf (cmd, sizeof cmd, "rm -rf %s", base);
  if (system (cmd) != 0) { /* best effort */ }
  ogs_core_terminate ();
  return failed ? 1 : 0;
}

#endif
