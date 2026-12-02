/* sort.c process and temp-file layer with library calls wrapped at compile
   time (this test TU only), to reach failures a normal system does not
   produce on demand: pthread_sigmask failing (cs_enter/cs_leave), the
   process table's allocations failing (register_proc), each posix_spawn
   setup call failing and posix_spawnp returning EAGAIN (pipe_child's retry
   loop with xnanosleep), posix_spawn_file_actions_move_fd's second step
   failing, and fdopen failing (stream_open, maybe_create_temp, open_temp).
   unlink and mkostemp_safer are wrapped only to record whether the caught
   signals were blocked when they ran (the critical sections).
   Every wrapper calls the real function unless told to fail.  */
#define unlink t_unlink
#define mkostemp_safer t_mkostemp_safer
#define pthread_sigmask t_pthread_sigmask
#define hash_initialize t_hash_initialize
#define hash_insert t_hash_insert
#define posix_spawnattr_init t_posix_spawnattr_init
#define posix_spawnattr_setflags t_posix_spawnattr_setflags
#define posix_spawn_file_actions_init t_posix_spawn_file_actions_init
#define posix_spawn_file_actions_addclose t_posix_spawn_file_actions_addclose
#define posix_spawn_file_actions_adddup2 t_posix_spawn_file_actions_adddup2
#define posix_spawnp t_posix_spawnp
#define pipe2_safer t_pipe2_safer
#define xnanosleep t_xnanosleep
#define fdopen t_fdopen
#define main sort_main
#include "sort.c"
#undef main
#undef unlink
#undef mkostemp_safer
#undef pthread_sigmask
#undef hash_initialize
#undef hash_insert
#undef posix_spawnattr_init
#undef posix_spawnattr_setflags
#undef posix_spawn_file_actions_init
#undef posix_spawn_file_actions_addclose
#undef posix_spawn_file_actions_adddup2
#undef posix_spawnp
#undef pipe2_safer
#undef xnanosleep
#undef fdopen
int pthread_sigmask (int, sigset_t const *, sigset_t *);
Hash_table *hash_initialize (size_t, Hash_tuning const *, Hash_hasher,
                             Hash_comparator, Hash_data_freer);
void *hash_insert (Hash_table *, void const *);
int posix_spawnattr_init (posix_spawnattr_t *);
int posix_spawnattr_setflags (posix_spawnattr_t *, short int);
int posix_spawn_file_actions_init (posix_spawn_file_actions_t *);
int posix_spawn_file_actions_addclose (posix_spawn_file_actions_t *, int);
int posix_spawn_file_actions_adddup2 (posix_spawn_file_actions_t *, int, int);
int posix_spawnp (pid_t *, char const *, posix_spawn_file_actions_t const *,
                  posix_spawnattr_t const *, char *const[], char *const[]);
int pipe2_safer (int[2], int);
int xnanosleep (double);
FILE *fdopen (int, char const *);
int mkostemp_safer (char *, int);
int unlink (char const *);
#include "unit.h"
#include "test_io_util.h"

SIGNATURE (cs_enter, void, struct cs_status *);
SIGNATURE (cs_leave, void, struct cs_status const *);
SIGNATURE (register_proc, void, struct tempnode *);
SIGNATURE (posix_spawn_file_actions_move_fd, int, posix_spawn_file_actions_t *, int, int);
SIGNATURE (pipe_child, int, pid_t *, int *, int, bool, size_t);
SIGNATURE (create_temp_file, struct tempnode *, int *, bool);
SIGNATURE (maybe_create_temp, struct tempnode *, FILE **, bool);
SIGNATURE (create_temp, struct tempnode *, FILE **);
SIGNATURE (open_temp, FILE *, struct tempnode *);
SIGNATURE (stream_open, FILE *, char const *, char const *);
SIGNATURE (zaptemp, void, char const *);
SIGNATURE (exit_cleanup, void, void);

/* A wrapped function fails with ERR on calls number AT .. AT+COUNT-1
   (1-based; COUNT < 0 means every call from AT on).  */
struct inject { int at, count, err, calls; };
static struct inject i_sigmask, i_hinit, i_hinsert, i_attr_init, i_setflags,
  i_fa_init, i_addclose, i_adddup2, i_spawnp, i_pipe2, i_fdopen;

static void
arm (struct inject *i, int at, int count, int err)
{
  i->at = at;
  i->count = count;
  i->err = err;
}

static bool
fire (struct inject *i)
{
  i->calls++;
  return i->at && i->calls >= i->at && (i->count < 0 || i->calls < i->at + i->count);
}

int
t_pthread_sigmask (int how, sigset_t const *set, sigset_t *old)
{
  return fire (&i_sigmask) ? i_sigmask.err : pthread_sigmask (how, set, old);
}

Hash_table *
t_hash_initialize (size_t n, Hash_tuning const *t, Hash_hasher h,
                   Hash_comparator c, Hash_data_freer f)
{
  if (fire (&i_hinit))
    return NULL;
  return hash_initialize (n, t, h, c, f);
}

void *
t_hash_insert (Hash_table *t, void const *e)
{
  if (fire (&i_hinsert))
    return NULL;
  return hash_insert (t, e);
}

int
t_posix_spawnattr_init (posix_spawnattr_t *a)
{
  return fire (&i_attr_init) ? i_attr_init.err : posix_spawnattr_init (a);
}

int
t_posix_spawnattr_setflags (posix_spawnattr_t *a, short int f)
{
  return fire (&i_setflags) ? i_setflags.err : posix_spawnattr_setflags (a, f);
}

int
t_posix_spawn_file_actions_init (posix_spawn_file_actions_t *a)
{
  return fire (&i_fa_init) ? i_fa_init.err : posix_spawn_file_actions_init (a);
}

int
t_posix_spawn_file_actions_addclose (posix_spawn_file_actions_t *a, int fd)
{
  return fire (&i_addclose) ? i_addclose.err : posix_spawn_file_actions_addclose (a, fd);
}

int
t_posix_spawn_file_actions_adddup2 (posix_spawn_file_actions_t *a, int o, int n)
{
  return fire (&i_adddup2) ? i_adddup2.err : posix_spawn_file_actions_adddup2 (a, o, n);
}

/* What the spawn saw.  */
static struct tempnode *spawn_temphead = (struct tempnode *) 1;
static bool spawn_term_blocked;

int
t_posix_spawnp (pid_t *pid, char const *file, posix_spawn_file_actions_t const *fa,
                posix_spawnattr_t const *attr, char *const argv[], char *const envp[])
{
  spawn_temphead = temphead;
  sigset_t cur;
  pthread_sigmask (SIG_SETMASK, NULL, &cur);
  spawn_term_blocked = sigismember (&cur, SIGTERM);
  if (fire (&i_spawnp))
    return i_spawnp.err;
  return posix_spawnp (pid, file, fa, attr, argv, envp);
}

int
t_pipe2_safer (int fd[2], int flags)
{
  if (fire (&i_pipe2))
    {
      errno = i_pipe2.err;
      return -1;
    }
  return pipe2_safer (fd, flags);
}

static double sleeps[16];
static int nsleeps;

int
t_xnanosleep (double s)
{
  if (nsleeps < 16)
    sleeps[nsleeps] = s;
  nsleeps++;
  return 0;
}

FILE *
t_fdopen (int fd, char const *mode)
{
  if (fire (&i_fdopen))
    {
      errno = i_fdopen.err;
      return NULL;
    }
  return fdopen (fd, mode);
}

static void
use_gzip (void)
{
  setenv ("PATH", "/usr/bin:/bin", 1);
  compress_program = "gzip";
}

static bool
blocked (int sig)
{
  sigset_t cur;
  pthread_sigmask (SIG_SETMASK, NULL, &cur);
  return sigismember (&cur, sig);
}

/* ---- cs_enter / cs_leave ---- */

TEST (cs_enter_failure_marks_the_status_invalid)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
  arm (&i_sigmask, 1, 1, EINVAL);
  struct cs_status cs;
  cs.valid = true;
  cs_enter (&cs);
  CHECK (!cs.valid);
  CHECK (!blocked (SIGTERM));
  CHECK_INT (i_sigmask.calls, 1);
  /* cs_leave then does not touch the mask at all.  */
  cs_leave (&cs);
  CHECK_INT (i_sigmask.calls, 1);
}

TEST (cs_leave_ignores_a_restore_failure)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
  struct cs_status cs;
  cs_enter (&cs);
  CHECK (cs.valid && blocked (SIGTERM));
  arm (&i_sigmask, i_sigmask.calls + 1, 1, EINVAL);
  cs_leave (&cs);
  CHECK (blocked (SIGTERM));
}

TEST (create_temp_file_works_without_a_critical_section)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
  arm (&i_sigmask, 1, -1, EINVAL);
  add_temp_dir (".");
  int fd;
  struct tempnode *n = create_temp_file (&fd, false);
  CHECK (n && fd > 2);
  CHECK (exists (n->name));
  CHECK (temphead == n);
  zaptemp (n->name);
  CHECK (temphead == NULL);
  CHECK_INT (sort_files_in ("."), 0);
}

/* ---- register_proc ---- */

TEST (register_proc_table_allocation_failure_dies)
{
  initialize_exit_failure (SORT_FAILURE);
  arm (&i_hinit, 1, 1, 0);
  struct tempnode *n = new_node ("t", 5);
  CHECK_EXITS (SORT_FAILURE, (io_err (), register_proc (n)));
  CHECK_ERR ("sort: memory exhausted\n");
}

TEST (register_proc_insert_failure_dies)
{
  initialize_exit_failure (SORT_FAILURE);
  register_proc (new_node ("a", 5));
  arm (&i_hinsert, 2, 1, 0);
  struct tempnode *n = new_node ("b", 6);
  CHECK_EXITS (SORT_FAILURE, (io_err (), register_proc (n)));
  CHECK_ERR ("sort: memory exhausted\n");
}

/* ---- posix_spawn_file_actions_move_fd ---- */

TEST (posix_spawn_file_actions_move_fd_close_failure_is_returned)
{
  posix_spawn_file_actions_t a;
  posix_spawn_file_actions_init (&a);
  arm (&i_addclose, 1, 1, ENOMEM);
  CHECK_INT (posix_spawn_file_actions_move_fd (&a, 3, 4), ENOMEM);
  CHECK_INT (i_adddup2.calls, 1);
  posix_spawn_file_actions_destroy (&a);
}

TEST (posix_spawn_file_actions_move_fd_dup2_failure_skips_the_close)
{
  posix_spawn_file_actions_t a;
  posix_spawn_file_actions_init (&a);
  arm (&i_adddup2, 1, 1, ENOMEM);
  CHECK_INT (posix_spawn_file_actions_move_fd (&a, 3, 4), ENOMEM);
  CHECK_INT (i_addclose.calls, 0);
  posix_spawn_file_actions_destroy (&a);
}

/* ---- pipe_child setup failures ---- */

/* Run pipe_child and check that it failed with ERR without leaving a
   descriptor or a process behind.  */
static void
pipe_child_fails (bool decompress, int err)
{
  int tempfd = open ("t", O_RDWR | O_CREAT, 0600);
  int before = count_open_fds ();
  pid_t pid = -9;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, decompress, 4), err);
  CHECK_INT (pid, -9);
  CHECK_INT (nprocs, 0);
  CHECK_INT (count_open_fds (), before);
  CHECK (fd_is_open (tempfd));
}

TEST (pipe_child_attr_init_failure)
{
  use_gzip ();
  arm (&i_attr_init, 1, 1, ENOMEM);
  pipe_child_fails (false, ENOMEM);
  CHECK_INT (i_pipe2.calls, 0);
}

TEST (pipe_child_setflags_failure)
{
  use_gzip ();
  arm (&i_setflags, 1, 1, EINVAL);
  pipe_child_fails (true, EINVAL);
  CHECK_INT (i_fa_init.calls, 0);
  CHECK_INT (i_pipe2.calls, 0);
}

TEST (pipe_child_file_actions_init_failure)
{
  use_gzip ();
  arm (&i_fa_init, 1, 1, ENOMEM);
  pipe_child_fails (false, ENOMEM);
  CHECK_INT (i_pipe2.calls, 0);
}

TEST (pipe_child_pipe_failure_returns_its_errno)
{
  use_gzip ();
  arm (&i_pipe2, 1, 1, ENFILE);
  pipe_child_fails (false, ENFILE);
  CHECK_INT (i_spawnp.calls, 0);
}

TEST (pipe_child_each_close_action_failure)
{
  use_gzip ();
  /* compress: close 0, close 1, close pipefds[1], move tempfd (dup2+close),
     move pipefds[0] (dup2+close); fail each addclose in turn.  */
  for (int at = 1; at <= 5; at++)
    {
      i_addclose.calls = 0;
      arm (&i_addclose, at, 1, ENOMEM);
      pipe_child_fails (false, ENOMEM);
      CHECK_INT (i_addclose.calls, at);
      CHECK_INT (i_spawnp.calls, 0);
    }
  for (int at = 1; at <= 5; at++)
    {
      i_addclose.calls = 0;
      arm (&i_addclose, at, 1, ENOMEM);
      pipe_child_fails (true, ENOMEM);
      CHECK_INT (i_addclose.calls, at);
    }
}

TEST (pipe_child_dup_action_failure)
{
  use_gzip ();
  for (int at = 1; at <= 2; at++)
    {
      i_adddup2.calls = 0;
      arm (&i_adddup2, at, 1, ENOMEM);
      pipe_child_fails (at == 2, ENOMEM);
      CHECK_INT (i_adddup2.calls, at);
      CHECK_INT (i_spawnp.calls, 0);
    }
}

/* ---- pipe_child retry loop ---- */

TEST (pipe_child_retries_eagain_with_doubling_backoff)
{
  use_gzip ();
  arm (&i_spawnp, 1, 2, EAGAIN);
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 4), 0);
  CHECK_INT (i_spawnp.calls, 3);
  CHECK_INT (nsleeps, 2);
  CHECK (sleeps[0] == 0.25 && sleeps[1] == 0.5);
  CHECK_INT (nprocs, 1);
  close (fds[0]);
  close (fds[1]);
  CHECK_INT (waitpid (pid, NULL, 0), pid);
}

TEST (pipe_child_gives_up_after_the_tries)
{
  use_gzip ();
  arm (&i_spawnp, 1, -1, EAGAIN);
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  int before = count_open_fds ();
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 4), EAGAIN);
  CHECK_INT (i_spawnp.calls, 4);
  /* It sleeps after the last failed try too.  */
  CHECK_INT (nsleeps, 4);
  CHECK (sleeps[0] == 0.25 && sleeps[1] == 0.5 && sleeps[2] == 1 && sleeps[3] == 2);
  CHECK_INT (nprocs, 0);
  CHECK_INT (count_open_fds (), before);
}

TEST (pipe_child_reaps_exited_children_between_tries)
{
  use_gzip ();
  pid_t old = spawn_exiting (0, 0);
  struct tempnode *n = track_child (old);
  wait_exited (old);
  arm (&i_spawnp, 1, 1, EAGAIN);
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, false, 4), 0);
  CHECK_INT (n->state, REAPED);
  CHECK_INT (nprocs, 1);
  close (fds[0]);
  close (fds[1]);
  waitpid (pid, NULL, 0);
}

TEST (pipe_child_other_spawn_error_is_not_retried)
{
  use_gzip ();
  arm (&i_spawnp, 1, -1, ENOMEM);
  int tempfd = open ("t", O_WRONLY | O_CREAT, 0600);
  int before = count_open_fds ();
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, tempfd, true, 9), ENOMEM);
  CHECK_INT (i_spawnp.calls, 1);
  CHECK_INT (nsleeps, 0);
  CHECK_INT (count_open_fds (), before);
}

TEST (pipe_child_spawns_with_temps_hidden_and_signals_blocked)
{
  use_gzip ();
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
  add_temp_dir (".");
  int t;
  struct tempnode *n = create_temp_file (&t, false);
  pid_t pid;
  int fds[2];
  CHECK_INT (pipe_child (&pid, fds, t, false, 1), 0);
  CHECK (spawn_temphead == NULL);
  CHECK (spawn_term_blocked);
  CHECK (temphead == n);
  CHECK (!blocked (SIGTERM));
  close (fds[0]);
  close (fds[1]);
  waitpid (pid, NULL, 0);
}

/* ---- maybe_create_temp / create_temp ---- */

TEST (maybe_create_temp_fdopen_failure_dies)
{
  add_temp_dir (".");
  arm (&i_fdopen, 1, 1, ENOMEM);
  FILE *fp;
  /* With main's atexit (exit_cleanup), as in sort.  */
  CHECK_EXITS (SORT_FAILURE, (io_err (), atexit (exit_cleanup), maybe_create_temp (&fp, true)));
  char *e = err_text ();
  CHECK (strncmp (e, "sort: couldn't create temporary file: ./sort", 44) == 0);
  CHECK (strstr (e, ": Cannot allocate memory\n"));
  free (e);
  /* exit_cleanup removed the temp file on the way out.  */
  CHECK_INT (sort_files_in ("."), 0);
}

TEST (create_temp_fdopen_failure_on_the_compressor_pipe_dies)
{
  use_gzip ();
  add_temp_dir (".");
  arm (&i_fdopen, 1, 1, EINVAL);
  FILE *fp;
  CHECK_EXITS (SORT_FAILURE, (io_err (), create_temp (&fp)));
  char *e = err_text ();
  CHECK (strstr (e, "sort: couldn't create temporary file: ./sort"));
  CHECK (strstr (e, ": Invalid argument\n"));
  free (e);
}

TEST (maybe_create_temp_eagain_falls_back_to_plain_temp)
{
  use_gzip ();
  add_temp_dir (".");
  arm (&i_spawnp, 1, -1, EAGAIN);
  capture (stderr, "err");
  FILE *fp;
  struct tempnode *n = maybe_create_temp (&fp, false);
  CHECK (n && fp);
  CHECK_INT (n->state, UNCOMPRESSED);
  CHECK_INT (i_spawnp.calls, MAX_TRIES_COMPRESS);
  CHECK_ERR ("sort: could not run compress program 'gzip': Resource temporarily unavailable\n");
  fputs ("plain\n", fp);
  fclose (fp);
  char *c = read_file (n->name);
  CHECK_STR (c, "plain\n");
  free (c);
}

/* ---- open_temp ---- */

static struct tempnode *
gz_temp (char const *text)
{
  use_gzip ();
  add_temp_dir (".");
  FILE *fp;
  struct tempnode *n = maybe_create_temp (&fp, false);
  fputs (text, fp);
  fclose (fp);
  wait_proc (n->pid);
  return n;
}

TEST (open_temp_fdopen_failure_returns_null_with_its_errno)
{
  struct tempnode *n = gz_temp ("x\n");
  int before = count_open_fds ();
  arm (&i_fdopen, i_fdopen.calls + 1, 1, ENOMEM);
  errno = 0;
  CHECK (open_temp (n) == NULL);
  CHECK_ERRNO (ENOMEM);
  CHECK_INT (count_open_fds (), before);
  /* The decompressor was started and registered anyway.  */
  CHECK_INT (n->state, UNREAPED);
  CHECK_INT (nprocs, 1);
}

TEST (open_temp_pipe_emfile_returns_null_emfile)
{
  struct tempnode *n = gz_temp ("x\n");
  int before = count_open_fds ();
  arm (&i_pipe2, i_pipe2.calls + 1, 1, EMFILE);
  errno = 0;
  CHECK (open_temp (n) == NULL);
  CHECK_ERRNO (EMFILE);
  CHECK_INT (count_open_fds (), before);
  CHECK_INT (n->state, REAPED);
}

TEST (open_temp_pipe_enfile_dies)
{
  struct tempnode *n = gz_temp ("x\n");
  arm (&i_pipe2, i_pipe2.calls + 1, 1, ENFILE);
  CHECK_EXITS (SORT_FAILURE, (io_err (), open_temp (n)));
  CHECK_ERR ("sort: could not run compress program 'gzip' -d: Too many open files in system\n");
}

static int spawn_calls_before;
static void
record_tries (void)
{
  char buf[64];
  snprintf (buf, sizeof buf, "%d %d", i_spawnp.calls - spawn_calls_before, nsleeps);
  write_file ("tries", buf, 0644);
}

TEST (open_temp_eagain_retries_then_dies)
{
  struct tempnode *n = gz_temp ("x\n");
  spawn_calls_before = i_spawnp.calls;
  arm (&i_spawnp, i_spawnp.calls + 1, -1, EAGAIN);
  CHECK_EXITS (SORT_FAILURE, (io_err (), atexit (record_tries), open_temp (n)));
  CHECK_ERR ("sort: could not run compress program 'gzip' -d: "
             "Resource temporarily unavailable\n");
  /* MAX_TRIES_DECOMPRESS (9) tries, each followed by a sleep.  */
  char *t = read_file ("tries");
  CHECK_STR (t, "9 9");
  free (t);
}

/* ---- stream_open ---- */

TEST (stream_open_fdopen_failure_returns_null)
{
  write_file ("in", "x\n", 0644);
  arm (&i_fdopen, 1, 1, ENOMEM);
  errno = 0;
  CHECK (stream_open ("in", "r") == NULL);
  CHECK_ERRNO (ENOMEM);
  CHECK (stream_open ("in", "r") != NULL);
}

/* ---- added by the independent check of this area ---- */

/* How many unlink / mkostemp_safer calls ran with and without SIGTERM blocked.  */
static int unlink_in_cs, unlink_outside_cs, mkostemp_in_cs, mkostemp_outside_cs;

int
t_unlink (char const *name)
{
  if (blocked (SIGTERM))
    unlink_in_cs++;
  else
    unlink_outside_cs++;
  return unlink (name);
}

int
t_mkostemp_safer (char *templ, int flags)
{
  if (blocked (SIGTERM))
    mkostemp_in_cs++;
  else
    mkostemp_outside_cs++;
  return mkostemp_safer (templ, flags);
}

static void
catch_term (void)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
}

TEST (create_temp_file_creates_the_file_inside_a_critical_section)
{
  catch_term ();
  add_temp_dir (".");
  int fd;
  CHECK (create_temp_file (&fd, false));
  CHECK_INT (mkostemp_in_cs, 1);
  CHECK_INT (mkostemp_outside_cs, 0);
  CHECK (!blocked (SIGTERM));
}

TEST (zaptemp_unlinks_inside_a_critical_section)
{
  catch_term ();
  add_temp_dir (".");
  int fd;
  struct tempnode *n = create_temp_file (&fd, false);
  close (fd);
  zaptemp (n->name);
  CHECK_INT (unlink_in_cs, 1);
  CHECK_INT (unlink_outside_cs, 0);
  CHECK (!blocked (SIGTERM));
}

TEST (exit_cleanup_unlinks_inside_a_critical_section)
{
  catch_term ();
  add_temp_dir (".");
  for (int i = 0; i < 2; i++)
    {
      int fd;
      create_temp_file (&fd, false);
      close (fd);
    }
  capture (stdout, "out");
  exit_cleanup ();
  CHECK_INT (unlink_in_cs, 2);
  CHECK_INT (unlink_outside_cs, 0);
  CHECK (!blocked (SIGTERM));
  CHECK_INT (sort_files_in ("."), 0);
}

TEST (open_temp_spawn_emfile_returns_null_emfile)
{
  /* EMFILE from posix_spawnp (which does not set errno) is reported through
     errno by open_temp itself.  */
  struct tempnode *n = gz_temp ("x\n");
  int before = count_open_fds ();
  arm (&i_spawnp, i_spawnp.calls + 1, 1, EMFILE);
  errno = 0;
  CHECK (open_temp (n) == NULL);
  CHECK_ERRNO (EMFILE);
  CHECK_INT (count_open_fds (), before);
  CHECK_INT (nprocs, 0);
}
