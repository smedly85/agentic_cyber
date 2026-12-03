/* remove.c: rm_fts, the per-entry dispatcher, one test group per fts_info
   case and per command-line check ('.'/'..', --preserve-root, and
   --preserve-root=all, --one-file-system).  Branches that call fts_read
   (fts_skip_tree) run on a real stream; the rest also on hand-built entries
   so a single field can be varied.  */
#include "remove.c"
#include "unit.h"
#include "test_remove_util.h"

SIGNATURE (rm_fts, enum RM_status, FTS *, FTSENT *, struct rm_options const *);

static struct rm_options
recursive_opts (void)
{
  struct rm_options x = plain_opts ();
  x.recursive = true;
  return x;
}

/* The path of the next entry, or "(end)".  */
static char const *
next_path (FTS *fts)
{
  FTSENT *e = fts_read (fts);
  return e ? e->fts_path : "(end)";
}

/* ---- FTS_D without -r ---- */

TEST (rm_fts_dir_not_recursive_is_eisdir)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  write_file ("z", "", 0644);
  char *files[] = { (char *) "d", (char *) "z", NULL };
  FTS *fts = real_fts (files, false);
  struct rm_options x = plain_opts ();
  begin_capture ();
  FTSENT *d = fts_read (fts);
  CHECK_INT (rm_fts (fts, d, &x), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'd': Is a directory\n");
  /* d's contents and its post-order visit were consumed.  */
  CHECK_STR (next_path (fts), "z");
  CHECK_STR (next_path (fts), "(end)");
  CHECK_INT (fts_close (fts), 0);
  CHECK (exists ("d/x"));
}

TEST (rm_fts_dir_not_recursive_with_d_defers_to_postorder)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  struct rm_options x = plain_opts ();
  x.remove_empty_directories = true;
  begin_capture ();
  FTSENT *d = fts_read (fts);
  CHECK_INT (rm_fts (fts, d, &x), RM_OK);
  CHECK_STR (err (), "");
  /* The contents are skipped; d comes back post-order.  */
  FTSENT *e = fts_read (fts);
  CHECK_STR (e->fts_path, "d");
  CHECK_INT (e->fts_info, FTS_DP);
  CHECK (exists ("d/x"));
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'd': Directory not empty\n");
  CHECK_INT (fts_close (fts), 0);
}

/* ---- FTS_D: '.' and '..' ---- */

TEST (rm_fts_refuses_dot_and_dotdot)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  char const *names[] = { ".", "..", "./", "d/.", "d/..", "d/../", "d/./", "./." };
  for (size_t i = 0; i < countof (names); i++)
    {
      char *files[] = { (char *) names[i], NULL };
      FTS *fts = real_fts (files, false);
      struct rm_options x;
      mv_rm_options (&x);
      begin_capture ();
      FTSENT *e = fts_read (fts);
      CHECK_INT (e->fts_info, FTS_D);
      CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
      char want[256];
      snprintf (want, sizeof want, "mv: refusing to remove '.' or '..' directory:"
                " skipping '%s'\n", names[i]);
      CHECK_STR (err (), want);
      CHECK_STR (next_path (fts), "(end)");
      CHECK_INT (fts_close (fts), 0);
    }
  CHECK (exists ("d/x"));
}

TEST (rm_fts_dot_check_only_at_root_level)
{
  /* Inside the tree "." never appears (no FTS_SEEDOT); a name starting with
     dots is an ordinary entry.  */
  make_dir ("d", 0755);
  make_dir ("d/...", 0755);
  make_dir ("d/.x", 0755);
  char *files[] = { (char *) "d", NULL };
  struct rm_options x;
  mv_rm_options (&x);
  begin_capture ();
  FTS *fts = real_fts (files, false);
  for (FTSENT *e; (e = fts_read (fts)); )
    CHECK_INT (rm_fts (fts, e, &x), RM_OK);
  CHECK_INT (fts_close (fts), 0);
  CHECK_STR (err (), "");
  CHECK (!exists ("d"));
}

/* ---- FTS_D: --preserve-root ---- */

static struct dev_ino
dev_ino_of (char const *path)
{
  struct stat st;
  if (lstat (path, &st) != 0)
    UNIT_FAIL ("lstat %s", path);
  return (struct dev_ino) { .st_ino = st.st_ino, .st_dev = st.st_dev };
}

TEST (rm_fts_preserve_root_refuses_same_inode)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  make_symlink ("d", "ld");
  struct dev_ino di = dev_ino_of ("d");
  struct rm_options x = recursive_opts ();
  x.root_dev_ino = &di;   /* pretend d is "/" */
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  begin_capture ();
  FTSENT *e = fts_read (fts);
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_STR (err (), "mv: it is dangerous to operate recursively on 'd' (same as '/')\n"
                     "mv: use --no-preserve-root to override this failsafe\n");
  CHECK_STR (next_path (fts), "(end)");
  CHECK_INT (fts_close (fts), 0);
  CHECK (exists ("d/x"));
}

TEST (rm_fts_preserve_root_message_for_slash)
{
  /* The fts_path "/" itself gets the short message (the entry is d, so
     nothing real is at stake).  */
  make_dir ("d", 0755);
  struct dev_ino di = dev_ino_of ("d");
  struct rm_options x = recursive_opts ();
  x.root_dev_ino = &di;
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  begin_capture ();
  FTSENT *e = fts_read (fts);
  char *saved = e->fts_path;
  e->fts_path = (char *) "/";
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  e->fts_path = saved;
  CHECK_STR (err (), "mv: it is dangerous to operate recursively on '/'\n"
                     "mv: use --no-preserve-root to override this failsafe\n");
  CHECK_INT (fts_close (fts), 0);
  CHECK (exists ("d"));
}

TEST (rm_fts_preserve_root_only_matches_dev_and_ino)
{
  make_dir ("d", 0755);
  make_dir ("e", 0755);
  struct dev_ino di = dev_ino_of ("e");
  struct rm_options x = recursive_opts ();
  x.root_dev_ino = &di;
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  begin_capture ();
  FTSENT *ent = fts_read (fts);
  CHECK_INT (rm_fts (fts, ent, &x), RM_OK);
  di.st_ino = ent->fts_statp->st_ino;
  di.st_dev = ent->fts_statp->st_dev + 1;   /* same inode number elsewhere */
  CHECK_INT (rm_fts (fts, ent, &x), RM_OK);
  x.root_dev_ino = NULL;                   /* --no-preserve-root */
  CHECK_INT (rm_fts (fts, ent, &x), RM_OK);
  CHECK_STR (err (), "");
  CHECK_INT (fts_close (fts), 0);
}

TEST (rm_fts_preserve_root_only_at_root_level)
{
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  struct dev_ino di = dev_ino_of ("d/s");
  struct rm_options x = recursive_opts ();
  x.root_dev_ino = &di;
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  begin_capture ();
  for (FTSENT *e; (e = fts_read (fts)); )
    CHECK_INT (rm_fts (fts, e, &x), RM_OK);
  CHECK_INT (fts_close (fts), 0);
  CHECK_STR (err (), "");
  CHECK (!exists ("d"));
}

TEST (rm_fts_mv_options_protect_real_root)
{
  /* mv's rm_option_init records "/"; an entry that is "/" is refused before
     anything is touched (checked on a stream over "/" without traversing it).  */
  struct rm_options x;
  mv_rm_options (&x);
  CHECK (x.root_dev_ino != NULL);
  char *files[] = { (char *) "/", NULL };
  FTS *fts = real_fts (files, false);
  begin_capture ();
  FTSENT *e = fts_read (fts);
  CHECK_STR (e->fts_path, "/");
  CHECK_INT (e->fts_info, FTS_D);
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_STR (err (), "mv: it is dangerous to operate recursively on '/'\n"
                     "mv: use --no-preserve-root to override this failsafe\n");
  CHECK_STR (next_path (fts), "(end)");
  CHECK_INT (fts_close (fts), 0);
}

/* ---- FTS_D: --preserve-root=all ---- */

TEST (rm_fts_preserve_all_root_same_device_passes)
{
  make_dir ("d", 0755);
  struct rm_options x = recursive_opts ();
  x.preserve_all_root = true;
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  begin_capture ();
  FTSENT *e = fts_read (fts);
  CHECK_INT (rm_fts (fts, e, &x), RM_OK);
  CHECK_STR (err (), "");
  e = fts_read (fts);
  CHECK_INT (e->fts_info, FTS_DP);
  CHECK_INT (rm_fts (fts, e, &x), RM_OK);
  CHECK_INT (fts_close (fts), 0);
  CHECK (!exists ("d"));
}

TEST (rm_fts_preserve_all_root_parent_stat_fails)
{
  skip_if_root ();
  make_dir ("u", 0755);
  CHECK_INT (chmod ("u", 0600), 0);   /* readable, but u/.. cannot be reached */
  struct rm_options x = recursive_opts ();
  x.preserve_all_root = true;
  char *files[] = { (char *) "u", NULL };
  FTS *fts = real_fts (files, false);
  begin_capture ();
  FTSENT *e = fts_read (fts);
  CHECK_INT (e->fts_info, FTS_D);
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_STR (err (), "mv: failed to stat 'u/..': skipping 'u'\n");
  CHECK_STR (next_path (fts), "(end)");
  CHECK_INT (fts_close (fts), 0);
  CHECK (exists ("u"));
}

TEST (rm_fts_preserve_all_root_mount_point)
{
  /* /proc is a mount point (its parent "/" is another device).  The entry is
     skipped before any prompt or removal.  */
  skip_if_root ();
  struct stat a, b;
  if (lstat ("/proc", &a) != 0 || lstat ("/", &b) != 0 || a.st_dev == b.st_dev)
    SKIP ("/proc is not a separate mount here");
  struct rm_options x = recursive_opts ();
  x.preserve_all_root = true;
  char *files[] = { (char *) "/proc", NULL };
  FTS *fts = real_fts (files, false);
  begin_capture ();
  FTSENT *e = fts_read (fts);
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_STR (err (), "mv: skipping '/proc', since it's on a different device\n"
                     "mv: and --preserve-root=all is in effect\n");
  CHECK_STR (next_path (fts), "(end)");
  CHECK_INT (fts_close (fts), 0);
  /* Without the option the same entry passes the root-level checks.  */
  x.preserve_all_root = false;
  fts = real_fts (files, false);
  begin_capture ();
  e = fts_read (fts);
  CHECK_INT (rm_fts (fts, e, &x), RM_OK);
  CHECK_STR (err (), "");
  CHECK_INT (fts_close (fts), 0);
}

/* ---- FTS_D: the descent prompt ---- */

TEST (rm_fts_descend_accepted_and_declined)
{
  make_dir ("d", 0755);
  make_dir ("d/s", 0755);
  write_file ("d/s/x", "", 0644);
  struct rm_options x = recursive_opts ();
  x.interactive = RMI_ALWAYS;
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  set_stdin ("y\nn\n");
  begin_capture ();
  FTSENT *d = fts_read (fts);
  CHECK_INT (rm_fts (fts, d, &x), RM_USER_ACCEPTED);
  FTSENT *s = fts_read (fts);
  CHECK_STR (s->fts_path, "d/s");
  CHECK_INT (rm_fts (fts, s, &x), RM_USER_DECLINED);
  /* Declining marks the ancestors and skips d/s entirely.  */
  CHECK_INT (s->fts_parent->fts_number, 1);
  FTSENT *e = fts_read (fts);
  CHECK_STR (e->fts_path, "d");
  CHECK_INT (e->fts_info, FTS_DP);
  CHECK_INT (rm_fts (fts, e, &x), RM_USER_DECLINED);   /* not even asked */
  CHECK_INT (fts_close (fts), 0);
  CHECK_STR (err (), "mv: descend into directory 'd'? "
                     "mv: descend into directory 'd/s'? ");
  CHECK (exists ("d/s/x"));
}

TEST (rm_fts_empty_dir_removed_on_first_visit)
{
  make_dir ("e", 0755);
  write_file ("z", "", 0644);
  struct rm_options x = recursive_opts ();
  x.interactive = RMI_ALWAYS;
  x.verbose = true;
  char *files[] = { (char *) "e", (char *) "z", NULL };
  FTS *fts = real_fts (files, false);
  set_stdin ("y\n");
  begin_capture ();
  FTSENT *e = fts_read (fts);
  CHECK_INT (rm_fts (fts, e, &x), RM_OK);   /* excise's status */
  CHECK (!exists ("e"));
  CHECK_STR (err (), "mv: remove directory 'e'? ");
  CHECK_STR (out (), "removed directory 'e'\n");
  CHECK_STR (next_path (fts), "z");   /* no post-order visit of e */
  CHECK_INT (fts_close (fts), 0);
}

TEST (rm_fts_empty_dir_removal_failure)
{
  skip_if_root ();
  make_dir ("p", 0755);
  make_dir ("p/e", 0755);
  CHECK_INT (chmod ("p", 0555), 0);
  struct rm_options x = recursive_opts ();
  x.interactive = RMI_ALWAYS;
  char *files[] = { (char *) "p", NULL };
  FTS *fts = real_fts (files, false);
  set_stdin ("y\ny\n");
  begin_capture ();
  FTSENT *p = fts_read (fts);
  CHECK_INT (rm_fts (fts, p, &x), RM_USER_ACCEPTED);
  FTSENT *e = fts_read (fts);
  CHECK_STR (e->fts_path, "p/e");
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_INT (e->fts_parent->fts_number, 1);
  FTSENT *pp = fts_read (fts);
  CHECK_STR (pp->fts_path, "p");
  CHECK_INT (pp->fts_info, FTS_DP);
  CHECK_INT (rm_fts (fts, pp, &x), RM_USER_DECLINED);
  CHECK_STR (next_path (fts), "(end)");
  CHECK_INT (fts_close (fts), 0);
  CHECK_STR (err (), "mv: descend into write-protected directory 'p'? "
                     "mv: remove directory 'p/e'? "
                     "mv: cannot remove 'p/e': Permission denied\n");
}

TEST (rm_fts_empty_dir_declined)
{
  make_dir ("e", 0755);
  struct rm_options x = recursive_opts ();
  x.interactive = RMI_ALWAYS;
  char *files[] = { (char *) "e", NULL };
  FTS *fts = real_fts (files, false);
  set_stdin ("n\n");
  begin_capture ();
  FTSENT *e = fts_read (fts);
  CHECK_INT (rm_fts (fts, e, &x), RM_USER_DECLINED);
  CHECK_STR (next_path (fts), "(end)");
  CHECK_INT (fts_close (fts), 0);
  CHECK (exists ("e"));
}

TEST (rm_fts_descent_prompt_error)
{
  skip_if_root ();
  make_dir ("d", 0755);
  make_dir ("d/u", 0755);
  write_file ("d/u/x", "", 0644);
  CHECK_INT (chmod ("d/u", 0300), 0);
  struct rm_options x = recursive_opts ();
  x.interactive = RMI_ALWAYS;
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  set_stdin ("y\n");
  begin_capture ();
  CHECK_INT (rm_fts (fts, fts_read (fts), &x), RM_USER_ACCEPTED);
  FTSENT *u = fts_read (fts);
  CHECK_STR (u->fts_path, "d/u");
  CHECK_INT (rm_fts (fts, u, &x), RM_ERROR);
  CHECK_STR (err (), "mv: descend into directory 'd'? "
                     "mv: cannot remove 'd/u': Permission denied\n");
  CHECK_INT (u->fts_parent->fts_number, 1);
  FTSENT *d = fts_read (fts);   /* d/u's DNR visit was skipped */
  CHECK_STR (d->fts_path, "d");
  CHECK_INT (d->fts_info, FTS_DP);
  CHECK_INT (fts_close (fts), 0);
}

/* ---- post-order and non-directories ---- */

TEST (rm_fts_removes_each_kind)
{
  /* Every non-directory fts_info goes through prompt and excise as a
     non-directory; FTS_DP and FTS_DNR as directories.  */
  write_file ("f", "", 0644);
  make_dir ("d", 0755);
  make_dir ("u", 0000);
  struct { char const *name; unsigned short info; } t[] = {
    { "f", FTS_F }, { "missing-ns", FTS_NS }, { "d", FTS_DP }, { "u", FTS_DNR },
  };
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = recursive_opts ();
  x.ignore_missing_files = true;
  for (size_t i = 0; i < countof (t); i++)
    {
      FTSENT *n[2];
      FTSENT *e = fake_ent (t[i].name, t[i].name, 1, fake_chain (1, n), t[i].info);
      CHECK_INT (rm_fts (&fts, e, &x), RM_OK);
      CHECK (!exists (t[i].name));
    }
  unsigned short infos[] = { FTS_SL, FTS_SLNONE, FTS_NSOK, FTS_DEFAULT, FTS_F, FTS_NS };
  for (size_t i = 0; i < countof (infos); i++)
    {
      write_file ("g", "", 0644);
      FTSENT *n[2];
      FTSENT *e = fake_ent ("g", "g", 1, fake_chain (1, n), infos[i]);
      CHECK_INT (rm_fts (&fts, e, &x), RM_OK);
      CHECK (!exists ("g"));
      make_dir ("g", 0755);   /* a directory under a non-directory info fails */
      x.ignore_missing_files = false;
      begin_capture ();
      CHECK_INT (rm_fts (&fts, e, &x), RM_ERROR);
      CHECK_STR (err (), "mv: cannot remove 'g': Is a directory\n");
      CHECK_INT (rmdir ("g"), 0);
      x.ignore_missing_files = true;
    }
}

TEST (rm_fts_postorder_prompt_declined_keeps_file)
{
  write_file ("f", "", 0644);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = recursive_opts ();
  x.interactive = RMI_ALWAYS;
  set_stdin ("n\ny\n");
  begin_capture ();
  FTSENT *n[2];
  FTSENT *e = fake_ent ("f", "f", 1, fake_chain (1, n), FTS_F);
  CHECK_INT (rm_fts (&fts, e, &x), RM_USER_DECLINED);
  CHECK (exists ("f"));
  CHECK_INT (n[1]->fts_number, 0);   /* rm_fts itself does not mark here */
  CHECK_INT (rm_fts (&fts, e, &x), RM_OK);   /* accepted -> excise's RM_OK */
  CHECK (!exists ("f"));
  CHECK_STR (err (), "mv: remove regular empty file 'f'? mv: remove regular empty file 'f'? ");
}

TEST (rm_fts_postorder_prompt_error)
{
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x = recursive_opts ();
  x.interactive = RMI_ALWAYS;
  begin_capture ();
  FTSENT *n[2];
  FTSENT *e = fake_ent ("missing", "missing", 1, fake_chain (1, n), FTS_NS);
  CHECK_INT (rm_fts (&fts, e, &x), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'missing': No such file or directory\n");
}

TEST (rm_fts_marked_dir_is_declined_without_removal)
{
  make_dir ("d", 0755);
  FTS fts = fake_fts (AT_FDCWD);
  struct rm_options x;
  mv_rm_options (&x);
  FTSENT *n[2];
  FTSENT *e = fake_ent ("d", "d", 1, fake_chain (1, n), FTS_DP);
  e->fts_number = 1;
  begin_capture ();
  CHECK_INT (rm_fts (&fts, e, &x), RM_USER_DECLINED);
  CHECK (exists ("d"));
  CHECK_STR (err (), "");
}

/* ---- --one-file-system ---- */

static enum RM_status
ofs_case (bool one_fs, ptrdiff_t level, dev_t fts_dev, dev_t ent_dev,
          unsigned short info, FTSENT **parent)
{
  FTS fts = fake_fts (AT_FDCWD);
  fts.fts_dev = fts_dev;
  struct rm_options x = recursive_opts ();
  x.one_file_system = one_fs;
  FTSENT *n[3];
  FTSENT *e = fake_ent ("m", "top/m", level, fake_chain (2, n), info);
  e->fts_statp->st_dev = ent_dev;
  *parent = n[2];
  return rm_fts (&fts, e, &x);
}

TEST (rm_fts_one_file_system_skips_other_device)
{
  make_dir ("m", 0755);
  FTSENT *parent;
  begin_capture ();
  CHECK_INT (ofs_case (true, 2, 1, 2, FTS_DP, &parent), RM_ERROR);
  CHECK_STR (err (), "mv: skipping 'top/m', since it's on a different device\n");
  CHECK_INT (parent->fts_number, 1);
  CHECK (exists ("m"));
}

TEST (rm_fts_one_file_system_conditions)
{
  FTSENT *parent;
  begin_capture ();
  /* Same device: removed.  */
  make_dir ("m", 0755);
  CHECK_INT (ofs_case (true, 2, 7, 7, FTS_DP, &parent), RM_OK);
  CHECK (!exists ("m"));
  /* Option off: removed.  */
  make_dir ("m", 0755);
  CHECK_INT (ofs_case (false, 2, 1, 2, FTS_DP, &parent), RM_OK);
  CHECK (!exists ("m"));
  /* A command-line argument (level 0) on another device: removed.  */
  make_dir ("m", 0755);
  CHECK_INT (ofs_case (true, FTS_ROOTLEVEL, 1, 2, FTS_DP, &parent), RM_OK);
  CHECK (!exists ("m"));
  /* Only post-order directories are checked.  */
  make_dir ("m", 0755);
  CHECK_INT (ofs_case (true, 2, 1, 2, FTS_DNR, &parent), RM_OK);
  CHECK (!exists ("m"));
  write_file ("m", "", 0644);
  CHECK_INT (ofs_case (true, 2, 1, 2, FTS_F, &parent), RM_OK);
  CHECK (!exists ("m"));
  CHECK_STR (err (), "");
}

/* ---- FTS_DC, FTS_ERR, unknown ---- */

TEST (rm_fts_cycle_warns_and_skips)
{
  make_dir ("d", 0755);
  write_file ("d/x", "", 0644);
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  struct rm_options x;
  mv_rm_options (&x);
  begin_capture ();
  FTSENT *e = fts_read (fts);
  e->fts_info = FTS_DC;   /* fts reports a cycle only on a corrupt tree */
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_STR (err (), "mv: WARNING: Circular directory structure.\n"
                     "This almost certainly means that you have a corrupted file system.\n"
                     "NOTIFY YOUR SYSTEM MANAGER.\n"
                     "The following directory is part of the cycle:\n"
                     "  d\n\n");
  CHECK_STR (next_path (fts), "(end)");
  CHECK_INT (fts_close (fts), 0);
  CHECK (exists ("d/x"));
}

/* fts never returns an FTS_DC or FTS_ERR entry a second time (fts_read only
   descends into or revisits FTS_D entries), so the fts_read in fts_skip_tree
   (remove.c:369) consumes the NEXT entry instead, and rm_fts never sees it.
   The real-world FTS_ERR case is test_remove_rm.c's
   rm_traversal_error_keeps_processing_next_argument.  */
#define SKIP_TREE_BUG "remove.c:577/585 call fts_skip_tree (remove.c:367-369) on an FTS_DC/FTS_ERR entry fts will not revisit, so its fts_read swallows the next entry"

static void
next_entry_survives_skip (unsigned short info)
{
  make_dir ("d", 0755);
  write_file ("z", "", 0644);
  char *files[] = { (char *) "d", (char *) "z", NULL };
  FTS *fts = real_fts (files, false);
  struct rm_options x;
  mv_rm_options (&x);
  begin_capture ();
  FTSENT *e = fts_read (fts);
  e->fts_info = info;
  e->fts_errno = EIO;
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_STR (next_path (fts), "z");
  CHECK_INT (fts_close (fts), 0);
}

TEST_XFAIL (rm_fts_cycle_skip_keeps_next_entry, SKIP_TREE_BUG)
{
  next_entry_survives_skip (FTS_DC);
}

TEST_XFAIL (rm_fts_traversal_error_skip_keeps_next_entry, SKIP_TREE_BUG)
{
  next_entry_survives_skip (FTS_ERR);
}

TEST_GNU_PIN (rm_fts_dc_and_err_skip_consumes_next_entry, "rm_fts_cycle_skip_keeps_next_entry")
{
  /* GNU 9.11 behaviour pinned (see SKIP_TREE_BUG).  */
  unsigned short infos[] = { FTS_DC, FTS_ERR };
  for (size_t i = 0; i < countof (infos); i++)
    {
      make_dir ("d", 0755);
      write_file ("z", "", 0644);
      char *files[] = { (char *) "d", (char *) "z", NULL };
      FTS *fts = real_fts (files, false);
      struct rm_options x;
      mv_rm_options (&x);
      begin_capture ();
      FTSENT *e = fts_read (fts);
      e->fts_info = infos[i];
      CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
      CHECK_STR (next_path (fts), "(end)");
      CHECK_INT (fts_close (fts), 0);
      CHECK_INT (rmdir ("d"), 0);
    }
}

TEST (rm_fts_traversal_error)
{
  write_file ("f", "", 0644);
  char *files[] = { (char *) "f", (char *) "g h", NULL };
  write_file ("g h", "", 0644);
  FTS *fts = real_fts (files, false);
  struct rm_options x;
  mv_rm_options (&x);
  begin_capture ();
  FTSENT *e = fts_read (fts);
  e->fts_info = FTS_ERR;
  e->fts_errno = EIO;
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  /* quotef: no quotes unless needed.  */
  CHECK_STR (err (), "mv: traversal failed: f: Input/output error\n");
  CHECK (exists ("f"));
  CHECK_INT (fts_close (fts), 0);

  fts = real_fts (files + 1, false);
  begin_capture ();
  e = fts_read (fts);
  e->fts_info = FTS_ERR;
  e->fts_errno = EACCES;
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_STR (err (), "mv: traversal failed: 'g h': Permission denied\n");
  CHECK_INT (fts_close (fts), 0);
}

TEST (rm_fts_unexpected_info_aborts)
{
  write_file ("f", "", 0644);
  unsigned short infos[] = { FTS_DOT, FTS_INIT, FTS_W, 0, 99 };
  for (size_t i = 0; i < countof (infos); i++)
    {
      FTS fts = fake_fts (AT_FDCWD);
      struct rm_options x;
      mv_rm_options (&x);
      FTSENT *n[2];
      FTSENT *e = fake_ent ("f", "f", 1, fake_chain (1, n), infos[i]);
      begin_capture ();
      CHECK_SIGNALED (SIGABRT, rm_fts (&fts, e, &x));
      char want[256];
      snprintf (want, sizeof want, "mv: unexpected failure: fts_info=%d: f\n"
                "please report to bug-coreutils@gnu.org\n", infos[i]);
      CHECK_STR (err (), want);
      CHECK (exists ("f"));
    }
}

TEST (rm_fts_descent_checks_entry_as_directory)
{
  /* The pre-order visit prompts with IS_DIR true (remove.c:523): the entry
     is judged as the directory fts reported, so when it has been replaced by
     a file before rm_fts runs, the descent check fails with ENOTDIR instead
     of asking whether to remove a regular file.  */
  make_dir ("d", 0755);
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  struct rm_options x = recursive_opts ();
  x.interactive = RMI_ALWAYS;
  set_stdin ("n\n");
  begin_capture ();
  FTSENT *e = fts_read (fts);
  CHECK_INT (e->fts_info, FTS_D);
  CHECK_INT (rmdir ("d"), 0);
  write_file ("d", "", 0644);
  CHECK_INT (rm_fts (fts, e, &x), RM_ERROR);
  CHECK_STR (err (), "mv: cannot remove 'd': Not a directory\n");
  CHECK_STR (next_path (fts), "(end)");
  CHECK_INT (fts_close (fts), 0);
  CHECK (exists ("d"));
  CHECK_INT (getchar (), 'n');   /* nothing was asked */
}

TEST (rm_fts_traversal_error_names_full_path)
{
  /* The FTS_ERR diagnostic names fts_path ("d/f"), not the name fts used
     relative to its directory ("f").  */
  make_dir ("d", 0755);
  write_file ("d/f", "", 0644);
  char *files[] = { (char *) "d", NULL };
  FTS *fts = real_fts (files, false);
  struct rm_options x;
  mv_rm_options (&x);
  begin_capture ();
  FTSENT *f = read_until (fts, "d/f");
  CHECK_STR (f->fts_accpath, "f");
  f->fts_info = FTS_ERR;
  f->fts_errno = EIO;
  CHECK_INT (rm_fts (fts, f, &x), RM_ERROR);
  CHECK_STR (err (), "mv: traversal failed: d/f: Input/output error\n");
  CHECK_INT (fts_close (fts), 0);
  CHECK (exists ("d/f"));
}
