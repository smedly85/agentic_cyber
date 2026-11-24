/* copy.c helpers: tests added by mutation testing.  They pin down argument
   plumbing that the other test_copy_helpers_ files could not tell apart
   (DST_NAME vs DST_DIRFD+DST_RELNAME, DEST_DESC vs name) and the
   ownership of hash table entries.  */
#include "copy.c"
#include "unit.h"

#include <malloc.h>
#include <time.h>

SIGNATURE (set_owner, int, const struct cp_options *, char const *, int,
           char const *, int, struct stat const *, bool, struct stat const *);
SIGNATURE (abandon_move, bool, const struct cp_options *, char const *, int,
           char const *, struct stat const *);
SIGNATURE (dest_info_init, void, struct cp_options *);
SIGNATURE (src_info_init, void, struct cp_options *);

static struct stat
lst (char const *p)
{
  struct stat st;
  if (lstat (p, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", p, strerror (errno));
  return st;
}

static void
pause_for_ctime (void)
{
  struct timespec ts = { 0, 20 * 1000 * 1000 };
  nanosleep (&ts, NULL);
}

static bool
same_ctime (struct stat const *a, struct stat const *b)
{
  return a->st_ctim.tv_sec == b->st_ctim.tv_sec
         && a->st_ctim.tv_nsec == b->st_ctim.tv_nsec;
}

static struct stat
fake_src (uid_t uid, gid_t gid, mode_t mode)
{
  struct stat st;
  memset (&st, 0, sizeof st);
  st.st_uid = uid;
  st.st_gid = gid;
  st.st_mode = S_IFREG | mode;
  return st;
}

/* ======================= set_owner ======================= */

/* Without a descriptor, the chown goes to DST_DIRFD+DST_RELNAME; DST_NAME
   is only used in diagnostics.  */
TEST (set_owner_chowns_dirfd_relname_not_dst_name)
{
  struct cp_options x;
  cp_options_default (&x);
  x.require_preserve = true;
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  struct stat src = fake_src (getuid (), getgid (), 0644);
  struct stat before = lst ("d/f");
  pause_for_ctime ();
  capture (stderr, "err");
  CHECK_INT (set_owner (&x, "no-such-name", dfd, "f", -1, &src, true, NULL), 1);
  struct stat after = lst ("d/f");
  CHECK (!same_ctime (&before, &after));
  CHECK (!exists ("no-such-name"));
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
  close (dfd);
}

/* After the full chown fails with EPERM, the group-only chown also goes to
   DST_DIRFD+DST_RELNAME (seen through ctime).  */
TEST (set_owner_group_fallback_uses_dirfd_relname)
{
  if (geteuid () == 0)
    SKIP ("root can chown to uid 0, so there is no fallback");
  struct cp_options x;
  cp_options_default (&x);
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  struct stat src = fake_src (0, getgid (), 0644);
  struct stat before = lst ("d/f");
  pause_for_ctime ();
  capture (stderr, "err");
  CHECK_INT (set_owner (&x, "no-such-name", dfd, "f", -1, &src, true, NULL), 0);
  struct stat after = lst ("d/f");
  CHECK (!same_ctime (&before, &after));
  CHECK_INT (after.st_uid, getuid ());
  CHECK_INT (after.st_gid, getgid ());
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
  close (dfd);
}

/* With a valid DEST_DESC, both the full chown and the group-only fallback
   use the descriptor, even when no name resolves to the file.  */
TEST (set_owner_uses_desc_for_chown_and_fallback)
{
  struct cp_options x;
  cp_options_default (&x);
  x.require_preserve = true;
  write_file ("real", "", 0644);
  int fd = open ("real", O_RDONLY);
  CHECK (fd >= 0);
  capture (stderr, "err");
  struct stat src = fake_src (getuid (), getgid (), 0644);
  struct stat before = lst ("real");
  pause_for_ctime ();
  CHECK_INT (set_owner (&x, "gone", AT_FDCWD, "gone", fd, &src, true, NULL), 1);
  struct stat mid = lst ("real");
  CHECK (!same_ctime (&before, &mid));
  if (geteuid () != 0)
    {
      x.require_preserve = false;
      src = fake_src (0, getgid (), 0644);
      pause_for_ctime ();
      CHECK_INT (set_owner (&x, "gone", AT_FDCWD, "gone", fd, &src, true,
                            NULL), 0);
      struct stat after = lst ("real");
      CHECK (!same_ctime (&mid, &after));   /* fchown (fd, -1, gid) ran */
    }
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
  CHECK (!exists ("gone"));
  close (fd);
}

/* ======================= abandon_move ======================= */

/* The writability test uses DST_DIRFD+DST_RELNAME, not DST_NAME: a
   writable d/t named "shown" (which does not exist) needs no prompt.  */
TEST (abandon_move_writable_check_uses_dirfd_relname)
{
  struct cp_options x;
  cp_options_default (&x);
  x.move_mode = true;
  x.stdin_tty = true;
  make_dir ("d", 0755);
  write_file ("d/t", "", 0644);
  struct stat st = lst ("d/t");
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  capture (stderr, "err");
  set_stdin ("n\n");
  CHECK (!abandon_move (&x, "shown", dfd, "t", &st));
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
  CHECK_INT (ftell (stdin), 0);
  close (dfd);
}

/* With -i, overwrite_ok picks its prompt from the writability of
   DST_DIRFD+DST_RELNAME but shows DST_NAME.  */
TEST (abandon_move_prompt_uses_dirfd_relname_and_shows_dst_name)
{
  struct cp_options x;
  cp_options_default (&x);
  x.move_mode = true;
  x.interactive = I_ASK_USER;
  make_dir ("d", 0755);
  write_file ("d/t", "", 0644);
  struct stat st = lst ("d/t");
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  capture (stderr, "err");
  set_stdin ("n\n");
  CHECK (abandon_move (&x, "shown", dfd, "t", &st));
  fflush (stderr);
  CHECK_STR (read_file ("err"), "cp: overwrite 'shown'? ");
  close (dfd);
}

/* ======================= dest_info_init / src_info_init ============== */

/* The tables own their entries: hash_free must release the name copies
   that record_file made (triple_free is the data freer).  */
static size_t
heap_in_use (void)
{
  return mallinfo2 ().uordblks;
}

static void
check_table_frees_entries (bool dest)
{
  enum { N = 8, LEN = 40000 };          /* below the mmap threshold */
  static char name[LEN];
  struct stat st;
  memset (&st, 0, sizeof st);
  struct cp_options x;
  cp_options_default (&x);
  size_t base = heap_in_use ();
  if (dest)
    dest_info_init (&x);
  else
    src_info_init (&x);
  Hash_table *t = dest ? x.dest_info : x.src_info;
  for (int i = 0; i < N; i++)
    {
      memset (name, 'a' + i, LEN - 1);
      name[LEN - 1] = '\0';
      st.st_ino = 1000 + i;
      record_file (t, name, &st);
    }
  CHECK_INT (hash_get_n_entries (t), N);
  CHECK (heap_in_use () >= base + N * LEN);
  hash_free (t);
  size_t now = heap_in_use ();
  CHECK (now < base + LEN);             /* the N name copies are gone */
}

TEST (dest_info_table_frees_entries)
{
  check_table_frees_entries (true);
}

TEST (src_info_table_frees_entries)
{
  check_table_frees_entries (false);
}

/* ======================= fchmod_or_lchmod / fchown_or_lchown ========== */

SIGNATURE (fchmod_or_lchmod, int, int, int, char const *, mode_t);
SIGNATURE (fchown_or_lchown, int, int, int, char const *, uid_t, gid_t);

/* Open PATH so that it gets descriptor 0 (0 is a valid descriptor).  */
static int
open_as_fd0 (char const *path)
{
  /* cp's open() is gnulib's open_safer, which never returns 0..2 */
  int fd = open (path, O_RDONLY);
  if (fd < 0 || dup2 (fd, STDIN_FILENO) != STDIN_FILENO)
    UNIT_FAIL ("dup2 to fd 0: %s", strerror (errno));
  close (fd);
  return STDIN_FILENO;
}

TEST (fchmod_or_lchmod_fd_zero_is_a_descriptor)
{
  write_file ("f", "", 0644);
  int fd = open_as_fd0 ("f");
  /* the name does not exist: only fchmod (0, ...) can succeed */
  CHECK_INT (fchmod_or_lchmod (fd, AT_FDCWD, "missing", 0600), 0);
  CHECK_INT (file_mode ("f") & 07777, 0600);
  CHECK (!exists ("missing"));
}

TEST (fchown_or_lchown_fd_zero_is_a_descriptor)
{
  write_file ("f", "", 0644);
  int fd = open_as_fd0 ("f");
  struct stat before = lst ("f");
  pause_for_ctime ();
  CHECK_INT (fchown_or_lchown (fd, AT_FDCWD, "missing", getuid (), getgid ()),
             0);
  struct stat after = lst ("f");
  CHECK (!same_ctime (&before, &after));
  CHECK (!exists ("missing"));
}

TEST (set_owner_fd_zero_is_a_descriptor)
{
  struct cp_options x;
  cp_options_default (&x);
  x.require_preserve = true;
  x.preserve_mode = true;
  write_file ("f", "", 0666);
  struct stat dst = lst ("f");
  int fd = open_as_fd0 ("f");
  struct stat src = fake_src (getuid (), getgid (), 0600);
  capture (stderr, "err");
  /* restrictive chmod and chown both via fd 0; the names do not exist */
  CHECK_INT (set_owner (&x, "missing", AT_FDCWD, "missing", fd, &src, false,
                        &dst), 1);
  CHECK_INT (file_mode ("f") & 07777, 0600);
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

/* The gid really is passed: a group we are not in is refused (EPERM),
   whereas a gid of -1 (no change) would succeed.  */
TEST (fchown_or_lchown_passes_gid)
{
  if (geteuid () == 0)
    SKIP ("root may chgrp to any group");
  gid_t groups[256];
  int n = getgroups (256, groups);
  for (int i = 0; i < n; i++)
    if (groups[i] == 0)
      SKIP ("member of group 0");
  if (getegid () == 0)
    SKIP ("primary group is 0");
  write_file ("f", "", 0644);
  int fd = open ("f", O_RDONLY);
  errno = 0;
  CHECK_INT (fchown_or_lchown (fd, AT_FDCWD, "f", getuid (), 0), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (fchown_or_lchown (-1, AT_FDCWD, "f", getuid (), 0), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (fchown_or_lchown (fd, AT_FDCWD, "f", -1, 0), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (fchown_or_lchown (-1, AT_FDCWD, "f", -1, 0), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (lst ("f").st_gid, getgid ());
  CHECK_INT (fchown_or_lchown (fd, AT_FDCWD, "f", getuid (), -1), 0);
  CHECK_INT (fchown_or_lchown (-1, AT_FDCWD, "f", getuid (), -1), 0);
  close (fd);
}

/* dest_info hashes the name too (triple_hash): N names of ONE inode spread
   over several buckets.  src_info hashes only dev+ino (triple_hash_no_name),
   so the same N entries share a single bucket.  */
static size_t
buckets_used_for_one_inode (bool dest)
{
  struct cp_options x;
  cp_options_default (&x);
  if (dest)
    dest_info_init (&x);
  else
    src_info_init (&x);
  Hash_table *t = dest ? x.dest_info : x.src_info;
  struct stat st;
  memset (&st, 0, sizeof st);
  st.st_ino = 4242;
  st.st_dev = 7;
  char name[32];
  for (int i = 0; i < 30; i++)
    {
      snprintf (name, sizeof name, "name-%d", i);
      record_file (t, name, &st);
    }
  CHECK_INT (hash_get_n_entries (t), 30);   /* distinct names: 30 entries */
  size_t used = hash_get_n_buckets_used (t);
  hash_free (t);
  return used;
}

TEST (dest_info_hash_uses_name)
{
  CHECK (buckets_used_for_one_inode (true) > 1);
}

TEST (src_info_hash_ignores_name)
{
  CHECK_INT (buckets_used_for_one_inode (false), 1);
}

/* ======================= source_is_dst_backup ======================= */

SIGNATURE (source_is_dst_backup, bool, char const *, struct stat const *,
           int, char const *);

/* Fill the stack area that the next call's locals will occupy with V. */
static __attribute__ ((noinline)) void
paint_stack (unsigned long long v)
{
  volatile unsigned long long buf[4096];
  for (size_t i = 0; i < sizeof buf / sizeof *buf; i++)
    buf[i] = v;
}

/* When the backup name does not exist, fstatat fails and leaves its
   buffer unset: the result must not depend on that stale memory, even
   if it happens to hold the source's dev+ino.  */
TEST (source_is_dst_backup_missing_backup_ignores_stale_stat)
{
  simple_backup_suffix = "~";
  unsigned long long v = 0x5A5A5A5A5A5A5A5AULL;
  struct stat src;
  memset (&src, 0, sizeof src);
  src.st_dev = (dev_t) v;
  src.st_ino = (ino_t) v;
  for (int i = 0; i < 4; i++)
    {
      paint_stack (v);
      CHECK (!source_is_dst_backup ("f~", &src, AT_FDCWD, "f"));
    }
  CHECK (!exists ("f~"));
}

/* ======================= subst_suffix ======================= */

SIGNATURE (subst_suffix, char *, char const *, char const *, char const *);

/* Record the size of every allocation while recording is on.  */
extern void *__libc_malloc (size_t);
static volatile bool record_allocs;
static size_t last_alloc_size;
void *
malloc (size_t n)
{
  if (record_allocs)
    last_alloc_size = n;
  return __libc_malloc (n);
}

/* The result buffer is exactly prefix + new suffix + NUL bytes.  */
TEST (subst_suffix_allocates_exact_size)
{
  char const *s = "abcdef";
  struct { size_t cut; char const *ns; size_t want; char const *res; } c[] = {
    { 2, "xy", 2 + 2 + 1, "abxy" },
    { 6, "", 6 + 0 + 1, "abcdef" },
    { 0, "", 1, "" },
    { 0, "longer-suffix", 14, "longer-suffix" },
  };
  for (size_t i = 0; i < sizeof c / sizeof *c; i++)
    {
      record_allocs = true;
      last_alloc_size = 0;
      char *r = subst_suffix (s, s + c[i].cut, c[i].ns);
      record_allocs = false;
      CHECK_INT (last_alloc_size, c[i].want);
      CHECK_STR (r, c[i].res);
      free (r);
    }
}

/* ======================= set_owner: restrictive window ================ */

/* A newly created destination never gets the restrictive temporary mode,
   whatever the mode options say (DST_SB is only used when !NEW_DST).  */
TEST (set_owner_new_dst_never_restricts_mode)
{
  write_file ("dst", "", 0666);
  struct stat dst = lst ("dst");
  struct stat src = fake_src (getuid (), getgid (), 0600);
  capture (stderr, "err");
  for (int opt = 0; opt < 3; opt++)
    {
      struct cp_options x;
      cp_options_default (&x);
      x.preserve_mode = opt == 0;
      x.move_mode = opt == 1;
      x.set_mode = opt == 2;
      x.mode = 0;
      CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, true, &dst),
                 1);
      CHECK_INT (file_mode ("dst") & 07777, 0666);
    }
  fflush (stderr);
  CHECK_STR (read_file ("err"), "");
}

/* A setgid bit on the old mode forces the restrictive window even when
   the new mode keeps every bit (02750 & 02750 & 0700 = 0700).  */
TEST (set_owner_existing_dst_setgid_triggers_restriction)
{
  struct cp_options x;
  cp_options_default (&x);
  x.preserve_mode = true;
  write_file ("dst", "", 02750);
  if ((file_mode ("dst") & 07777) != 02750)
    SKIP ("cannot set the setgid bit here");
  struct stat dst = lst ("dst");
  struct stat src = fake_src (getuid (), getgid (), 02750);
  CHECK_INT (set_owner (&x, "dst", AT_FDCWD, "dst", -1, &src, false, &dst), 1);
  CHECK_INT (file_mode ("dst") & 07777, 0700);
}
