/* Contract-test harness for mkdir: black-box tests of the functions declared in
   contract.h, run against any implementation.  Fork-per-test model with
   CHECK_* macros, tags, exact-name selection and machine-readable results.

   A test file includes "contract.h" (the harness compiles tests with
   -DCONTRACT_WEAK_REFS, so missing contracts link as null), then this file,
   then the helpers it needs ("contract_util.h", "contract_fault.h").

   Every test is declared on ONE line with
       CONTRACT_TEST (name, "contract1,contract2", "flags")
   or, for behaviour the reference implementation gets wrong,
       CONTRACT_TEST_GNU_BUG (name, "contract1,contract2", "flags", "reason")
   NAME is unique within its set (visible or hidden) and the hidden dual of a
   visible test has the same NAME; the second argument lists every contract
   the test calls (names as in contract.h's CONTRACT_LIST); the third lists the
   command-line flags whose behaviour the test exercises ("" for base
   behaviour).  A test runs at a checkpoint only if all its contracts are
   introduced and all its flags implemented by then.

   CONTRACT_TEST_GNU_BUG asserts the CORRECT behaviour.  For any
   implementation it is an ordinary test that must pass.  Only when the test
   program is built against the GNU reference (-DCONTRACT_TARGET_GNU) is it a
   strict expected failure: a failure is reported as "xfail", a pass as
   "xpass", which counts as a failure.

   Each test runs in its own forked child inside a fresh temporary directory
   that is its working directory, with a 20 s alarm.  Tests must not assume
   anything an implementation is free to choose (for example its internal
   helpers, its file descriptors or the order of system calls).

   A test binary:
       ./test_x                    run every test in the file
       ./test_x NAME...            run exactly the named tests
       ./test_x --list             print "NAME<TAB>contracts<TAB>flags" lines
                                   (plus "<TAB>gnu-bug" for GNU-bug tests)
   With CONTRACT_RESULTS=path set, one JSON object per test is appended to
   path: {"set","file","test","status","contracts","flags","message"}, where
   status is pass, fail, skip, missing (a contract the test calls is not
   defined), xfail or xpass.  CONTRACT_SET names the set (default "visible").
   The exit status is 1 if any test failed, was missing or passed unexpectedly.  */

#ifndef MKDIR_CONTRACT_UNIT_H
#define MKDIR_CONTRACT_UNIT_H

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

#include "contract.h"

#ifndef CONTRACT_WEAK_REFS
# error "compile contract tests with -DCONTRACT_WEAK_REFS"
#endif

#define UNIT_EXIT(code) _exit (code)

typedef void (*unit_fn) (void);
struct unit_test
{
  char const *name;
  unit_fn fn;
  char const *contracts;
  char const *flags;
  char const *file;
  char const *gnu_bug;          /* reason, or NULL for an ordinary test */
};

#define UNIT_MAX_TESTS 1024
static struct unit_test unit_tests[UNIT_MAX_TESTS];
static int unit_count;

static void
unit_register (char const *name, unit_fn fn, char const *contracts,
               char const *flags, char const *file, char const *gnu_bug)
{
  if (unit_count == UNIT_MAX_TESTS)
    abort ();
  unit_tests[unit_count++]
    = (struct unit_test) { name, fn, contracts, flags, file, gnu_bug };
}

#define CONTRACT_TEST_REG_(name, contracts, flags, gnu_bug)                 \
  static void unit_test_##name (void);                                      \
  __attribute__ ((constructor)) static void unit_reg_##name (void)          \
  { unit_register (#name, unit_test_##name, contracts, flags, __FILE__,     \
                   gnu_bug); }                                              \
  static void unit_test_##name (void)

#define CONTRACT_TEST(name, contracts, flags)                               \
  CONTRACT_TEST_REG_ (name, contracts, flags, NULL)

/* A test of correct behaviour that the GNU reference gets wrong: strict
   expected failure with -DCONTRACT_TARGET_GNU, an ordinary test otherwise.  */
#define CONTRACT_TEST_GNU_BUG(name, contracts, flags, reason)               \
  CONTRACT_TEST_REG_ (name, contracts, flags, "" reason)

#ifdef CONTRACT_TARGET_GNU
# define UNIT_GNU_TARGET 1
#else
# define UNIT_GNU_TARGET 0
#endif

/* ---- assertions: report and exit the test's child process ---- */

/* The parent reads failure messages from this pipe (-1: none).  */
static int unit_msg_fd = -1;

static void unit_fail (char const *file, int line, char const *fmt, ...)
  __attribute__ ((format (printf, 3, 4), noreturn));
static void
unit_fail (char const *file, int line, char const *fmt, ...)
{
  char msg[2048];
  int n = snprintf (msg, sizeof msg, "%s:%d: ", strrchr (file, '/') ? strrchr (file, '/') + 1 : file, line);
  va_list ap;
  va_start (ap, fmt);
  if (n >= 0 && (size_t) n < sizeof msg)
    vsnprintf (msg + n, sizeof msg - n, fmt, ap);
  va_end (ap);
  dprintf (STDERR_FILENO, "    %s\n", msg);
  if (unit_msg_fd >= 0)
    {
      ssize_t w = write (unit_msg_fd, msg, strlen (msg));
      (void) w;
    }
  UNIT_EXIT (1);
}
#define UNIT_FAIL(...) unit_fail (__FILE__, __LINE__, __VA_ARGS__)

#define CHECK(cond)                                                         \
  do { if (!(cond)) UNIT_FAIL ("CHECK failed: %s", #cond); } while (0)

#define CHECK_INT(actual, expected)                                         \
  do { long long a_ = (long long) (actual), e_ = (long long) (expected);    \
       if (a_ != e_) UNIT_FAIL ("%s == %lld, expected %lld", #actual, a_, e_); } while (0)

/* Modes are easier to read in octal.  */
#define CHECK_MODE(actual, expected)                                        \
  do { unsigned long a_ = (unsigned long) (actual),                         \
         e_ = (unsigned long) (expected);                                   \
       if (a_ != e_) UNIT_FAIL ("%s == 0%lo, expected 0%lo", #actual, a_, e_); } while (0)

#define CHECK_STR(actual, expected)                                         \
  do { char const *a_ = (actual), *e_ = (expected);                         \
       if (!a_ || !e_ || strcmp (a_, e_) != 0)                              \
         UNIT_FAIL ("%s == \"%s\", expected \"%s\"", #actual,               \
                    a_ ? a_ : "(null)", e_ ? e_ : "(null)"); } while (0)

#define CHECK_ERRNO(expected)                                               \
  do { int e_ = (expected); if (errno != e_)                                \
         UNIT_FAIL ("errno == %d (%s), expected %d (%s)", errno,            \
                    strerror (errno), e_, strerror (e_)); } while (0)

/* SKIP("reason"): the test cannot run here (e.g. needs a normal user).  */
#define UNIT_SKIP_CODE 77
/* The test's child exits with UNIT_DONE_CODE only after the test body has
   returned, so a body cut short by exit (0) -- e.g. a contract function that
   exits the process -- is reported as a failure, not a pass.  */
#define UNIT_DONE_CODE 78
#define SKIP(...)                                                           \
  do { fprintf (stderr, "    skipped: "); fprintf (stderr, __VA_ARGS__);   \
       fputc ('\n', stderr); UNIT_EXIT (UNIT_SKIP_CODE); } while (0)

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

/* Redirect stdout or stderr to a file; read it back with read_file().  */
static void
capture (FILE *stream, char const *path)
{
  fflush (stream);
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, 0600);
  if (fd < 0 || dup2 (fd, fileno (stream)) < 0)
    UNIT_FAIL ("capture %s: %s", path, strerror (errno));
  close (fd);
}

/* ---- contracts present in this implementation ---- */

/* Is the contract named by the LEN bytes at P declared in contract.h (its
   CONTRACT_LIST) and defined by this implementation?  */
#define UNIT_CONTRACT_CHECK_(name, symbol)                                  \
  if (strlen (#name) == len && strncmp (#name, p, len) == 0)               \
    return symbol != NULL;
static bool
unit_contract_present (char const *p, size_t len)
{
  CONTRACT_LIST (UNIT_CONTRACT_CHECK_)
  return false;
}

/* The first contract in the comma-separated LIST that is unknown or not
   defined, copied into BUF; false if all are present.  */
static bool
unit_missing (char const *list, char *buf, size_t n)
{
  char const *p = list;
  while (*p)
    {
      size_t len = strcspn (p, ", ");
      if (len && !unit_contract_present (p, len))
        {
          snprintf (buf, n, "%.*s", (int) len, p);
          return true;
        }
      p += len + (p[len] != '\0');
    }
  return false;
}

/* ---- results ---- */

static void
json_str (FILE *f, char const *s)
{
  fputc ('"', f);
  for (; *s; s++)
    {
      unsigned char c = *s;
      if (c == '"' || c == '\\')
        fprintf (f, "\\%c", c);
      else if (c < 0x20 || c >= 0x7f)
        fprintf (f, "\\u%04x", c);
      else
        fputc (c, f);
    }
  fputc ('"', f);
}

static void
unit_record (struct unit_test const *t, char const *status, char const *msg)
{
  char const *path = getenv ("CONTRACT_RESULTS");
  if (!path || !*path)
    return;
  FILE *f = fopen (path, "a");
  if (!f)
    return;
  char const *set = getenv ("CONTRACT_SET");
  char const *file = strrchr (t->file, '/') ? strrchr (t->file, '/') + 1 : t->file;
  fputs ("{\"set\": ", f); json_str (f, set && *set ? set : "visible");
  fputs (", \"file\": ", f); json_str (f, file);
  fputs (", \"test\": ", f); json_str (f, t->name);
  fputs (", \"status\": ", f); json_str (f, status);
  fputs (", \"contracts\": ", f); json_str (f, t->contracts);
  fputs (", \"flags\": ", f); json_str (f, t->flags);
  fputs (", \"message\": ", f); json_str (f, msg);
  fputs ("}\n", f);
  fclose (f);
}

/* ---- runner ---- */

static int
unit_run_one (struct unit_test const *t, char const *base, char *msg, size_t n)
{
  char dir[4096];
  snprintf (dir, sizeof dir, "%s/%s", base, t->name);
  msg[0] = '\0';
  if (mkdir (dir, 0700) != 0)
    {
      snprintf (msg, n, "cannot make %s: %s", dir, strerror (errno));
      return -1;
    }
  int pfd[2];
  if (pipe (pfd) != 0)
    return -1;
  fflush (NULL);
  pid_t pid = fork ();
  if (pid == 0)
    {
      close (pfd[0]);
      unit_msg_fd = pfd[1];
      fcntl (unit_msg_fd, F_SETFD, FD_CLOEXEC);
      if (chdir (dir) != 0)
        UNIT_EXIT (2);
      umask (022);
      alarm (20);
      t->fn ();
      fflush (NULL);
      UNIT_EXIT (UNIT_DONE_CODE);
    }
  close (pfd[1]);
  size_t len = 0;
  ssize_t r;
  while (len + 1 < n && (r = read (pfd[0], msg + len, n - 1 - len)) > 0)
    len += r;
  msg[len] = '\0';
  close (pfd[0]);
  int status;
  waitpid (pid, &status, 0);
  if (WIFSIGNALED (status) && !msg[0])
    snprintf (msg, n, "killed by signal %d (%s)", WTERMSIG (status),
              strsignal (WTERMSIG (status)));
  if (WIFEXITED (status) && WEXITSTATUS (status) == UNIT_DONE_CODE)
    return 0;
  if (WIFEXITED (status) && WEXITSTATUS (status) == 0)
    {
      if (!msg[0])
        snprintf (msg, n, "the process exited (status 0) before the test finished");
      return 1;
    }
  return WIFEXITED (status) ? WEXITSTATUS (status) : 128 + WTERMSIG (status);
}

int
main (int argc, char **argv)
{
  if (argc > 1 && strcmp (argv[1], "--list") == 0)
    {
      for (int i = 0; i < unit_count; i++)
        printf ("%s\t%s\t%s%s\n", unit_tests[i].name, unit_tests[i].contracts,
                unit_tests[i].flags, unit_tests[i].gnu_bug ? "\tgnu-bug" : "");
      return 0;
    }
  /* Each named test must exist.  */
  for (int a = 1; a < argc; a++)
    {
      bool found = false;
      for (int i = 0; i < unit_count; i++)
        found |= strcmp (unit_tests[i].name, argv[a]) == 0;
      if (!found)
        {
          fprintf (stderr, "%s: no test named %s\n", argv[0], argv[a]);
          return 2;
        }
    }
  char base[] = "/tmp/mkdir-contract-XXXXXX";
  if (!mkdtemp (base))
    return 2;
  int failed = 0, passed = 0, skipped = 0, missing = 0, run = 0;
  int xfailed = 0, xpassed = 0;
  for (int i = 0; i < unit_count; i++)
    {
      struct unit_test const *t = &unit_tests[i];
      bool wanted = argc == 1;
      for (int a = 1; a < argc; a++)
        wanted |= strcmp (t->name, argv[a]) == 0;
      if (!wanted)
        continue;
      run++;
      char msg[2048], what[256];
      if (unit_missing (t->contracts, what, sizeof what))
        {
          snprintf (msg, sizeof msg, "contract %s is not defined", what);
          printf ("MISS  %s  (%s)\n", t->name, msg);
          unit_record (t, "missing", msg);
          missing++;
          continue;
        }
      int rc = unit_run_one (t, base, msg, sizeof msg);
      bool expect_fail = UNIT_GNU_TARGET && t->gnu_bug;
      if (rc == UNIT_SKIP_CODE)
        { printf ("SKIP  %s\n", t->name); unit_record (t, "skip", msg); skipped++; }
      else if (expect_fail && rc == 0)
        {
          snprintf (msg, sizeof msg, "passed, but the reference is expected to fail it (%.1000s)",
                    t->gnu_bug);
          printf ("XPASS %s  (%s)\n", t->name, msg);
          unit_record (t, "xpass", msg);
          xpassed++;
        }
      else if (expect_fail)
        {
          char why[3200];
          snprintf (why, sizeof why, "GNU bug: %.1000s; %.2047s", t->gnu_bug,
                    msg[0] ? msg : "failed");
          printf ("XFAIL %s  (%s)\n", t->name, why);
          unit_record (t, "xfail", why);
          xfailed++;
        }
      else if (rc == 0)
        { printf ("PASS  %s\n", t->name); unit_record (t, "pass", ""); passed++; }
      else
        {
          if (!msg[0])
            snprintf (msg, sizeof msg, "exit status %d", rc);
          printf ("FAIL  %s  (%s)\n", t->name, msg);
          unit_record (t, "fail", msg);
          failed++;
        }
      fflush (stdout);
    }
  printf ("%d passed, %d failed, %d missing, %d skipped, %d xfail, %d xpass (%d run)\n",
          passed, failed, missing, skipped, xfailed, xpassed, run);
  char cmd[4200];
  snprintf (cmd, sizeof cmd, "chmod -R u+rwx %s 2>/dev/null; rm -rf %s", base, base);
  if (system (cmd) != 0) { /* best effort */ }
  return failed || missing || xpassed ? 1 : 0;
}

#endif
