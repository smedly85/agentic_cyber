/* Shared helpers for the option/key/buffer tests (test_sort_opt*.c).  Include
   after sort.c and unit.h.

   RUN ("-k2", "in") runs sort_main ("sort", "-k2", "in") in a forked child,
   the way the program starts: a clean environment (only LC_ALL=C and
   PATH, plus what run_env lists), stdin from run_stdin (default /dev/null),
   stdout and stderr captured into run_out and run_err.  The child exits with
   sort_main's value, so atexit handlers (exit_cleanup, close_stdout) run as
   for a real return from main.

   With run_dump set, a handler registered before sort_main (so it runs
   last, after close_stdout) writes sort.c's option globals to the file
   "state" in the test directory; run_state holds its text afterwards.  This
   is how the tests observe the global state main leaves behind (keylist,
   tab, nmerge, sort_size, temp_dirs, ...).  */
#ifndef TEST_OPTIONS_UTIL_H
#define TEST_OPTIONS_UTIL_H

#include <sys/resource.h>

static char *run_out, *run_err, *run_state;

static char const *run_argv0 = "sort";   /* argv[0], i.e. program_name */
static char const *run_locale = "C";     /* LC_ALL (NULL: unset) */
static char const *run_env[16];          /* extra "NAME=VALUE" entries */
/* NULL: /dev/null; otherwise this text through a regular file.  */
static char const *run_stdin;
static char const *run_stdin_path;      /* if set, this file is stdin */
/* Where the child's stdout/stderr goes: NULL = captured, "closed" = fd
   closed before sort_main runs, otherwise a path opened for writing.  */
static char const *run_stdout, *run_stderr;
static bool run_dump;

static void
run_slurp (char **dst, char const *path)
{
  free (*dst);
  *dst = read_file (path);
  if (!*dst)
    *dst = strdup ("");
  unlink (path);
}

static void
run_redirect (FILE *stream, char const *spec, char const *path)
{
  if (!spec)
    capture (stream, path);
  else if (strcmp (spec, "closed") == 0)
    {
      fflush (stream);
      close (fileno (stream));
    }
  else
    {
      fflush (stream);
      int fd = open (spec, O_WRONLY);
      if (fd < 0 || dup2 (fd, fileno (stream)) < 0)
        UNIT_EXIT (90);
      close (fd);
    }
}

/* Print a size_t field: SIZE_MAX as "max", SIZE_MAX - 1 as "max-1".  */
static void
dump_size (FILE *f, char const *name, size_t v)
{
  if (v == SIZE_MAX)
    fprintf (f, " %s=max", name);
  else if (v == SIZE_MAX - 1)
    fprintf (f, " %s=max-1", name);
  else
    fprintf (f, " %s=%zu", name, v);
}

/* One key, independently of key_to_opts: positions, then the ordering
   flags in key_to_opts order but with -b split into its two halves.  */
static void
dump_key (FILE *f, struct keyfield const *k)
{
  dump_size (f, "s", k->sword);
  dump_size (f, "sc", k->schar);
  dump_size (f, "e", k->eword);
  dump_size (f, "ec", k->echar);
  fputs (" [", f);
  if (k->skipsblanks) fputc ('<', f);
  if (k->skipeblanks) fputc ('>', f);
  if (k->ignore == nondictionary) fputc ('d', f);
  else if (k->ignore == nonprinting) fputc ('i', f);
  else if (k->ignore) fputc ('?', f);
  if (k->translate == fold_toupper) fputc ('f', f);
  else if (k->translate) fputc ('?', f);
  if (k->general_numeric) fputc ('g', f);
  if (k->human_numeric) fputc ('h', f);
  if (k->month) fputc ('M', f);
  if (k->numeric) fputc ('n', f);
  if (k->random) fputc ('R', f);
  if (k->reverse) fputc ('r', f);
  if (k->version) fputc ('V', f);
  fputc (']', f);
  if (k->traditional_used) fputs (" trad", f);
}

static void
dump_state (void)
{
  FILE *f = fopen ("state", "w");
  if (!f)
    return;
  for (struct keyfield const *k = keylist; k; k = k->next)
    {
      fputs ("key", f);
      dump_key (f, k);
      fputc ('\n', f);
    }
  if (tab == TAB_DEFAULT)
    fputs ("tab=default\n", f);
  else
    fprintf (f, "tab=%d\n", tab);
  fprintf (f, "eol=%d unique=%d stable=%d reverse=%d debug=%d\n",
           eolchar, unique, stable, reverse, debug);
  fprintf (f, "nmerge=%u sort_size=%zu\n", nmerge, sort_size);
  fputs ("temp_dirs=", f);
  for (idx_t i = 0; i < temp_dir_count; i++)
    fprintf (f, "%s%s", i ? "," : "", temp_dirs[i]);
  fprintf (f, "\ncompress=%s\n", compress_program ? compress_program : "(none)");
  fprintf (f, "decimal=%c thousands=%d ignored=%d hard_collate=%d\n",
           decimal_point, thousands_sep, thousands_sep_ignored,
           hard_LC_COLLATE);
  fclose (f);
}

static int
run_sort_v (char const *const *args)
{
  char outp[64], errp[64];
  snprintf (outp, sizeof outp, "/tmp/sortopt-%d.out", (int) getpid ());
  snprintf (errp, sizeof errp, "/tmp/sortopt-%d.err", (int) getpid ());
  unlink ("state");
  if (run_stdin)
    write_file (".stdin", run_stdin, 0600);
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      int in = open (run_stdin_path ? run_stdin_path
                     : run_stdin ? ".stdin" : "/dev/null", O_RDONLY);
      if (in < 0 || dup2 (in, STDIN_FILENO) < 0)
        UNIT_EXIT (91);
      close (in);
      run_redirect (stdout, run_stdout, outp);
      run_redirect (stderr, run_stderr, errp);
      int n = 0;
      while (args[n])
        n++;
      char **argv = calloc (n + 2, sizeof *argv);
      argv[0] = strdup (run_argv0);
      for (int i = 0; i < n; i++)
        argv[i + 1] = strdup (args[i]);
      clearenv ();
      setenv ("PATH", "/usr/bin:/bin", 1);
      if (run_locale)
        setenv ("LC_ALL", run_locale, 1);
      for (int i = 0; run_env[i]; i++)
        putenv ((char *) run_env[i]);
      if (run_dump)
        atexit (dump_state);
      exit (sort_main (n + 1, argv));
    }
  int w;
  waitpid (p, &w, 0);
  run_slurp (&run_out, outp);
  run_slurp (&run_err, errp);
  free (run_state);
  run_state = read_file ("state");
  if (!run_state)
    run_state = strdup ("");
  return WIFEXITED (w) ? WEXITSTATUS (w) : 128 + WTERMSIG (w);
}
#define RUN(...) run_sort_v ((char const *const[]) { __VA_ARGS__, NULL })
#define RUN0() run_sort_v ((char const *const[]) { NULL })

/* Run STMT (void) in a forked child with stdout/stderr captured into
   run_out/run_err; return its exit status (0 if STMT returns), or
   128+signal.  */
#define RUN_FN(rc, stmt)                                                   \
  do {                                                                     \
    char o_[64], e_[64];                                                   \
    snprintf (o_, sizeof o_, "/tmp/sortopt-%d.fo", (int) getpid ());       \
    snprintf (e_, sizeof e_, "/tmp/sortopt-%d.fe", (int) getpid ());       \
    fflush (NULL);                                                         \
    pid_t p_ = fork ();                                                    \
    if (p_ == 0)                                                           \
      {                                                                    \
        capture (stdout, o_);                                              \
        capture (stderr, e_);                                              \
        stmt;                                                              \
        fflush (NULL);                                                     \
        UNIT_EXIT (0);                                                     \
      }                                                                    \
    int w_;                                                                \
    waitpid (p_, &w_, 0);                                                  \
    run_slurp (&run_out, o_);                                              \
    run_slurp (&run_err, e_);                                              \
    (rc) = WIFEXITED (w_) ? WEXITSTATUS (w_) : 128 + WTERMSIG (w_);        \
  } while (0)

#define CHECK_CONTAINS(hay, needle)                                        \
  do { char const *h_ = (hay), *n_ = (needle);                             \
       if (!h_ || !strstr (h_, n_))                                        \
         UNIT_FAIL ("%s does not contain \"%s\"; it is \"%s\"", #hay, n_,  \
                    h_ ? h_ : "(null)"); } while (0)

#define CHECK_PREFIX(str, prefix)                                          \
  do { char const *s_ = (str), *p_ = (prefix);                             \
       if (!s_ || strncmp (s_, p_, strlen (p_)) != 0)                      \
         UNIT_FAIL ("%s does not start with \"%s\"; it is \"%s\"", #str,   \
                    p_, s_ ? s_ : "(null)"); } while (0)

/* A struct line over the NUL-terminated copy of TEXT (as fillbuf makes it:
   the delimiter replaced by NUL and counted in length).  */
static struct line
mkline (char const *text)
{
  size_t n = strlen (text);
  char *p = malloc (n + 1);
  memcpy (p, text, n + 1);
  return (struct line) { p, n + 1, NULL, NULL };
}

/* A key as key_init leaves it, then positions (SIZE_MAX allowed).  */
static struct keyfield
mkkey (size_t sword, size_t schar, size_t eword, size_t echar)
{
  struct keyfield k;
  key_init (&k);
  k.sword = sword;
  k.schar = schar;
  k.eword = eword;
  k.echar = echar;
  return k;
}

#define TRY "Try 'sort --help' for more information.\n"

#endif
