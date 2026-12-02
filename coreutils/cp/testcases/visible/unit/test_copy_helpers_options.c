/* copy.c option helpers: cp_options_default, dest_info_init, src_info_init,
   valid_options, chown_failure_ok, owner_failure_ok, cached_umask,
   should_dereference.  */
#include "copy.c"
#include "unit.h"

#include <signal.h>
#include <sys/resource.h>

SIGNATURE (cp_options_default, void, struct cp_options *);
SIGNATURE (dest_info_init, void, struct cp_options *);
SIGNATURE (src_info_init, void, struct cp_options *);
SIGNATURE (valid_options, void, const struct cp_options *);
SIGNATURE (chown_failure_ok, bool, struct cp_options const *);
SIGNATURE (owner_failure_ok, bool, struct cp_options const *);
SIGNATURE (cached_umask, mode_t, void);
SIGNATURE (should_dereference, bool, const struct cp_options *, bool);

/* Run STMT in a grandchild and require that it dies with SIGABRT
   (affirm() is assert() in this build).  */
#define CHECK_ABORTS(stmt)                                                  \
  do { fflush (NULL); pid_t p_ = fork ();                                   \
       if (p_ == 0) { stmt; UNIT_EXIT (0); }                                \
       int w_; waitpid (p_, &w_, 0);                                        \
       if (!WIFSIGNALED (w_) || WTERMSIG (w_) != SIGABRT)                   \
         UNIT_FAIL ("%s: expected SIGABRT, got %s %d", #stmt,               \
                    WIFEXITED (w_) ? "exit" : "signal",                     \
                    WIFEXITED (w_) ? WEXITSTATUS (w_) : WTERMSIG (w_)); } while (0)

/* A cp_options that passes valid_options.  */
static struct cp_options
valid_opts (void)
{
  struct cp_options x;
  cp_options_default (&x);
  x.sparse_mode = SPARSE_AUTO;
  x.reflink_mode = REFLINK_AUTO;
  x.backup_type = no_backups;
  return x;
}

/* ---------------- cp_options_default ---------------- */

TEST (cp_options_default_zeroes_everything_but_rename_errno)
{
  struct cp_options x;
  memset (&x, 0xA5, sizeof x);
  cp_options_default (&x);

  /* Expected image: all zero bytes, then the documented non-zero fields.  */
  struct cp_options want;
  memset (&want, 0, sizeof want);
  want.chown_privileges = want.owner_privileges = geteuid () == 0;
  want.rename_errno = -1;
  CHECK (memcmp (&x, &want, sizeof x) == 0);

  CHECK_INT (x.rename_errno, -1);
  CHECK_INT (x.chown_privileges, geteuid () == 0);
  CHECK_INT (x.owner_privileges, geteuid () == 0);
  CHECK_INT (x.backup_type, no_backups);
  CHECK_INT (x.dereference, 0);         /* not even DEREF_UNDEFINED */
  CHECK_INT (x.interactive, I_UNSPECIFIED);
  CHECK_INT (x.sparse_mode, SPARSE_UNUSED);
  CHECK_INT (x.reflink_mode, REFLINK_NEVER);
  CHECK_INT (x.update, UPDATE_ALL);
  CHECK_INT (x.mode, 0);
  CHECK (x.set_security_context == NULL);
  CHECK (x.dest_info == NULL);
  CHECK (x.src_info == NULL);
  CHECK (!x.data_copy_required && !x.recursive && !x.move_mode
         && !x.hard_link && !x.symbolic_link && !x.verbose && !x.debug
         && !x.preserve_mode && !x.preserve_ownership
         && !x.preserve_timestamps && !x.require_preserve
         && !x.stdin_tty && !x.last_file && !x.exchange && !x.no_copy
         && !x.install_mode && !x.one_file_system && !x.set_mode
         && !x.copy_as_regular && !x.unlink_dest_before_opening
         && !x.unlink_dest_after_failed_open && !x.preserve_links
         && !x.preserve_security_context && !x.require_preserve_context
         && !x.preserve_xattr && !x.require_preserve_xattr
         && !x.reduce_diagnostics && !x.keep_directory_symlink
         && !x.open_dangling_dest_symlink && !x.explicit_no_preserve_mode);
}

TEST (cp_options_default_unprivileged_user)
{
  if (geteuid () == 0)
    SKIP ("running as root: privileges would be true");
  struct cp_options x;
  memset (&x, 0xFF, sizeof x);
  int saved = errno = 1234;
  cp_options_default (&x);
  CHECK (!x.chown_privileges);
  CHECK (!x.owner_privileges);
  CHECK_INT (errno, saved);             /* no syscall that sets errno */
}

TEST (cp_options_default_is_idempotent)
{
  struct cp_options a, b;
  cp_options_default (&a);
  a.verbose = true;
  a.dest_info = (Hash_table *) &a;
  cp_options_default (&a);              /* reinitialisation clears again */
  cp_options_default (&b);
  CHECK (memcmp (&a, &b, sizeof a) == 0);
}

/* ---------------- dest_info_init / src_info_init ---------------- */

TEST (dest_info_init_creates_empty_table)
{
  struct cp_options x;
  cp_options_default (&x);
  x.src_info = NULL;
  dest_info_init (&x);
  CHECK (x.dest_info != NULL);
  CHECK (x.src_info == NULL);           /* only dest_info touched */
  CHECK_INT (hash_get_n_entries (x.dest_info), 0);
  CHECK_INT (hash_get_n_buckets_used (x.dest_info), 0);
  /* 61 entries at the default 0.8 growth threshold -> next prime >= 76.  */
  CHECK_INT (hash_get_n_buckets (x.dest_info), 79);
  CHECK (x.rename_errno == -1);         /* other fields untouched */
  hash_free (x.dest_info);
}

TEST (dest_info_init_uses_name_hash)
{
  write_file ("a", "x", 0644);
  write_file ("b", "y", 0644);
  struct stat sa, sb;
  CHECK (stat ("a", &sa) == 0 && stat ("b", &sb) == 0);
  struct cp_options x;
  cp_options_default (&x);
  dest_info_init (&x);

  CHECK (!seen_file (x.dest_info, "a", &sa));
  record_file (x.dest_info, "a", &sa);
  CHECK_INT (hash_get_n_entries (x.dest_info), 1);
  CHECK (seen_file (x.dest_info, "a", &sa));
  CHECK (!seen_file (x.dest_info, "a", &sb));  /* other inode */
  CHECK (!seen_file (x.dest_info, "b", &sb));

  /* Hasher really is triple_hash (name-based): equal to the bucket the
     entry was stored in.  */
  struct F_triple key = { .name = (char *) "a", .st_ino = sa.st_ino,
                          .st_dev = sa.st_dev };
  struct F_triple *found = hash_lookup (x.dest_info, &key);
  CHECK (found != NULL);
  CHECK_STR (found->name, "a");
  CHECK (found->name != key.name);      /* table owns a copy */

  /* Recording the same triple again does not add an entry.  */
  record_file (x.dest_info, "a", &sa);
  CHECK_INT (hash_get_n_entries (x.dest_info), 1);
  record_file (x.dest_info, "b", &sb);
  CHECK_INT (hash_get_n_entries (x.dest_info), 2);
  hash_free (x.dest_info);              /* triple_free frees the copies */
}

TEST (src_info_init_creates_empty_inode_keyed_table)
{
  write_file ("a", "x", 0644);
  write_file ("other", "y", 0644);
  struct stat sa, so;
  CHECK (stat ("a", &sa) == 0 && stat ("other", &so) == 0);
  struct cp_options x;
  cp_options_default (&x);
  src_info_init (&x);
  CHECK (x.src_info != NULL);
  CHECK (x.dest_info == NULL);          /* only src_info touched */
  CHECK_INT (hash_get_n_entries (x.src_info), 0);
  CHECK_INT (hash_get_n_buckets (x.src_info), 79);

  record_file (x.src_info, "a", &sa);
  CHECK_INT (hash_get_n_entries (x.src_info), 1);
  /* triple_hash_no_name: "cp a ./a d/" is detected.  */
  CHECK (seen_file (x.src_info, "a", &sa));
  CHECK (seen_file (x.src_info, "./a", &sa));
  make_dir ("sub", 0755);
  CHECK (seen_file (x.src_info, "sub/../a", &sa));
  /* triple_compare also requires the same file name (same_name):
     another name for the same inode is a different entry.  */
  CHECK (link ("a", "sub/hard") == 0);
  CHECK (!seen_file (x.src_info, "sub/hard", &sa));
  CHECK (!seen_file (x.src_info, "completely/different", &sa));
  CHECK (!seen_file (x.src_info, "a", &so));
  CHECK (!seen_file (x.src_info, "other", &so));
  record_file (x.src_info, "./a", &sa);
  CHECK_INT (hash_get_n_entries (x.src_info), 1);   /* same inode: no add */
  record_file (x.src_info, "other", &so);
  CHECK_INT (hash_get_n_entries (x.src_info), 2);
  hash_free (x.src_info);
}

TEST (info_init_twice_gives_distinct_tables)
{
  struct cp_options x;
  cp_options_default (&x);
  dest_info_init (&x);
  Hash_table *first = x.dest_info;
  dest_info_init (&x);
  CHECK (x.dest_info != NULL && x.dest_info != first);
  src_info_init (&x);
  CHECK (x.src_info != NULL && x.src_info != x.dest_info);
  hash_free (first);
  hash_free (x.dest_info);
  hash_free (x.src_info);
}

/* Use up the whole address space so the next malloc fails.  */
static struct rlimit saved_as;
static void
restore_as_limit (void)
{
  setrlimit (RLIMIT_AS, &saved_as);    /* let the coverage writer run */
}
static void
exhaust_memory (void)
{
  getrlimit (RLIMIT_AS, &saved_as);
  atexit (restore_as_limit);
  struct rlimit rl = { 64 << 20, saved_as.rlim_max };   /* soft limit only */
  setrlimit (RLIMIT_AS, &rl);
  for (size_t sz = 1 << 20; sz >= 8; sz /= 2)
    while (malloc (sz))
      continue;
}

/* Allocation failure injection: forward to glibc's allocator unless
   fail_allocs is set.  The flag is cleared again at exit so the coverage
   writer (an earlier atexit handler) can allocate.  */
extern void *__libc_malloc (size_t);
extern void *__libc_calloc (size_t, size_t);
static volatile bool fail_allocs;
void *
malloc (size_t n)
{
  if (fail_allocs)
    {
      errno = ENOMEM;
      return NULL;
    }
  return __libc_malloc (n);
}
void *
calloc (size_t n, size_t m)
{
  if (fail_allocs)
    {
      errno = ENOMEM;
      return NULL;
    }
  return __libc_calloc (n, m);
}
static void
stop_failing (void)
{
  fail_allocs = false;
}
static void
start_failing (void)
{
  atexit (stop_failing);
  fail_allocs = true;
}

TEST (dest_info_init_alloc_failure_dies_and_leaves_field)
{
  capture (stderr, "err");
  struct cp_options x;
  cp_options_default (&x);
  CHECK_EXITS (EXIT_FAILURE, (start_failing (), dest_info_init (&x),
                              /* not reached: */ fail_allocs = false,
                              printf ("returned\n")));
  char *err = read_file ("err");
  CHECK_STR (err, "cp: memory exhausted\n");
  CHECK (x.dest_info == NULL);
}

TEST (src_info_init_alloc_failure_dies)
{
  capture (stderr, "err");
  capture (stdout, "out");
  struct cp_options x;
  cp_options_default (&x);
  CHECK_EXITS (EXIT_FAILURE, (start_failing (), src_info_init (&x),
                              fail_allocs = false, printf ("returned\n")));
  CHECK_STR (read_file ("err"), "cp: memory exhausted\n");
  CHECK_STR (read_file ("out"), "");
}

TEST (dest_info_init_out_of_memory_dies)
{
  capture (stderr, "err");
  struct cp_options x;
  cp_options_default (&x);
  CHECK_EXITS (EXIT_FAILURE, (exhaust_memory (), dest_info_init (&x)));
  char *err = read_file ("err");
  CHECK_STR (err, "cp: memory exhausted\n");
}

TEST (src_info_init_out_of_memory_dies)
{
  capture (stderr, "err");
  struct cp_options x;
  cp_options_default (&x);
  CHECK_EXITS (EXIT_FAILURE, (exhaust_memory (), src_info_init (&x)));
  char *err = read_file ("err");
  CHECK_STR (err, "cp: memory exhausted\n");
}

/* ---------------- valid_options ---------------- */

TEST (valid_options_accepts_valid_combinations)
{
  struct cp_options x = valid_opts ();
  valid_options (&x);
  for (int b = no_backups; b <= numbered_backups; b++)
    for (int s = SPARSE_NEVER; s <= SPARSE_ALWAYS; s++)
      for (int r = REFLINK_NEVER; r <= REFLINK_ALWAYS; r++)
        {
          if (r == REFLINK_ALWAYS && s != SPARSE_AUTO)
            continue;
          x.backup_type = b; x.sparse_mode = s; x.reflink_mode = r;
          x.hard_link = false; x.symbolic_link = false;
          valid_options (&x);
          x.hard_link = true;
          valid_options (&x);
          x.hard_link = false; x.symbolic_link = true;
          valid_options (&x);
        }
  /* valid_options reads only; struct unchanged.  */
  struct cp_options before = x;
  valid_options (&x);
  CHECK (memcmp (&before, &x, sizeof x) == 0);
}

TEST (valid_options_rejects_bad_backup_type)
{
  struct cp_options x = valid_opts ();
  capture (stderr, "err");
  x.backup_type = numbered_backups + 1;
  CHECK_ABORTS (valid_options (&x));
  x.backup_type = (enum backup_type) -1;
  CHECK_ABORTS (valid_options (&x));
  char *err = read_file ("err");
  CHECK (strstr (err, "valid_options(const struct cp_options *): Assertion") != NULL);
}

TEST (valid_options_rejects_bad_sparse_mode)
{
  struct cp_options x = valid_opts ();
  capture (stderr, "err");
  x.sparse_mode = SPARSE_UNUSED;        /* the cp_options_default value */
  CHECK_ABORTS (valid_options (&x));
  x.sparse_mode = SPARSE_ALWAYS + 1;
  CHECK_ABORTS (valid_options (&x));
  char *err = read_file ("err");
  CHECK (strstr (err, "valid_options(const struct cp_options *): Assertion") != NULL);
}

TEST (valid_options_rejects_bad_reflink_mode)
{
  struct cp_options x = valid_opts ();
  x.reflink_mode = REFLINK_ALWAYS + 1;
  CHECK_ABORTS (valid_options (&x));
  x.reflink_mode = (enum Reflink_type) -1;
  CHECK_ABORTS (valid_options (&x));
}

TEST (valid_options_rejects_hard_and_symbolic_link)
{
  struct cp_options x = valid_opts ();
  x.hard_link = x.symbolic_link = true;
  CHECK_ABORTS (valid_options (&x));
}

TEST (valid_options_rejects_reflink_always_without_sparse_auto)
{
  struct cp_options x = valid_opts ();
  x.reflink_mode = REFLINK_ALWAYS;
  x.sparse_mode = SPARSE_NEVER;
  CHECK_ABORTS (valid_options (&x));
  x.sparse_mode = SPARSE_ALWAYS;
  CHECK_ABORTS (valid_options (&x));
  x.sparse_mode = SPARSE_AUTO;
  valid_options (&x);                   /* the allowed combination */
}

TEST (valid_options_rejects_default_options)
{
  /* cp_options_default leaves sparse_mode = SPARSE_UNUSED, which callers
     must override before copying.  */
  struct cp_options x;
  cp_options_default (&x);
  CHECK_ABORTS (valid_options (&x));
}

/* ---------------- chown_failure_ok / owner_failure_ok ---------------- */

TEST (chown_failure_ok_errno_matrix)
{
  struct cp_options x;
  cp_options_default (&x);
  int ok[] = { EPERM, EINVAL, EACCES };
  int bad[] = { 0, ENOENT, EIO, ENOTSUP, EROFS, ENOSPC, EBADF, ELOOP, ENOTDIR };
  for (int priv = 0; priv <= 1; priv++)
    {
      x.chown_privileges = priv;
      x.owner_privileges = !priv;       /* must be ignored */
      for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
        {
          errno = ok[i];
          CHECK_INT (chown_failure_ok (&x), !priv);
          CHECK_ERRNO (ok[i]);          /* errno is only read */
        }
      for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
        {
          errno = bad[i];
          CHECK (!chown_failure_ok (&x));
          CHECK_ERRNO (bad[i]);
        }
    }
}

TEST (owner_failure_ok_errno_matrix)
{
  struct cp_options x;
  cp_options_default (&x);
  int ok[] = { EPERM, EINVAL, EACCES };
  int bad[] = { 0, ENOENT, EIO, ENOTSUP, EROFS, ENOSPC, EBADF, ELOOP, ENOTDIR };
  for (int priv = 0; priv <= 1; priv++)
    {
      x.owner_privileges = priv;
      x.chown_privileges = !priv;       /* must be ignored */
      for (size_t i = 0; i < sizeof ok / sizeof *ok; i++)
        {
          errno = ok[i];
          CHECK_INT (owner_failure_ok (&x), !priv);
          CHECK_ERRNO (ok[i]);
        }
      for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
        {
          errno = bad[i];
          CHECK (!owner_failure_ok (&x));
          CHECK_ERRNO (bad[i]);
        }
    }
}

TEST (chown_failure_ok_after_real_chown_failure)
{
  if (geteuid () == 0)
    SKIP ("root can chown to any uid");
  write_file ("f", "", 0644);
  struct cp_options x;
  cp_options_default (&x);
  CHECK (chown ("f", 0, 0) != 0);       /* EPERM for a normal user */
  CHECK_ERRNO (EPERM);
  CHECK (chown_failure_ok (&x));
  errno = EPERM;
  CHECK (owner_failure_ok (&x));
  CHECK (chown ("missing", 0, 0) != 0);
  CHECK (!chown_failure_ok (&x));       /* ENOENT is a real error */
}

/* ---------------- cached_umask ---------------- */

TEST (cached_umask_returns_umask_and_restores_it)
{
  umask (027);
  CHECK_INT (cached_umask (), 027);
  CHECK_INT (umask (027), 027);         /* process umask unchanged */
}

TEST (cached_umask_caches_first_value)
{
  umask (0);
  CHECK_INT (cached_umask (), 0);
  umask (077);
  CHECK_INT (cached_umask (), 0);       /* cached: later umask ignored */
  CHECK_INT (umask (077), 077);         /* and not reset by the call */
  umask (022);
  CHECK_INT (cached_umask (), 0);
}

TEST (cached_umask_all_bits)
{
  umask (0777);
  CHECK_INT (cached_umask (), 0777);
  CHECK_INT (umask (0), 0777);
  /* A file created now gets the real (now 0) umask, not the cached one.  */
  int fd = open ("f", O_CREAT | O_WRONLY, 0666);
  CHECK (fd >= 0);
  close (fd);
  CHECK_INT (file_mode ("f") & 07777, 0666);
  CHECK_INT (cached_umask (), 0777);
}

/* ---------------- should_dereference ---------------- */

TEST (should_dereference_matrix)
{
  struct cp_options x;
  cp_options_default (&x);
  struct { int deref; bool cl, want; } cases[] = {
    { 0, false, false }, { 0, true, false },
    { DEREF_UNDEFINED, false, false }, { DEREF_UNDEFINED, true, false },
    { DEREF_NEVER, false, false }, { DEREF_NEVER, true, false },
    { DEREF_COMMAND_LINE_ARGUMENTS, false, false },
    { DEREF_COMMAND_LINE_ARGUMENTS, true, true },
    { DEREF_ALWAYS, false, true }, { DEREF_ALWAYS, true, true },
  };
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
      x.dereference = cases[i].deref;
      struct cp_options before = x;
      CHECK_INT (should_dereference (&x, cases[i].cl), cases[i].want);
      CHECK (memcmp (&before, &x, sizeof x) == 0);
    }
}

TEST (should_dereference_ignores_other_options)
{
  struct cp_options x;
  memset (&x, 0xFF, sizeof x);
  x.dereference = DEREF_NEVER;
  CHECK (!should_dereference (&x, true));
  x.dereference = DEREF_COMMAND_LINE_ARGUMENTS;
  CHECK (!should_dereference (&x, false));
  CHECK (should_dereference (&x, true));
}
