/* force-link.c: force_linkat, try_link, samedir_template.  */
#include "force-link.c"
#include "unit.h"

#include <dirent.h>

SIGNATURE (force_linkat, int, int, char const *, int, char const *, int, bool, int);
SIGNATURE (try_link, int, char *, void *);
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

static nlink_t
nlink_of (char const *path)
{
  struct stat st;
  if (lstat (path, &st) != 0)
    UNIT_FAIL ("lstat %s: %s", path, strerror (errno));
  return st.st_nlink;
}

/* Number of entries (other than . and ..) in DIR.  */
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

/* Number of entries in DIR whose name starts with "Cu" (force-link temporaries).  */
static int
count_cu_temps (char const *dir)
{
  DIR *d = opendir (dir);
  if (!d)
    UNIT_FAIL ("opendir %s: %s", dir, strerror (errno));
  int n = 0;
  for (struct dirent *e; (e = readdir (d)); )
    if (strncmp (e->d_name, "Cu", 2) == 0 && strlen (e->d_name) == 8)
      n++;
  closedir (d);
  return n;
}

/* ================= samedir_template ================= */

TEST (samedir_template_bare_name_uses_buf)
{
  char buf[smallsize];
  memset (buf, 'Z', sizeof buf);
  char *t = samedir_template ("dst", buf);
  CHECK (t == buf);
  CHECK_STR (t, "CuXXXXXX");
  CHECK_INT (strlen (t), 8);
  CHECK (buf[9] == 'Z');            /* nothing written past the NUL */
}

TEST (samedir_template_empty_name)
{
  char buf[smallsize];
  char *t = samedir_template ("", buf);
  CHECK (t == buf);
  CHECK_STR (t, "CuXXXXXX");
}

TEST (samedir_template_keeps_directory_prefix)
{
  char buf[smallsize];
  CHECK_STR (samedir_template ("a/b/dst", buf), "a/b/CuXXXXXX");
  CHECK_STR (samedir_template ("/dst", buf), "/CuXXXXXX");
  CHECK_STR (samedir_template ("/", buf), "/CuXXXXXX");
  CHECK_STR (samedir_template ("//x", buf), "//CuXXXXXX");
  CHECK_STR (samedir_template ("a//b", buf), "a//CuXXXXXX");
  CHECK_STR (samedir_template ("./x", buf), "./CuXXXXXX");
  CHECK_STR (samedir_template ("../x", buf), "../CuXXXXXX");
}

TEST (samedir_template_trailing_slash_is_part_of_last_component)
{
  char buf[smallsize];
  /* last_component ("dir/") is "dir/", so the template has no directory.  */
  CHECK_STR (samedir_template ("dir/", buf), "CuXXXXXX");
  CHECK_STR (samedir_template ("a/dir//", buf), "a/CuXXXXXX");
}

TEST (samedir_template_boundary_fits_buf)
{
  /* dirlen + sizeof "CuXXXXXX" (9) == 256: exactly fits the buffer.  */
  char name[400];
  memset (name, 'd', 246);
  name[246] = '/';
  strcpy (name + 247, "file");
  char buf[smallsize];
  memset (buf, 'Z', sizeof buf);
  char *t = samedir_template (name, buf);
  CHECK (t == buf);
  CHECK_INT (strlen (t), 255);
  CHECK (memcmp (t, name, 247) == 0);
  CHECK_STR (t + 247, "CuXXXXXX");
}

TEST (samedir_template_boundary_plus_one_mallocs)
{
  /* dirlen 248 -> 257 bytes needed: malloc'd, BUF untouched.  */
  char name[400];
  memset (name, 'd', 247);
  name[247] = '/';
  strcpy (name + 248, "file");
  char buf[smallsize];
  memset (buf, 'Z', sizeof buf);
  char *t = samedir_template (name, buf);
  CHECK (t != NULL);
  CHECK (t != buf);
  CHECK_INT (strlen (t), 256);
  CHECK (memcmp (t, name, 248) == 0);
  CHECK_STR (t + 248, "CuXXXXXX");
  for (int i = 0; i < smallsize; i++)
    CHECK (buf[i] == 'Z');
  free (t);
}

TEST (samedir_template_very_long_dir)
{
  size_t n = 5000;
  char *name = malloc (n + 10);
  memset (name, 'q', n);
  name[n] = '/';
  strcpy (name + n + 1, "f");
  char buf[smallsize];
  char *t = samedir_template (name, buf);
  CHECK (t && t != buf);
  CHECK_INT (strlen (t), n + 1 + 8);
  CHECK_STR (t + n + 1, "CuXXXXXX");
  free (t);
  free (name);
}

/* ================= try_link ================= */

TEST (try_link_creates_hard_link)
{
  write_file ("src", "hello", 0640);
  struct link_arg a = { AT_FDCWD, "src", AT_FDCWD, 0 };
  char dest[] = "dst";
  CHECK_INT (try_link (dest, &a), 0);
  CHECK (ino_of ("dst") == ino_of ("src"));
  CHECK_INT (nlink_of ("src"), 2);
  CHECK_STR (read_file ("dst"), "hello");
}

TEST (try_link_existing_dest_eexist)
{
  write_file ("src", "a", 0600);
  write_file ("dst", "b", 0600);
  struct link_arg a = { AT_FDCWD, "src", AT_FDCWD, 0 };
  char dest[] = "dst";
  errno = 0;
  CHECK_INT (try_link (dest, &a), -1);
  CHECK_ERRNO (EEXIST);
  CHECK_STR (read_file ("dst"), "b");
  CHECK_INT (nlink_of ("src"), 1);
}

TEST (try_link_missing_source_enoent)
{
  struct link_arg a = { AT_FDCWD, "nope", AT_FDCWD, 0 };
  char dest[] = "dst";
  errno = 0;
  CHECK_INT (try_link (dest, &a), -1);
  CHECK_ERRNO (ENOENT);
  CHECK (!exists ("dst"));
}

TEST (try_link_uses_dirfds_and_flags)
{
  make_dir ("s", 0755);
  make_dir ("d", 0755);
  write_file ("s/target", "T", 0600);
  CHECK_INT (symlink ("target", "s/sl"), 0);
  int sfd = open ("s", O_RDONLY | O_DIRECTORY);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK (sfd >= 0 && dfd >= 0);
  struct link_arg follow = { sfd, "sl", dfd, AT_SYMLINK_FOLLOW };
  char d1[] = "followed";
  CHECK_INT (try_link (d1, &follow), 0);
  CHECK (ino_of ("d/followed") == ino_of ("s/target"));
  CHECK (S_ISREG (file_mode ("d/followed")));
  struct link_arg nofollow = { sfd, "sl", dfd, 0 };
  char d2[] = "lnk";
  CHECK_INT (try_link (d2, &nofollow), 0);
  CHECK (S_ISLNK (file_mode ("d/lnk")));
  CHECK (ino_of ("d/lnk") == ino_of ("s/sl"));
  close (sfd);
  close (dfd);
}

/* ================= force_linkat ================= */

TEST (force_linkat_new_link_returns_0)
{
  write_file ("src", "data", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, false, -1), 0);
  CHECK (ino_of ("dst") == ino_of ("src"));
  CHECK_INT (nlink_of ("src"), 2);
  CHECK_STR (read_file ("dst"), "data");
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_new_link_with_force_returns_0)
{
  write_file ("src", "data", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, -1), 0);
  CHECK (ino_of ("dst") == ino_of ("src"));
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_errno_zero_means_already_done)
{
  write_file ("src", "data", 0644);
  /* Nothing is attempted: dst is not created.  */
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, 0), 0);
  CHECK (!exists ("dst"));
  CHECK_INT (nlink_of ("src"), 1);
}

TEST (force_linkat_positive_errno_passed_through)
{
  write_file ("src", "data", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, EACCES), EACCES);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, false, EXDEV), EXDEV);
  CHECK (!exists ("dst"));
  CHECK_INT (nlink_of ("src"), 1);
}

TEST (force_linkat_eexist_without_force)
{
  write_file ("src", "new", 0644);
  write_file ("dst", "old", 0600);
  ino_t old = ino_of ("dst");
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, false, -1), EEXIST);
  CHECK (ino_of ("dst") == old);
  CHECK_STR (read_file ("dst"), "old");
  CHECK_INT (nlink_of ("src"), 1);
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_given_eexist_without_force)
{
  write_file ("src", "new", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, false, EEXIST), EEXIST);
  CHECK (!exists ("dst"));
}

TEST (force_linkat_force_replaces_existing)
{
  write_file ("src", "new", 0644);
  write_file ("dst", "old", 0600);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, -1), -1);
  CHECK (ino_of ("dst") == ino_of ("src"));
  CHECK_INT (nlink_of ("src"), 2);
  CHECK_STR (read_file ("dst"), "new");
  CHECK_INT (file_mode ("dst") & 07777, 0644);
  CHECK_INT (count_cu_temps ("."), 0);
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_force_replaces_existing_symlink)
{
  write_file ("src", "new", 0644);
  CHECK_INT (symlink ("dangling", "dst"), 0);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, -1), -1);
  CHECK (S_ISREG (file_mode ("dst")));
  CHECK (ino_of ("dst") == ino_of ("src"));
  CHECK (!exists ("dangling"));
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_given_eexist_with_force_skips_first_attempt)
{
  write_file ("src", "new", 0644);
  /* Caller says the link already failed with EEXIST; dst does not exist,
     so the temporary is simply renamed into place.  */
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, EEXIST), -1);
  CHECK (ino_of ("dst") == ino_of ("src"));
  CHECK_INT (count_cu_temps ("."), 0);
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_force_same_link_already)
{
  /* dst is already a hard link to src: renameat is a no-op, but the
     temporary must still be removed.  */
  write_file ("src", "x", 0644);
  CHECK_INT (link ("src", "dst"), 0);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, -1), -1);
  CHECK (ino_of ("dst") == ino_of ("src"));
  CHECK_INT (nlink_of ("src"), 2);
  CHECK_INT (count_cu_temps ("."), 0);
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_force_src_equals_dst)
{
  write_file ("f", "x", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "f", AT_FDCWD, "f", 0, true, -1), -1);
  CHECK_INT (nlink_of ("f"), 1);
  CHECK_STR (read_file ("f"), "x");
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_linkat_force_in_subdir_temp_in_same_dir)
{
  make_dir ("sub", 0755);
  write_file ("src", "S", 0644);
  write_file ("sub/dst", "D", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "sub/dst", 0, true, -1), -1);
  CHECK (ino_of ("sub/dst") == ino_of ("src"));
  CHECK_INT (count_entries ("sub"), 1);
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_dirfds)
{
  make_dir ("s", 0755);
  make_dir ("d", 0755);
  write_file ("s/f", "S", 0644);
  write_file ("d/g", "D", 0644);
  int sfd = open ("s", O_RDONLY | O_DIRECTORY);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  CHECK_INT (force_linkat (sfd, "f", dfd, "new", 0, false, -1), 0);
  CHECK (ino_of ("d/new") == ino_of ("s/f"));
  CHECK_INT (force_linkat (sfd, "f", dfd, "g", 0, true, -1), -1);
  CHECK (ino_of ("d/g") == ino_of ("s/f"));
  CHECK_INT (nlink_of ("s/f"), 3);
  CHECK_INT (count_entries ("d"), 2);
  /* fds are left open and usable.  */
  CHECK (fcntl (sfd, F_GETFD) >= 0 && fcntl (dfd, F_GETFD) >= 0);
  close (sfd);
  close (dfd);
}

TEST (force_linkat_symlink_follow_flag)
{
  write_file ("target", "T", 0644);
  CHECK_INT (symlink ("target", "sl"), 0);
  write_file ("dst", "D", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "sl", AT_FDCWD, "dst", AT_SYMLINK_FOLLOW, true, -1), -1);
  CHECK (S_ISREG (file_mode ("dst")));
  CHECK (ino_of ("dst") == ino_of ("target"));
  write_file ("dst2", "D", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "sl", AT_FDCWD, "dst2", 0, true, -1), -1);
  CHECK (S_ISLNK (file_mode ("dst2")));
  CHECK (ino_of ("dst2") == ino_of ("sl"));
  CHECK_INT (count_cu_temps ("."), 0);
}

TEST (force_linkat_dangling_symlink_follow_enoent)
{
  CHECK_INT (symlink ("missing", "sl"), 0);
  CHECK_INT (force_linkat (AT_FDCWD, "sl", AT_FDCWD, "dst", AT_SYMLINK_FOLLOW, true, -1), ENOENT);
  CHECK (!exists ("dst"));
  /* Without following, the dangling symlink itself is linked.  */
  CHECK_INT (force_linkat (AT_FDCWD, "sl", AT_FDCWD, "dst", 0, true, -1), 0);
  CHECK (S_ISLNK (file_mode ("dst")));
}

TEST (force_linkat_missing_source_enoent)
{
  CHECK_INT (force_linkat (AT_FDCWD, "nope", AT_FDCWD, "dst", 0, true, -1), ENOENT);
  CHECK (!exists ("dst"));
}

TEST (force_linkat_force_missing_source_with_existing_dst)
{
  /* linkat reports ENOENT for the missing source before EEXIST.  */
  write_file ("dst", "D", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "nope", AT_FDCWD, "dst", 0, true, -1), ENOENT);
  CHECK_STR (read_file ("dst"), "D");
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_linkat_given_eexist_missing_source_fails_in_tempname)
{
  /* With LINKAT_ERRNO == EEXIST the temp link attempt fails with ENOENT,
     which try_tempname_len does not retry.  */
  write_file ("dst", "D", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "nope", AT_FDCWD, "dst", 0, true, EEXIST), ENOENT);
  CHECK_STR (read_file ("dst"), "D");
  CHECK_INT (count_entries ("."), 1);
}

TEST (force_linkat_directory_source_eperm)
{
  make_dir ("dir", 0755);
  CHECK_INT (force_linkat (AT_FDCWD, "dir", AT_FDCWD, "dst", 0, true, -1), EPERM);
  CHECK (!exists ("dst"));
}

TEST (force_linkat_enotdir)
{
  write_file ("file", "F", 0644);
  write_file ("src", "S", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "file/x", AT_FDCWD, "dst", 0, true, -1), ENOTDIR);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "file/dst", 0, true, -1), ENOTDIR);
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_missing_dest_dir_enoent)
{
  write_file ("src", "S", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "nodir/dst", 0, true, -1), ENOENT);
  CHECK_INT (nlink_of ("src"), 1);
}

TEST (force_linkat_eloop)
{
  CHECK_INT (symlink ("b", "a"), 0);
  CHECK_INT (symlink ("a", "b"), 0);
  CHECK_INT (force_linkat (AT_FDCWD, "a", AT_FDCWD, "dst", AT_SYMLINK_FOLLOW, true, -1), ELOOP);
  CHECK (!exists ("dst"));
}

TEST (force_linkat_enametoolong)
{
  write_file ("src", "S", 0644);
  char name[400];
  memset (name, 'n', 300);
  name[300] = '\0';
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, name, 0, true, -1), ENAMETOOLONG);
  CHECK_INT (nlink_of ("src"), 1);
}

TEST (force_linkat_dest_dir_not_writable_eacces)
{
  make_dir ("ro", 0755);
  write_file ("src", "S", 0644);
  write_file ("ro/dst", "D", 0644);
  CHECK_INT (chmod ("ro", 0555), 0);
  if (access ("ro", W_OK) == 0)
    SKIP ("running with privileges that bypass directory permissions");
  /* New name: EACCES directly.  */
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "ro/new", 0, true, -1), EACCES);
  /* Existing name: EEXIST first, then the temporary cannot be created.  */
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "ro/dst", 0, true, -1), EACCES);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "ro/dst", 0, false, -1), EEXIST);
  CHECK_STR (read_file ("ro/dst"), "D");
  CHECK_INT (nlink_of ("src"), 1);
  CHECK_INT (count_entries ("ro"), 1);
}

TEST (force_linkat_force_over_directory_rename_fails)
{
  /* The temporary link is created but renaming it over a directory fails;
     the temporary is removed and the directory survives.  */
  write_file ("src", "S", 0644);
  make_dir ("dst", 0755);
  write_file ("dst/inside", "I", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, -1), EISDIR);
  CHECK (S_ISDIR (file_mode ("dst")));
  CHECK_STR (read_file ("dst/inside"), "I");
  CHECK_INT (nlink_of ("src"), 1);
  CHECK_INT (count_cu_temps ("."), 0);
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_force_over_empty_directory_rename_fails)
{
  write_file ("src", "S", 0644);
  make_dir ("dst", 0755);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, "dst", 0, true, -1), EISDIR);
  CHECK (S_ISDIR (file_mode ("dst")));
  CHECK_INT (nlink_of ("src"), 1);
  CHECK_INT (count_entries ("."), 2);
}

TEST (force_linkat_long_dest_dir_uses_malloc_template)
{
  /* Directory prefix longer than smallsize: the template is malloc'd.  */
  char dir[300];
  memset (dir, 'd', 250);
  dir[250] = '\0';
  make_dir (dir, 0755);
  char dst[400];
  snprintf (dst, sizeof dst, "%s/dst", dir);
  write_file ("src", "S", 0644);
  write_file (dst, "D", 0644);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, dst, 0, true, -1), -1);
  CHECK (ino_of (dst) == ino_of ("src"));
  CHECK_INT (count_entries (dir), 1);
  /* And the malloc'd-template failure path (rename over a directory).  */
  char sub[400];
  snprintf (sub, sizeof sub, "%s/sub", dir);
  make_dir (sub, 0755);
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, sub, 0, true, -1), EISDIR);
  CHECK (S_ISDIR (file_mode (sub)));
  CHECK_INT (count_entries (dir), 2);
  CHECK_INT (nlink_of ("src"), 2);
}

/* ---- allocation failure (template longer than smallsize) ---- */

#include <sys/mman.h>
#include <sys/resource.h>

/* Build a name with a LEN-byte directory prefix in an mmap'd region, then cap
   the address space just above current use so the template malloc fails.  */
static char *
huge_name_then_cap_memory (size_t len)
{
  char *name = mmap (NULL, len + 16, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
  if (name == MAP_FAILED)
    SKIP ("mmap failed");
  memset (name, 'd', len);
  memcpy (name + len, "/dst", 5);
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

TEST (samedir_template_malloc_failure_returns_null_enomem)
{
  char buf[smallsize];
  memset (buf, 'Z', sizeof buf);
  char *name = huge_name_then_cap_memory (64 << 20);
  errno = 0;
  CHECK (samedir_template (name, buf) == NULL);
  CHECK_ERRNO (ENOMEM);
  CHECK (buf[0] == 'Z');
}

TEST (force_linkat_template_malloc_failure_returns_enomem)
{
  write_file ("src", "S", 0644);
  char *name = huge_name_then_cap_memory (64 << 20);
  /* Only reached with FORCE and EEXIST (given by the caller here, since the
     name is too long for a real linkat).  */
  CHECK_INT (force_linkat (AT_FDCWD, "src", AT_FDCWD, name, 0, true, EEXIST), ENOMEM);
  CHECK_INT (nlink_of ("src"), 1);
  CHECK_INT (count_entries ("."), 1);
}
