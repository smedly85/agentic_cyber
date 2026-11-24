/* force-link.c: force_symlinkat, try_symlink.  */
#include "force-link.c"
#include "unit.h"

#include <dirent.h>

SIGNATURE (force_symlinkat, int, char const *, int, char const *, bool, int);
SIGNATURE (try_symlink, int, char *, void *);

/* ---- local helpers ---- */

static ino_t
ino_of (char const *path)
{
  struct stat st;
  if (lstat (path, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", path, strerror (errno));
  return st.st_ino;
}

/* readlink into a static buffer; NULL if not a symlink.  */
static char const *
link_target (char const *path)
{
  static char buf[8192];
  ssize_t n = readlink (path, buf, sizeof buf - 1);
  if (n < 0)
    return NULL;
  buf[n] = '\0';
  return buf;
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

/* ================= try_symlink ================= */

TEST (try_symlink_creates_symlink)
{
  struct symlink_arg a = { "some/target", AT_FDCWD };
  char dest[] = "lnk";
  CHECK_INT (try_symlink (dest, &a), 0);
  CHECK (S_ISLNK (file_mode ("lnk")));
  CHECK_STR (link_target ("lnk"), "some/target");
}

TEST (try_symlink_existing_eexist)
{
  write_file ("lnk", "keep", 0644);
  struct symlink_arg a = { "t", AT_FDCWD };
  char dest[] = "lnk";
  errno = 0;
  CHECK_INT (try_symlink (dest, &a), -1);
  CHECK_ERRNO (EEXIST);
  CHECK (S_ISREG (file_mode ("lnk")));
  CHECK_STR (read_file ("lnk"), "keep");
}

TEST (try_symlink_uses_dirfd)
{
  make_dir ("d", 0755);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (dfd >= 0);
  struct symlink_arg a = { "../x", dfd };
  char dest[] = "lnk";
  CHECK_INT (try_symlink (dest, &a), 0);
  CHECK_STR (link_target ("d/lnk"), "../x");
  CHECK (!exists ("lnk"));
  close (dfd);
}

TEST (try_symlink_missing_dir_enoent)
{
  struct symlink_arg a = { "t", AT_FDCWD };
  char dest[] = "nodir/lnk";
  errno = 0;
  CHECK_INT (try_symlink (dest, &a), -1);
  CHECK_ERRNO (ENOENT);
}

/* ================= force_symlinkat ================= */

TEST (force_symlinkat_new_returns_0)
{
  CHECK_INT (force_symlinkat ("target", AT_FDCWD, "lnk", false, -1), 0);
  CHECK (S_ISLNK (file_mode ("lnk")));
  CHECK_STR (link_target ("lnk"), "target");
  CHECK (!exists ("target"));          /* dangling is fine */
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_new_with_force_returns_0)
{
  CHECK_INT (force_symlinkat ("/abs/target", AT_FDCWD, "lnk", true, -1), 0);
  CHECK_STR (link_target ("lnk"), "/abs/target");
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_errno_zero_means_already_done)
{
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "lnk", true, 0), 0);
  CHECK (!exists ("lnk"));
}

TEST (force_symlinkat_positive_errno_passed_through)
{
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "lnk", true, EPERM), EPERM);
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "lnk", false, ENOSPC), ENOSPC);
  CHECK (!exists ("lnk"));
}

TEST (force_symlinkat_eexist_without_force)
{
  CHECK_INT (symlink ("old", "lnk"), 0);
  ino_t ino = ino_of ("lnk");
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, "lnk", false, -1), EEXIST);
  CHECK_STR (link_target ("lnk"), "old");
  CHECK (ino_of ("lnk") == ino);
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_given_eexist_without_force)
{
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, "lnk", false, EEXIST), EEXIST);
  CHECK (!exists ("lnk"));
}

TEST (force_symlinkat_force_replaces_symlink)
{
  CHECK_INT (symlink ("old", "lnk"), 0);
  ino_t ino = ino_of ("lnk");
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, "lnk", true, -1), -1);
  CHECK_STR (link_target ("lnk"), "new");
  CHECK (ino_of ("lnk") != ino);
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_force_replaces_regular_file)
{
  write_file ("f", "content", 0600);
  write_file ("keep", "k", 0600);
  CHECK_INT (link ("f", "other"), 0);
  CHECK_INT (force_symlinkat ("keep", AT_FDCWD, "f", true, -1), -1);
  CHECK (S_ISLNK (file_mode ("f")));
  CHECK_STR (link_target ("f"), "keep");
  CHECK_STR (read_file ("f"), "k");            /* follows to keep */
  CHECK_STR (read_file ("other"), "content");  /* old inode survives via other link */
  CHECK_INT (count_entries ("."), 3);
}

TEST (force_symlinkat_force_same_target)
{
  CHECK_INT (symlink ("t", "lnk"), 0);
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "lnk", true, -1), -1);
  CHECK_STR (link_target ("lnk"), "t");
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_given_eexist_with_force_skips_first_attempt)
{
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "lnk", true, EEXIST), -1);
  CHECK_STR (link_target ("lnk"), "t");
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_force_in_subdir)
{
  make_dir ("sub", 0755);
  write_file ("sub/lnk", "x", 0644);
  CHECK_INT (force_symlinkat ("../target", AT_FDCWD, "sub/lnk", true, -1), -1);
  CHECK_STR (link_target ("sub/lnk"), "../target");
  CHECK_INT (count_entries ("sub"), 1);
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_dirfd)
{
  make_dir ("d", 0755);
  CHECK_INT (symlink ("old", "d/lnk"), 0);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK_INT (force_symlinkat ("new", dfd, "lnk", true, -1), -1);
  CHECK_STR (link_target ("d/lnk"), "new");
  CHECK_INT (force_symlinkat ("x", dfd, "n2", false, -1), 0);
  CHECK_STR (link_target ("d/n2"), "x");
  CHECK_INT (count_entries ("d"), 2);
  CHECK_INT (count_entries ("."), 1);
  CHECK (fcntl (dfd, F_GETFD) >= 0);
  close (dfd);
}

TEST (force_symlinkat_empty_target_enoent)
{
  CHECK_INT (force_symlinkat ("", AT_FDCWD, "lnk", true, -1), ENOENT);
  CHECK (!exists ("lnk"));
}

TEST (force_symlinkat_given_eexist_empty_target_tempname_fails)
{
  /* The temporary symlink cannot be made (ENOENT for an empty target);
     try_tempname_len gives up without retrying.  */
  write_file ("lnk", "keep", 0644);
  CHECK_INT (force_symlinkat ("", AT_FDCWD, "lnk", true, EEXIST), ENOENT);
  CHECK_STR (read_file ("lnk"), "keep");
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_missing_dir_enoent)
{
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "nodir/lnk", true, -1), ENOENT);
  CHECK_INT (count_entries ("."), 0);
}

TEST (force_symlinkat_enotdir)
{
  write_file ("file", "F", 0644);
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "file/lnk", true, -1), ENOTDIR);
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_enametoolong)
{
  char name[400];
  memset (name, 'n', 300);
  name[300] = '\0';
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, name, true, -1), ENAMETOOLONG);
  /* Target longer than PATH_MAX.  */
  char *big = malloc (5000);
  memset (big, 'a', 4999);
  big[4999] = '\0';
  CHECK_INT (force_symlinkat (big, AT_FDCWD, "lnk", true, -1), ENAMETOOLONG);
  CHECK_INT (count_entries ("."), 0);
  free (big);
}

TEST (force_symlinkat_eloop_in_dir)
{
  CHECK_INT (symlink ("b", "a"), 0);
  CHECK_INT (symlink ("a", "b"), 0);
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "a/lnk", true, -1), ELOOP);
}

TEST (force_symlinkat_dir_not_writable_eacces)
{
  make_dir ("ro", 0755);
  CHECK_INT (symlink ("old", "ro/lnk"), 0);
  CHECK_INT (chmod ("ro", 0555), 0);
  if (access ("ro", W_OK) == 0)
    SKIP ("running with privileges that bypass directory permissions");
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, "ro/new", true, -1), EACCES);
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, "ro/lnk", true, -1), EACCES);
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, "ro/lnk", false, -1), EEXIST);
  CHECK_STR (link_target ("ro/lnk"), "old");
  CHECK_INT (count_entries ("ro"), 1);
}

TEST (force_symlinkat_force_over_directory_rename_fails)
{
  /* Temporary symlink made, rename over a directory fails with EISDIR;
     the temporary is unlinked.  */
  make_dir ("dst", 0755);
  write_file ("dst/inside", "I", 0644);
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, "dst", true, -1), EISDIR);
  CHECK (S_ISDIR (file_mode ("dst")));
  CHECK_STR (read_file ("dst/inside"), "I");
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_symlinkat_trailing_slash_dest)
{
  /* "dir/" names the directory itself; its template has no directory
     part, so the temporary is created in the cwd and renaming it onto
     "dir/" fails (ENOTDIR: a symlink is not a directory).  */
  make_dir ("dir", 0755);
  int r = force_symlinkat ("t", AT_FDCWD, "dir/", true, -1);
  CHECK_INT (r, ENOTDIR);
  CHECK (S_ISDIR (file_mode ("dir")));
  CHECK_INT (count_entries ("."), 1);
  CHECK_INT (count_entries ("dir"), 0);
}

TEST (force_symlinkat_long_dir_uses_malloc_template)
{
  char dir[300];
  memset (dir, 'd', 250);
  dir[250] = '\0';
  make_dir (dir, 0755);
  char dst[400];
  snprintf (dst, sizeof dst, "%s/lnk", dir);
  CHECK_INT (symlink ("old", dst), 0);
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, dst, true, -1), -1);
  CHECK_STR (link_target (dst), "new");
  CHECK_INT (count_entries (dir), 1);
  char sub[400];
  snprintf (sub, sizeof sub, "%s/sub", dir);
  make_dir (sub, 0755);
  CHECK_INT (force_symlinkat ("new", AT_FDCWD, sub, true, -1), EISDIR);
  CHECK (S_ISDIR (file_mode (sub)));
  CHECK_INT (count_entries (dir), 2);
}

/* ---- allocation failure (template longer than smallsize) ---- */

#include <sys/mman.h>
#include <sys/resource.h>

static char *
huge_name_then_cap_memory (size_t len)
{
  char *name = mmap (NULL, len + 16, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (name == MAP_FAILED)
    SKIP ("mmap failed");
  memset (name, 'd', len);
  memcpy (name + len, "/lnk", 5);
  long pages = 0;
  FILE *f = fopen ("/proc/self/statm", "r");
  if (!f || fscanf (f, "%ld", &pages) != 1)
    SKIP ("cannot read /proc/self/statm");
  fclose (f);
  rlim_t cur = (rlim_t) pages * sysconf (_SC_PAGESIZE);
  struct rlimit rl = { cur + (1 << 20), cur + (1 << 20) };
  if (setrlimit (RLIMIT_AS, &rl) != 0)
    SKIP ("setrlimit RLIMIT_AS failed");
  void *probe = malloc (len);
  if (probe)
    SKIP ("address-space cap did not make malloc fail");
  return name;
}

TEST (force_symlinkat_template_malloc_failure_returns_enomem)
{
  char *name = huge_name_then_cap_memory (64 << 20);
  CHECK_INT (force_symlinkat ("t", AT_FDCWD, name, true, EEXIST), ENOMEM);
  CHECK_INT (count_entries ("."), 0);
}
