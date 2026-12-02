/* sort.c I/O layer: cleanup, sighandler, sort_die, exit_cleanup, cs_enter,
   cs_leave, get_outstatus, stream_open, xfopen, xfclose, move_fd,
   check_inputs, check_output, open_input_files (plain files and stdin) and
   avoid_trashing_input.  Compressed temp files are in test_sort_proc.c,
   temp-file creation in test_sort_temp.c, injected failures in
   test_sort_inject.c.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_io_util.h"

SIGNATURE (cleanup, void, void);
SIGNATURE (sighandler, void, int);
SIGNATURE (sort_die, void, char const *, char const *);
SIGNATURE (exit_cleanup, void, void);
SIGNATURE (cs_enter, void, struct cs_status *);
SIGNATURE (cs_leave, void, struct cs_status const *);
SIGNATURE (get_outstatus, struct stat *, void);
SIGNATURE (stream_open, FILE *, char const *, char const *);
SIGNATURE (xfopen, FILE *, char const *, char const *);
SIGNATURE (xfclose, void, FILE *, char const *);
SIGNATURE (move_fd, void, int, int);
SIGNATURE (check_inputs, void, char *const *, size_t);
SIGNATURE (check_output, void, char const *);
SIGNATURE (open_input_files, size_t, struct sortfile *, size_t, FILE ***);
SIGNATURE (avoid_trashing_input, void, struct sortfile *, size_t, size_t, char const *);

/* Three temp files in the current directory; their names go to NAMES.  */
static void
three_temps (char names[3][64])
{
  add_temp_dir (".");
  for (int i = 0; i < 3; i++)
    {
      int fd;
      struct tempnode *n = create_temp_file (&fd, false);
      CHECK (n);
      close (fd);
      snprintf (names[i], 64, "%s", n->name);
      CHECK (exists (names[i]));
    }
}

static bool
blocked (int sig)
{
  sigset_t cur;
  pthread_sigmask (SIG_SETMASK, NULL, &cur);
  return sigismember (&cur, sig);
}

static bool
pending (int sig)
{
  sigset_t p;
  sigpending (&p);
  return sigismember (&p, sig);
}

static void
block (int sig)
{
  sigset_t s;
  sigemptyset (&s);
  sigaddset (&s, sig);
  pthread_sigmask (SIG_BLOCK, &s, NULL);
}

static void
unblock (int sig)
{
  sigset_t s;
  sigemptyset (&s);
  sigaddset (&s, sig);
  pthread_sigmask (SIG_UNBLOCK, &s, NULL);
}

static void
exit5 (int sig)
{
  (void) sig;
  _exit (5);
}

/* ---- cleanup ---- */

TEST (cleanup_unlinks_every_temp_and_empties_the_list)
{
  char names[3][64];
  three_temps (names);
  CHECK_INT (temp_count (), 3);
  cleanup ();
  CHECK (temphead == NULL);
  for (int i = 0; i < 3; i++)
    CHECK (!exists (names[i]));
  CHECK_INT (sort_files_in ("."), 0);
}

TEST (cleanup_with_no_temps_does_nothing)
{
  write_file ("sortkeep", "x\n", 0644);
  cleanup ();
  CHECK (temphead == NULL);
  CHECK (exists ("sortkeep"));
}

TEST (cleanup_ignores_an_already_removed_temp)
{
  char names[3][64];
  three_temps (names);
  CHECK_INT (unlink (names[1]), 0);
  capture (stderr, "err");
  cleanup ();
  CHECK (!exists (names[0]));
  CHECK (!exists (names[2]));
  CHECK (temphead == NULL);
  CHECK_ERR ("");
}

TEST (cleanup_removes_only_the_listed_names)
{
  char names[3][64];
  three_temps (names);
  write_file ("other", "keep\n", 0644);
  cleanup ();
  CHECK (exists ("other"));
}

/* ---- sighandler ---- */

/* With SIGTERM blocked, sighandler's raise stays pending, so the state it
   leaves can be checked before the signal is delivered.  */
static void
sighandler_child (char const *name)
{
  block (SIGTERM);
  signal (SIGTERM, exit5);
  sighandler (SIGTERM);
  if (exists (name) || temphead != NULL)
    UNIT_EXIT (10);
  struct sigaction act;
  sigaction (SIGTERM, NULL, &act);
  if (act.sa_handler != SIG_DFL)
    UNIT_EXIT (11);
  if (!pending (SIGTERM))
    UNIT_EXIT (12);
  write_file ("reached", "", 0644);
  io_cov_dump ();
  unblock (SIGTERM);
  UNIT_EXIT (13);
}

TEST (sighandler_removes_temps_restores_default_and_reraises)
{
  char names[3][64];
  three_temps (names);
  CHECK_KILLED (SIGTERM, sighandler_child (names[0]));
  CHECK (exists ("reached"));
  for (int i = 0; i < 3; i++)
    CHECK (!exists (names[i]));
}

TEST (sighandler_ends_the_process_with_the_same_signal_unblocked)
{
  char names[3][64];
  three_temps (names);
  /* A handler installed before is replaced by SIG_DFL, so the process dies
     of SIGHUP instead of running exit5.  */
  CHECK_KILLED (SIGHUP, (signal (SIGHUP, exit5), sighandler (SIGHUP)));
  for (int i = 0; i < 3; i++)
    CHECK (!exists (names[i]));
}

TEST (sighandler_installed_like_main_cleans_up_on_a_delivered_signal)
{
  char names[3][64];
  three_temps (names);
  struct sigaction act;
  memset (&act, 0, sizeof act);
  act.sa_handler = sighandler;
  sigemptyset (&act.sa_mask);
  CHECK_KILLED (SIGINT, (sigaction (SIGINT, &act, NULL), kill (getpid (), SIGINT),
                         UNIT_EXIT (20)));
  for (int i = 0; i < 3; i++)
    CHECK (!exists (names[i]));
}

TEST (sighandler_with_no_temps_only_reraises)
{
  write_file ("sortkeep", "", 0644);
  CHECK_KILLED (SIGUSR1, sighandler (SIGUSR1));
  CHECK (exists ("sortkeep"));
}

/* ---- sort_die ---- */

TEST (sort_die_reports_message_file_and_errno)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), errno = ENOENT, sort_die ("open failed", "missing")));
  CHECK_ERR ("sort: open failed: missing: No such file or directory\n");
}

TEST (sort_die_null_file_means_standard_output)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), errno = ENOSPC, sort_die ("write failed", NULL)));
  CHECK_ERR ("sort: write failed: 'standard output': No space left on device\n");
}

TEST (sort_die_quotes_the_file_name)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), errno = EACCES, sort_die ("cannot read", "a b")));
  CHECK_ERR ("sort: cannot read: 'a b': Permission denied\n");
  CHECK_EXITS (SORT_FAILURE, (io_err (), errno = EACCES, sort_die ("cannot read", "x:y")));
  CHECK_ERR ("sort: cannot read: 'x:y': Permission denied\n");
}

TEST (sort_die_with_errno_zero_has_no_error_text)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), errno = 0, sort_die ("read failed", "f")));
  CHECK_ERR ("sort: read failed: f\n");
}

TEST (sort_die_epipe_on_stdout_with_default_sigpipe_dies_of_sigpipe)
{
  char names[3][64];
  three_temps (names);
  CHECK_KILLED (SIGPIPE, (io_err (), default_SIGPIPE = true, errno = EPIPE,
                          sort_die ("write failed", NULL)));
  CHECK_ERR ("");
  /* It went through sighandler, which removed the temp files.  */
  for (int i = 0; i < 3; i++)
    CHECK (!exists (names[i]));
}

/* SIGPIPE blocked: sighandler's raise stays pending and sort_die goes on to
   the diagnostic (this is the path a coverage build can record).  */
static void
note_pending_sigpipe (void)
{
  if (pending (SIGPIPE))
    write_file ("pipe-pending", "", 0644);
}

TEST (sort_die_epipe_raises_sigpipe_before_reporting)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), atexit (note_pending_sigpipe), block (SIGPIPE),
                              default_SIGPIPE = true, errno = EPIPE,
                              sort_die ("write failed", NULL)));
  CHECK (exists ("pipe-pending"));
  CHECK_ERR ("sort: write failed: 'standard output': Broken pipe\n");
}

TEST (sort_die_epipe_with_ignored_sigpipe_reports)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), default_SIGPIPE = false, errno = EPIPE,
                              sort_die ("write failed", NULL)));
  CHECK_ERR ("sort: write failed: 'standard output': Broken pipe\n");
}

TEST (sort_die_epipe_on_a_named_file_reports)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), default_SIGPIPE = true, errno = EPIPE,
                              sort_die ("write failed", "out")));
  CHECK_ERR ("sort: write failed: out: Broken pipe\n");
}

/* ---- exit_cleanup ---- */

static void
exit_cleanup_child (char const *name)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
  capture (stdout, "out");
  fputs ("pending\n", stdout);
  exit_cleanup ();
  if (exists (name) || temphead)
    UNIT_EXIT (10);
  if (blocked (SIGTERM))
    UNIT_EXIT (11);
  if (fd_is_open (STDOUT_FILENO))
    UNIT_EXIT (12);
  UNIT_EXIT (0);
}

TEST (exit_cleanup_removes_temps_restores_mask_and_closes_stdout)
{
  char names[3][64];
  three_temps (names);
  CHECK_EXITS (0, exit_cleanup_child (names[2]));
  char *out = read_file ("out");
  CHECK_STR (out, "pending\n");
  free (out);
  for (int i = 0; i < 3; i++)
    CHECK (!exists (names[i]));
}

TEST (exit_cleanup_without_temps_closes_stdout)
{
  capture (stdout, "out");
  fputs ("data", stdout);
  exit_cleanup ();
  CHECK (!fd_is_open (STDOUT_FILENO));
  char *out = read_file ("out");
  CHECK_STR (out, "data");
  free (out);
}

TEST (exit_cleanup_reports_a_write_error_on_stdout)
{
  initialize_exit_failure (SORT_FAILURE);
  CHECK_EXITS (SORT_FAILURE, (io_err (), redirect_fd (1, "/dev/full", O_WRONLY),
                              fputs ("x\n", stdout), exit_cleanup ()));
  CHECK_ERR ("sort: write error: No space left on device\n");
}

TEST (exit_cleanup_closed_stdout_with_nothing_written_is_fine)
{
  initialize_exit_failure (SORT_FAILURE);
  CHECK_EXITS (0, (io_err (), close (1), exit_cleanup ()));
  CHECK_ERR ("");
}

TEST (exit_cleanup_closed_stdout_with_pending_output_fails)
{
  initialize_exit_failure (SORT_FAILURE);
  CHECK_EXITS (SORT_FAILURE, (io_err (), fflush (stdout), close (1),
                              fputs ("x", stdout), exit_cleanup ()));
  CHECK_ERR ("sort: write error: Bad file descriptor\n");
}

/* ---- cs_enter / cs_leave ---- */

TEST (cs_enter_blocks_caught_signals_and_cs_leave_restores)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
  sigaddset (&caught_signals, SIGHUP);
  block (SIGUSR1);
  struct cs_status cs;
  cs_enter (&cs);
  CHECK (cs.valid);
  CHECK (blocked (SIGTERM));
  CHECK (blocked (SIGHUP));
  CHECK (blocked (SIGUSR1));
  /* The saved mask is the one from before.  */
  CHECK (sigismember (&cs.sigs, SIGUSR1));
  CHECK (!sigismember (&cs.sigs, SIGTERM));
  CHECK (!sigismember (&cs.sigs, SIGHUP));
  cs_leave (&cs);
  CHECK (!blocked (SIGTERM));
  CHECK (!blocked (SIGHUP));
  CHECK (blocked (SIGUSR1));
}

static volatile sig_atomic_t term_count;
static void
count_term (int sig)
{
  (void) sig;
  term_count++;
}

TEST (cs_enter_defers_a_signal_until_cs_leave)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
  signal (SIGTERM, count_term);
  struct cs_status cs;
  cs_enter (&cs);
  raise (SIGTERM);
  CHECK_INT (term_count, 0);
  CHECK (pending (SIGTERM));
  cs_leave (&cs);
  CHECK_INT (term_count, 1);
}

TEST (cs_enter_with_no_caught_signals_changes_nothing)
{
  sigemptyset (&caught_signals);
  struct cs_status cs;
  cs_enter (&cs);
  CHECK (cs.valid);
  CHECK (!blocked (SIGTERM));
  cs_leave (&cs);
  CHECK (!blocked (SIGTERM));
}

TEST (cs_leave_with_invalid_status_leaves_the_mask)
{
  block (SIGTERM);
  struct cs_status cs;
  cs.valid = false;
  sigemptyset (&cs.sigs);
  cs_leave (&cs);
  CHECK (blocked (SIGTERM));
}

TEST (cs_enter_nested_sections_unwind_in_order)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
  struct cs_status outer, inner;
  cs_enter (&outer);
  cs_enter (&inner);
  CHECK (sigismember (&inner.sigs, SIGTERM));
  cs_leave (&inner);
  CHECK (blocked (SIGTERM));
  cs_leave (&outer);
  CHECK (!blocked (SIGTERM));
}

/* ---- get_outstatus ---- */

TEST (get_outstatus_returns_stdout_status)
{
  capture (stdout, "out");
  struct stat *st = get_outstatus ();
  CHECK (st);
  struct stat ref;
  CHECK_INT (stat ("out", &ref), 0);
  CHECK (psame_inode (st, &ref));
  CHECK (S_ISREG (st->st_mode));
}

TEST (get_outstatus_closed_stdout_returns_null)
{
  close (STDOUT_FILENO);
  CHECK (get_outstatus () == NULL);
}

TEST (get_outstatus_caches_a_failure)
{
  close (STDOUT_FILENO);
  CHECK (get_outstatus () == NULL);
  redirect_fd (1, "out", O_WRONLY | O_CREAT);
  CHECK (get_outstatus () == NULL);
}

TEST (get_outstatus_caches_the_first_status)
{
  capture (stdout, "a");
  struct stat *st = get_outstatus ();
  CHECK (st);
  ino_t first = st->st_ino;
  capture (stdout, "b");
  struct stat *again = get_outstatus ();
  CHECK (again == st);
  CHECK_INT (again->st_ino, first);
  struct stat b;
  CHECK_INT (stat ("b", &b), 0);
  CHECK (b.st_ino != first);
}

TEST (get_outstatus_reports_a_pipe)
{
  int p[2];
  CHECK_INT (pipe (p), 0);
  CHECK (dup2 (p[1], 1) == 1);
  struct stat *st = get_outstatus ();
  CHECK (st && S_ISFIFO (st->st_mode));
}

/* ---- stream_open ---- */

TEST (stream_open_dash_for_reading_is_stdin)
{
  set_stdin ("x\n");
  CHECK (!have_read_stdin);
  FILE *fp = stream_open ("-", "r");
  CHECK (fp == stdin);
  CHECK (have_read_stdin);
}

TEST (stream_open_reads_a_file_on_a_new_cloexec_fd)
{
  write_file ("in", "hello\n", 0644);
  FILE *fp = stream_open ("in", "r");
  CHECK (fp);
  CHECK (fp != stdin);
  CHECK (fileno (fp) > 2);
  CHECK (fd_cloexec (fileno (fp)));
  CHECK (!have_read_stdin);
  char buf[16];
  CHECK (fgets (buf, sizeof buf, fp));
  CHECK_STR (buf, "hello\n");
  fclose (fp);
}

TEST (stream_open_missing_file_returns_null_with_errno)
{
  errno = 0;
  CHECK (stream_open ("missing", "r") == NULL);
  CHECK_ERRNO (ENOENT);
  CHECK (stream_open ("missing/x", "r") == NULL);
  CHECK_ERRNO (ENOENT);
  write_file ("f", "", 0644);
  CHECK (stream_open ("f/x", "r") == NULL);
  CHECK_ERRNO (ENOTDIR);
}

TEST (stream_open_unreadable_file_returns_null_eacces)
{
  if (geteuid () == 0)
    SKIP ("root can read a mode-000 file");
  write_file ("secret", "x\n", 0);
  CHECK (stream_open ("secret", "r") == NULL);
  CHECK_ERRNO (EACCES);
}

TEST (stream_open_directory_opens_but_reading_fails)
{
  make_dir ("d", 0755);
  FILE *fp = stream_open ("d", "r");
  CHECK (fp);
  CHECK (getc (fp) == EOF);
  CHECK (ferror (fp));
  CHECK_ERRNO (EISDIR);
  fclose (fp);
}

TEST (stream_open_empty_name_fails)
{
  CHECK (stream_open ("", "r") == NULL);
  CHECK_ERRNO (ENOENT);
}

TEST_XFAIL (stream_open_ordinary_file_avoids_std_fds,
            "sort.c:941-943 says stream_open does not return fds 0-2 for an ordinary "
            "file, but sort.c:1000 uses plain open(); with stdin closed 'in' gets fd 0, "
            "so 'sort -m - in <&-' reads in's data through both '-' and 'in' and exits 0 "
            "instead of diagnosing '-: Bad file descriptor'")
{
  write_file ("in", "a\n", 0644);
  close (STDIN_FILENO);
  FILE *fp = stream_open ("in", "r");
  CHECK (fp);
  CHECK (fileno (fp) > 2);
}

TEST (stream_open_write_without_name_keeps_stdout_contents)
{
  write_file ("out", "old\n", 0644);
  redirect_fd (1, "out", O_WRONLY);
  CHECK (stream_open (NULL, "w") == stdout);
  struct stat st;
  CHECK_INT (stat ("out", &st), 0);
  CHECK_INT (st.st_size, 4);
}

TEST (stream_open_write_with_name_truncates_stdout)
{
  write_file ("out", "old contents\n", 0644);
  redirect_fd (1, "out", O_WRONLY);
  CHECK (stream_open ("out", "w") == stdout);
  struct stat st;
  CHECK_INT (stat ("out", &st), 0);
  CHECK_INT (st.st_size, 0);
}

TEST (stream_open_write_to_a_pipe_ignores_the_truncate_failure)
{
  int p[2];
  CHECK_INT (pipe (p), 0);
  CHECK (dup2 (p[1], 1) == 1);
  capture (stderr, "err");
  CHECK (stream_open ("out", "w") == stdout);
  CHECK_ERR ("");
}

TEST (stream_open_write_to_dev_null_ignores_the_truncate_failure)
{
  redirect_fd (1, "/dev/null", O_WRONLY);
  capture (stderr, "err");
  CHECK (stream_open ("out", "w") == stdout);
  CHECK_ERR ("");
}

TEST (stream_open_write_to_a_directory_fd_ignores_the_truncate_failure)
{
  make_dir ("d", 0755);
  redirect_fd (1, "d", O_RDONLY);
  capture (stderr, "err");
  CHECK (stream_open ("d", "w") == stdout);
  CHECK_ERR ("");
}

TEST (stream_open_write_regular_file_not_open_for_writing_dies)
{
  write_file ("out", "keep\n", 0644);
  redirect_fd (1, "out", O_RDONLY);
  errno = 0;
  CHECK (ftruncate (1, 0) != 0);
  char want[256];
  snprintf (want, sizeof want, "sort: out: error truncating: %s\n", strerror (errno));
  CHECK_EXITS (SORT_FAILURE, (io_err (), stream_open ("out", "w")));
  CHECK_ERR (want);
  char *c = read_file ("out");
  CHECK_STR (c, "keep\n");
  free (c);
}

TEST (stream_open_write_with_closed_stdout_dies)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), close (1), stream_open ("o u t", "w")));
  CHECK_ERR ("sort: 'o u t': error truncating: Bad file descriptor\n");
}

TEST (stream_open_write_null_name_with_closed_stdout_returns_stdout)
{
  close (1);
  CHECK (stream_open (NULL, "w") == stdout);
}

static void
on_abort (int sig)
{
  (void) sig;
  io_cov_dump ();
  _exit (134);
}

TEST (stream_open_other_mode_is_an_assertion_failure)
{
  CHECK_EXITS (134, (io_err (), signal (SIGABRT, on_abort), stream_open ("in", "a")));
  char *e = err_text ();
  CHECK (strstr (e, "unexpected mode passed to stream_open"));
  free (e);
}

/* ---- xfopen ---- */

TEST (xfopen_returns_the_stream)
{
  write_file ("in", "z\n", 0644);
  FILE *fp = xfopen ("in", "r");
  CHECK (fp && fileno (fp) > 2);
  CHECK (xfopen ("-", "r") == stdin);
  CHECK (have_read_stdin);
  capture (stdout, "out");
  CHECK (xfopen ("out", "w") == stdout);
  CHECK (xfopen (NULL, "w") == stdout);
}

TEST (xfopen_failure_dies_with_open_failed)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), xfopen ("missing", "r")));
  CHECK_ERR ("sort: open failed: missing: No such file or directory\n");
}

TEST (xfopen_unreadable_dies_with_eacces)
{
  if (geteuid () == 0)
    SKIP ("root can read a mode-000 file");
  write_file ("secret", "", 0);
  CHECK_EXITS (SORT_FAILURE, (io_err (), xfopen ("secret", "r")));
  CHECK_ERR ("sort: open failed: secret: Permission denied\n");
}

TEST (xfopen_write_truncate_failure_dies)
{
  write_file ("out", "", 0644);
  redirect_fd (1, "out", O_RDONLY);
  CHECK_EXITS (SORT_FAILURE, (io_err (), xfopen ("out", "w")));
  char *e = err_text ();
  CHECK (strncmp (e, "sort: out: error truncating: ", 29) == 0);
  free (e);
}

/* ---- xfclose ---- */

TEST (xfclose_stdin_clears_eof_and_keeps_it_open)
{
  set_stdin ("a\n");
  while (getchar () != EOF)
    continue;
  CHECK (feof (stdin));
  xfclose (stdin, "-");
  CHECK (!feof (stdin));
  CHECK (!ferror (stdin));
  CHECK (fd_is_open (STDIN_FILENO));
}

TEST (xfclose_stdin_clears_an_error_too)
{
  make_dir ("d", 0755);
  redirect_fd (0, "d", O_RDONLY);
  CHECK (getchar () == EOF);
  CHECK (ferror (stdin));
  xfclose (stdin, "-");
  CHECK (!ferror (stdin));
}

TEST (xfclose_stdout_flushes_and_keeps_it_open)
{
  capture (stdout, "out");
  fputs ("buffered", stdout);
  xfclose (stdout, NULL);
  CHECK (fd_is_open (STDOUT_FILENO));
  char *c = read_file ("out");
  CHECK_STR (c, "buffered");
  free (c);
  fputs ("+more", stdout);
  fflush (stdout);
  c = read_file ("out");
  CHECK_STR (c, "buffered+more");
  free (c);
}

TEST (xfclose_stdout_flush_failure_dies)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), redirect_fd (1, "/dev/full", O_WRONLY),
                              fputs ("x", stdout), xfclose (stdout, NULL)));
  CHECK_ERR ("sort: fflush failed: 'standard output': No space left on device\n");
  CHECK_EXITS (SORT_FAILURE, (io_err (), redirect_fd (1, "/dev/full", O_WRONLY),
                              fputs ("x", stdout), xfclose (stdout, "out")));
  CHECK_ERR ("sort: fflush failed: out: No space left on device\n");
}

static void
broken_stdout (void)
{
  int p[2];
  if (pipe (p) != 0)
    UNIT_EXIT (90);
  dup2 (p[1], 1);
  close (p[1]);
  close (p[0]);
}

TEST (xfclose_stdout_broken_pipe_with_default_sigpipe_dies_of_sigpipe)
{
  /* sort ignores SIGPIPE while running (main) and remembers whether it was
     the default; on EPIPE it then dies of SIGPIPE like a normal filter.  */
  CHECK_KILLED (SIGPIPE, (io_err (), broken_stdout (), signal (SIGPIPE, SIG_IGN),
                          default_SIGPIPE = true, fputs ("x", stdout),
                          xfclose (stdout, NULL)));
  CHECK_ERR ("");
}

TEST (xfclose_stdout_broken_pipe_with_ignored_sigpipe_reports)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), broken_stdout (), signal (SIGPIPE, SIG_IGN),
                              default_SIGPIPE = false, fputs ("x", stdout),
                              xfclose (stdout, NULL)));
  CHECK_ERR ("sort: fflush failed: 'standard output': Broken pipe\n");
}

TEST (xfclose_other_stream_is_closed)
{
  FILE *fp = fopen ("f", "w");
  CHECK (fp);
  int fd = fileno (fp);
  fputs ("data\n", fp);
  xfclose (fp, "f");
  CHECK (!fd_is_open (fd));
  char *c = read_file ("f");
  CHECK_STR (c, "data\n");
  free (c);
}

TEST (xfclose_close_failure_dies)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), ({ FILE *fp = fopen ("/dev/full", "w");
                                            fputs ("x", fp); xfclose (fp, "/dev/full"); })));
  CHECK_ERR ("sort: close failed: /dev/full: No space left on device\n");
}

TEST (xfclose_stderr_fd_is_closed_like_any_other)
{
  /* Only fds 0 and 1 are special; a stream on fd 2 is fclose'd.  */
  FILE *fp = fdopen (dup2 (open ("f", O_WRONLY | O_CREAT, 0644), 2), "w");
  CHECK (fp && fileno (fp) == 2);
  xfclose (fp, "f");
  CHECK (!fd_is_open (2));
}

/* ---- move_fd ---- */

TEST (move_fd_same_fd_is_a_no_op)
{
  int fd = open ("f", O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
  CHECK (fd > 2);
  move_fd (fd, fd);
  CHECK (fd_is_open (fd));
  CHECK (fd_cloexec (fd));
}

TEST (move_fd_moves_and_clears_cloexec)
{
  int fd = open ("f", O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
  CHECK (fd > 2);
  int target = fd + 5;
  move_fd (fd, target);
  CHECK (!fd_is_open (fd));
  CHECK (fd_is_open (target));
  CHECK (!fd_cloexec (target));
  write_all (target, "moved");
  char *c = read_file ("f");
  CHECK_STR (c, "moved");
  free (c);
}

TEST (move_fd_replaces_an_open_target)
{
  write_file ("a", "", 0644);
  int fd = open ("a", O_WRONLY);
  capture (stdout, "out");
  move_fd (fd, STDOUT_FILENO);
  CHECK (!fd_is_open (fd));
  write_all (1, "to-a");
  char *c = read_file ("a");
  CHECK_STR (c, "to-a");
  free (c);
  c = read_file ("out");
  CHECK_STR (c, "");
  free (c);
}

TEST (move_fd_ignores_errors)
{
  /* "These should never fail for our usage": a bad source is ignored.  */
  move_fd (900, 901);
  CHECK (!fd_is_open (901));
}

/* ---- check_inputs ---- */

TEST (check_inputs_accepts_readable_files_and_dash)
{
  write_file ("a", "", 0644);
  write_file ("b", "", 0400);
  make_dir ("d", 0755);
  char *files[] = { (char *) "a", (char *) "-", (char *) "b", (char *) "d" };
  check_inputs (files, 4);
  check_inputs (files, 0);
}

TEST (check_inputs_dash_is_skipped_even_with_stdin_closed)
{
  close (STDIN_FILENO);
  char *files[] = { (char *) "-" };
  check_inputs (files, 1);
}

TEST (check_inputs_missing_file_dies)
{
  write_file ("a", "", 0644);
  char *files[] = { (char *) "a", (char *) "missing", (char *) "other" };
  CHECK_EXITS (SORT_FAILURE, (io_err (), check_inputs (files, 3)));
  CHECK_ERR ("sort: cannot read: missing: No such file or directory\n");
}

TEST (check_inputs_reports_only_the_first_bad_file)
{
  char *files[] = { (char *) "first", (char *) "second" };
  CHECK_EXITS (SORT_FAILURE, (io_err (), check_inputs (files, 2)));
  CHECK_ERR ("sort: cannot read: first: No such file or directory\n");
}

TEST (check_inputs_only_checks_the_first_nfiles)
{
  write_file ("a", "", 0644);
  char *files[] = { (char *) "a", (char *) "missing" };
  check_inputs (files, 1);
}

TEST (check_inputs_unreadable_file_dies)
{
  if (geteuid () == 0)
    SKIP ("root can read a mode-000 file");
  write_file ("w", "", 0200);
  char *files[] = { (char *) "w" };
  CHECK_EXITS (SORT_FAILURE, (io_err (), check_inputs (files, 1)));
  CHECK_ERR ("sort: cannot read: w: Permission denied\n");
}

TEST (check_inputs_does_not_open_anything)
{
  /* euidaccess only: a FIFO with no writer would block an open.  */
  CHECK_INT (mkfifo ("fifo", 0644), 0);
  char *files[] = { (char *) "fifo" };
  check_inputs (files, 1);
}

/* ---- check_output ---- */

TEST (check_output_null_leaves_stdout_alone)
{
  capture (stdout, "out");
  struct stat before, after;
  fstat (1, &before);
  check_output (NULL);
  fstat (1, &after);
  CHECK (psame_inode (&before, &after));
}

TEST (check_output_creates_the_file_on_stdout)
{
  umask (022);
  capture (stdout, "old");
  check_output ("new");
  CHECK (exists ("new"));
  CHECK_INT (file_mode ("new") & 07777, 0644);
  struct stat a, b;
  fstat (1, &a);
  stat ("new", &b);
  CHECK (psame_inode (&a, &b));
  CHECK (!fd_cloexec (1));
  CHECK_INT (count_open_fds (), 3);
  int fl = fcntl (1, F_GETFL);
  CHECK_INT (fl & O_ACCMODE, O_WRONLY);
  CHECK (!(fl & O_APPEND));
}

TEST (check_output_mode_follows_umask)
{
  umask (0);
  check_output ("o1");
  CHECK_INT (file_mode ("o1") & 07777, 0666);
  umask (077);
  check_output ("o2");
  CHECK_INT (file_mode ("o2") & 07777, 0600);
}

TEST (check_output_does_not_truncate)
{
  write_file ("out", "existing data\n", 0600);
  check_output ("out");
  struct stat st;
  stat ("out", &st);
  CHECK_INT (st.st_size, 14);
  CHECK_INT (file_mode ("out") & 07777, 0600);
  /* The new stdout starts at offset 0.  */
  CHECK_INT (lseek (1, 0, SEEK_CUR), 0);
}

TEST (check_output_with_stdout_closed_lands_on_fd_1)
{
  close (1);
  check_output ("out");
  struct stat a, b;
  CHECK_INT (fstat (1, &a), 0);
  stat ("out", &b);
  CHECK (psame_inode (&a, &b));
}

TEST (check_output_follows_a_symlink)
{
  CHECK_INT (symlink ("target", "link"), 0);
  check_output ("link");
  CHECK (exists ("target"));
  CHECK (S_ISREG (file_mode ("target")));
}

TEST (check_output_missing_directory_dies)
{
  CHECK_EXITS (SORT_FAILURE, (io_err (), check_output ("nodir/out")));
  CHECK_ERR ("sort: open failed: nodir/out: No such file or directory\n");
}

TEST (check_output_directory_dies)
{
  make_dir ("d", 0755);
  CHECK_EXITS (SORT_FAILURE, (io_err (), check_output ("d")));
  CHECK_ERR ("sort: open failed: d: Is a directory\n");
}

TEST (check_output_unwritable_dies)
{
  if (geteuid () == 0)
    SKIP ("root can write a mode-444 file");
  write_file ("ro", "keep", 0444);
  CHECK_EXITS (SORT_FAILURE, (io_err (), check_output ("ro")));
  CHECK_ERR ("sort: open failed: ro: Permission denied\n");
  make_dir ("rodir", 0555);
  CHECK_EXITS (SORT_FAILURE, (io_err (), check_output ("rodir/out")));
  CHECK_ERR ("sort: open failed: rodir/out: Permission denied\n");
}

TEST (check_output_dangling_symlink_into_missing_dir_dies)
{
  CHECK_INT (symlink ("nodir/x", "link"), 0);
  CHECK_EXITS (SORT_FAILURE, (io_err (), check_output ("link")));
  CHECK_ERR ("sort: open failed: link: No such file or directory\n");
}

/* ---- open_input_files ---- */

TEST (open_input_files_opens_every_file)
{
  write_file ("a", "1\n", 0644);
  write_file ("b", "2\n", 0644);
  set_stdin ("0\n");
  struct sortfile files[] = { { "a", NULL }, { "-", NULL }, { "b", NULL } };
  FILE **fps = NULL;
  CHECK_INT (open_input_files (files, 3, &fps), 3);
  CHECK (fps);
  CHECK (fps[1] == stdin);
  CHECK (have_read_stdin);
  CHECK (fileno (fps[0]) > 2 && fileno (fps[2]) > 2);
  CHECK (getc (fps[0]) == '1');
  CHECK (getc (fps[2]) == '2');
  CHECK (getc (fps[1]) == '0');
  free (fps);
}

TEST (open_input_files_stops_at_the_first_failure)
{
  write_file ("a", "", 0644);
  write_file ("c", "", 0644);
  struct sortfile files[] = { { "a", NULL }, { "missing", NULL }, { "c", NULL } };
  FILE **fps;
  int before = count_open_fds ();
  errno = 0;
  CHECK_INT (open_input_files (files, 3, &fps), 1);
  CHECK_ERRNO (ENOENT);
  CHECK (fps[0]);
  CHECK (fps[1] == NULL);
  /* c was never opened.  */
  CHECK_INT (count_open_fds (), before + 1);
}

TEST (open_input_files_zero_files)
{
  FILE **fps = (FILE **) 1;
  CHECK_INT (open_input_files (NULL, 0, &fps), 0);
  CHECK (fps != (FILE **) 1);
}

TEST (open_input_files_uncompressed_temp_is_opened_by_name)
{
  write_file ("sortT", "t\n", 0600);
  struct tempnode *n = new_node ("sortT", 0);
  n->state = UNCOMPRESSED;
  struct sortfile files[] = { { n->name, n } };
  FILE **fps;
  CHECK_INT (open_input_files (files, 1, &fps), 1);
  CHECK (getc (fps[0]) == 't');
}

TEST (open_input_files_emfile)
{
  write_file ("a", "", 0644);
  write_file ("b", "", 0644);
  limit_fds (max_open_fd () + 2);
  struct sortfile files[] = { { "a", NULL }, { "b", NULL } };
  FILE **fps;
  CHECK_INT (open_input_files (files, 2, &fps), 1);
  CHECK_ERRNO (EMFILE);
  unlimit_fds ();
}

TEST_XFAIL (open_input_files_dash_and_file_with_stdin_closed_are_distinct,
            "sort.c:1000: stream_open gives an ordinary file fd 0 when stdin is closed, so "
            "'-' (stdin) and the file share one descriptor; GNU 'sort -m - in <&-' "
            "prints in's lines once and exits 0")
{
  write_file ("in", "a\n", 0644);
  close (STDIN_FILENO);
  struct sortfile files[] = { { "-", NULL }, { "in", NULL } };
  FILE **fps;
  CHECK_INT (open_input_files (files, 2, &fps), 2);
  CHECK (fileno (fps[0]) != fileno (fps[1]));
}

/* ---- avoid_trashing_input ---- */

static char *
read_name (char const *name)
{
  char *s = read_file (name);
  if (!s)
    UNIT_FAIL ("cannot read %s", name);
  return s;
}

TEST (avoid_trashing_input_copies_an_input_named_as_the_output)
{
  add_temp_dir (".");
  write_file ("in", "a\nb\n", 0644);
  check_output ("in");
  struct sortfile files[] = { { "in", NULL } };
  avoid_trashing_input (files, 0, 1, "in");
  CHECK (files[0].temp != NULL);
  CHECK (files[0].name == files[0].temp->name);
  CHECK (temphead == files[0].temp);
  CHECK_INT (files[0].temp->state, UNCOMPRESSED);
  char *c = read_name (files[0].name);
  CHECK_STR (c, "a\nb\n");
  free (c);
  c = read_name ("in");
  CHECK_STR (c, "a\nb\n");
  free (c);
}

TEST (avoid_trashing_input_shares_one_copy)
{
  add_temp_dir (".");
  write_file ("in", "x\n", 0644);
  write_file ("other", "y\n", 0644);
  check_output ("in");
  struct sortfile files[] = { { "in", NULL }, { "other", NULL }, { "in", NULL } };
  avoid_trashing_input (files, 0, 3, "in");
  CHECK_INT (temp_count (), 1);
  CHECK (files[0].temp && files[0].temp == files[2].temp);
  CHECK (files[2].name == files[0].temp->name);
  CHECK_STR (files[1].name, "other");
  CHECK (files[1].temp == NULL);
}

TEST (avoid_trashing_input_detects_the_same_inode_through_another_name)
{
  add_temp_dir (".");
  write_file ("in", "q\n", 0644);
  CHECK_INT (link ("in", "alias"), 0);
  check_output ("alias");
  struct sortfile files[] = { { "in", NULL } };
  avoid_trashing_input (files, 0, 1, "alias");
  CHECK (files[0].temp);
  char *c = read_name (files[0].name);
  CHECK_STR (c, "q\n");
  free (c);
}

TEST (avoid_trashing_input_detects_stdout_without_an_output_name)
{
  add_temp_dir (".");
  write_file ("in", "s\n", 0644);
  redirect_fd (1, "in", O_WRONLY);
  struct sortfile files[] = { { "in", NULL } };
  avoid_trashing_input (files, 0, 1, NULL);
  CHECK (files[0].temp);
}

TEST (avoid_trashing_input_copies_stdin_that_is_the_output)
{
  add_temp_dir (".");
  write_file ("io", "from stdin\n", 0644);
  redirect_fd (0, "io", O_RDONLY);
  redirect_fd (1, "io", O_WRONLY);
  struct sortfile files[] = { { "-", NULL } };
  avoid_trashing_input (files, 0, 1, NULL);
  CHECK (files[0].temp);
  CHECK (have_read_stdin);
  char *c = read_name (files[0].name);
  CHECK_STR (c, "from stdin\n");
  free (c);
}

TEST (avoid_trashing_input_dash_output_name_does_not_match_stdin_by_name)
{
  add_temp_dir (".");
  set_stdin ("z\n");
  capture (stdout, "out");
  struct sortfile files[] = { { "-", NULL } };
  avoid_trashing_input (files, 0, 1, "-");
  CHECK (files[0].temp == NULL);
  CHECK_STR (files[0].name, "-");
  CHECK_INT (temp_count (), 0);
}

TEST (avoid_trashing_input_leaves_distinct_and_missing_files)
{
  add_temp_dir (".");
  write_file ("a", "1\n", 0644);
  capture (stdout, "out");
  struct sortfile files[] = { { "a", NULL }, { "missing", NULL } };
  avoid_trashing_input (files, 0, 2, NULL);
  CHECK (files[0].temp == NULL && files[1].temp == NULL);
  CHECK_INT (temp_count (), 0);
  CHECK_INT (sort_files_in ("."), 0);
}

TEST (avoid_trashing_input_skips_the_leading_temps)
{
  add_temp_dir (".");
  write_file ("in", "k\n", 0644);
  check_output ("in");
  struct sortfile files[] = { { "in", NULL }, { "in", NULL } };
  avoid_trashing_input (files, 1, 2, "in");
  CHECK (files[0].temp == NULL);
  CHECK_STR (files[0].name, "in");
  CHECK (files[1].temp != NULL);
}

TEST (avoid_trashing_input_stops_when_stdout_status_is_unknown)
{
  add_temp_dir (".");
  write_file ("a", "", 0644);
  write_file ("b", "", 0644);
  close (1);
  struct sortfile files[] = { { "a", NULL }, { "b", NULL } };
  /* "b" matches by name, but the loop has already stopped at "a".  */
  avoid_trashing_input (files, 0, 2, "b");
  CHECK (files[1].temp == NULL);
  CHECK_INT (temp_count (), 0);
}

TEST (avoid_trashing_input_by_name_needs_no_stdout_status)
{
  add_temp_dir (".");
  write_file ("b", "v\n", 0644);
  close (1);
  struct sortfile files[] = { { "b", NULL } };
  avoid_trashing_input (files, 0, 1, "b");
  CHECK (files[0].temp != NULL);
}

TEST (avoid_trashing_input_temp_creation_failure_dies)
{
  add_temp_dir ("nodir");
  write_file ("in", "a\n", 0644);
  check_output ("in");
  struct sortfile files[] = { { "in", NULL } };
  CHECK_EXITS (SORT_FAILURE, (io_err (), avoid_trashing_input (files, 0, 1, "in")));
  CHECK_ERR ("sort: cannot create temporary file in 'nodir': No such file or directory\n");
}

/* ---- added by the independent check of this area ---- */

TEST (stream_open_with_stdin_closed_still_reads_the_file)
{
  /* Whatever descriptor the file gets (fd 0 here, see the XFAIL above),
     stream_open returns a stream on it.  */
  write_file ("in", "data\n", 0644);
  close (STDIN_FILENO);
  FILE *fp = stream_open ("in", "r");
  CHECK (fp);
  CHECK (fp != stdin);
  CHECK (!have_read_stdin);
  char buf[16];
  CHECK (fgets (buf, sizeof buf, fp));
  CHECK_STR (buf, "data\n");
}

TEST (xfclose_stdin_keeps_buffered_input_and_the_file_offset)
{
  /* stdin is only clearerr'd: not flushed (which would seek the descriptor
     back to the logical position) and not closed.  */
  set_stdin ("abc\n");
  CHECK_INT (fileno (stdin), STDIN_FILENO);
  CHECK (getchar () == 'a');
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 4);
  xfclose (stdin, "-");
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 4);
  CHECK (getchar () == 'b');
}

TEST (check_inputs_checks_the_files_after_a_dash)
{
  write_file ("a", "", 0644);
  char *files[] = { (char *) "-", (char *) "a", (char *) "missing" };
  CHECK_EXITS (SORT_FAILURE, (io_err (), check_inputs (files, 3)));
  CHECK_ERR ("sort: cannot read: missing: No such file or directory\n");
}

TEST (check_output_with_stdin_closed_moves_the_file_to_fd_1)
{
  /* open() returns fd 0 here; it is moved to stdout and fd 0 is closed.  */
  capture (stdout, "old");
  close (STDIN_FILENO);
  check_output ("out");
  CHECK (!fd_is_open (STDIN_FILENO));
  struct stat a, b;
  CHECK_INT (fstat (1, &a), 0);
  CHECK_INT (stat ("out", &b), 0);
  CHECK (psame_inode (&a, &b));
  CHECK (!fd_cloexec (1));
}

TEST (check_output_landing_on_fd_1_keeps_close_on_exec)
{
  /* With stdout closed the file is opened (O_CLOEXEC) directly as fd 1 and
     move_fd has nothing to do, so fd 1 stays close-on-exec.  */
  close (1);
  check_output ("out");
  CHECK (fd_cloexec (1));
}
