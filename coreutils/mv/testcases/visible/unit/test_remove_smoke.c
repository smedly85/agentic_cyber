/* Smoke test for remove.c: the signature of every function in the translation unit
   (remove.c's own and the system.h helpers it inlines) and one trivial test.  */
#include "remove.c"
#include "unit.h"

SIGNATURE (cache_fstatat, int, int, char const *, struct stat *, int);
SIGNATURE (cache_stat_init, struct stat *, struct stat *);
SIGNATURE (write_protected_non_symlink, int, int, char const *, struct stat *);
SIGNATURE (get_dir_status, int, FTS const *, FTSENT const *, int *);
SIGNATURE (prompt, enum RM_status, FTS const *, FTSENT const *, bool, struct rm_options const *, enum Prompt_action, int *);
SIGNATURE (nonexistent_file_errno, bool, int);
SIGNATURE (ignorable_missing, bool, struct rm_options const *, int);
SIGNATURE (fts_skip_tree, void, FTS *, FTSENT *);
SIGNATURE (mark_ancestor_dirs, void, FTSENT *);
SIGNATURE (excise, enum RM_status, FTS *, FTSENT *, struct rm_options const *, bool);
SIGNATURE (rm_fts, enum RM_status, FTS *, FTSENT *, struct rm_options const *);
SIGNATURE (rm, enum RM_status, char *const *, struct rm_options const *);
/* system.h helpers emitted in remove.o.  */
SIGNATURE (dot_or_dotdot, bool, char const *);
SIGNATURE (readdir_ignoring_dot_and_dotdot, struct dirent const *, DIR *);
SIGNATURE (directory_status, int, int, char const *);

TEST (smoke_rm_removes_tree)
{
  make_dir ("d", 0755);
  make_dir ("d/e", 0755);
  write_file ("d/e/f", "x", 0644);
  struct rm_options x = { 0 };
  x.recursive = true;
  x.interactive = RMI_NEVER;
  x.require_restore_cwd = true;
  char *files[] = { (char *) "d", NULL };
  CHECK_INT (rm (files, &x), RM_OK);
  CHECK (!exists ("d"));
}
