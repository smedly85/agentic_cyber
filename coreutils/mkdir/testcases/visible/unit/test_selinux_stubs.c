/* The no-SELinux, no-SMACK stubs that mkdir calls in this build, tested directly:
   selinux.h (ignorable_ctx_err, restorecon, defaultcon), lib/smack.h
   (is_smack_enabled, smack_set_label_for_self, smack_new_label_from_self) and
   gnulib's <selinux/selinux.h> (setfscreatecon). mkdir's own use of them, with
   recording fakes for the enabled branches, is in test_mkdir_sefake.c.  */
#include "selinux.c"
#include <selinux/selinux.h>
#include "smack.h"
#include "unit.h"

#if HAVE_SELINUX_LABEL_H || defined HAVE_SMACK
# error "these tests describe the no-SELinux, no-smack stub build"
#endif

SIGNATURE (ignorable_ctx_err, bool, int);
SIGNATURE (restorecon, bool, struct selabel_handle *, char const *, bool);
SIGNATURE (defaultcon, int, struct selabel_handle *, char const *, mode_t);
SIGNATURE (is_smack_enabled, bool, void);
SIGNATURE (smack_set_label_for_self, int, char const *);
SIGNATURE (smack_new_label_from_self, ssize_t, char **);
SIGNATURE (setfscreatecon, int, char const *);

/* ================= ignorable_ctx_err ================= */

TEST (ignorable_ctx_err_values)
{
  CHECK (ignorable_ctx_err (ENOTSUP));
  CHECK (ignorable_ctx_err (EOPNOTSUPP));   /* same value as ENOTSUP on Linux */
  CHECK (ignorable_ctx_err (ENODATA));
  CHECK (!ignorable_ctx_err (0));
  CHECK (!ignorable_ctx_err (ENOENT));
  CHECK (!ignorable_ctx_err (EACCES));
  CHECK (!ignorable_ctx_err (EPERM));
  CHECK (!ignorable_ctx_err (EINVAL));
  CHECK (!ignorable_ctx_err (ENOSYS));
  CHECK (!ignorable_ctx_err (-ENOTSUP));
  CHECK (!ignorable_ctx_err (-ENODATA));
}

TEST (ignorable_ctx_err_accepts_every_stub_errno)
{
  /* What mkdir relies on (make_ancestor, process_dir): a stub's failure is
     ignorable, so -Z without SELinux prints nothing.  */
  errno = 0;
  CHECK (!restorecon (NULL, "x", false));
  CHECK (ignorable_ctx_err (errno));
  errno = 0;
  CHECK_INT (defaultcon (NULL, "x", S_IFDIR), -1);
  CHECK (ignorable_ctx_err (errno));
  errno = 0;
  CHECK_INT (setfscreatecon ("u:r:t:s0"), -1);
  CHECK (ignorable_ctx_err (errno));
}

/* ================= restorecon (stub) ================= */

TEST (restorecon_stub_existing_dir_untouched)
{
  make_dir ("d", 0750);
  struct stat before, after;
  CHECK_INT (lstat ("d", &before), 0);
  for (int rec = 0; rec < 2; rec++)
    {
      errno = 0;
      CHECK (restorecon (NULL, "d", rec) == false);
      CHECK_ERRNO (ENOTSUP);
    }
  CHECK_INT (lstat ("d", &after), 0);
  CHECK_INT (after.st_mode, before.st_mode);
  CHECK_INT (after.st_ino, before.st_ino);
  CHECK_INT (after.st_ctim.tv_sec, before.st_ctim.tv_sec);
  CHECK_INT (after.st_ctim.tv_nsec, before.st_ctim.tv_nsec);
}

TEST (restorecon_stub_missing_and_odd_paths)
{
  /* The stub never touches the file system: every path reports ENOTSUP,
     not ENOENT, and nothing is created.  */
  char const *paths[] = { "missing", "/nonexistent/x", "", "/", ".", "a/../b" };
  for (size_t i = 0; i < sizeof paths / sizeof *paths; i++)
    for (int rec = 0; rec < 2; rec++)
      {
        errno = EBADF;
        CHECK (!restorecon (NULL, paths[i], rec));
        CHECK_ERRNO (ENOTSUP);
      }
  CHECK (!exists ("missing"));
  CHECK (!exists ("b"));
}

TEST (restorecon_stub_handle_not_dereferenced)
{
  struct selabel_handle *h = (struct selabel_handle *) (uintptr_t) 0x1;
  errno = 0;
  CHECK (!restorecon (h, "x", true));
  CHECK_ERRNO (ENOTSUP);
}

/* ================= defaultcon (stub) ================= */

TEST (defaultcon_stub_returns_enotsup_for_every_type)
{
  mode_t modes[] = { S_IFDIR | 0777, S_IFDIR, S_IFREG | 0644, S_IFLNK | 0777,
                     S_IFIFO | 0600, S_IFCHR, S_IFBLK, S_IFSOCK, 0 };
  for (size_t i = 0; i < sizeof modes / sizeof *modes; i++)
    {
      errno = 0;
      CHECK_INT (defaultcon (NULL, "new", modes[i]), -1);
      CHECK_ERRNO (ENOTSUP);
    }
  CHECK (!exists ("new"));
}

TEST (defaultcon_stub_paths_handle_and_umask)
{
  struct selabel_handle *h = (struct selabel_handle *) (uintptr_t) 0x1;
  char const *paths[] = { "rel", "/abs/missing", "", ".", "a/b/c" };
  mode_t old = umask (027);
  for (size_t i = 0; i < sizeof paths / sizeof *paths; i++)
    {
      errno = EBADF;
      CHECK_INT (defaultcon (h, paths[i], S_IFDIR | 0700), -1);
      CHECK_ERRNO (ENOTSUP);
    }
  CHECK (!exists ("rel"));
  CHECK (!exists ("a"));
  /* The umask is untouched, so a later mkdir gets ordinary permissions.  */
  CHECK_INT (umask (027), 027);
  CHECK_INT (mkdir ("after", 0777), 0);
  CHECK_INT (file_mode ("after") & 07777, 0750);
  umask (old);
}

/* ================= setfscreatecon (gnulib stub) ================= */

TEST (setfscreatecon_stub_returns_enotsup)
{
  char const *cons[] = { "u:r:t:s0", "", "system_u:object_r:tmp_t:s0", NULL };
  for (size_t i = 0; i < sizeof cons / sizeof *cons; i++)
    {
      errno = EBADF;
      CHECK_INT (setfscreatecon (cons[i]), -1);
      CHECK_ERRNO (ENOTSUP);
    }
  /* No creation context is installed: a new directory is created normally.  */
  mode_t old = umask (022);
  CHECK_INT (mkdir ("made", 0777), 0);
  CHECK_INT (file_mode ("made") & 07777, 0755);
  umask (old);
}

/* ================= smack.h stubs ================= */

TEST (is_smack_enabled_stub_is_false_and_keeps_errno)
{
  for (int i = 0; i < 3; i++)
    {
      errno = EXDEV;
      CHECK (!is_smack_enabled ());
      CHECK_ERRNO (EXDEV);
    }
}

TEST (smack_set_label_for_self_stub_fails_without_errno)
{
  /* Returns -1 but leaves errno alone: mkdir -Z/--context=CTX under SMACK
     would report whatever errno held before (here unreachable: SMACK is off).  */
  char const *labels[] = { "_", "label", "", NULL };
  for (size_t i = 0; i < sizeof labels / sizeof *labels; i++)
    {
      errno = EXDEV;
      CHECK_INT (smack_set_label_for_self (labels[i]), -1);
      CHECK_ERRNO (EXDEV);
    }
}

TEST (smack_new_label_from_self_stub_fails_and_leaves_label)
{
  char sentinel[] = "keep";
  char *label = sentinel;
  errno = EXDEV;
  CHECK_INT (smack_new_label_from_self (&label), -1);
  CHECK_ERRNO (EXDEV);
  CHECK (label == sentinel);
  CHECK_INT (smack_new_label_from_self (NULL), -1);
}
