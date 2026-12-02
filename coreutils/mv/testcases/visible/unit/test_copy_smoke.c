/* Smoke test for copy.c: the signature of every function in the translation unit
   (copy.c's own, the selinux.h stubs and the system.h helper it inlines) and one
   trivial test.  */
#include "copy.c"
#include "unit.h"

SIGNATURE (copy_debug_string, char const *, enum copy_debug_val);
SIGNATURE (copy_debug_sparse_string, char const *, enum copy_debug_val);
SIGNATURE (emit_debug, void, const struct cp_options *);
SIGNATURE (follow_fstatat, int, int, char const *, struct stat *, int);
SIGNATURE (is_terminal_error, bool, int);
SIGNATURE (clone_file, int, int, int);
SIGNATURE (is_ancestor, bool, const struct stat *, const struct dir_list *);
SIGNATURE (errno_unsupported, bool, int);
SIGNATURE (copy_attr, bool, char const *, int, char const *, int, struct cp_options const *);
SIGNATURE (copy_dir, bool, char const *, char const *, int, char const *, bool, const struct stat *, struct dir_list *, const struct cp_options *, bool *, bool *);
SIGNATURE (fchmod_or_lchmod, int, int, int, char const *, mode_t);
SIGNATURE (fchown_or_lchown, int, int, int, char const *, uid_t, gid_t);
SIGNATURE (set_owner, int, const struct cp_options *, char const *, int, char const *, int, struct stat const *, bool, struct stat const *);
SIGNATURE (set_author, void, char const *, int, const struct stat *);
SIGNATURE (set_process_security_ctx, bool, char const *, char const *, mode_t, bool, const struct cp_options *);
SIGNATURE (set_file_security_ctx, bool, char const *, bool, const struct cp_options *);
SIGNATURE (handle_clone_fail, bool, int, char const *, char const *, char const *, int, bool, enum Reflink_type);
SIGNATURE (copy_reg, bool, char const *, char const *, int, char const *, const struct cp_options *, mode_t, mode_t, bool *, struct stat *);
SIGNATURE (same_file_ok, bool, char const *, struct stat const *, int, char const *, struct stat const *, const struct cp_options *, bool *);
SIGNATURE (writable_destination, bool, int, char const *, mode_t);
SIGNATURE (overwrite_ok, bool, struct cp_options const *, char const *, int, char const *, struct stat const *);
SIGNATURE (dest_info_init, void, struct cp_options *);
SIGNATURE (src_info_init, void, struct cp_options *);
SIGNATURE (abandon_move, bool, const struct cp_options *, char const *, int, char const *, struct stat const *);
SIGNATURE (emit_verbose, void, char const *, char const *, char const *, char const *);
SIGNATURE (restore_default_fscreatecon_or_die, void, void);
SIGNATURE (subst_suffix, char *, char const *, char const *, char const *);
SIGNATURE (create_hard_link, bool, char const *, int, char const *, char const *, int, char const *, bool, bool, bool);
SIGNATURE (should_dereference, bool, const struct cp_options *, bool);
SIGNATURE (source_is_dst_backup, bool, char const *, struct stat const *, int, char const *);
SIGNATURE (copy_internal, bool, char const *, char const *, int, char const *, int, struct stat const *, struct dir_list *, const struct cp_options *, bool, bool *, bool *, bool *);
SIGNATURE (valid_options, void, const struct cp_options *);
SIGNATURE (copy, bool, char const *, char const *, int, char const *, int, const struct cp_options *, bool *, bool *);
SIGNATURE (cp_options_default, void, struct cp_options *);
SIGNATURE (chown_failure_ok, bool, struct cp_options const *);
SIGNATURE (owner_failure_ok, bool, struct cp_options const *);
SIGNATURE (cached_umask, mode_t, void);
/* selinux.h stubs (no libselinux in this build) and the system.h helper in copy.o.  */
SIGNATURE (ignorable_ctx_err, bool, int);
SIGNATURE (restorecon, bool, struct selabel_handle *, char const *, bool);
SIGNATURE (defaultcon, int, struct selabel_handle *, char const *, mode_t);
SIGNATURE (dot_or_dotdot, bool, char const *);

TEST (smoke_copy_subst_suffix)
{
  CHECK_STR (subst_suffix ("dir/a.x", "a.x", "b~"), "dir/b~");
  CHECK (errno_unsupported (ENOTSUP));
  CHECK (!errno_unsupported (EACCES));
}
