/* force-link.c: gaps found by mutation testing of force_linkat,
   force_symlinkat and samedir_template (temporary file naming and
   location, cleanup through a directory fd, freeing of the template).  */
#include "force-link.c"
#include "unit.h"

#include <dirent.h>
#include <malloc.h>
#include <sys/inotify.h>

SIGNATURE (force_linkat, int, int, char const *, int, char const *, int, bool, int);
SIGNATURE (force_symlinkat, int, char const *, int, char const *, bool, int);
SIGNATURE (samedir_template, char *, char const *, char *);

/* ---- local helpers ---- */

static ino_t
ino_of (char const *path)
{
  struct stat st;
  if (lstat (path, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", path, strerror (errno));
  return st.st_ino;
}

static int
count_entries (char const *dir)
{
  DIR *d = opendir (dir);
  if (!d)
    UNIT_FAIL ("opendir %s: %s", dir, strerror (errno));
  int n = 0;
  for (struct dirent *e; (e = readdir (d)); )
    if (strcmp (e->d_name, ".") && strcmp (e->d_name, ".."))
      n++;
  closedir (d);
  return n;
}

static char const *
link_target (char const *path)
{
  static char buf[4096];
  ssize_t n = readlink (path, buf, sizeof buf - 1);
  if (n < 0)
    return NULL;
  buf[n] = '\0';
  return buf;
}

/* inotify events seen in one directory, flattened.  */
struct ev { uint32_t mask; char name[64]; };
struct evlog { struct ev e[64]; int n; };

static int
watch (char const *dir)
{
  int fd = inotify_init1 (IN_NONBLOCK);
  if (fd < 0)
    SKIP ("inotify unavailable: %s", strerror (errno));
  if (inotify_add_watch (fd, dir, IN_CREATE | IN_DELETE | IN_MOVED_FROM | IN_MOVED_TO) < 0)
    SKIP ("inotify_add_watch: %s", strerror (errno));
  return fd;
}

static void
drain (int fd, struct evlog *log)
{
  log->n = 0;
  char buf[8192] __attribute__ ((aligned (__alignof__ (struct inotify_event))));
  ssize_t len;
  while ((len = read (fd, buf, sizeof buf)) > 0)
    for (char *p = buf; p < buf + len; )
      {
        struct inotify_event *ie = (struct inotify_event *) p;
        if (log->n < 64)
          {
            log->e[log->n].mask = ie->mask;
            snprintf (log->e[log->n].name, sizeof log->e[log->n].name, "%s",
                      ie->len ? ie->name : "");
            log->n++;
          }
        p += sizeof *ie + ie->len;
      }
}

static bool
tempname_ok (char const *name)
{
  if (strlen (name) != 8 || strncmp (name, "Cu", 2) != 0)
    return false;
  for (int i = 2; i < 8; i++)
    if (!(('a' <= name[i] && name[i] <= 'z') || ('A' <= name[i] && name[i] <= 'Z')
          || ('0' <= name[i] && name[i] <= '9')))
      return false;
  return true;
}

/* ================= temporary naming and location ================= */

/* With FORCE over an existing name, a temporary "Cu" + 6 random alphanumerics
   is created in DST's directory, renamed onto DST, and nothing else is
   created there.  Over 20 runs every one of the six suffix characters must be
   randomized (a template left partly as "XXXXXX" is caught).  */
TEST (force_linkat_temp_name_created_and_renamed_in_dst_dir)
{
  make_dir ("d", 0755);
  write_file ("src", "S", 0644);
  int x_at[8] = { 0 };
  for (int run = 0; run < 20; run++)
    {
      write_file ("d/dst", "D", 0644);
      int fd = watch ("d");
      CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "d/dst", 0, true, -1), -1);
      struct evlog log;
      drain (fd, &log);
      close (fd);
      /* CREATE tmp, MOVED_FROM tmp, MOVED_TO dst (the unlink of tmp after a
         successful rename finds nothing and generates no event).  */
      CHECK_INT (log.n, 3);
      CHECK (log.e[0].mask & IN_CREATE);
      CHECK (tempname_ok (log.e[0].name));
      CHECK (log.e[1].mask & IN_MOVED_FROM);
      CHECK_STR (log.e[1].name, log.e[0].name);
      CHECK (log.e[2].mask & IN_MOVED_TO);
      CHECK_STR (log.e[2].name, "dst");
      for (int i = 2; i < 8; i++)
        x_at[i] += log.e[0].name[i] == 'X';
      CHECK (ino_of ("d/dst") == ino_of ("src"));
      CHECK_INT (count_entries ("d"), 1);
      CHECK_INT (unlink ("d/dst"), 0);
    }
  for (int i = 2; i < 8; i++)
    if (x_at[i] == 20)
      UNIT_FAIL ("template position %d was never randomized", i);
}

TEST (force_symlinkat_temp_name_created_and_renamed_in_dst_dir)
{
  make_dir ("d", 0755);
  int x_at[8] = { 0 };
  for (int run = 0; run < 20; run++)
    {
      write_file ("d/dst", "D", 0644);
      int fd = watch ("d");
      CHECK_INT (force_symlinkat ("tgt", AT_FDCWD, "d/dst", true, -1), -1);
      struct evlog log;
      drain (fd, &log);
      close (fd);
      CHECK_INT (log.n, 3);
      CHECK (log.e[0].mask & IN_CREATE);
      CHECK (tempname_ok (log.e[0].name));
      CHECK (log.e[1].mask & IN_MOVED_FROM);
      CHECK_STR (log.e[1].name, log.e[0].name);
      CHECK (log.e[2].mask & IN_MOVED_TO);
      CHECK_STR (log.e[2].name, "dst");
      for (int i = 2; i < 8; i++)
        x_at[i] += log.e[0].name[i] == 'X';
      CHECK_STR (link_target ("d/dst"), "tgt");
      CHECK_INT (count_entries ("d"), 1);
      CHECK_INT (unlink ("d/dst"), 0);
    }
  for (int i = 2; i < 8; i++)
    if (x_at[i] == 20)
      UNIT_FAIL ("template position %d was never randomized", i);
}

/* Same hard link already: renameat is a no-op, so the temporary must be
   unlinked explicitly (IN_DELETE of the temporary name).  */
TEST (force_linkat_same_link_temp_deleted_event)
{
  make_dir ("d", 0755);
  write_file ("d/src", "S", 0644);
  CHECK_INT (link ("d/src", "d/dst"), 0);
  int fd = watch ("d");
  CHECK_INT (force_linkat (AT_FDCWD, "d/src", AT_FDCWD, "d/dst", 0, true, -1), -1);
  struct evlog log;
  drain (fd, &log);
  close (fd);
  CHECK_INT (log.n, 2);
  CHECK (log.e[0].mask & IN_CREATE);
  CHECK (tempname_ok (log.e[0].name));
  CHECK (log.e[1].mask & IN_DELETE);
  CHECK_STR (log.e[1].name, log.e[0].name);
  CHECK_INT (count_entries ("d"), 2);
}

/* ================= cleanup goes through DSTDIR, not the cwd ================= */

TEST (force_linkat_dirfd_same_link_temp_removed_in_dstdir)
{
  make_dir ("d", 0755);
  write_file ("d/f", "F", 0644);
  CHECK_INT (link ("d/f", "d/g"), 0);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  CHECK_INT (force_linkat (dfd, "f", dfd, "g", 0, true, -1), -1);
  CHECK (ino_of ("d/g") == ino_of ("d/f"));
  CHECK_INT (count_entries ("d"), 2);     /* no leftover CuXXXXXX in d */
  CHECK_INT (count_entries ("."), 1);
  close (dfd);
}

TEST (force_linkat_dirfd_rename_failure_temp_removed_in_dstdir)
{
  make_dir ("d", 0755);
  make_dir ("d/sub", 0755);
  write_file ("d/f", "F", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  CHECK_INT (force_linkat (dfd, "f", dfd, "sub", 0, true, -1), EISDIR);
  CHECK_INT (count_entries ("d"), 2);
  struct stat st;
  CHECK_INT (stat ("d/f", &st), 0);
  CHECK_INT (st.st_nlink, 1);
  close (dfd);
}

TEST (force_symlinkat_dirfd_rename_failure_temp_removed_in_dstdir)
{
  make_dir ("d", 0755);
  make_dir ("d/sub", 0755);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  CHECK_INT (force_symlinkat ("t", dfd, "sub", true, -1), EISDIR);
  CHECK (S_ISDIR (file_mode ("d/sub")));
  CHECK_INT (count_entries ("d"), 1);     /* no leftover temporary symlink */
  CHECK_INT (count_entries ("."), 1);
  close (dfd);
}

/* ================= malloc'd template is freed ================= */

/* A destination directory longer than smallsize makes samedir_template
   malloc; force_linkat / force_symlinkat must free it on every path.  */
static void
make_long_dir (char *dir, size_t len)
{
  /* Two components (each under NAME_MAX): LEN 'd's with a '/' in the middle.  */
  memset (dir, 'd', len);
  dir[len] = '\0';
  dir[len / 2] = '\0';
  make_dir (dir, 0755);
  dir[len / 2] = '/';
  make_dir (dir, 0755);
}

TEST (force_linkat_frees_malloced_template)
{
  char dir[300], dst[400], sub[400];
  make_long_dir (dir, 280);
  snprintf (dst, sizeof dst, "%s/dst", dir);
  snprintf (sub, sizeof sub, "%s/sub", dir);
  make_dir (sub, 0755);
  write_file ("src", "S", 0644);
  write_file (dst, "D", 0644);
  /* Warm up (first calls may allocate lazily, e.g. tempname's state).  */
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, dst, 0, true, -1), -1);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, sub, 0, true, -1), EISDIR);
  size_t before = mallinfo2 ().uordblks;
  for (int i = 0; i < 500; i++)
    {
      CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, dst, 0, true, -1), -1);
      CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, sub, 0, true, -1), EISDIR);
    }
  size_t after = mallinfo2 ().uordblks;
  if (after > before + 1024)
    UNIT_FAIL ("heap grew by %zu bytes over 1000 calls", after - before);
  CHECK_INT (count_entries (dir), 2);
}

TEST (force_symlinkat_frees_malloced_template)
{
  char dir[300], dst[400], sub[400];
  make_long_dir (dir, 280);
  snprintf (dst, sizeof dst, "%s/dst", dir);
  snprintf (sub, sizeof sub, "%s/sub", dir);
  make_dir (sub, 0755);
  CHECK_INT (symlink ("old", dst), 0);
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, dst, true, -1), -1);
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, sub, true, -1), EISDIR);
  size_t before = mallinfo2 ().uordblks;
  for (int i = 0; i < 500; i++)
    {
      CHECK_INT (force_symlinkat ("new", AT_FDCWD, dst, true, -1), -1);
      CHECK_INT (force_symlinkat ("new", AT_FDCWD, sub, true, -1), EISDIR);
    }
  size_t after = mallinfo2 ().uordblks;
  if (after > before + 1024)
    UNIT_FAIL ("heap grew by %zu bytes over 1000 calls", after - before);
  CHECK_STR (link_target (dst), "new");
  CHECK_INT (count_entries (dir), 2);
}

/* The short (stack-buffer) path must not allocate either.  */
TEST (force_linkat_short_template_no_heap_growth)
{
  write_file ("src", "S", 0644);
  write_file ("dst", "D", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, -1), -1);
  size_t before = mallinfo2 ().uordblks;
  for (int i = 0; i < 500; i++)
    CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, -1), -1);
  CHECK (mallinfo2 ().uordblks <= before + 1024);
}

/* ================= first attempt's errno is returned as is ================= */

TEST (force_linkat_first_attempt_errno_values)
{
  write_file ("src", "S", 0644);
  make_dir ("dir", 0755);
  CHECK_INT (force_linkat (AT_FDCWD, "missing", AT_FDCWD, "x", 0, false, -1), ENOENT);
  CHECK_INT (force_linkat (AT_FDCWD, "dir", AT_FDCWD, "x", 0, false, -1), EPERM);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dir", 0, false, -1), EEXIST);
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_symlinkat_first_attempt_errno_values)
{
  make_dir ("dir", 0755);
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "nodir/x", false, -1), ENOENT);
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "dir", false, -1), EEXIST);
  CHECK_INT (force_symlinkat ("", AT_FDCWD, "x", false, -1), ENOENT);
  CHECK_INT (count_entries ("."), 1);
}

/* ================= rename failure errno is the real one ================= */

TEST (force_linkat_trailing_slash_dest_rename_enotdir)
{
  /* "dir/" exists (EEXIST); its template has no directory part, so the
     temporary link is made in the cwd and renaming it onto "dir/" fails
     with ENOTDIR (not EISDIR); the temporary is removed.  */
  write_file ("src", "S", 0644);
  make_dir ("dir", 0755);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dir/", 0, true, -1), ENOTDIR);
  CHECK (S_ISDIR (file_mode ("dir")));
  CHECK_INT (count_entries ("dir"), 0);
  CHECK_INT (count_entries ("."), 2);
  struct stat st;
  CHECK_INT (stat ("src", &st), 0);
  CHECK_INT (st.st_nlink, 1);
}
