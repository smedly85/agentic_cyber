/* Helpers for the grep.c output-area tests (test_grep_{buffer,binary,print,
   search,files,recurse,exit,ioinject}.c): set up grep.c's globals the way
   main () does, compile a pattern with one of grep's matchers, read back
   captured output byte for byte, and run grep_main () in a child.
   Include after grep.c and unit.h.  */
#ifndef TEST_OUTPUT_UTIL_H
#define TEST_OUTPUT_UTIL_H

#include <locale.h>
#include <signal.h>

/* ---- stderr capture that keeps failure messages visible ----
   err_capture () sends stderr to a file; UNIT_FAIL (redefined here) puts
   the original stderr back before reporting, so an assertion that fails
   while stderr is captured is still seen.  */
static int saved_stderr = -1;

static void
err_restore (void)
{
  fflush (stderr);
  if (0 <= saved_stderr)
    dup2 (saved_stderr, STDERR_FILENO);
}

static void
err_capture (char const *path)
{
  fflush (stderr);
  if (saved_stderr < 0)
    saved_stderr = fcntl (STDERR_FILENO, F_DUPFD_CLOEXEC, 100);
  capture (stderr, path);
}

#undef UNIT_FAIL
#define UNIT_FAIL(...)                                                      \
  do { err_restore ();                                                      \
       fprintf (stderr, "    %s:%d: ", __FILE__, __LINE__);                 \
       fprintf (stderr, __VA_ARGS__); fputc ('\n', stderr); UNIT_EXIT (1); } while (0)

/* ---- byte-exact file contents ---- */

/* Read PATH into a malloc'd buffer (NUL-terminated for convenience) and
   store its length in *LEN; NULL if unreadable.  */
static char *
slurp (char const *path, size_t *len)
{
  int fd = open (path, O_RDONLY);
  if (fd < 0)
    return NULL;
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

/* A printable C-like rendering of LEN bytes at P (for failure messages).  */
static char const *
esc (char const *p, size_t len)
{
  if (!p)
    return "(unreadable)";
  char *out = malloc (4 * len + 1), *q = out;
  for (size_t i = 0; i < len; i++)
    {
      unsigned char c = p[i];
      if (c == '\n')
        q += sprintf (q, "\\n");
      else if (c == '\\')
        q += sprintf (q, "\\\\");
      else if (c < ' ' || c >= 127)
        q += sprintf (q, "\\%03o", c);
      else
        *q++ = c;
    }
  *q = '\0';
  return out;
}

/* PATH must hold exactly the bytes of string literal LIT (NULs allowed).  */
#define CHECK_FILE(path, lit) CHECK_FILE_MEM (path, lit, sizeof (lit) - 1)
#define CHECK_FILE_MEM(path, data, dlen)                                    \
  do { size_t l_; char const *x_ = (data); size_t xl_ = (dlen);              \
       fflush (stdout); fflush (stderr);                                    \
       char *d_ = slurp (path, &l_);                                        \
       if (!d_ || l_ != xl_ || memcmp (d_, x_, l_) != 0)                    \
         UNIT_FAIL ("%s holds \"%s\", expected \"%s\"", path,               \
                    esc (d_, d_ ? l_ : 0), esc (x_, xl_)); } while (0)
/* Memory at P (LEN bytes) equals literal LIT.  */
#define CHECK_MEM(p, len, lit)                                              \
  do { char const *p_ = (p); size_t l_ = (len);                             \
       if (l_ != sizeof (lit) - 1 || memcmp (p_, lit, l_) != 0)             \
         UNIT_FAIL ("%s == \"%s\", expected \"%s\"", #p, esc (p_, l_),      \
                    esc (lit, sizeof (lit) - 1)); } while (0)

/* PATH's contents contain the C string NEEDLE.  */
#define CHECK_FILE_HAS(path, needle)                                        \
  do { size_t l_; fflush (stdout); fflush (stderr);                         \
       char *d_ = slurp (path, &l_);                                        \
       if (!d_ || !memmem (d_, l_, needle, strlen (needle)))                \
         UNIT_FAIL ("%s holds \"%s\", expected it to contain \"%s\"", path, \
                    esc (d_, d_ ? l_ : 0), needle); } while (0)

/* Write LEN bytes of C to the open stream F.  */
static void
fill_stream (FILE *f, int c, size_t len)
{
  for (size_t i = 0; i < len; i++)
    putc (c, f);
}

/* ---- direct-call setup: grep.c's globals as main () leaves them ---- */

/* Select LOCALE (SKIP if this system lacks it) and recompute what main ()
   derives from it.  */
static void
out_locale (char const *locale)
{
  if (!setlocale (LC_ALL, locale))
    SKIP ("locale %s is not available", locale);
  init_localeinfo (&localeinfo);
  initialize_unibyte_mask ();
}

/* main ()'s defaults for the output globals (no options given).  */
static void
out_defaults (void)
{
  eolbyte = '\n';
  filename_mask = ~0;
  max_count = INTMAX_MAX;
  out_after = out_before = -1;
  out_file = 0;
  filename = NULL;
}

/* main ()'s buffer allocation.  */
static void
out_buffers (void)
{
  long psize = sysconf (_SC_PAGESIZE);
  pagesize = psize;
  good_readsize = ALIGN_TO (GOOD_READSIZE_MIN, pagesize);
  bufalloc = good_readsize + pagesize + uword_size;
  buffer = ximalloc (bufalloc);
}

/* Compile PATTERN (newline-separated patterns) with matcher MATCHER (0 -G,
   1 -E, 2 -F, 6 -P), as main () does once all options are known, and
   compute skip_empty_lines.  */
static void
out_compile (int matcher, char const *pattern)
{
  idx_t n = strlen (pattern);
  char *keys = ximalloc (n + 1);
  memcpy (keys, pattern, n);
  keys[n] = '\n';
  pattern_array = keys;
  execute = matchers[matcher].execute;
  compiled_pattern = matchers[matcher].compile (keys, n,
                                                matchers[matcher].syntax,
                                                only_matching | color_option);
  char eolbytes[3] = { 0, eolbyte, 0 };
  idx_t match_size;
  skip_empty_lines = (!execute (compiled_pattern, eolbytes + 1, 1,
                                &match_size, nullptr)
                      == out_invert);
}

/* The usual setup: locale C, defaults, buffers, and PATTERN with -G.
   Set option globals between out_defaults and out_compile when they
   affect compilation (only_matching, color_option, match_*).  */
static void
out_setup (char const *pattern)
{
  out_locale ("C");
  out_defaults ();
  out_buffers ();
  out_compile (0, pattern);
}

/* Fresh stdout capture onto PATH.  */
static void
out_capture (char const *path)
{
  fflush (stdout);
  clearerr (stdout);
  capture (stdout, path);
}

/* Run grep () on a file holding LEN bytes of DATA (written to NAME), as
   grepdesc () would; return the count and store *INEOF.  Stdout must
   already be captured; it is flushed afterwards.  */
static intmax_t
grep_data (char const *name, void const *data, size_t len, bool *ineof)
{
  write_data (name, data, len, 0644);
  int fd = open (name, O_RDONLY);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", name, strerror (errno));
  struct stat st;
  fstat (fd, &st);
  filename = name;
  bool eof = false;
  intmax_t n = grep (fd, &st, &eof);
  fflush (stdout);
  close (fd);
  if (ineof)
    *ineof = eof;
  return n;
}
#define GREP_STR(name, lit, ineof) grep_data (name, lit, sizeof (lit) - 1, ineof)

/* ---- whole-program runs ---- */

/* Locale for run_main's child (main calls setlocale (LC_ALL, "")).  */
static char const *run_locale = "C";

/* Run grep_main with the NULL-terminated ARGV (argv[0] included) in a
   child, stdout into "o" and stderr into "e" (unless STDOUT_PATH says
   otherwise: NULL keeps "o"; "-" leaves stdout as it is), stdin from file
   STDIN_PATH if non-null.  Return the exit status (128 + signal if it was
   killed).  */
static int
run_main_io (char **argv, char const *stdin_path, char const *stdout_path)
{
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      setenv ("LC_ALL", run_locale, 1);
      unsetenv ("GREP_COLORS");
      unsetenv ("GREP_COLOR");
      unsetenv ("POSIXLY_CORRECT");
      if (!stdout_path)
        capture (stdout, "o");
      else if (strcmp (stdout_path, "-") != 0)
        {
          int fd = open (stdout_path, O_WRONLY | O_CREAT | O_APPEND, 0644);
          if (fd < 0 || dup2 (fd, STDOUT_FILENO) < 0)
            _exit (99);
          close (fd);
        }
      capture (stderr, "e");
      if (stdin_path)
        {
          int fd = open (stdin_path, O_RDONLY);
          if (fd < 0 || dup2 (fd, STDIN_FILENO) < 0)
            _exit (98);
          close (fd);
        }
      int argc = 0;
      while (argv[argc])
        argc++;
      exit (grep_main (argc, argv));
    }
  int w;
  waitpid (p, &w, 0);
  return WIFEXITED (w) ? WEXITSTATUS (w) : 128 + WTERMSIG (w);
}
#define ARGV(...) ((char *[]) { (char *) "grep", __VA_ARGS__, NULL })
#define RUN(...) run_main_io (ARGV (__VA_ARGS__), NULL, NULL)
#define RUN_IN(in, ...) run_main_io (ARGV (__VA_ARGS__), in, NULL)

/* Run STMT in a grandchild and require that it is killed by signal SIG.
   Coverage builds dump their counters from a SIGABRT handler first.  */
#ifdef UNIT_COVERAGE
static void
unit_abort_dump (int sig)
{
  __gcov_dump ();
  signal (sig, SIG_DFL);
  raise (sig);
}
# define UNIT_ABORT_HANDLER unit_abort_dump
#else
# define UNIT_ABORT_HANDLER SIG_DFL
#endif
#define CHECK_SIGNALS(sig, stmt)                                            \
  do { fflush (NULL); pid_t p_ = fork ();                                   \
       if (p_ == 0) { signal (SIGABRT, UNIT_ABORT_HANDLER); stmt;           \
                      UNIT_EXIT (0); }                                      \
       int w_; waitpid (p_, &w_, 0);                                        \
       if (!WIFSIGNALED (w_) || WTERMSIG (w_) != (sig))                     \
         UNIT_FAIL ("%s: expected signal %d", #stmt, (sig)); } while (0)

#endif
