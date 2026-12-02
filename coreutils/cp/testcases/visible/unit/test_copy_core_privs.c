/* copy() / copy_internal(): ownership/permission failures against files we
   do not own, and the security-context branches in a build without SELinux
   (gnulib stubs: restorecon/defaultcon/setfscreatecon fail with ENOTSUP).  */
#include "copy.c"
#include "unit.h"
#include "test_copy_core_util.h"

/* An empty directory owned by another user (root in the agent-c image). */
static char const *
foreign_empty_dir (void)
{
  if (geteuid () == 0)
    SKIP ("running as root: nothing is foreign");
  char const *cands[] = { "/srv", "/mnt", "/media" };
  for (size_t i = 0; i < sizeof cands / sizeof *cands; i++)
    {
      struct stat st;
      if (lstat (cands[i], &st) != 0 || !S_ISDIR (st.st_mode)
          || st.st_uid == geteuid ())
        continue;
      char *names = savedir (cands[i], SAVEDIR_SORT_NONE);
      bool empty = names && !*names;
      free (names);
      if (empty)
        return cands[i];
    }
  SKIP ("no empty directory owned by another user");
}

/* A dummy non-null selabel handle: only its non-nullness is used. */
static char dummy_handle;
#define DUMMY_LABEL ((struct selabel_handle *) &dummy_handle)

TEST (core_priv_copy_foreign_dir_ownership_not_preserved)
{
  /* -p ownership of a root-owned dir: chown fails with EPERM, which is ok
     for non-root; the copy is ours and succeeds. */
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  umask (022);
  char const *src = foreign_empty_dir ();
  struct stat ss = lst (src);
  CAP_ERR ();
  bool into;
  CHECK (cp1 (src, "d", &x, &into));
  CHECK_STR (ERR_TEXT (), "");
  CHECK (S_ISDIR (file_mode ("d")));
  CHECK_INT (lst ("d").st_uid, geteuid ());
  CHECK_INT (file_mode ("d") & 07777, ss.st_mode & 0755);
}

TEST (core_priv_copy_foreign_dir_ownership_privileged_flag)
{
  /* Claiming chown privileges turns the EPERM into an error; with
     require_preserve the copy fails (the dir itself remains). */
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  x.chown_privileges = true;
  x.require_preserve = true;
  char const *src = foreign_empty_dir ();
  CAP_ERR ();
  bool into;
  CHECK (!cp1 (src, "d", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: failed to preserve ownership for 'd': Operation not permitted\n");
  CHECK (S_ISDIR (file_mode ("d")));
}

TEST (core_priv_copy_foreign_dir_ownership_privileged_not_required)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  x.chown_privileges = true;
  char const *src = foreign_empty_dir ();
  CAP_ERR ();
  bool into;
  CHECK (cp1 (src, "d", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: failed to preserve ownership for 'd': Operation not permitted\n");
}

TEST (core_priv_preserve_mode_onto_foreign_dir_required)
{
  /* Copying an (empty) dir onto an existing root-owned dir with
     --preserve=mode: the chmod fails; require_preserve -> failure. */
  struct cp_options x; core_opts_r (&x);
  x.preserve_mode = true;
  x.require_preserve = true;
  char const *dst = foreign_empty_dir ();
  mode_t before = file_mode (dst);
  make_dir ("s", 0700);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", dst, &x, &into));
  CHECK_INT (file_mode (dst), before);
  char want[256];
  snprintf (want, sizeof want, "cp: preserving permissions for '%s': Operation not permitted\n", dst);
  CHECK_STR (ERR_TEXT (), want);
}

TEST (core_priv_preserve_mode_onto_foreign_dir_not_required)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_mode = true;
  char const *dst = foreign_empty_dir ();
  make_dir ("s", 0700);
  CAP_ERR ();
  bool into;
  CHECK (cp1 ("s", dst, &x, &into));
  CHECK_CONTAINS (ERR_TEXT (), "preserving permissions for");
}

TEST (core_priv_set_mode_onto_foreign_dir)
{
  struct cp_options x; core_opts_r (&x);
  x.set_mode = true;
  x.mode = 0700;
  char const *dst = foreign_empty_dir ();
  make_dir ("s", 0700);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", dst, &x, &into));
  CHECK_CONTAINS (ERR_TEXT (), "Operation not permitted");
}

TEST (core_priv_preserve_owner_and_mode_onto_foreign_dir)
{
  /* Different owner + --preserve=mode: set_owner first tries to clear
     permissions; that fails (EPERM, tolerated for non-root): set_owner
     returns -require_preserve. */
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = x.preserve_mode = true;
  x.require_preserve = true;
  char const *dst = foreign_empty_dir ();
  make_dir ("s", 0700);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", dst, &x, &into));
  CHECK_STR (ERR_TEXT (), "");                  /* owner_failure_ok: silent */
}

TEST (core_priv_preserve_owner_onto_foreign_dir_not_required)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_ownership = true;
  char const *dst = foreign_empty_dir ();
  make_dir ("s", 0700);
  CAP_ERR ();
  bool into;
  CHECK (cp1 ("s", dst, &x, &into));
  CHECK_STR (ERR_TEXT (), "");
  CHECK (lst (dst).st_uid != geteuid ());
}

TEST (core_priv_context_set_on_rename)
{
  /* -Z in move mode: set_file_security_ctx failures are only warnings. */
  struct cp_options x; core_opts (&x);
  x.move_mode = true;
  x.set_security_context = DUMMY_LABEL;
  write_file ("a", "x", 0644);
  CAP_ERR ();
  bool into, rs = false;
  CHECK (copy ("a", "b", AT_FDCWD, "b", 0, &x, &into, &rs));
  CHECK (rs);
  CHECK_STR (slurp ("b"), "x");
  CHECK_STR (ERR_TEXT (), "");     /* ENOTSUP is not reported */
}

TEST (core_priv_context_existing_dir_ignored)
{
  struct cp_options x; core_opts_r (&x);
  x.set_security_context = DUMMY_LABEL;
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  make_dir ("d", 0755);
  CAP_ERR ();
  bool into;
  CHECK (cp1 ("s", "d", &x, &into));
  CHECK_STR (slurp ("d/f"), "x");
  CHECK_STR (ERR_TEXT (), "");
}

TEST (core_priv_context_existing_dir_required)
{
  struct cp_options x; core_opts_r (&x);
  x.set_security_context = DUMMY_LABEL;
  x.require_preserve_context = true;
  make_dir ("s", 0755);
  write_file ("s/f", "x", 0644);
  make_dir ("d", 0755);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", "d", &x, &into));
  CHECK (!exists ("d/f"));                    /* fails before recursing */
  CHECK_STR (ERR_TEXT (), "cp: failed to set the security context of 'd': Operation not supported\n");
}

TEST (core_priv_context_existing_nondir_ignored)
{
  /* -l -f over an existing file with -Z: context failure only a warning */
  struct cp_options x; core_opts (&x);
  x.copy_as_regular = false;
  x.hard_link = true;
  x.unlink_dest_after_failed_open = true;
  x.set_security_context = DUMMY_LABEL;
  write_file ("f", "x", 0644);
  write_file ("h", "old", 0644);
  CAP_ERR ();
  bool into;
  CHECK (cp1 ("f", "h", &x, &into));
  CHECK (same_ino ("f", "h"));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (core_priv_context_existing_nondir_required)
{
  struct cp_options x; core_opts (&x);
  x.copy_as_regular = false;
  x.hard_link = true;
  x.unlink_dest_after_failed_open = true;
  x.set_security_context = DUMMY_LABEL;
  x.require_preserve_context = true;
  write_file ("f", "x", 0644);
  write_file ("h", "old", 0644);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("f", "h", &x, &into));
  CHECK (same_ino ("f", "h"));                /* link already replaced */
  CHECK_STR (ERR_TEXT (), "cp: failed to set the security context of 'h': Operation not supported\n");
  struct stat sf = lst ("f");
  CHECK (src_to_dest_lookup (sf.st_ino, sf.st_dev) == NULL);
}

TEST (core_priv_context_new_file_defaultcon_ignored)
{
  /* -Z on a new destination: defaultcon's ENOTSUP is ignorable. */
  struct cp_options x; core_opts_r (&x);
  x.set_security_context = DUMMY_LABEL;
  CHECK (mkfifo ("p", 0644) == 0);
  CAP_ERR ();
  bool into;
  CHECK (cp1 ("p", "q", &x, &into));
  CHECK (S_ISFIFO (file_mode ("q")));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (core_priv_preserve_context_symlink_dies_without_selinux)
{
  /* --preserve=context (not required) on a symlink: after creating it,
     restore_default_fscreatecon_or_die calls the stub setfscreatecon,
     which fails, so the process exits 1. (cp itself only enables
     preserve_security_context when SELinux is enabled.) */
  struct cp_options x; core_opts (&x);
  x.preserve_security_context = true;
  CHECK (symlink ("t", "s") == 0);
  CAP_ERR ();
  bool into;
  CHECK_EXITS (1, cp1 ("s", "c", &x, &into));
  CHECK_STR (link_target ("c"), "t");
  CHECK_STR (ERR_TEXT (), "cp: failed to restore the default file creation context: Operation not supported\n");
}

TEST (core_priv_preserve_context_failure_dies_in_un_backup)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_security_context = true;
  CHECK (mkfifo ("p", 0644) == 0);
  CAP_ERR ();
  bool into;
  CHECK_EXITS (1, cp1 ("p", "nodir/q", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: cannot create fifo 'nodir/q': No such file or directory\n"
             "cp: failed to restore the default file creation context: Operation not supported\n");
}

TEST (core_priv_preserve_context_fifo_ok)
{
  /* A FIFO with --preserve=context: no fscreatecon restore on success. */
  struct cp_options x; core_opts_r (&x);
  x.preserve_security_context = true;
  CHECK (mkfifo ("p", 0644) == 0);
  CAP_ERR ();
  bool into;
  CHECK (cp1 ("p", "q", &x, &into));
  CHECK (S_ISFIFO (file_mode ("q")));
  CHECK_STR (ERR_TEXT (), "");
}

TEST (core_priv_preserve_context_attr_only_reports)
{
  /* --attributes-only makes every context error reportable. */
  struct cp_options x; core_opts_r (&x);
  x.preserve_security_context = true;
  x.data_copy_required = false;
  CHECK (mkfifo ("p", 0644) == 0);
  CAP_ERR ();
  bool into;
  CHECK (cp1 ("p", "q", &x, &into));
  CHECK_STR (ERR_TEXT (), "cp: failed to get security context of 'p': Operation not supported\n");
}

TEST (core_priv_preserve_timestamps_onto_foreign_dir_required)
{
  /* utimensat on a dir we do not own fails (EPERM): with require_preserve
     the copy fails, and the foreign dir's times are unchanged. */
  struct cp_options x; core_opts_r (&x);
  x.preserve_timestamps = true;
  x.require_preserve = true;
  char const *dst = foreign_empty_dir ();
  struct stat before = lst (dst);
  make_dir ("s", 0700);
  set_time ("s", 1234);
  CAP_ERR ();
  bool into;
  CHECK (!cp1 ("s", dst, &x, &into));
  CHECK_INT (lst (dst).st_mtime, before.st_mtime);
  char want[256];
  snprintf (want, sizeof want, "cp: preserving times for '%s': Operation not permitted\n", dst);
  CHECK_STR (ERR_TEXT (), want);
}

TEST (core_priv_preserve_timestamps_onto_foreign_dir_not_required)
{
  struct cp_options x; core_opts_r (&x);
  x.preserve_timestamps = true;
  char const *dst = foreign_empty_dir ();
  make_dir ("s", 0700);
  CAP_ERR ();
  bool into;
  CHECK (cp1 ("s", dst, &x, &into));
  CHECK_CONTAINS (ERR_TEXT (), "preserving times for");
}
