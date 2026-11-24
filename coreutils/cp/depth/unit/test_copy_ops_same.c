/* same_file_ok (copy.c): every decision branch.  The stat buffers are
   computed the way copy_internal does: lstat with DEREF_NEVER, stat
   otherwise.  */
#include "copy.c"
#include "unit.h"
#include "test_copy_ops_common.h"

SIGNATURE (same_file_ok, bool, char const *, struct stat const *, int,
           char const *, struct stat const *, const struct cp_options *,
           bool *);

static int rn;   /* last *return_now: 0, 1 */

static bool
sfo (char const *src, char const *dst, struct cp_options const *x)
{
  struct stat s, d;
  if (x->dereference == DEREF_NEVER)
    s = ops_lstat (src), d = ops_lstat (dst);
  else
    s = ops_stat (src), d = ops_stat (dst);
  bool return_now = true;          /* must be reset by same_file_ok */
  ops_capture ();
  bool r = same_file_ok (src, &s, AT_FDCWD, dst, &d, x, &return_now);
  CHECK_STR (ops_grab ("err"), "");     /* never prints anything */
  CHECK_STR (ops_grab ("out"), "");
  rn = return_now;
  return r;
}

#define OPTS(...) struct cp_options x; ops_opts (&x); __VA_ARGS__

/* ---- same inode + hard_link: early return ---- */

TEST (copy_ops_same_hard_link_same_file_returns_now)
{
  OPTS (x.hard_link = true;);
  write_file ("a", "x", 0644);
  CHECK (sfo ("a", "a", &x));
  CHECK_INT (rn, 1);
  ops_link ("a", "b");
  CHECK (sfo ("a", "b", &x));
  CHECK_INT (rn, 1);
  x.dereference = DEREF_ALWAYS;
  CHECK (sfo ("a", "b", &x));
  CHECK_INT (rn, 1);
}

/* ---- distinct files ---- */

TEST (copy_ops_same_distinct_regular_files_ok)
{
  OPTS ();
  write_file ("a", "x", 0644);
  write_file ("b", "x", 0644);
  CHECK (sfo ("a", "b", &x));
  CHECK_INT (rn, 0);
  x.dereference = DEREF_ALWAYS;
  CHECK (sfo ("a", "b", &x));
  CHECK_INT (rn, 0);
  x.backup_type = simple_backups;
  CHECK (sfo ("a", "b", &x));
  x.dereference = DEREF_NEVER;
  CHECK (sfo ("a", "b", &x));
  CHECK_INT (rn, 0);
}

/* ---- the very same file ---- */

TEST (copy_ops_same_same_name_not_ok)
{
  OPTS ();
  write_file ("a", "x", 0644);
  CHECK (!sfo ("a", "a", &x));
  CHECK_INT (rn, 0);
  CHECK (!sfo ("a", "./a", &x));
  x.dereference = DEREF_ALWAYS;
  CHECK (!sfo ("a", "a", &x));
  CHECK_INT (rn, 0);
}

TEST (copy_ops_same_same_name_with_backup_not_ok)
{
  OPTS (x.backup_type = numbered_backups;);
  write_file ("a", "x", 0644);
  CHECK (!sfo ("a", "a", &x));
  CHECK (!sfo ("a", "./a", &x));
  x.dereference = DEREF_ALWAYS;
  CHECK (!sfo ("a", "a", &x));
  CHECK_INT (rn, 0);
}

TEST (copy_ops_same_hard_links_not_ok_without_backup)
{
  OPTS ();
  write_file ("a", "x", 0644);
  ops_link ("a", "b");
  CHECK (!sfo ("a", "b", &x));
  CHECK_INT (rn, 0);
  x.dereference = DEREF_ALWAYS;
  CHECK (!sfo ("a", "b", &x));
}

TEST (copy_ops_same_hard_links_ok_with_backup)
{
  OPTS (x.backup_type = simple_backups;);
  write_file ("a", "x", 0644);
  ops_link ("a", "b");
  CHECK (sfo ("a", "b", &x));
  CHECK_INT (rn, 0);
  x.dereference = DEREF_ALWAYS;
  CHECK (sfo ("a", "b", &x));
}

TEST (copy_ops_same_hard_links_remove_destination)
{
  /* unlink_dest_before_opening: distinct hard links to one file are
     OK for cp, not for mv (data-loss race).  */
  OPTS (x.unlink_dest_before_opening = true;);
  write_file ("a", "x", 0644);
  ops_link ("a", "b");
  CHECK (sfo ("a", "b", &x));
  CHECK_INT (rn, 0);
  x.dereference = DEREF_ALWAYS;
  CHECK (sfo ("a", "b", &x));
  x.move_mode = true;
  CHECK (!sfo ("a", "b", &x));
  x.dereference = DEREF_NEVER;
  CHECK (!sfo ("a", "b", &x));
  /* the same entry is never OK, even with nlink > 1 */
  x.move_mode = false;
  CHECK (!sfo ("a", "a", &x));
}

TEST (copy_ops_same_remove_destination_single_link_not_ok)
{
  OPTS (x.unlink_dest_before_opening = true;);
  write_file ("a", "x", 0644);
  CHECK (!sfo ("a", "a", &x));
  CHECK_INT (rn, 0);
}

/* ---- both symlinks, DEREF_NEVER ---- */

TEST (copy_ops_same_two_distinct_symlinks_ok)
{
  OPTS ();
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s1");
  ops_symlink ("f", "s2");
  CHECK (sfo ("s1", "s2", &x));
  CHECK_INT (rn, 0);
  ops_symlink ("other", "s3");
  CHECK (sfo ("s1", "s3", &x));
}

TEST (copy_ops_same_symlink_onto_itself_not_ok)
{
  OPTS ();
  ops_symlink ("f", "s");
  CHECK (!sfo ("s", "s", &x));
  CHECK_INT (rn, 0);
  CHECK (!sfo ("s", "./s", &x));
  x.backup_type = simple_backups;     /* same entry: backup does not help */
  CHECK (!sfo ("s", "s", &x));
}

TEST (copy_ops_same_hardlinked_symlinks)
{
  OPTS ();
  ops_symlink ("f", "s");
  ops_link ("s", "t");                 /* t: hard link to the symlink */
  CHECK (sfo ("s", "t", &x));
  CHECK_INT (rn, 1);
  x.move_mode = true;
  CHECK (!sfo ("s", "t", &x));
  CHECK_INT (rn, 1);
  x.backup_type = simple_backups;
  CHECK (sfo ("s", "t", &x));
  CHECK_INT (rn, 0);
}

/* ---- symlink vs its target, DEREF_NEVER ---- */

TEST (copy_ops_same_symlink_onto_its_target_not_ok)
{
  /* cp -P s f, where s -> f: replacing f with the link loses data */
  OPTS ();
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s");
  CHECK (!sfo ("s", "f", &x));
  CHECK_INT (rn, 0);
}

TEST (copy_ops_same_symlink_onto_its_target_hard_link_mode)
{
  OPTS (x.hard_link = true;);
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s");
  CHECK (sfo ("s", "f", &x));
  CHECK_INT (rn, 1);                   /* dst is not a symlink */
}

TEST (copy_ops_same_file_onto_symlink_to_it_hard_link_mode)
{
  OPTS (x.hard_link = true;);
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s");
  CHECK (sfo ("f", "s", &x));
  CHECK_INT (rn, 0);                   /* must replace the symlink */
}

TEST (copy_ops_same_file_onto_symlink_to_it_not_ok)
{
  /* cp -P f s, s -> f: writing through s would truncate f */
  OPTS ();
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s");
  CHECK (!sfo ("f", "s", &x));
  CHECK_INT (rn, 0);
}

TEST (copy_ops_same_file_onto_symlink_with_symbolic_link_ok)
{
  OPTS (x.symbolic_link = true;);
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s");
  CHECK (sfo ("f", "s", &x));
  CHECK_INT (rn, 0);
  x.dereference = DEREF_ALWAYS;         /* stat sbs equal: same, no unlink */
  CHECK (sfo ("f", "s", &x));
}

TEST (copy_ops_same_file_onto_symlink_remove_destination_ok)
{
  OPTS (x.unlink_dest_before_opening = true;);
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s");
  CHECK (sfo ("f", "s", &x));
  CHECK_INT (rn, 0);
  x.dereference = DEREF_ALWAYS;
  CHECK (sfo ("f", "s", &x));
}

TEST (copy_ops_same_symlink_unrelated_target_ok)
{
  OPTS ();
  write_file ("f", "x", 0644);
  write_file ("g", "y", 0644);
  ops_symlink ("f", "s");
  CHECK (sfo ("s", "g", &x));          /* src link -> f, dst g */
  CHECK_INT (rn, 0);
  CHECK (sfo ("g", "s", &x));          /* src g, dst link -> f */
  x.hard_link = true;
  CHECK (sfo ("s", "g", &x));
  CHECK_INT (rn, 0);
}

TEST (copy_ops_same_dangling_symlinks_ok)
{
  OPTS ();
  write_file ("g", "y", 0644);
  ops_symlink ("nowhere", "s");
  CHECK (sfo ("s", "g", &x));          /* stat (src) fails */
  CHECK_INT (rn, 0);
  CHECK (sfo ("g", "s", &x));          /* fstatat (dst) fails */
  CHECK_INT (rn, 0);
}

/* ---- DEREF_ALWAYS: symlinks resolved to the same file ---- */

TEST (copy_ops_same_deref_symlink_onto_target_not_ok)
{
  /* cp -L s f, s -> f */
  OPTS (x.dereference = DEREF_ALWAYS;);
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s");
  CHECK (!sfo ("s", "f", &x));
  CHECK_INT (rn, 0);
  CHECK (!sfo ("f", "s", &x));
}

TEST (copy_ops_same_deref_symlink_onto_target_with_backup)
{
  /* backing up f would leave s dangling: refuse for cp, allow for mv */
  OPTS (x.dereference = DEREF_ALWAYS; x.backup_type = simple_backups;);
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s");
  CHECK (!sfo ("s", "f", &x));
  x.move_mode = true;
  CHECK (sfo ("s", "f", &x));
  /* dst is the symlink: backing it up is fine */
  x.move_mode = false;
  CHECK (sfo ("f", "s", &x));
  /* with -H the source symlink is also resolved */
  x.dereference = DEREF_COMMAND_LINE_ARGUMENTS;
  CHECK (!sfo ("s", "f", &x));
}

TEST (copy_ops_same_deref_two_symlinks_to_same_file)
{
  OPTS (x.dereference = DEREF_ALWAYS;);
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s1");
  ops_symlink ("f", "s2");
  CHECK (!sfo ("s1", "s2", &x));       /* would truncate the source */
  x.unlink_dest_before_opening = true;
  CHECK (sfo ("s1", "s2", &x));
  CHECK_INT (rn, 0);
  x.unlink_dest_before_opening = false;
  x.symbolic_link = true;
  CHECK (sfo ("s1", "s2", &x));
  x.symbolic_link = false;
  x.move_mode = true;                  /* dst is a link: mv replaces it */
  CHECK (sfo ("s1", "s2", &x));
}

TEST (copy_ops_same_deref_entries_vanished_ok)
{
  /* same stat, but the names cannot be lstat'ed any more */
  OPTS (x.dereference = DEREF_ALWAYS;);
  write_file ("a", "x", 0644);
  struct stat s = ops_stat ("a");
  bool return_now = true;
  CHECK (same_file_ok ("a", &s, AT_FDCWD, "gone", &s, &x, &return_now));
  CHECK (!return_now);
  CHECK (same_file_ok ("gone", &s, AT_FDCWD, "a", &s, &x, &return_now));
  CHECK (!return_now);
}

/* ---- mv special case: symlink onto a hard link of its referent ---- */

TEST (copy_ops_same_move_symlink_onto_other_hard_link_ok)
{
  /* touch f && ln f l && ln -s f s:  mv s l succeeds, mv s f fails */
  OPTS (x.move_mode = true;);
  write_file ("f", "x", 0644);
  ops_link ("f", "l");
  ops_symlink ("f", "s");
  CHECK (sfo ("s", "l", &x));
  CHECK_INT (rn, 0);
  CHECK (!sfo ("s", "f", &x));
  CHECK_INT (rn, 0);
}

TEST (copy_ops_same_move_dangling_symlink_onto_multilink)
{
  /* canonicalize_file_name fails for a dangling source: falls through */
  OPTS (x.move_mode = true;);
  write_file ("f", "x", 0644);
  ops_link ("f", "l");
  ops_symlink ("nowhere", "s");
  CHECK (sfo ("s", "l", &x));          /* stat (src) fails -> ok */
}

TEST (copy_ops_same_move_symlink_onto_single_link_target)
{
  OPTS (x.move_mode = true;);
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s");
  CHECK (!sfo ("s", "f", &x));
}

/* ---- dirfd + relname ---- */

TEST (copy_ops_same_uses_dst_dirfd)
{
  OPTS ();
  make_dir ("d", 0755);
  write_file ("d/a", "x", 0644);
  write_file ("a", "y", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  struct stat s = ops_lstat ("d/a");
  bool return_now = true;
  /* the same entry reached through a dirfd */
  CHECK (!same_file_ok ("d/a", &s, dfd, "a", &s, &x, &return_now));
  CHECK (!return_now);
  /* a different entry (hard link) with backup: ok */
  ops_link ("d/a", "d/b");
  struct stat s2 = ops_lstat ("d/a");
  x.backup_type = simple_backups;
  CHECK (same_file_ok ("d/a", &s2, dfd, "b", &s2, &x, &return_now));
  CHECK (!same_file_ok ("d/a", &s2, dfd, "a", &s2, &x, &return_now));
  close (dfd);
}

/* ---- verifier additions ---- */

TEST (copy_ops_same_symbolic_link_onto_same_regular_file_not_ok)
{
  /* cp -s f f: --symbolic-link only excuses a destination that is itself
     a symlink.  */
  OPTS (x.symbolic_link = true;);
  write_file ("f", "x", 0644);
  CHECK (!sfo ("f", "f", &x));
  CHECK_INT (rn, 0);
  ops_link ("f", "g");                 /* also two hard links */
  CHECK (!sfo ("f", "g", &x));
  CHECK_INT (rn, 0);
}

TEST (copy_ops_same_deref_backup_two_symlinks_ok)
{
  /* cp -L -b s1 s2, both -> f: dst is a symlink, so backing it up does
     not leave the source dangling.  */
  OPTS (x.dereference = DEREF_ALWAYS; x.backup_type = simple_backups;);
  write_file ("f", "x", 0644);
  ops_symlink ("f", "s1");
  ops_symlink ("f", "s2");
  CHECK (sfo ("s1", "s2", &x));
  CHECK_INT (rn, 0);
  /* but a source symlink onto a regular file is refused */
  CHECK (!sfo ("s1", "f", &x));
  CHECK_INT (rn, 0);
}

TEST (copy_ops_same_move_deref_symlink_onto_other_hard_link_not_ok)
{
  /* The mv-only "symlink onto another hard link of its referent" excuse
     tests the unresolved source (src_sb is a symlink only with
     DEREF_NEVER); with dereferencing it does not apply.  */
  OPTS (x.dereference = DEREF_ALWAYS; x.move_mode = true;);
  write_file ("f", "x", 0644);
  ops_link ("f", "l");
  ops_symlink ("f", "s");
  CHECK (!sfo ("s", "l", &x));
  CHECK_INT (rn, 0);
  /* with DEREF_NEVER the same names are fine (mv s l) */
  x.dereference = DEREF_NEVER;
  CHECK (sfo ("s", "l", &x));
  CHECK_INT (rn, 0);
}
