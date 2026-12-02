/* sort.c --compress-program process layer: proctab_hasher,
   proctab_comparator, reap, register_proc, delete_proc, wait_proc,
   reap_exited, reap_some, reap_all, get_resolved_compress_program,
   posix_spawn_file_actions_move_fd, pipe_child, and the compressed paths of
   maybe_create_temp, open_temp, zaptemp and open_input_files.  Real
   compressors (gzip, and shell scripts that record how they were run) are
   used; failures that need a broken system are in test_sort_inject.c.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_io_util.h"

SIGNATURE (proctab_hasher, size_t, void const *, size_t);
SIGNATURE (proctab_comparator, bool, void const *, void const *);
SIGNATURE (reap, pid_t, pid_t);
SIGNATURE (register_proc, void, struct tempnode *);
SIGNATURE (delete_proc, bool, pid_t);
SIGNATURE (wait_proc, void, pid_t);
SIGNATURE (reap_exited, void, void);
SIGNATURE (reap_some, void, void);
SIGNATURE (reap_all, void, void);
SIGNATURE (get_resolved_compress_program, char const *, void);
SIGNATURE (posix_spawn_file_actions_move_fd, int, posix_spawn_file_actions_t *, int, int);
SIGNATURE (pipe_child, int, pid_t *, int *, int, bool, size_t);
SIGNATURE (maybe_create_temp, struct tempnode *, FILE **, bool);
SIGNATURE (open_temp, FILE *, struct tempnode *);
SIGNATURE (zaptemp, void, char const *);
SIGNATURE (open_input_files, size_t, struct sortfile *, size_t, FILE ***);

static void
use_path (void)
{
  setenv ("PATH", "/usr/bin:/bin", 1);
}

/* Whether child P can still be waited for (it was not reaped).  */
static bool
unreaped (pid_t p)
{
  siginfo_t si;
  si.si_pid = 0;
  return waitid (P_PID, p, &si, WEXITED | WNOHANG | WNOWAIT) == 0;
}

static char *
slurp (FILE *fp)
{
  static char buf[65536];
  size_t n = fread (buf, 1, sizeof buf - 1, fp);
  buf[n] = '\0';
  return buf;
}

static bool
is_gzip (char const *name)
{
  int fd = open (name, O_RDONLY);
  unsigned char m[2] = { 0, 0 };
  bool ok = fd >= 0 && read (fd, m, 2) == 2 && m[0] == 0x1f && m[1] == 0x8b;
  if (fd >= 0)
    close (fd);
  return ok;
}

/* ---- proctab_hasher / proctab_comparator ---- */

TEST (proctab_hasher_is_pid_modulo_size)
{
  struct tempnode n;
  n.pid = 100;
  CHECK_INT (proctab_hasher (&n, 47), 100 % 47);
  n.pid = 47;
  CHECK_INT (proctab_hasher (&n, 47), 0);
  n.pid = 1;
  CHECK_INT (proctab_hasher (&n, 1), 0);
  CHECK_INT (proctab_hasher (&n, 2), 1);
  n.pid = 2147483647;
  CHECK_INT (proctab_hasher (&n, 1000), 647);
}

TEST (proctab_comparator_compares_pids_only)
{
  struct tempnode *a = new_node ("a", 5), *b = new_node ("b", 5), *c = new_node ("a", 6);
  a->state = UNREAPED;
  b->state = REAPED;
  CHECK (proctab_comparator (a, b));
  CHECK (proctab_comparator (b, a));
  CHECK (!proctab_comparator (a, c));
  CHECK (proctab_comparator (a, a));
}

/* ---- register_proc / delete_proc ---- */

TEST (register_proc_creates_the_table_and_marks_unreaped)
{
  CHECK (proctab == NULL);
  struct tempnode *n = new_node ("t", 1234);
  register_proc (n);
  CHECK (proctab != NULL);
  CHECK_INT (n->state, UNREAPED);
  struct tempnode key;
  key.pid = 1234;
  CHECK (hash_lookup (proctab, &key) == n);
  CHECK_INT (hash_get_n_entries (proctab), 1);
  /* register_proc does not count processes; pipe_child does.  */
  CHECK_INT (nprocs, 0);
}

TEST (register_proc_reuses_the_table)
{
  register_proc (new_node ("a", 10));
  Hash_table *t = proctab;
  register_proc (new_node ("b", 57));
  CHECK (proctab == t);
  CHECK_INT (hash_get_n_entries (proctab), 2);
  for (int i = 0; i < 200; i++)
    register_proc (new_node ("c", 1000 + i));
  CHECK_INT (hash_get_n_entries (proctab), 202);
}

TEST (register_proc_same_pid_keeps_the_first_entry)
{
  struct tempnode *a = new_node ("a", 77), *b = new_node ("b", 77);
  register_proc (a);
  register_proc (b);
  CHECK_INT (hash_get_n_entries (proctab), 1);
  CHECK_INT (b->state, UNREAPED);
  struct tempnode key;
  key.pid = 77;
  CHECK (hash_lookup (proctab, &key) == a);
}

TEST (delete_proc_removes_and_marks_reaped)
{
  struct tempnode *a = new_node ("a", 31), *b = new_node ("b", 32);
  register_proc (a);
  register_proc (b);
  CHECK (delete_proc (31));
  CHECK_INT (a->state, REAPED);
  CHECK_INT (b->state, UNREAPED);
  CHECK_INT (hash_get_n_entries (proctab), 1);
  CHECK (!delete_proc (31));
  CHECK (!delete_proc (99));
  CHECK (delete_proc (32));
  CHECK_INT (hash_get_n_entries (proctab), 0);
}

/* ---- reap ---- */

TEST (reap_pid_waits_and_counts_down)
{
  compress_program = "gzip";
  pid_t p = spawn_exiting (0, 50);
  nprocs = 1;
  CHECK_INT (reap (p), p);
  CHECK_INT (nprocs, 0);
  CHECK (!unreaped (p));
}

TEST (reap_pid_does_not_consult_the_table)
{
  compress_program = "gzip";
  pid_t p = spawn_exiting (0, 0);
  struct tempnode *n = track_child (p);
  CHECK_INT (reap (p), p);
  CHECK_INT (nprocs, 0);
  /* The caller is expected to have removed it already.  */
  CHECK_INT (n->state, UNREAPED);
  CHECK_INT (hash_get_n_entries (proctab), 1);
}

TEST (reap_pid_nonzero_exit_dies)
{
  compress_program = "gzip";
  /* The child must be the waiting process's own, so it is made inside the
     process CHECK_EXITS forks.  */
  CHECK_EXITS (SORT_FAILURE, (io_err (), nprocs = 1, reap (spawn_exiting (1, 0))));
  CHECK_ERR ("sort: 'gzip' [-d] terminated abnormally\n");
}

TEST (reap_pid_killed_child_dies)
{
  compress_program = "my zip";
  CHECK_EXITS (SORT_FAILURE, (io_err (), nprocs = 1, reap (spawn_exiting (-SIGKILL, 0))));
  CHECK_ERR ("sort: 'my zip' [-d] terminated abnormally\n");
}

TEST (reap_pid_not_a_child_dies)
{
  compress_program = "xz";
  CHECK_EXITS (SORT_FAILURE, (io_err (), reap (getppid ())));
  CHECK_ERR ("sort: waiting for 'xz' [-d]: No child processes\n");
}

TEST (reap_zero_with_nothing_exited_returns_zero)
{
  compress_program = "gzip";
  pid_t p = spawn_exiting (0, 300);
  track_child (p);
  CHECK_INT (reap (0), 0);
  CHECK_INT (nprocs, 1);
  waitpid (p, NULL, 0);
}

TEST (reap_zero_with_no_children_dies)
{
  compress_program = "gzip";
  CHECK_EXITS (SORT_FAILURE, (io_err (), reap (0)));
  CHECK_ERR ("sort: waiting for 'gzip' [-d]: No child processes\n");
}

TEST (reap_zero_reaps_an_exited_registered_child)
{
  compress_program = "gzip";
  pid_t p = spawn_exiting (0, 0);
  struct tempnode *n = track_child (p);
  wait_exited (p);
  CHECK_INT (reap (0), p);
  CHECK_INT (nprocs, 0);
  CHECK_INT (n->state, REAPED);
  CHECK_INT (hash_get_n_entries (proctab), 0);
}

TEST (reap_zero_registered_child_failure_dies)
{
  compress_program = "gzip";
  CHECK_EXITS (SORT_FAILURE, (io_err (), ({ pid_t p = spawn_exiting (2, 0);
                                            track_child (p); wait_exited (p); }),
                              reap (0)));
  CHECK_ERR ("sort: 'gzip' [-d] terminated abnormally\n");
}

TEST (reap_zero_ignores_an_unregistered_child)
{
  compress_program = "gzip";
  register_proc (new_node ("x", 1));
  pid_t p = spawn_exiting (3, 0);
  wait_exited (p);
  nprocs = 1;
  /* Reaped, but neither checked nor counted.  */
  CHECK_INT (reap (0), p);
  CHECK_INT (nprocs, 1);
  CHECK (!unreaped (p));
}

TEST (reap_minus_one_blocks_for_a_child)
{
  compress_program = "gzip";
  pid_t p = spawn_exiting (0, 100);
  struct tempnode *n = track_child (p);
  CHECK_INT (reap (-1), p);
  CHECK_INT (nprocs, 0);
  CHECK_INT (n->state, REAPED);
}

/* ---- wait_proc ---- */

TEST (wait_proc_waits_for_a_registered_child)
{
  compress_program = "gzip";
  pid_t p = spawn_exiting (0, 100);
  struct tempnode *n = track_child (p);
  wait_proc (p);
  CHECK_INT (n->state, REAPED);
  CHECK_INT (nprocs, 0);
  CHECK (!unreaped (p));
}

TEST (wait_proc_ignores_an_unregistered_pid)
{
  compress_program = "gzip";
  register_proc (new_node ("x", 1));
  pid_t p = spawn_exiting (0, 0);
  wait_exited (p);
  nprocs = 1;
  wait_proc (p);
  CHECK_INT (nprocs, 1);
  CHECK (unreaped (p));
}

TEST (wait_proc_failed_child_dies)
{
  compress_program = "bzip2";
  CHECK_EXITS (SORT_FAILURE, (io_err (), ({ pid_t p = spawn_exiting (1, 0);
                                            track_child (p); wait_proc (p); })));
  CHECK_ERR ("sort: 'bzip2' [-d] terminated abnormally\n");
}

/* ---- reap_exited / reap_some / reap_all ---- */

TEST (reap_exited_with_no_processes_does_not_wait)
{
  pid_t p = spawn_exiting (0, 0);
  wait_exited (p);
  reap_exited ();
  CHECK (unreaped (p));
}

TEST (reap_exited_reaps_every_exited_child)
{
  compress_program = "gzip";
  pid_t a = spawn_exiting (0, 0), b = spawn_exiting (0, 0);
  struct tempnode *na = track_child (a), *nb = track_child (b);
  wait_exited (a);
  wait_exited (b);
  reap_exited ();
  CHECK_INT (nprocs, 0);
  CHECK_INT (na->state, REAPED);
  CHECK_INT (nb->state, REAPED);
}

TEST (reap_exited_leaves_running_children)
{
  compress_program = "gzip";
  pid_t a = spawn_exiting (0, 0), b = spawn_exiting (0, 400);
  struct tempnode *na = track_child (a), *nb = track_child (b);
  wait_exited (a);
  reap_exited ();
  CHECK_INT (nprocs, 1);
  CHECK_INT (na->state, REAPED);
  CHECK_INT (nb->state, UNREAPED);
  waitpid (b, NULL, 0);
}

TEST (reap_exited_counted_but_no_children_dies)
{
  compress_program = "gzip";
  nprocs = 1;
  CHECK_EXITS (SORT_FAILURE, (io_err (), reap_exited ()));
  CHECK_ERR ("sort: waiting for 'gzip' [-d]: No child processes\n");
}

TEST (reap_some_waits_for_one_then_reaps_the_exited)
{
  compress_program = "gzip";
  pid_t a = spawn_exiting (0, 100), b = spawn_exiting (0, 100), c = spawn_exiting (0, 2000);
  struct tempnode *na = track_child (a), *nb = track_child (b), *nc = track_child (c);
  wait_exited (a);
  wait_exited (b);
  reap_some ();
  CHECK_INT (nprocs, 1);
  CHECK_INT (na->state, REAPED);
  CHECK_INT (nb->state, REAPED);
  CHECK_INT (nc->state, UNREAPED);
  kill (c, SIGKILL);
  waitpid (c, NULL, 0);
}

TEST (reap_some_blocks_when_nothing_has_exited)
{
  compress_program = "gzip";
  pid_t a = spawn_exiting (0, 150);
  struct tempnode *na = track_child (a);
  reap_some ();
  CHECK_INT (nprocs, 0);
  CHECK_INT (na->state, REAPED);
}

TEST (reap_all_waits_for_every_child)
{
  compress_program = "gzip";
  pid_t a = spawn_exiting (0, 50), b = spawn_exiting (0, 150);
  struct tempnode *na = track_child (a), *nb = track_child (b);
  reap_all ();
  CHECK_INT (nprocs, 0);
  CHECK_INT (na->state, REAPED);
  CHECK_INT (nb->state, REAPED);
  CHECK (!unreaped (a) && !unreaped (b));
}

TEST (reap_all_with_no_processes_returns)
{
  pid_t p = spawn_exiting (0, 0);
  wait_exited (p);
  reap_all ();
  CHECK (unreaped (p));
}

TEST (reap_all_failed_child_dies)
{
  compress_program = "gzip";
  CHECK_EXITS (SORT_FAILURE, (io_err (), track_child (spawn_exiting (0, 0)),
                              track_child (spawn_exiting (4, 50)), reap_all ()));
  CHECK_ERR ("sort: 'gzip' [-d] terminated abnormally\n");
}

/* ---- get_resolved_compress_program ---- */

TEST (get_resolved_compress_program_searches_path)
{
  use_path ();
  compress_program = "gzip";
  char const *r = get_resolved_compress_program ();
  CHECK (r);
  CHECK_STR (r, "/usr/bin/gzip");
}

TEST (get_resolved_compress_program_uses_path_order)
{
  make_dir ("bin", 0755);
  write_script ("bin/gzip", "exit 0");
  char path[4200], cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (path, sizeof path, "%s/bin:/usr/bin:/bin", cwd);
  setenv ("PATH", path, 1);
  compress_program = "gzip";
  char want[4200];
  snprintf (want, sizeof want, "%s/bin/gzip", cwd);
  CHECK_STR (get_resolved_compress_program (), want);
}

TEST (get_resolved_compress_program_skips_non_executables_in_path)
{
  make_dir ("bin", 0755);
  write_file ("bin/gzip", "not a program", 0644);
  char path[4200], cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (path, sizeof path, "%s/bin:/usr/bin", cwd);
  setenv ("PATH", path, 1);
  compress_program = "gzip";
  CHECK_STR (get_resolved_compress_program (), "/usr/bin/gzip");
}

TEST (get_resolved_compress_program_name_with_slash_is_used_as_is)
{
  use_path ();
  write_script ("comp", "cat");
  compress_program = "./comp";
  CHECK_STR (get_resolved_compress_program (), "./comp");
}

TEST (get_resolved_compress_program_missing_returns_null_enoent)
{
  use_path ();
  compress_program = "no-such-compressor";
  errno = 0;
  CHECK (get_resolved_compress_program () == NULL);
  CHECK_ERRNO (ENOENT);
  compress_program = "./missing";
  errno = 0;
  CHECK (get_resolved_compress_program () == NULL);
  CHECK_ERRNO (ENOENT);
}

TEST (get_resolved_compress_program_not_executable_with_slash_is_eacces)
{
  if (geteuid () == 0)
    SKIP ("root's access check accepts some mode-644 files");
  use_path ();
  write_file ("plain", "x", 0644);
  compress_program = "./plain";
  errno = 0;
  CHECK (get_resolved_compress_program () == NULL);
  CHECK_ERRNO (EACCES);
}

TEST (get_resolved_compress_program_caches_a_success)
{
  use_path ();
  compress_program = "gzip";
  char const *first = get_resolved_compress_program ();
  CHECK (first);
  compress_program = "xz";
  CHECK (get_resolved_compress_program () == first);
  CHECK_STR (get_resolved_compress_program (), "/usr/bin/gzip");
}

TEST (get_resolved_compress_program_does_not_cache_a_failure)
{
  use_path ();
  compress_program = "no-such-compressor";
  CHECK (get_resolved_compress_program () == NULL);
  compress_program = "cat";
  CHECK_STR (get_resolved_compress_program (), "/usr/bin/cat");
}

TEST (get_resolved_compress_program_without_path_variable)
{
  unsetenv ("PATH");
  compress_program = "no-such-compressor";
  errno = 0;
  CHECK (get_resolved_compress_program () == NULL);
  CHECK_ERRNO (ENOENT);
}

TEST (get_resolved_compress_program_empty_path_entry_is_the_current_dir)
{
  write_script ("comp", "cat");
  setenv ("PATH", "/nonexistent:", 1);
  compress_program = "comp";
  char const *r = get_resolved_compress_program ();
  CHECK (r);
  CHECK (strcmp (r, "comp") == 0 || strcmp (r, "./comp") == 0);
}

/* ---- posix_spawn_file_actions_move_fd ---- */

/* Spawn sh -c SCRIPT with ACTIONS; return its exit status.  */
static int
spawn_sh (posix_spawn_file_actions_t *actions, char const *script)
{
  pid_t p;
  char *argv[] = { (char *) "sh", (char *) "-c", (char *) script, NULL };
  int r = posix_spawn (&p, "/bin/sh", actions, NULL, argv, environ);
  if (r)
    UNIT_FAIL ("posix_spawn: %s", strerror (r));
  int st;
  waitpid (p, &st, 0);
  return WIFEXITED (st) ? WEXITSTATUS (st) : 128;
}

TEST (posix_spawn_file_actions_move_fd_moves_in_the_child)
{
  int fd = open ("f", O_WRONLY | O_CREAT, 0644);
  CHECK (fd >= 3 && fd != 9);
  posix_spawn_file_actions_t a;
  CHECK_INT (posix_spawn_file_actions_init (&a), 0);
  CHECK_INT (posix_spawn_file_actions_move_fd (&a, fd, 9), 0);
  char script[200];
  snprintf (script, sizeof script,
            "[ -e /proc/self/fd/9 ] || exit 1; [ -e /proc/self/fd/%d ] && exit 2; "
            "echo moved >&9", fd);
  CHECK_INT (spawn_sh (&a, script), 0);
  posix_spawn_file_actions_destroy (&a);
  /* The parent's descriptors are untouched.  */
  CHECK (fd_is_open (fd));
  CHECK (!fd_is_open (9));
  char *c = read_file ("f");
  CHECK_STR (c, "moved\n");
  free (c);
}

TEST (posix_spawn_file_actions_move_fd_clears_cloexec_on_the_target)
{
  int fd = open ("f", O_WRONLY | O_CREAT | O_CLOEXEC, 0644);
  posix_spawn_file_actions_t a;
  posix_spawn_file_actions_init (&a);
  CHECK_INT (posix_spawn_file_actions_move_fd (&a, fd, 8), 0);
  CHECK_INT (spawn_sh (&a, "echo x >&8"), 0);
  posix_spawn_file_actions_destroy (&a);
  char *c = read_file ("f");
  CHECK_STR (c, "x\n");
  free (c);
}

TEST (posix_spawn_file_actions_move_fd_same_fd_adds_nothing)
{
  int fd = open ("f", O_WRONLY | O_CREAT, 0644);
  posix_spawn_file_actions_t a;
  posix_spawn_file_actions_init (&a);
  CHECK_INT (posix_spawn_file_actions_move_fd (&a, fd, fd), 0);
  char script[100];
  snprintf (script, sizeof script, "echo same >&%d", fd);
  CHECK_INT (spawn_sh (&a, script), 0);
  posix_spawn_file_actions_destroy (&a);
  char *c = read_file ("f");
  CHECK_STR (c, "same\n");
  free (c);
  /* Even invalid descriptors are accepted when they are equal.  */
  posix_spawn_file_actions_init (&a);
  CHECK_INT (posix_spawn_file_actions_move_fd (&a, -1, -1), 0);
  posix_spawn_file_actions_destroy (&a);
}

TEST (posix_spawn_file_actions_move_fd_bad_descriptor_is_ebadf)
{
  posix_spawn_file_actions_t a;
  posix_spawn_file_actions_init (&a);
  CHECK_INT (posix_spawn_file_actions_move_fd (&a, -1, 3), EBADF);
  CHECK_INT (posix_spawn_file_actions_move_fd (&a, 3, -1), EBADF);
  struct rlimit rl;
  getrlimit (RLIMIT_NOFILE, &rl);
  CHECK_INT (posix_spawn_file_actions_move_fd (&a, 3, (int) rl.rlim_cur), EBADF);
  posix_spawn_file_actions_destroy (&a);
}

/* ---- pipe_child ---- */

TEST (pipe_child_compresses_through_a_pipe)
{
  use_path ();
  compress_program = "gzip";
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  int before = count_open_fds ();
  pid_t pid = 0;
  int fds[2] = { -1, -1 };
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 4), 0);
  CHECK (pid > 0);
  CHECK_INT (nprocs, 1);
  CHECK (fd_cloexec (fds[0]) && fd_cloexec (fds[1]));
  CHECK_INT (count_open_fds (), before + 2);
  close (fds[0]);
  close (tempfd);
  write_all (fds[1], "hello\nworld\n");
  close (fds[1]);
  int st;
  CHECK_INT (waitpid (pid, &st, 0), pid);
  CHECK (WIFEXITED (st) && WEXITSTATUS (st) == 0);
  CHECK (is_gzip ("t"));

  /* And back.  */
  tempfd = open ("t", O_RDONLY);
  CHECK_INT (pipe_child (&pid, fds, tempfd, true, 9), 0);
  CHECK_INT (nprocs, 2);
  close (fds[1]);
  close (tempfd);
  FILE *fp = fdopen (fds[0], "r");
  CHECK_STR (slurp (fp), "hello\nworld\n");
  fclose (fp);
  CHECK_INT (waitpid (pid, &st, 0), pid);
  CHECK (WIFEXITED (st) && WEXITSTATUS (st) == 0);
}

/* A compressor that records its arguments and descriptors, then copies.  */
static void
recorder (void)
{
  write_script ("rec", "echo \"$#:$*\" >> args; "
                "for f in 0 1 2 3 4 5 6 7 8 9; do [ -e /proc/$$/fd/$f ] && printf %s $f; done >> args; "
                "echo >> args; cat");
}

TEST (pipe_child_runs_the_program_with_and_without_d)
{
  use_path ();
  recorder ();
  compress_program = "./rec";
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 1), 0);
  close (fds[0]);
  close (tempfd);
  write_all (fds[1], "plain\n");
  close (fds[1]);
  waitpid (pid, NULL, 0);
  char *c = read_file ("t");
  CHECK_STR (c, "plain\n");
  free (c);

  tempfd = open ("t", O_RDONLY);
  CHECK_INT (pipe_child (&pid, fds, tempfd, true, 1), 0);
  close (fds[1]);
  close (tempfd);
  FILE *fp = fdopen (fds[0], "r");
  CHECK_STR (slurp (fp), "plain\n");
  fclose (fp);
  waitpid (pid, NULL, 0);
  /* Only stdin, stdout and stderr reach the program.  */
  c = read_file ("args");
  CHECK_STR (c, "0:\n012\n1:-d\n012\n");
  free (c);
}

TEST (pipe_child_missing_program_returns_enoent)
{
  use_path ();
  compress_program = "no-such-compressor";
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  int before = count_open_fds ();
  pid_t pid = -7;
  int fds[2] = { -3, -3 };
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 4), ENOENT);
  CHECK_INT (pid, -7);
  CHECK_INT (fds[0], -3);
  CHECK_INT (nprocs, 0);
  CHECK_INT (count_open_fds (), before);
}

TEST (pipe_child_spawn_failure_closes_the_pipe)
{
  use_path ();
  write_file ("bad", "#!/nonexistent/interpreter\n", 0755);
  compress_program = "./bad";
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  int before = count_open_fds ();
  pid_t pid;
  int fds[2];
  int r = pipe_child (&pid, fds, tempfd, false, 4);
  CHECK_INT (r, ENOENT);
  CHECK_INT (nprocs, 0);
  CHECK_INT (count_open_fds (), before);
  CHECK (fd_is_open (tempfd));
}

TEST (pipe_child_reaps_when_too_many_processes_run)
{
  use_path ();
  compress_program = "gzip";
  nmerge = 1;
  pid_t a = spawn_exiting (0, 0), b = spawn_exiting (0, 0), c = spawn_exiting (0, 0);
  struct tempnode *na = track_child (a), *nb = track_child (b), *nc = track_child (c);
  wait_exited (a);
  wait_exited (b);
  wait_exited (c);
  /* nmerge + 1 < nprocs: 2 < 3.  */
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 4), 0);
  CHECK_INT (nprocs, 1);
  CHECK_INT (na->state, REAPED);
  CHECK_INT (nb->state, REAPED);
  CHECK_INT (nc->state, REAPED);
  close (fds[1]);
  close (fds[0]);
  waitpid (pid, NULL, 0);
}

TEST (pipe_child_does_not_reap_at_the_limit)
{
  use_path ();
  compress_program = "gzip";
  nmerge = 1;
  pid_t a = spawn_exiting (0, 0), b = spawn_exiting (0, 0);
  struct tempnode *na = track_child (a), *nb = track_child (b);
  wait_exited (a);
  wait_exited (b);
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 4), 0);
  CHECK_INT (nprocs, 3);
  CHECK_INT (na->state, UNREAPED);
  CHECK_INT (nb->state, UNREAPED);
  close (fds[1]);
  close (fds[0]);
  waitpid (pid, NULL, 0);
}

TEST (pipe_child_hides_temp_files_from_the_child)
{
  /* temphead is NULL while spawning and restored after.  */
  use_path ();
  add_temp_dir (".");
  int t;
  struct tempnode *n = create_temp_file (&t, false);
  compress_program = "gzip";
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, t, false, 1), 0);
  CHECK (temphead == n);
  close (fds[0]);
  close (fds[1]);
  waitpid (pid, NULL, 0);
}

TEST (pipe_child_pipe_failure_returns_emfile)
{
  use_path ();
  compress_program = "gzip";
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  limit_fds (max_open_fd () + 2);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 4), EMFILE);
  CHECK_INT (nprocs, 0);
  unlimit_fds ();
}

/* ---- maybe_create_temp with a compressor ---- */

TEST (maybe_create_temp_starts_the_compressor)
{
  use_path ();
  add_temp_dir (".");
  compress_program = "gzip";
  int before = count_open_fds ();
  FILE *fp;
  struct tempnode *n = maybe_create_temp (&fp, false);
  CHECK (n && fp);
  CHECK_INT (n->state, UNREAPED);
  CHECK (n->pid > 0);
  CHECK_INT (nprocs, 1);
  struct tempnode key;
  key.pid = n->pid;
  CHECK (hash_lookup (proctab, &key) == n);
  /* Only the pipe's write end stays open in sort.  */
  CHECK_INT (count_open_fds (), before + 1);
  fputs ("b\na\n", fp);
  CHECK_INT (fclose (fp), 0);
  wait_proc (n->pid);
  CHECK_INT (n->state, REAPED);
  CHECK_INT (nprocs, 0);
  CHECK (is_gzip (n->name));
}

TEST (maybe_create_temp_warns_once_per_distinct_failure)
{
  if (geteuid () == 0)
    SKIP ("root's access check accepts some mode-644 files");
  use_path ();
  add_temp_dir (".");
  write_file ("plain", "", 0644);
  capture (stderr, "err");
  compress_program = "no-such-compressor";
  FILE *fp;
  struct tempnode *a = maybe_create_temp (&fp, false);
  CHECK_INT (a->state, UNCOMPRESSED);
  fputs ("raw\n", fp);
  fclose (fp);
  char *c = read_file (a->name);
  CHECK_STR (c, "raw\n");
  free (c);
  maybe_create_temp (&fp, false);
  fclose (fp);
  CHECK_ERR ("sort: could not run compress program 'no-such-compressor': "
             "No such file or directory\n");
  /* A different failure is reported again.  */
  compress_program = "./plain";
  maybe_create_temp (&fp, false);
  fclose (fp);
  CHECK_ERR ("sort: could not run compress program 'no-such-compressor': "
             "No such file or directory\n"
             "sort: could not run compress program './plain': Permission denied\n");
  CHECK_INT (nprocs, 0);
  CHECK (proctab == NULL);
}

TEST (maybe_create_temp_warns_again_after_a_success)
{
  use_path ();
  add_temp_dir (".");
  capture (stderr, "err");
  compress_program = "no-such-compressor";
  FILE *fp;
  maybe_create_temp (&fp, false);
  fclose (fp);
  compress_program = "gzip";
  struct tempnode *ok = maybe_create_temp (&fp, false);
  CHECK_INT (ok->state, UNREAPED);
  fclose (fp);
  wait_proc (ok->pid);
  /* get_resolved_compress_program caches "gzip", so make spawning fail
     another way: the descriptor limit (pipe2 fails with EMFILE).  */
  int t2 = max_open_fd ();
  limit_fds (t2 + 2);
  maybe_create_temp (&fp, false);
  limit_fds (t2 + 64);
  CHECK_ERR ("sort: could not run compress program 'no-such-compressor': "
             "No such file or directory\n"
             "sort: could not run compress program 'gzip': Too many open files\n");
  unlimit_fds ();
}

TEST (maybe_create_temp_survive_with_compressor_and_no_fds)
{
  use_path ();
  add_temp_dir (".");
  compress_program = "gzip";
  limit_fds (max_open_fd () + 1);
  FILE *fp;
  CHECK (maybe_create_temp (&fp, true) == NULL);
  CHECK_INT (nprocs, 0);
  unlimit_fds ();
}

/* ---- open_temp ---- */

/* A compressed temp file holding TEXT, its compressor already finished
   (state UNREAPED until someone waits).  */
static struct tempnode *
compressed_temp (char const *text)
{
  use_path ();
  add_temp_dir (".");
  compress_program = "gzip";
  FILE *fp;
  struct tempnode *n = maybe_create_temp (&fp, false);
  fputs (text, fp);
  fclose (fp);
  return n;
}

TEST (open_temp_decompresses)
{
  struct tempnode *n = compressed_temp ("one\ntwo\n");
  pid_t compressor = n->pid;
  int before = count_open_fds ();
  FILE *fp = open_temp (n);
  CHECK (fp);
  /* It waited for the compressor, then registered the decompressor.  */
  CHECK (!unreaped (compressor));
  CHECK (n->pid != compressor);
  CHECK_INT (n->state, UNREAPED);
  CHECK_INT (nprocs, 1);
  CHECK_INT (count_open_fds (), before + 1);
  CHECK_STR (slurp (fp), "one\ntwo\n");
  fclose (fp);
  wait_proc (n->pid);
  CHECK_INT (nprocs, 0);
}

TEST (open_temp_already_reaped_compressor)
{
  struct tempnode *n = compressed_temp ("x\n");
  wait_proc (n->pid);
  CHECK_INT (n->state, REAPED);
  FILE *fp = open_temp (n);
  CHECK (fp);
  CHECK_STR (slurp (fp), "x\n");
  fclose (fp);
}

TEST (open_temp_missing_file_returns_null)
{
  struct tempnode *n = compressed_temp ("x\n");
  wait_proc (n->pid);
  unlink (n->name);
  errno = 0;
  CHECK (open_temp (n) == NULL);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (nprocs, 0);
  CHECK_INT (n->state, REAPED);
}

TEST (open_temp_descriptor_exhaustion_returns_null_emfile)
{
  struct tempnode *n = compressed_temp ("x\n");
  wait_proc (n->pid);
  int before = count_open_fds ();
  /* Room for the temp file but not for the pipe.  */
  limit_fds (max_open_fd () + 2);
  errno = 0;
  CHECK (open_temp (n) == NULL);
  CHECK_ERRNO (EMFILE);
  CHECK_INT (count_open_fds (), before);
  CHECK_INT (nprocs, 0);
  unlimit_fds ();
}

TEST (open_temp_other_spawn_failure_dies)
{
  use_path ();
  write_file ("sortZ", "data", 0600);
  struct tempnode *n = new_node ("sortZ", 0);
  n->state = REAPED;
  compress_program = "no-such-compressor";
  CHECK_EXITS (SORT_FAILURE, (io_err (), open_temp (n)));
  CHECK_ERR ("sort: could not run compress program 'no-such-compressor' -d: "
             "No such file or directory\n");
}

TEST (open_temp_failing_decompressor_is_seen_when_reaped)
{
  use_path ();
  write_file ("sortZ", "not gzip data", 0600);
  struct tempnode *n = new_node ("sortZ", 0);
  n->state = REAPED;
  compress_program = "gzip";
  CHECK_EXITS (SORT_FAILURE, (io_err (), ({ FILE *fp = open_temp (n);
                                            slurp (fp); fclose (fp); wait_proc (n->pid); })));
  /* gzip's own complaint comes first (it shares sort's stderr).  */
  CHECK_ERR ("\ngzip: stdin: not in gzip format\n"
             "sort: 'gzip' [-d] terminated abnormally\n");
}

/* ---- zaptemp / open_input_files with compressed temps ---- */

TEST (zaptemp_waits_for_the_compressor_first)
{
  struct tempnode *n = compressed_temp ("z\n");
  pid_t p = n->pid;
  char name[64];
  snprintf (name, sizeof name, "%s", n->name);
  CHECK_INT (nprocs, 1);
  zaptemp (n->name);
  CHECK_INT (nprocs, 0);
  CHECK (!unreaped (p));
  CHECK (!exists (name));
  CHECK (temphead == NULL);
}

TEST (open_input_files_decompresses_temps)
{
  struct tempnode *t = compressed_temp ("c\n");
  write_file ("plain", "p\n", 0644);
  struct sortfile files[] = { { t->name, t }, { "plain", NULL } };
  FILE **fps;
  CHECK_INT (open_input_files (files, 2, &fps), 2);
  CHECK_STR (slurp (fps[0]), "c\n");
  CHECK_STR (slurp (fps[1]), "p\n");
}

TEST (open_input_files_stops_when_a_temp_cannot_be_opened)
{
  struct tempnode *t = compressed_temp ("c\n");
  wait_proc (t->pid);
  write_file ("plain", "p\n", 0644);
  struct sortfile files[] = { { "plain", NULL }, { t->name, t } };
  FILE **fps;
  limit_fds (max_open_fd () + 2);
  CHECK_INT (open_input_files (files, 2, &fps), 1);
  CHECK_ERRNO (EMFILE);
  unlimit_fds ();
}

/* ---- added by the independent check of this area ---- */

TEST (register_proc_table_starts_at_the_initial_size)
{
  register_proc (new_node ("a", 10));
  Hash_table *ref = hash_initialize (47, NULL, proctab_hasher, proctab_comparator, NULL);
  CHECK (ref);
  CHECK_INT (hash_get_n_buckets (proctab), hash_get_n_buckets (ref));
  hash_free (ref);
}

TEST (reap_minus_one_waits_for_a_child_in_another_process_group)
{
  /* waitpid (-1): any child, not only those in sort's process group.  */
  compress_program = "gzip";
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      setpgid (0, 0);
      usleep (100 * 1000);
      _exit (0);
    }
  setpgid (p, p);
  struct tempnode *n = track_child (p);
  CHECK_INT (reap (-1), p);
  CHECK_INT (n->state, REAPED);
  CHECK_INT (nprocs, 0);
}

static long
cpu_ms (void)
{
  struct rusage r;
  getrusage (RUSAGE_SELF, &r);
  return (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1000L
         + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1000;
}

TEST (reap_all_blocks_instead_of_polling)
{
  compress_program = "gzip";
  struct tempnode *n = track_child (spawn_exiting (0, 600));
  long before = cpu_ms ();
  reap_all ();
  CHECK_INT (n->state, REAPED);
  CHECK (cpu_ms () - before < 60);
}

TEST (pipe_child_waits_for_a_child_when_too_many_are_running)
{
  /* Over the limit with no child exited yet, pipe_child blocks until one
     exits (reap_some), instead of only collecting exited ones.  */
  use_path ();
  compress_program = "gzip";
  nmerge = 1;
  struct tempnode *n[3];
  for (int i = 0; i < 3; i++)
    n[i] = track_child (spawn_exiting (0, 500));
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 4), 0);
  CHECK (nprocs <= 3);
  CHECK (n[0]->state == REAPED || n[1]->state == REAPED || n[2]->state == REAPED);
  close (fds[1]);
  close (fds[0]);
  waitpid (pid, NULL, 0);
}

TEST (pipe_child_passes_the_environment)
{
  use_path ();
  setenv ("UNIT_MARK", "marked value", 1);
  write_script ("envrec", "printf '%s\\n' \"$UNIT_MARK\" > env.out; cat");
  compress_program = "./envrec";
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 1), 0);
  close (fds[0]);
  close (fds[1]);
  waitpid (pid, NULL, 0);
  char *c = read_file ("env.out");
  CHECK_STR (c, "marked value\n");
  free (c);
}

TEST (pipe_child_runs_the_resolved_program_even_if_path_changes)
{
  use_path ();
  compress_program = "gzip";
  CHECK_STR (get_resolved_compress_program (), "/usr/bin/gzip");
  /* A later PATH that finds another "gzip" first is not looked at again.  */
  make_dir ("bin", 0755);
  write_script ("bin/gzip", "touch fake-ran; cat");
  char path[4200], cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd));
  snprintf (path, sizeof path, "%s/bin:/usr/bin:/bin", cwd);
  setenv ("PATH", path, 1);
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 1), 0);
  close (fds[0]);
  close (tempfd);
  write_all (fds[1], "x\n");
  close (fds[1]);
  waitpid (pid, NULL, 0);
  CHECK (!exists ("fake-ran"));
  CHECK (is_gzip ("t"));
}

TEST (open_input_files_decompresses_a_temp_whose_compressor_was_reaped)
{
  struct tempnode *t = compressed_temp ("r\n");
  wait_proc (t->pid);
  CHECK_INT (t->state, REAPED);
  struct sortfile files[] = { { t->name, t } };
  FILE **fps;
  CHECK_INT (open_input_files (files, 1, &fps), 1);
  CHECK_STR (slurp (fps[0]), "r\n");
  CHECK_INT (t->state, UNREAPED);
}

TEST (open_temp_only_needs_read_permission)
{
  if (geteuid () == 0)
    SKIP ("root can open a mode-400 file for writing");
  struct tempnode *n = compressed_temp ("ro\n");
  wait_proc (n->pid);
  CHECK_INT (chmod (n->name, 0400), 0);
  FILE *fp = open_temp (n);
  CHECK (fp);
  CHECK_STR (slurp (fp), "ro\n");
}

TEST (open_temp_with_stdin_closed_starts_the_decompressor)
{
  /* The temp file is opened as fd 0; open_temp still returns the pipe.  */
  struct tempnode *n = compressed_temp ("x\n");
  wait_proc (n->pid);
  capture (stderr, "err");
  close (STDIN_FILENO);
  FILE *fp = open_temp (n);
  CHECK (fp);
  CHECK_INT (n->state, UNREAPED);
  CHECK_INT (nprocs, 1);
}

TEST_XFAIL (open_temp_with_stdin_closed_decompresses,
            "latent: sort.c:1323 opens the temp file with plain open(), which returns "
            "fd 0 when stdin is closed, and pipe_child's actions close fd 0 before the "
            "(then empty) move to fd 0, so the decompressor's stdin is closed; not "
            "reachable from the command line, where the first input keeps fd 0")
{
  struct tempnode *n = compressed_temp ("x\n");
  wait_proc (n->pid);
  close (STDIN_FILENO);
  FILE *fp = open_temp (n);
  CHECK (fp);
  CHECK_STR (slurp (fp), "x\n");
}

TEST_XFAIL (open_temp_with_stdout_closed_decompresses,
            "sort.c:1323: with stdout closed the temp file is opened as fd 1, and "
            "pipe_child's actions close fd 1 before dup2 (1, 0), so posix_spawnp fails "
            "with EBADF; 'seq 20000 | sort -S 1k --compress-program=gzip >&-' reports "
            "\"could not run compress program 'gzip' -d: Bad file descriptor\" instead "
            "of the write error on standard output")
{
  struct tempnode *n = compressed_temp ("x\n");
  wait_proc (n->pid);
  close (STDOUT_FILENO);
  FILE *fp = open_temp (n);
  CHECK (fp);
  CHECK_STR (slurp (fp), "x\n");
}

TEST (reap_zero_reaps_an_exited_child_in_another_process_group)
{
  /* reap (0) polls with waitpid (-1, WNOHANG): any child, not only those in
     sort's process group.  */
  compress_program = "gzip";
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      setpgid (0, 0);
      _exit (0);
    }
  setpgid (p, p);
  struct tempnode *n = track_child (p);
  wait_exited (p);
  CHECK_INT (reap (0), p);
  CHECK_INT (n->state, REAPED);
  CHECK_INT (nprocs, 0);
}
