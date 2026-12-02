/* Helpers for the grep.c front-end ("options" area) tests:
   test_grep_options_*.c.  Include after grep.c and unit.h.

   run_grep () runs grep_main () in a forked child exactly as the real program
   runs: argv copied into writable strings (--exclude-dir edits its argument),
   stdin from a file (or /dev/null), stdout and stderr captured byte for byte,
   and the status passed to exit (), so the atexit handler clean_up_stdout ()
   runs too.  An optional AFTER callback runs in the child once grep_main ()
   has returned, to inspect grep.c's globals (main leaves them set); it may use
   CHECK*, and its stderr goes to the test's own stderr.  An optional BEFORE
   callback runs in the child just before grep_main () (after the redirections),
   to change the environment of that one run (stdout onto /dev/null, a pty, a
   closed descriptor...).  */
#ifndef TEST_OPTIONS_UTIL_H
#define TEST_OPTIONS_UTIL_H

#include <locale.h>
#include <signal.h>
#include <termios.h>

/* Every test in a binary starts from the same environment: the C locale and none
   of the variables grep reads, whatever the container passed.  */
__attribute__ ((constructor)) static void
opt_env_reset (void)
{
  static char const *const drop[] = {
    "LANG", "LANGUAGE", "LC_CTYPE", "LC_COLLATE", "LC_MESSAGES", "LC_NUMERIC",
    "LC_TIME", "LC_MONETARY", "GREP_COLOR", "GREP_COLORS", "POSIXLY_CORRECT",
    "TERM", "GREP_OPTIONS", "COLUMNS", nullptr };
  for (char const *const *v = drop; *v; v++)
    unsetenv (*v);
  setenv ("LC_ALL", "C", 1);
}

/* Byte-exact file contents (NUL bytes included); *LEN gets the size.  */
static char *
opt_slurp (char const *path, size_t *len)
{
  int fd = open (path, O_RDONLY);
  if (fd < 0)
    return nullptr;
  size_t cap = 4096, n = 0;
  char *buf = malloc (cap + 1);
  ssize_t r;
  while ((r = read (fd, buf + n, cap - n)) > 0)
    if ((n += r) == cap)
      buf = realloc (buf, (cap *= 2) + 1);
  close (fd);
  buf[n] = '\0';
  *len = n;
  return buf;
}

struct run
{
  int status;            /* exit status, or 128 + signal */
  char *out, *err;       /* NUL-terminated copies of stdout/stderr */
  size_t outlen, errlen; /* their sizes (they may contain NULs) */
};

struct run_opts
{
  char const *in;               /* stdin contents; nullptr: /dev/null */
  size_t inlen;                 /* its size if nonzero (for NUL bytes) */
  void (*before) (void);        /* in the child, just before grep_main */
  void (*after) (int);          /* in the child, after grep_main returns */
};

static int opt_run_seq;

static struct run
run_grep_opts (struct run_opts const *o, char const *const *args)
{
  /* The captures live outside the test's directory, so that -r over "."
     does not find them.  */
  int seq = opt_run_seq++;
  char dir[] = "/tmp/grep-opt-run-XXXXXX";
  if (!mkdtemp (dir))
    UNIT_FAIL ("mkdtemp: %s", strerror (errno));
  char outp[64], errp[64], inp[64], okp[64];
  snprintf (outp, sizeof outp, "%s/out", dir);
  snprintf (errp, sizeof errp, "%s/err", dir);
  snprintf (inp, sizeof inp, "%s/in", dir);
  snprintf (okp, sizeof okp, "%s/ok", dir);
  if (o->in)
    write_data (inp, o->in, o->inlen ? o->inlen : strlen (o->in), 0600);
  int argc = 0;
  while (args[argc])
    argc++;
  fflush (nullptr);
  pid_t pid = fork ();
  if (pid < 0)
    UNIT_FAIL ("fork: %s", strerror (errno));
  if (pid == 0)
    {
      int saved_err = dup (STDERR_FILENO);
      if (!freopen (o->in ? inp : "/dev/null", "r", stdin))
        UNIT_FAIL ("stdin: %s", strerror (errno));
      capture (stdout, outp);
      capture (stderr, errp);
      char **argv = calloc (argc + 1, sizeof *argv);
      for (int i = 0; i < argc; i++)
        argv[i] = strdup (args[i]);
      if (o->before)
        o->before ();
      int rc = grep_main (argc, argv);
      if (o->after)
        {
          fflush (stdout);
          fflush (stderr);
          dup2 (saved_err, STDERR_FILENO);
          o->after (rc);
          write_file (okp, "", 0600);
          fflush (stderr);
          /* Anything exit () writes is appended to the captured stderr.  */
          int fd = open (errp, O_WRONLY | O_APPEND);
          dup2 (fd, STDERR_FILENO);
          close (fd);
        }
      exit (rc);
    }
  int w;
  waitpid (pid, &w, 0);
  struct run r;
  r.status = WIFEXITED (w) ? WEXITSTATUS (w) : 128 + WTERMSIG (w);
  r.out = opt_slurp (outp, &r.outlen);
  r.err = opt_slurp (errp, &r.errlen);
  if (!r.out)
    r.out = strdup (""), r.outlen = 0;
  if (!r.err)
    r.err = strdup (""), r.errlen = 0;
  bool ok = !o->after || exists (okp);
  unlink (outp), unlink (errp), unlink (inp), unlink (okp), rmdir (dir);
  if (!ok)
    UNIT_FAIL ("the after-callback of run %d failed (status %d)", seq, r.status);
  return r;
}

#define OPT_ARGS(...) ((char const *const[]) { "grep", __VA_ARGS__, nullptr })
/* RUN ("-c", "x", "file") runs "grep -c x file" with stdin from /dev/null.  */
#define RUN(...) run_grep_opts (&(struct run_opts) { 0 }, OPT_ARGS (__VA_ARGS__))
/* RUN_IN ("text", "-c", "x") runs it with "text" as stdin.  */
#define RUN_IN(input, ...) \
  run_grep_opts (&(struct run_opts) { .in = (input) }, OPT_ARGS (__VA_ARGS__))
/* RUN_AFTER (fn, ...) also calls fn (status) in the child after grep_main.  */
#define RUN_AFTER(fn, ...) \
  run_grep_opts (&(struct run_opts) { .after = (fn) }, OPT_ARGS (__VA_ARGS__))
#define RUN_BEFORE(fn, ...) \
  run_grep_opts (&(struct run_opts) { .before = (fn) }, OPT_ARGS (__VA_ARGS__))

/* Check a run's status, stdout and stderr exactly.  */
#define CHECK_RUN(r, st, out_, err_)                                        \
  do { struct run r_ = (r);                                                \
       CHECK_STR (r_.err, (err_));                                         \
       CHECK_STR (r_.out, (out_));                                         \
       CHECK_INT (r_.status, (st)); } while (0)

/* Byte-exact comparison for outputs with NULs.  */
#define CHECK_MEM(p, n, lit)                                                \
  do { size_t n_ = (n); size_t l_ = sizeof (lit) - 1;                      \
       if (n_ != l_ || memcmp ((p), (lit), l_) != 0)                       \
         UNIT_FAIL ("%s: %zu bytes, expected %zu bytes of %s", #p, n_, l_, #lit); \
     } while (0)

/* The two lines usage (EXIT_TROUBLE) prints after a diagnostic.  */
#define USAGE_TAIL                                                          \
  "Usage: grep [OPTION]... PATTERNS [FILE]...\n"                            \
  "Try 'grep --help' for more information.\n"

/* Select LOCALE (C or C.UTF-8) and fill grep's localeinfo the way main does.  */
static void
opt_locale (char const *locale)
{
  if (!setlocale (LC_ALL, locale))
    SKIP ("locale %s is not available", locale);
  init_localeinfo (&localeinfo);
}

/* Build and select a private GBK locale "xx" (the agent-c image has only C,
   POSIX and C.UTF-8): two-byte characters whose trail byte can be ASCII, such
   as 0x81 0x61 ('a') and 0x81 0x5c ('\\').  LOCPATH points at it, so grep_main
   run afterwards (LC_ALL=xx) finds it too.  SKIPs without localedef or
   glibc's GBK converter.  */
static void
opt_gbk_locale (void)
{
  FILE *f = fopen ("xx.charmap", "w");
  fprintf (f, "<code_set_name> GBK\n<escape_char> /\n<comment_char> %%\n"
           "<mb_cur_min> 1\n<mb_cur_max> 2\nCHARMAP\n");
  for (int i = 0; i < 0x80; i++)
    fprintf (f, "<U%04X> /x%02x\n", i, i);
  fprintf (f, "<U20AC> /x80\n<U4E02> /x81/x40\n<U4E04> /x81/x41\n"
           "<U4E57> /x81/x5c\n<U4E6F> /x81/x61\nEND CHARMAP\n");
  fclose (f);
  f = fopen ("xx.src", "w");
  fprintf (f, "LC_CTYPE\nupper <U0041>..<U005A>\nlower <U0061>..<U007A>\n"
           "alpha <U0041>..<U005A>;<U0061>..<U007A>\ndigit <U0030>..<U0039>\n"
           "space <U0020>;<U000A>;<U0009>\nblank <U0020>;<U0009>\ntoupper ");
  for (int c = 'a'; c <= 'z'; c++)
    fprintf (f, "%s(<U%04X>,<U%04X>)", c == 'a' ? "" : ";", c, c - 32);
  fprintf (f, "\ntolower ");
  for (int c = 'A'; c <= 'Z'; c++)
    fprintf (f, "%s(<U%04X>,<U%04X>)", c == 'A' ? "" : ";", c, c + 32);
  fprintf (f, "\nEND LC_CTYPE\n");
  fclose (f);
  mkdir ("loc", 0700);
  if (system ("localedef -c -f ./xx.charmap -i ./xx.src ./loc/xx >/dev/null 2>&1") < 0
      || !exists ("loc/xx/LC_CTYPE"))
    SKIP ("localedef cannot build the test locale");
  char dir[4096];
  if (!getcwd (dir, sizeof dir - 8))
    UNIT_FAIL ("getcwd: %s", strerror (errno));
  strcat (dir, "/loc");
  setenv ("LOCPATH", dir, 1);
  setenv ("LC_ALL", "xx", 1);
  if (!setlocale (LC_ALL, "xx") || MB_CUR_MAX != 2)
    SKIP ("the test locale does not load");
  mbstate_t mbs = { 0 };
  if (mbrlen ("\x81\x61", 2, &mbs) != 2)
    SKIP ("glibc's GBK converter is not available");
  init_localeinfo (&localeinfo);
}

/* ---- stdout variants for BEFORE callbacks ---- */

static void
stdout_to_dev_null (void)
{
  int fd = open ("/dev/null", O_WRONLY);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
}

static void
stdout_to_dev_full (void)
{
  int fd = open ("/dev/full", O_WRONLY);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
}

/* A pseudo-terminal in raw mode for stdout (so --color=auto sees a tty).  The
   master stays open in the test process; opt_pty_read () drains it.  */
static int opt_pty_master = -1;
static char opt_pty_name[256];

static bool
opt_pty_open (void)
{
  opt_pty_master = posix_openpt (O_RDWR | O_NOCTTY);
  if (opt_pty_master < 0 || grantpt (opt_pty_master) != 0
      || unlockpt (opt_pty_master) != 0
      || ptsname_r (opt_pty_master, opt_pty_name, sizeof opt_pty_name) != 0)
    return false;
  int s = open (opt_pty_name, O_RDWR | O_NOCTTY);
  if (s < 0)
    return false;
  struct termios t;
  if (tcgetattr (s, &t) != 0)
    return false;
  cfmakeraw (&t);
  tcsetattr (s, TCSANOW, &t);
  close (s);
  return true;
}

static void
stdout_to_pty (void)
{
  int s = open (opt_pty_name, O_RDWR | O_NOCTTY);
  if (s < 0)
    _exit (99);
  dup2 (s, STDOUT_FILENO);
  close (s);
}

/* Whatever the child wrote to the pty (it has exited).  */
static char *
opt_pty_read (void)
{
  static char buf[8192];
  size_t n = 0;
  int fl = fcntl (opt_pty_master, F_GETFL);
  fcntl (opt_pty_master, F_SETFL, fl | O_NONBLOCK);
  for (ssize_t r; n < sizeof buf - 1
       && (r = read (opt_pty_master, buf + n, sizeof buf - 1 - n)) > 0; )
    n += r;
  buf[n] = '\0';
  return buf;
}

#endif
