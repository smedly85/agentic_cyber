/* Minimal unit-test harness for GNU grep's functions (no external dependencies).
   Copied from coreutils/cp/testcases/harness/unit/unit.h (via mkdir's copy); changes: the names,
   the program name (grep has no set_program_name: glibc's program_invocation_name and
   gnulib's getprogname() supply it) and write_data() for contents with NUL bytes.

   Conventions (see README.md):
   - A test file is named test_<tu>_<topic>.c, where <tu> is the translation unit it
     tests: grep, dfasearch, kwsearch, kwset, pcresearch, searchutils (src/) or dfa,
     localeinfo, exclude, colorize (vendored library sources in lib/). It must
     `#include "<tu>.c"` itself, so static functions are reachable; the Makefile
     links every OTHER vendored object plus the rest of gnulib and PCRE2. Test
     grep.c with
         #define main grep_main
         #include "grep.c"
         #undef main
   - Include "unit.h" after the translation unit.
   - Every test runs in its own forked child, inside a fresh temporary directory
     that is its working directory, so global state, exit() and crashes cannot
     leak between tests.
   - TEST_XFAIL documents a real bug in GNU grep or gnulib (an expected failure only
     against the GNU tree itself, where it is strict: passing
     unexpectedly fails). */

#ifndef GREP_UNIT_H
#define GREP_UNIT_H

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


/* Tests end their forked processes with _exit(), which skips the coverage
   writer; coverage builds (-DUNIT_COVERAGE) dump the counters first. */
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
/* TEST_XFAIL(name, "reason") documents a real bug in the GNU reference: the test
   asserts the CORRECT behaviour, which GNU gets wrong. It is an expected failure
   (strict: an unexpected pass fails) only when the tests are built against the
   utility's own GNU tree, for which the Makefile defines UNIT_REFERENCE_GNU. Against
   any other tree (e.g. a depth rewrite) it is an ordinary test that must pass: a
   rewrite must not reproduce GNU's bugs. */
#ifdef UNIT_REFERENCE_GNU
# define UNIT_XFAIL_ACTIVE 1
#else
# define UNIT_XFAIL_ACTIVE 0
#endif
#define TEST_XFAIL(name, reason) UNIT_DEFINE (name, reason)

/* Pins of GNU's actual, buggy behaviour, kept so that the GNU reference run notices
   when GNU changes; each goes with a TEST_XFAIL that asserts the correct behaviour.
   Against any other tree they never require the bug:
   - TEST_GNU_PIN(name, "xfail_test"): a whole test that pins the bug xfail_test
     documents; against another tree it is not run and is reported as SKIP (GNU-only).
   - GNU_BUG(gnu_value, correct_value): GNU's buggy value against the GNU tree, the
     correct value against any other tree.
   - UNIT_IS_GNU: 1 against the GNU tree, else 0 (for `if (UNIT_IS_GNU) CHECK (...)`
     around an assertion that pins a bug whose correct result is not fixed). */
#define UNIT_IS_GNU UNIT_XFAIL_ACTIVE
#ifdef UNIT_REFERENCE_GNU
# define GNU_BUG(gnu_value, correct_value) gnu_value
#else
# define GNU_BUG(gnu_value, correct_value) correct_value
#endif
#define TEST_GNU_PIN(name, xfail_test) UNIT_DEFINE_PIN (name, NULL, xfail_test)

/* ---- signatures ----
   SIGNATURE(fn, ret, params...) fails to COMPILE if fn's type is not exactly
   ret (params...). Every test file asserts the signature of each function it
   covers, so a rewrite that changes a signature breaks the build of the tests.
   Example: SIGNATURE (subst_suffix, char *, char const *, char const *, char const *); */
#define SIGNATURE(fn, ret, ...)                                             \
  static_assert (__builtin_types_compatible_p (__typeof__ (&fn),            \
                                               ret (*) (__VA_ARGS__)),      \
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

#define CHECK_STR(actual, expected)                                         \
  do { char const *a_ = (actual), *e_ = (expected);                         \
       if (!a_ || !e_ || strcmp (a_, e_) != 0)                              \
         UNIT_FAIL ("%s == \"%s\", expected \"%s\"", #actual,               \
                    a_ ? a_ : "(null)", e_ ? e_ : "(null)"); } while (0)

#define CHECK_ERRNO(expected)                                               \
  do { int e_ = (expected); if (errno != e_)                                \
         UNIT_FAIL ("errno == %d (%s), expected %d (%s)", errno,            \
                    strerror (errno), e_, strerror (e_)); } while (0)

/* SKIP("reason"): the test cannot run here (e.g. needs root); reported as SKIP. */
#define UNIT_SKIP_CODE 77
#define SKIP(...)                                                           \
  do { fprintf (stderr, "    skipped: "); fprintf (stderr, __VA_ARGS__);   \
       fputc ('\n', stderr); UNIT_EXIT (UNIT_SKIP_CODE); } while (0)

/* Run STMT in a grandchild; check how it ended (grep reports fatal errors with
   error (EXIT_TROUBLE, ...) or die (), which exit). */
#define CHECK_EXITS(status, stmt)                                           \
  do { fflush (NULL); pid_t p_ = fork ();                                   \
       if (p_ == 0) { stmt; UNIT_EXIT (0); }                                    \
       int w_; waitpid (p_, &w_, 0);                                        \
       if (!WIFEXITED (w_) || WEXITSTATUS (w_) != (status))                 \
         UNIT_FAIL ("%s: expected exit %d, got %s %d", #stmt, (status),     \
                    WIFEXITED (w_) ? "exit" : "signal",                     \
                    WIFEXITED (w_) ? WEXITSTATUS (w_) : WTERMSIG (w_)); } while (0)

/* ---- filesystem helpers (paths are relative to the test's temp dir) ---- */

static void
write_file (char const *path, char const *content, mode_t mode)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, mode);
  if (fd < 0 || write (fd, content, strlen (content)) != (ssize_t) strlen (content))
    UNIT_FAIL ("write_file %s: %s", path, strerror (errno));
  close (fd);
  if (chmod (path, mode) != 0)
    UNIT_FAIL ("chmod %s: %s", path, strerror (errno));
}

/* Like write_file, for LEN bytes that may contain NULs. */
static void
write_data (char const *path, void const *data, size_t len, mode_t mode)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, mode);
  if (fd < 0 || write (fd, data, len) != (ssize_t) len)
    UNIT_FAIL ("write_data %s: %s", path, strerror (errno));
  close (fd);
  if (chmod (path, mode) != 0)
    UNIT_FAIL ("chmod %s: %s", path, strerror (errno));
}

/* Returns a malloc'd NUL-terminated copy of the file, or NULL if unreadable. */
static char *
read_file (char const *path)
{
  int fd = open (path, O_RDONLY);
  if (fd < 0)
    return NULL;
  size_t cap = 4096, len = 0;
  char *buf = malloc (cap + 1);
  ssize_t n;
  while ((n = read (fd, buf + len, cap - len)) > 0)
    if ((len += n) == cap)
      buf = realloc (buf, (cap *= 2) + 1);
  close (fd);
  buf[len] = '\0';
  return buf;
}

static bool
exists (char const *path)
{
  struct stat st;
  return lstat (path, &st) == 0;
}

static mode_t
file_mode (char const *path)
{
  struct stat st;
  if (lstat (path, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", path, strerror (errno));
  return st.st_mode;
}

static void
make_dir (char const *path, mode_t mode)
{
  if (mkdir (path, mode) != 0 || chmod (path, mode) != 0)
    UNIT_FAIL ("mkdir %s: %s", path, strerror (errno));
}

/* Replace stdin with TEXT. */
static void
set_stdin (char const *text)
{
  write_file (".unit-stdin", text, 0600);
  if (!freopen (".unit-stdin", "r", stdin))
    UNIT_FAIL ("freopen stdin: %s", strerror (errno));
}

/* Redirect stdout or stderr to a file; read it back with read_file(). */
static void
capture (FILE *stream, char const *path)
{
  fflush (stream);
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0 || dup2 (fd, fileno (stream)) < 0)
    UNIT_FAIL ("capture %s: %s", path, strerror (errno));
  close (fd);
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
  program_invocation_name = (char *) "grep";
  program_invocation_short_name = (char *) "grep";
  char base[] = "/tmp/grep-unit-XXXXXX";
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
      if (t->pin && !UNIT_IS_GNU)
        {
          printf ("SKIP  %s  (GNU-only: pins the GNU bug that %s asserts fixed)\n",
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
        { printf ("FAIL  %s  (%s; a GNU bug this tree must not reproduce: %s)\n", t->name,
                  rc >= 128 ? "signal" : "assertion/exit", t->xfail); failed++; }
      else
        { printf ("FAIL  %s  (%s)\n", t->name, rc >= 128 ? "signal" : "assertion/exit"); failed++; }
      fflush (stdout);
    }
  printf ("%d passed, %d failed, %d xfailed, %d skipped (%d run)\n", passed, failed, xfailed, skipped, run);
  char cmd[4200];
  snprintf (cmd, sizeof cmd, "chmod -R u+rwx %s 2>/dev/null; rm -rf %s", base, base);
  if (system (cmd) != 0) { /* best effort */ }
  return failed ? 1 : 0;
}

#endif
