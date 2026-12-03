/* Hidden dual of visible/unit/test_selinux_stubs.c: the no-SELinux, no-SMACK
   stubs (selinux.h, lib/smack.h, gnulib's <selinux/selinux.h>) tested directly
   with different paths, modes, contexts, labels and errno sentinels.  */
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
  CHECK (ignorable_ctx_err (ENODATA));
  CHECK (ignorable_ctx_err (ENOTSUP));
  CHECK (ignorable_ctx_err (EOPNOTSUPP));
  CHECK (!ignorable_ctx_err (EEXIST));
  CHECK (!ignorable_ctx_err (ENOTDIR));
  CHECK (!ignorable_ctx_err (EIO));
  CHECK (!ignorable_ctx_err (ENOSPC));
  CHECK (!ignorable_ctx_err (EBADF));
  CHECK (!ignorable_ctx_err (ENOENT));
  CHECK (!ignorable_ctx_err (ENOTSUP + 1));
  CHECK (!ignorable_ctx_err (ENODATA - 1));
  CHECK (!ignorable_ctx_err (-EOPNOTSUPP));
  CHECK (!ignorable_ctx_err (1 << 20));
}

TEST (ignorable_ctx_err_accepts_every_stub_errno)
{
  errno = 0;
  CHECK_INT (setfscreatecon ("staff_u:staff_r:staff_t:s0"), -1);
  CHECK (ignorable_ctx_err (errno));
  errno = 0;
  CHECK (!restorecon (NULL, "dir.one", true));
  CHECK (ignorable_ctx_err (errno));
  errno = 0;
  CHECK_INT (defaultcon (NULL, "dir.two", S_IFDIR | 0700), -1);
  CHECK (ignorable_ctx_err (errno));
}

/* ================= restorecon (stub) ================= */

TEST (restorecon_stub_existing_dir_untouched)
{
  make_dir ("labelled", 0710);
  write_file ("labelled/inner", "data", 0640);
  struct stat before, after, fbefore, fafter;
  CHECK_INT (lstat ("labelled", &before), 0);
  CHECK_INT (lstat ("labelled/inner", &fbefore), 0);
  for (int rec = 1; rec >= 0; rec--)
    {
      errno = EINTR;
      CHECK (restorecon (NULL, "labelled", rec) == false);
      CHECK_ERRNO (ENOTSUP);
    }
  CHECK_INT (lstat ("labelled", &after), 0);
  CHECK_INT (lstat ("labelled/inner", &fafter), 0);
  CHECK_INT (after.st_mode, before.st_mode);
  CHECK_INT (after.st_ino, before.st_ino);
  CHECK_INT (after.st_ctim.tv_sec, before.st_ctim.tv_sec);
  CHECK_INT (after.st_ctim.tv_nsec, before.st_ctim.tv_nsec);
  CHECK_INT (fafter.st_mode, fbefore.st_mode);
  CHECK_INT (fafter.st_ctim.tv_nsec, fbefore.st_ctim.tv_nsec);
}

TEST (restorecon_stub_missing_and_odd_paths)
{
  char const *paths[] = { "absent.d", "/no/such/dir/y", "..", "//", "./x/./",
                          "p/../q", "trailing/" };
  for (size_t i = 0; i < sizeof paths / sizeof *paths; i++)
    for (int rec = 1; rec >= 0; rec--)
      {
        errno = ERANGE;
        CHECK (!restorecon (NULL, paths[i], rec));
        CHECK_ERRNO (ENOTSUP);
      }
  CHECK (!exists ("absent.d"));
  CHECK (!exists ("q"));
  CHECK (!exists ("x"));
  CHECK (!exists ("trailing"));
}

TEST (restorecon_stub_handle_not_dereferenced)
{
  struct selabel_handle *h = (struct selabel_handle *) (uintptr_t) 0xdead0;
  errno = 0;
  CHECK (!restorecon (h, "whatever", false));
  CHECK_ERRNO (ENOTSUP);
}

/* ================= defaultcon (stub) ================= */

TEST (defaultcon_stub_returns_enotsup_for_every_type)
{
  mode_t modes[] = { S_IFDIR | 0700, S_IFDIR | 07777, S_IFREG, S_IFREG | 0755,
                     S_IFLNK, S_IFIFO | 0644, S_IFCHR | 0600, S_IFBLK | 0660,
                     S_IFSOCK | 0777, 07777 };
  for (size_t i = 0; i < sizeof modes / sizeof *modes; i++)
    {
      errno = EAGAIN;
      CHECK_INT (defaultcon (NULL, "fresh.node", modes[i]), -1);
      CHECK_ERRNO (ENOTSUP);
    }
  CHECK (!exists ("fresh.node"));
}

TEST (defaultcon_stub_paths_handle_and_umask)
{
  struct selabel_handle *h = (struct selabel_handle *) (uintptr_t) 0x40;
  char const *paths[] = { "lvl1", "/tmp/absent-zz/q", "..", "x/y/z/w", "e/" };
  mode_t old = umask (007);
  for (size_t i = 0; i < sizeof paths / sizeof *paths; i++)
    {
      errno = ENOMEM;
      CHECK_INT (defaultcon (h, paths[i], S_IFDIR | 0755), -1);
      CHECK_ERRNO (ENOTSUP);
    }
  CHECK (!exists ("lvl1"));
  CHECK (!exists ("x"));
  CHECK (!exists ("e"));
  CHECK_INT (umask (007), 007);
  CHECK_INT (mkdir ("later", 0777), 0);
  CHECK_INT (file_mode ("later") & 07777, 0770);
  umask (old);
}

/* ================= setfscreatecon (gnulib stub) ================= */

TEST (setfscreatecon_stub_returns_enotsup)
{
  char const *cons[] = { "user_u:object_r:user_home_t:s0", "x", "::::",
                         NULL, "unconfined_u:object_r:default_t:s0-s0:c0.c1023" };
  for (size_t i = 0; i < sizeof cons / sizeof *cons; i++)
    {
      errno = ESRCH;
      CHECK_INT (setfscreatecon (cons[i]), -1);
      CHECK_ERRNO (ENOTSUP);
    }
  mode_t old = umask (077);
  CHECK_INT (mkdir ("plain.d", 0751), 0);
  CHECK_INT (file_mode ("plain.d") & 07777, 0700);
  umask (old);
}

/* ================= smack.h stubs ================= */

TEST (is_smack_enabled_stub_is_false_and_keeps_errno)
{
  int vals[] = { 0, ENOENT, ETIMEDOUT, EPIPE };
  for (size_t i = 0; i < sizeof vals / sizeof *vals; i++)
    {
      errno = vals[i];
      CHECK (!is_smack_enabled ());
      CHECK_ERRNO (vals[i]);
    }
}

TEST (smack_set_label_for_self_stub_fails_without_errno)
{
  char const *labels[] = { "*", "^", "System::Shared", NULL, "@" };
  int sentinels[] = { 0, EROFS, ENXIO, ECHILD, EDOM };
  for (size_t i = 0; i < sizeof labels / sizeof *labels; i++)
    {
      errno = sentinels[i];
      CHECK_INT (smack_set_label_for_self (labels[i]), -1);
      CHECK_ERRNO (sentinels[i]);
    }
}

TEST (smack_new_label_from_self_stub_fails_and_leaves_label)
{
  char *label = NULL;
  errno = ENOSYS;
  CHECK_INT (smack_new_label_from_self (&label), -1);
  CHECK_ERRNO (ENOSYS);
  CHECK (label == NULL);
  char buf[] = "orig";
  label = buf;
  errno = 0;
  CHECK_INT (smack_new_label_from_self (&label), -1);
  CHECK_ERRNO (0);
  CHECK (label == buf);
  CHECK_STR (label, "orig");
  CHECK_INT (smack_new_label_from_self (NULL), -1);
}
