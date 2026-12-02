/* cp.c: make_dir_parents_private and re_protect (the --parents helpers).  */
#define main cp_main
#include "cp.c"
#undef main
#include "unit.h"
#include "test_cp_util.h"

SIGNATURE (make_dir_parents_private, bool, char const *, size_t, int,
           char const *, struct dir_attr **, bool *,
           const struct cp_options *);
SIGNATURE (re_protect, bool, char const *, char const *, int, char const *,
           struct dir_attr *, const struct cp_options *);

static struct cp_options
opts (void)
{
  struct cp_options x;
  unsetenv ("POSIXLY_CORRECT");
  cp_option_init (&x);
  return x;
}

static int
dirfd_of (char const *d)
{
  int fd = open (d, O_RDONLY | O_DIRECTORY);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", d, strerror (errno));
  return fd;
}

static int
list_len (struct dir_attr *p)
{
  int n = 0;
  for (; p; p = p->next)
    n++;
  return n;
}

/* Run make_dir_parents_private in a child with output captured; the child
   reports (ret | new_dst<<1 | list_len<<2) as its exit code.  */
static int
mdpp_captured (char const *dir, size_t off, int fd, char const *fmt,
               struct cp_options const *x)
{
  int rc;
  RUN_CAPTURED (rc, ({ struct dir_attr *l = (struct dir_attr *) 1;
                       bool nd = false;
                       bool r = make_dir_parents_private (dir, off, fd, fmt,
                                                          &l, &nd, x);
                       r | nd << 1 | list_len (l) << 2; }));
  return rc;
}

/* re_protect for a destination "dst/<src>" relative to the dst dirfd */
static bool
rp4 (char const *name, int fd, struct dir_attr *l, const struct cp_options *x)
{
  return re_protect (name, name + 4, fd, name + 4, l, x);
}

/* ---------- make_dir_parents_private ---------- */

TEST (mdpp_parent_is_target_dir_returns_early)
{
  struct cp_options x = opts ();
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = (struct dir_attr *) 1;
  bool nd = true;
  /* dir_len ("dst/f") == 3 <= 4 */
  CHECK (make_dir_parents_private ("dst/f", 4, fd, "%s -> %s\n", &l, &nd, &x));
  CHECK (l == NULL);
  CHECK_INT (nd, true);          /* untouched */
  nd = false;
  CHECK (make_dir_parents_private ("dst/f", 3, fd, NULL, &l, &nd, &x));
  CHECK_INT (nd, false);
  CHECK (l == NULL);
}

TEST (mdpp_existing_parent)
{
  struct cp_options x = opts ();
  x.preserve_mode = x.preserve_timestamps = x.preserve_ownership = true;
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0700);
  make_dir ("dst/a/b", 0700);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = (struct dir_attr *) 1;
  bool nd = true;
  struct stat before = lst ("dst/a/b");
  /* All parents present: no list, nothing changed even with --preserve.  */
  CHECK (make_dir_parents_private ("dst/a/b/f", 4, fd, NULL, &l, &nd, &x));
  CHECK (l == NULL);
  CHECK_INT (nd, false);
  CHECK_INT (PERM ("dst/a"), 0700);
  struct stat after = lst ("dst/a/b");
  CHECK_INT (after.st_mtim.tv_sec, before.st_mtim.tv_sec);
  CHECK_INT (after.st_mtim.tv_nsec, before.st_mtim.tv_nsec);
}

TEST (mdpp_existing_parent_not_a_directory)
{
  struct cp_options x = opts ();
  make_dir ("dst", 0755);
  write_file ("dst/a", "x", 0644);
  int fd = dirfd_of ("dst");
  /* dst/a/b: fstatat fails (ENOTDIR) -> loop; component a is a file. */
  int rc = mdpp_captured ("dst/a/b/f", 4, fd, NULL, &x);
  CHECK_INT (rc & 1, 0);
  CHECK_STR (cp_err, "cp: 'dst/a' exists but is not a directory\n");
  /* parent itself a file (fstatat of dst/a succeeds, not a dir) */
  rc = mdpp_captured ("dst/a/f", 4, fd, NULL, &x);
  CHECK_INT (rc & 1, 0);
  CHECK_INT (rc >> 2, 0);
  CHECK_STR (cp_err, "cp: 'dst/a' exists but is not a directory\n");
  CHECK_STR (cp_out, "");
  CHECK_FILE ("dst/a", "x");
}

TEST (mdpp_creates_missing_dirs_and_list)
{
  struct cp_options x = opts ();
  umask (022);
  make_dir ("a", 0755);
  make_dir ("a/b", 0750);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  capture (stdout, "out");
  CHECK (make_dir_parents_private ("dst/a/b/f", 4, fd, "%s -> %s\n",
                                   &l, &nd, &x));
  fflush (stdout);
  CHECK_INT (nd, true);
  CHECK (S_ISDIR (file_mode ("dst/a")));
  CHECK_INT (PERM ("dst/a"), 0755);
  CHECK_INT (PERM ("dst/a/b"), 0750);
  CHECK (!exists ("dst/a/b/f"));
  CHECK_INT (list_len (l), 2);
  /* Innermost first.  */
  struct stat ab = fst ("a/b"), a = fst ("a");
  CHECK_INT (l->slash_offset, 7);
  CHECK_INT (l->st.st_ino, ab.st_ino);
  CHECK_INT (l->st.st_mode, ab.st_mode);
  CHECK_INT (l->restore_mode, false);
  CHECK_INT (l->next->slash_offset, 5);
  CHECK_INT (l->next->st.st_ino, a.st_ino);
  CHECK_INT (l->next->restore_mode, false);
  CHECK_FILE ("out", "a -> dst/a\na/b -> dst/a/b\n");
}

TEST (mdpp_no_verbose_prints_nothing)
{
  struct cp_options x = opts ();
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  int rc = mdpp_captured ("dst/a/f", 4, fd, NULL, &x);
  CHECK_INT (rc, 1 | 2 | 1 << 2);
  CHECK_STR (cp_out, "");
  CHECK_STR (cp_err, "");
  CHECK (S_ISDIR (file_mode ("dst/a")));
}

TEST (mdpp_existing_component_not_listed_without_preserve)
{
  struct cp_options x = opts ();
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0700);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a/b/f", 4, fd, NULL, &l, &nd, &x));
  CHECK_INT (list_len (l), 1);
  CHECK_INT (l->slash_offset, 7);
  CHECK_INT (nd, true);
  CHECK_INT (PERM ("dst/a"), 0700);   /* existing dir untouched */
}

TEST (mdpp_existing_component_listed_with_preserve)
{
  static int const which[] = { 0, 1, 2 };
  for (int i = 0; i < 3; i++)
    {
      struct cp_options x = opts ();
      if (which[i] == 0) x.preserve_mode = true;
      if (which[i] == 1) x.preserve_timestamps = true;
      if (which[i] == 2) x.preserve_ownership = true;
      char d[32];
      snprintf (d, sizeof d, "dst%d", i);
      if (i == 0)
        {
          make_dir ("a", 0755);
          make_dir ("a/b", 0755);
        }
      make_dir (d, 0755);
      char sub[40];
      snprintf (sub, sizeof sub, "%s/a", d);
      make_dir (sub, 0700);
      int fd = dirfd_of (d);
      char full[64];
      snprintf (full, sizeof full, "%s/a/b/f", d);
      struct dir_attr *l = NULL;
      bool nd = false;
      CHECK (make_dir_parents_private (full, strlen (d) + 1, fd, NULL,
                                       &l, &nd, &x));
      CHECK_INT (list_len (l), 2);
      CHECK_INT (l->next->restore_mode, false);
      CHECK_INT (l->next->st.st_ino, fst ("a").st_ino);
      CHECK_INT (nd, true);
    }
}

TEST (mdpp_last_component_existing_resets_new_dst)
{
  /* Component a is missing (created) but the order is a then a/b; to get
     an existing component AFTER a created one, use a/../b style names.  */
  struct cp_options x = opts ();
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/b", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  /* dst/a/../b: fstatat fails (dst/a missing); a is created -> new_dst
     true; then a/.. exists -> new_dst false.  */
  CHECK (make_dir_parents_private ("dst/a/../b/f", 4, fd, NULL, &l, &nd, &x));
  CHECK_INT (nd, false);
  CHECK (S_ISDIR (file_mode ("dst/a")));
  CHECK_INT (list_len (l), 1);
}

TEST (mdpp_adjacent_slashes)
{
  struct cp_options x = opts ();
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  capture (stdout, "out");
  CHECK (make_dir_parents_private ("dst/a///b//f", 4, fd, "[%s|%s]",
                                   &l, &nd, &x));
  fflush (stdout);
  CHECK_INT (list_len (l), 2);
  CHECK_INT (l->slash_offset, 9);
  CHECK_INT (l->next->slash_offset, 5);
  CHECK (S_ISDIR (file_mode ("dst/a/b")));
  CHECK_FILE ("out", "[a|dst/a][a///b|dst/a///b]");
}

TEST (mdpp_leading_slashes_in_source_part)
{
  /* Source part starting with '/' (absolute source names): the relative
     name used with DST_DIRFD skips the slashes.  */
  char cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd));
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  struct cp_options x = opts ();
  int fd = dirfd_of ("dst");
  char full[8192];
  snprintf (full, sizeof full, "dst%s/a/f", cwd);   /* "dst/tmp/.../a/f" */
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private (full, 3, fd, NULL, &l, &nd, &x));
  char made[8192];
  snprintf (made, sizeof made, "dst%s/a", cwd);
  CHECK (S_ISDIR (file_mode (made)));
  CHECK_INT (nd, true);
  CHECK (list_len (l) >= 3);
  CHECK_INT (l->st.st_ino, fst ("a").st_ino);
}

TEST (mdpp_source_component_missing)
{
  struct cp_options x = opts ();
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  int rc = mdpp_captured ("dst/nosuch/f", 4, fd, NULL, &x);
  CHECK_INT (rc & 1, 0);
  CHECK_STR (cp_err,
             "cp: failed to get attributes of 'nosuch': No such file or directory\n");
  CHECK (!exists ("dst/nosuch"));
}

TEST (mdpp_source_component_not_a_directory)
{
  struct cp_options x = opts ();
  write_file ("a", "x", 0644);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  int rc = mdpp_captured ("dst/a/f", 4, fd, NULL, &x);
  CHECK_INT (rc & 1, 0);
  CHECK_STR (cp_err, "cp: failed to get attributes of 'a': Not a directory\n");
  CHECK (!exists ("dst/a"));
}

TEST (mdpp_mkdir_fails_eacces)
{
  if (geteuid () == 0)
    SKIP ("root ignores directory permissions");
  struct cp_options x = opts ();
  make_dir ("a", 0755);
  make_dir ("dst", 0555);
  int fd = dirfd_of ("dst");
  int rc = mdpp_captured ("dst/a/f", 4, fd, "%s -> %s\n", &x);
  CHECK_INT (rc & 1, 0);
  CHECK_INT (rc & 2, 2);   /* new_dst was already set */
  CHECK_STR (cp_err, "cp: cannot make directory 'dst/a': Permission denied\n");
  CHECK_STR (cp_out, "");
  CHECK (!exists ("dst/a"));
}

TEST (mdpp_unwritable_source_dir_made_accessible)
{
  struct cp_options x = opts ();
  umask (022);
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  chmod ("a", 0500);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a/b/f", 4, fd, NULL, &l, &nd, &x));
  /* Temporarily u+rwx so the copy can write inside.  */
  CHECK_INT (PERM ("dst/a"), 0700);
  CHECK_INT (list_len (l), 2);
  struct dir_attr *pa = l->next;
  CHECK_INT (pa->restore_mode, true);
  CHECK_INT (pa->st.st_mode & 07777, 0500);
  CHECK (S_ISDIR (pa->st.st_mode));
  CHECK_INT (l->restore_mode, false);
  /* re_protect restores the source permissions */
  CHECK (rp4 ("dst/a/b/f", fd, l, &x));
  CHECK_INT (PERM ("dst/a"), 0500);
  CHECK_INT (PERM ("dst/a/b"), 0755);
  chmod ("dst/a", 0700);
  chmod ("a", 0700);
}

TEST (mdpp_umask_limits_mode_no_restore)
{
  struct cp_options x = opts ();
  umask (077);
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a/f", 4, fd, NULL, &l, &nd, &x));
  CHECK_INT (PERM ("dst/a"), 0700);
  CHECK_INT (l->restore_mode, false);   /* umask removal is intended */
}

TEST (mdpp_preserve_ownership_omits_group_other)
{
  struct cp_options x = opts ();
  x.preserve_ownership = true;
  umask (022);
  make_dir ("a", 0775);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a/f", 4, fd, NULL, &l, &nd, &x));
  /* created with group/other bits omitted */
  CHECK_INT (PERM ("dst/a"), 0700);
  CHECK_INT (l->restore_mode, true);
  /* omitted 075 limited by umask 022 -> 055 */
  CHECK_INT (l->st.st_mode & 07777, 0755);
  CHECK (rp4 ("dst/a/f", fd, l, &x));
  CHECK_INT (PERM ("dst/a"), 0755);
  CHECK_INT (lst ("dst/a").st_uid, geteuid ());
}

TEST (mdpp_preserve_ownership_umask_077_no_restore)
{
  struct cp_options x = opts ();
  x.preserve_ownership = true;
  umask (077);
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a/f", 4, fd, NULL, &l, &nd, &x));
  CHECK_INT (PERM ("dst/a"), 0700);
  CHECK_INT (l->restore_mode, false);
}

TEST (mdpp_preserve_mode_omits_group_other_write)
{
  struct cp_options x = opts ();
  x.preserve_mode = true;
  umask (0);
  make_dir ("a", 0777);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a/f", 4, fd, NULL, &l, &nd, &x));
  CHECK_INT (PERM ("dst/a"), 0755);
  CHECK_INT (l->restore_mode, false);    /* mode handled by xcopy_acl */
  CHECK_INT (l->st.st_mode & 07777, 0777);
  CHECK (rp4 ("dst/a/f", fd, l, &x));
  CHECK_INT (PERM ("dst/a"), 0777);
}

TEST (mdpp_preserve_mode_unwritable_source)
{
  struct cp_options x = opts ();
  x.preserve_mode = true;
  umask (022);
  make_dir ("a", 0755);
  chmod ("a", 0555);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a/f", 4, fd, NULL, &l, &nd, &x));
  CHECK_INT (PERM ("dst/a"), 0755);    /* made writable for now */
  CHECK_INT (l->restore_mode, false);
  CHECK (rp4 ("dst/a/f", fd, l, &x));
  CHECK_INT (PERM ("dst/a"), 0555);
  chmod ("a", 0755);
  chmod ("dst/a", 0755);
}

TEST (mdpp_explicit_no_preserve_mode_uses_default)
{
  struct cp_options x = opts ();
  x.explicit_no_preserve_mode = true;
  umask (022);
  make_dir ("a", 0700);
  chmod ("a", 0500);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a/f", 4, fd, NULL, &l, &nd, &x));
  CHECK_INT (PERM ("dst/a"), 0755);
  CHECK_INT (l->restore_mode, false);
  chmod ("a", 0700);
}

TEST (mdpp_setgid_source_dir)
{
  struct cp_options x = opts ();
  umask (022);
  make_dir ("a", 0755);
  if (chmod ("a", 02755) != 0 || !(file_mode ("a") & S_ISGID))
    SKIP ("cannot set setgid on a directory here");
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a/f", 4, fd, NULL, &l, &nd, &x));
  CHECK (S_ISDIR (file_mode ("dst/a")));
  CHECK_INT (PERM ("dst/a") & 0777, 0755);
}

TEST (mdpp_preserve_context_failure)
{
  /* Without SELinux, getting the source context fails; with
     --preserve=context that is fatal.  */
  struct cp_options x = opts ();
  x.preserve_security_context = true;
  x.require_preserve_context = true;
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  int rc = mdpp_captured ("dst/a/f", 4, fd, NULL, &x);
  CHECK_INT (rc & 1, 0);
  CHECK_CONTAINS (cp_err, "failed to get security context of 'a'");
  CHECK (!exists ("dst/a"));
}

TEST (mdpp_preserve_context_nonfatal)
{
  struct cp_options x = opts ();
  x.preserve_security_context = true;
  x.reduce_diagnostics = true;
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  make_dir ("a/b", 0755);
  int fd = dirfd_of ("dst");
  int rc = mdpp_captured ("dst/a/b/f", 4, fd, NULL, &x);
  CHECK_INT (rc & 1, 1);
  CHECK_STR (cp_err, "");
  CHECK (S_ISDIR (file_mode ("dst/a/b")));
}

TEST (mdpp_set_context_existing_dir_failure)
{
  /* -Z on an existing component: restorecon is unsupported here; with
     require_preserve_context the failure is fatal.  */
  struct cp_options x = opts ();
  x.set_security_context = (struct selabel_handle *) &x;   /* opaque, unused */
  x.require_preserve_context = true;
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  int fd = dirfd_of ("dst");
  int rc = mdpp_captured ("dst/a/b/f", 4, fd, NULL, &x);
  CHECK_INT (rc & 1, 0);
  CHECK_CONTAINS (cp_err, "failed to set the security context of 'dst/a'");
  CHECK (!exists ("dst/a/b"));
  /* Not required: warning only (all_errors false, reduce_diagnostics
     false, ENOTSUP is "unsupported" -> silent), and success.  */
  x.require_preserve_context = false;
  rc = mdpp_captured ("dst/a/b/f", 4, fd, NULL, &x);
  CHECK_INT (rc & 1, 1);
  CHECK (S_ISDIR (file_mode ("dst/a/b")));
}

/* ---------- re_protect ---------- */

static struct dir_attr *
attr (struct dir_attr *next, char const *src, size_t off, bool restore)
{
  struct dir_attr *p = calloc (1, sizeof *p);
  p->st = fst (src);
  p->slash_offset = off;
  p->restore_mode = restore;
  p->next = next;
  return p;
}

TEST (re_protect_empty_list)
{
  struct cp_options x = opts ();
  x.preserve_mode = x.preserve_timestamps = x.preserve_ownership = true;
  char const *name = "dst/a/f";
  CHECK (re_protect (name, name + 4, AT_FDCWD, "nonexistent", NULL, &x));
  CHECK_STR (name, "dst/a/f");
}

TEST (re_protect_nothing_requested)
{
  struct cp_options x = opts ();
  make_dir ("a", 0700);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  set_times ("dst/a", 1000, 2000);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  char name[] = "dst/a/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  CHECK_INT (PERM ("dst/a"), 0755);
  CHECK_INT (lst ("dst/a").st_mtime, 2000);
  CHECK_STR (name, "dst/a/f");
}

TEST (re_protect_timestamps)
{
  struct cp_options x = opts ();
  x.preserve_timestamps = true;
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  set_times ("a/b", 111, 222);
  set_times ("a", 333, 444);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  make_dir ("dst/a/b", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (attr (NULL, "a", 5, false), "a/b", 7, false);
  char const *name = "dst/a/b/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  CHECK_INT (lst ("dst/a/b").st_atime, 111);
  CHECK_INT (lst ("dst/a/b").st_mtime, 222);
  CHECK_INT (lst ("dst/a").st_atime, 333);
  CHECK_INT (lst ("dst/a").st_mtime, 444);
}

TEST (re_protect_timestamps_failure_stops)
{
  struct cp_options x = opts ();
  x.preserve_timestamps = true;
  make_dir ("a", 0755);
  make_dir ("b", 0755);
  set_times ("a", 5, 6);
  make_dir ("dst", 0755);
  make_dir ("dst/b", 0755);
  set_times ("dst/b", 7, 8);
  int fd = dirfd_of ("dst");
  /* first entry names dst/a (missing) -> failure; dst/b never touched */
  int rc;
  RUN_CAPTURED (rc, ({ struct dir_attr *l = attr (attr (NULL, "b", 5, false),
                                                  "a", 5, false);
                       char const *name = "dst/a/f";
                       re_protect (name, name + 4, fd, name + 4, l, &x); }));
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err,
             "cp: failed to preserve times for 'dst/a': No such file or directory\n");
  CHECK_INT (lst ("dst/b").st_mtime, 8);
}

TEST (re_protect_ownership_self)
{
  struct cp_options x = opts ();
  x.preserve_ownership = true;
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  char const *name = "dst/a/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  CHECK_INT (lst ("dst/a").st_uid, geteuid ());
  CHECK_INT (lst ("dst/a").st_gid, getegid ());
}

TEST (re_protect_ownership_eperm_tolerated)
{
  if (geteuid () == 0)
    SKIP ("root can chown");
  struct cp_options x = opts ();
  x.preserve_ownership = true;
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  l->st.st_uid = 0;     /* cannot give away to root: EPERM */
  int rc;
  RUN_CAPTURED (rc, ({ char const *name = "dst/a/f";
                       re_protect (name, name + 4, fd, name + 4, l, &x); }));
  CHECK_INT (rc, 1);
  CHECK_STR (cp_err, "");
  CHECK_INT (lst ("dst/a").st_uid, geteuid ());
  CHECK_INT (lst ("dst/a").st_gid, getegid ());
}

TEST (re_protect_ownership_eperm_fatal_with_privileges)
{
  if (geteuid () == 0)
    SKIP ("root can chown");
  struct cp_options x = opts ();
  x.preserve_ownership = true;
  x.chown_privileges = true;   /* claims privileges: failure is reported */
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  l->st.st_uid = 0;
  int rc;
  RUN_CAPTURED (rc, ({ char const *name = "dst/a/f";
                       re_protect (name, name + 4, fd, name + 4, l, &x); }));
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err,
             "cp: failed to preserve ownership for 'dst/a': Operation not permitted\n");
}

TEST (re_protect_ownership_enoent_fatal)
{
  struct cp_options x = opts ();
  x.preserve_ownership = true;
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  int rc;
  RUN_CAPTURED (rc, ({ char const *name = "dst/a/f";
                       re_protect (name, name + 4, fd, name + 4, l, &x); }));
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err,
             "cp: failed to preserve ownership for 'dst/a': No such file or directory\n");
}

TEST (re_protect_mode_via_acl_copy)
{
  struct cp_options x = opts ();
  x.preserve_mode = true;
  make_dir ("a", 0751);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0700);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, true);  /* restore_mode ignored */
  l->st.st_mode = S_IFDIR | 0710;                  /* the mode argument wins */
  char const *name = "dst/a/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  CHECK_INT (PERM ("dst/a"), 0710);
}

TEST (re_protect_mode_failure)
{
  struct cp_options x = opts ();
  x.preserve_mode = true;
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  int rc;
  RUN_CAPTURED (rc, ({ char const *name = "dst/a/f";
                       re_protect (name, name + 4, fd, name + 4, l, &x); }));
  CHECK_INT (rc, 0);
  CHECK_CONTAINS (cp_err, "preserving permissions for 'dst/a'");
}

TEST (re_protect_restore_mode)
{
  struct cp_options x = opts ();
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0700);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, true);
  l->st.st_mode = S_IFDIR | 0555;
  char const *name = "dst/a/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  CHECK_INT (PERM ("dst/a"), 0555);
  chmod ("dst/a", 0755);
}

TEST (re_protect_restore_mode_failure)
{
  struct cp_options x = opts ();
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, true);
  int rc;
  RUN_CAPTURED (rc, ({ char const *name = "dst/a/f";
                       re_protect (name, name + 4, fd, name + 4, l, &x); }));
  CHECK_INT (rc, 0);
  CHECK_STR (cp_err,
             "cp: failed to preserve permissions for 'dst/a': No such file or directory\n");
}

TEST (re_protect_all_three_in_order)
{
  /* chmod happens last, so setuid-ish bits are not cleared by chown;
     timestamps and ownership applied before.  */
  struct cp_options x = opts ();
  x.preserve_timestamps = x.preserve_ownership = x.preserve_mode = true;
  make_dir ("a", 0750);
  set_times ("a", 10, 20);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0700);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  char const *name = "dst/a/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  struct stat s = lst ("dst/a");
  CHECK_INT (s.st_mode & 07777, 0750);
  CHECK_INT (s.st_mtime, 20);
  CHECK_INT (s.st_atime, 10);
  CHECK_INT (s.st_uid, geteuid ());
}

TEST (re_protect_leading_slash_relname)
{
  /* DST_SRC_NAME begins with '/', DST_RELNAME skips it; the times are
     applied to DST_DIRFD-relative names.  */
  struct cp_options x = opts ();
  x.preserve_timestamps = true;
  make_dir ("a", 0755);
  set_times ("a", 50, 60);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 6, false);
  char const *name = "dst//a/f";
  CHECK (re_protect (name, name + 3, fd, name + 5, l, &x));
  CHECK_INT (lst ("dst/a").st_mtime, 60);
}

/* ---------- added by the independent verifier ---------- */

TEST (re_protect_outer_first_list_restores_each_name)
{
  /* re_protect must restore the '/' it overwrote after each entry, so a
     list whose shorter prefix comes first still reaches the longer name.  */
  struct cp_options x = opts ();
  x.preserve_timestamps = true;
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  set_times ("a/b", 111, 222);
  set_times ("a", 333, 444);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  make_dir ("dst/a/b", 0755);
  set_times ("dst/a/b", 1, 2);
  int fd = dirfd_of ("dst");
  /* head = "a" (offset 5), then "a/b" (offset 7) */
  struct dir_attr *l = attr (attr (NULL, "a/b", 7, false), "a", 5, false);
  char name[] = "dst/a/b/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  CHECK_INT (lst ("dst/a").st_atime, 333);
  CHECK_INT (lst ("dst/a").st_mtime, 444);
  CHECK_INT (lst ("dst/a/b").st_atime, 111);
  CHECK_INT (lst ("dst/a/b").st_mtime, 222);
  CHECK_STR (name, "dst/a/b/f");
}

TEST (re_protect_timestamps_follow_symlinked_component)
{
  /* utimensat is called without AT_SYMLINK_NOFOLLOW: a destination
     component that is a symlink to a directory gets the directory's
     times changed, not the symlink's.  */
  struct cp_options x = opts ();
  x.preserve_timestamps = true;
  make_dir ("a", 0755);
  set_times ("a", 70, 80);
  make_dir ("dst", 0755);
  make_dir ("dst/real", 0755);
  set_times ("dst/real", 5, 6);
  CHECK (symlink ("real", "dst/a") == 0);
  set_times ("dst/a", 7, 9);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  char const *name = "dst/a/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  CHECK_INT (lst ("dst/real").st_atime, 70);
  CHECK_INT (lst ("dst/real").st_mtime, 80);
  CHECK_INT (lst ("dst/a").st_mtime, 9);       /* symlink itself untouched */
  CHECK (S_ISLNK (file_mode ("dst/a")));
}

/* A supplementary group of this process other than the effective one, or -1. */
static gid_t
other_group (void)
{
  gid_t g[256];
  int n = getgroups (256, g);
  for (int i = 0; i < n; i++)
    if (g[i] != getegid ())
      return g[i];
  return (gid_t) -1;
}

TEST (re_protect_ownership_sets_group)
{
  gid_t g = other_group ();
  if (g == (gid_t) -1)
    SKIP ("process has no supplementary group to chgrp to");
  struct cp_options x = opts ();
  x.preserve_ownership = true;
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  l->st.st_gid = g;
  char const *name = "dst/a/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  CHECK_INT (lst ("dst/a").st_gid, g);
  CHECK_INT (lst ("dst/a").st_uid, geteuid ());
}

TEST (re_protect_ownership_eperm_still_sets_group)
{
  /* lchown (root, G) fails with EPERM for a normal user; that is
     tolerated and the group alone is still applied.  */
  gid_t g = other_group ();
  if (geteuid () == 0)
    SKIP ("root can chown");
  if (g == (gid_t) -1)
    SKIP ("process has no supplementary group to chgrp to");
  struct cp_options x = opts ();
  x.preserve_ownership = true;
  make_dir ("a", 0755);
  make_dir ("dst", 0755);
  make_dir ("dst/a", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = attr (NULL, "a", 5, false);
  l->st.st_uid = 0;
  l->st.st_gid = g;
  char const *name = "dst/a/f";
  CHECK (re_protect (name, name + 4, fd, name + 4, l, &x));
  CHECK_INT (lst ("dst/a").st_gid, g);
  CHECK_INT (lst ("dst/a").st_uid, geteuid ());
}

TEST (mdpp_dirlen_equal_to_offset_returns_early)
{
  /* "x/": dir_len is 0 == SRC_OFFSET, so nothing is examined or made even
     though x exists in the source and not under DST_DIRFD.  */
  struct cp_options x = opts ();
  make_dir ("x", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  int rc = mdpp_captured ("x/", 0, fd, "%s -> %s\n", &x);
  CHECK_INT (rc, 1);          /* true, new_dst untouched (false), no list */
  CHECK_STR (cp_out, "");
  CHECK_STR (cp_err, "");
  CHECK (!exists ("dst/x"));
}

TEST (mdpp_adjacent_slashes_with_preserve_one_entry_each)
{
  /* With --preserve, every component is listed; adjacent slashes must not
     produce extra entries for "a/" or "a//".  */
  struct cp_options x = opts ();
  x.preserve_timestamps = true;
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  CHECK (make_dir_parents_private ("dst/a///b//f", 4, fd, NULL, &l, &nd, &x));
  CHECK_INT (list_len (l), 2);
  CHECK_INT (l->slash_offset, 9);
  CHECK_INT (l->next->slash_offset, 5);
  CHECK_INT (l->st.st_ino, fst ("a/b").st_ino);
  CHECK_INT (l->next->st.st_ino, fst ("a").st_ino);
  CHECK_INT (nd, true);
}

TEST (mdpp_source_component_symlink_to_dir_followed)
{
  /* Source components are stat'ed (followed): a symlink to a directory
     counts as a directory, and the new dst directory gets its mode.  */
  struct cp_options x = opts ();
  umask (022);
  make_dir ("real", 0750);
  CHECK (symlink ("real", "lnk") == 0);
  make_dir ("dst", 0755);
  int fd = dirfd_of ("dst");
  struct dir_attr *l = NULL;
  bool nd = false;
  capture (stderr, "err");
  CHECK (make_dir_parents_private ("dst/lnk/f", 4, fd, NULL, &l, &nd, &x));
  fflush (stderr);
  CHECK_FILE ("err", "");
  CHECK (S_ISDIR (file_mode ("dst/lnk")));
  CHECK_INT (PERM ("dst/lnk"), 0750);
  CHECK_INT (list_len (l), 1);
  CHECK_INT (l->st.st_ino, fst ("real").st_ino);
  CHECK (S_ISDIR (l->st.st_mode));
  CHECK_INT (nd, true);
}
