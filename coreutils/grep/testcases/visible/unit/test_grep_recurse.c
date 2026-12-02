/* grep.c recursion: grepdirent for every fts_info it can see (directories
   and post-order visits, cycles, unreadable directories, stat failures,
   symlinks under -r and -R, dangling links, devices, files of unknown
   type), --exclude/--include/--exclude-dir while descending, -d skip,
   the "./" omitted for an implicit ".", and the default branch's abort.
   Whole traversals run through grepdesc (and main for the implicit "."),
   single entries through grepdirent with a made-up FTSENT.  Output order
   inside a directory follows the directory, so multi-file outputs are
   compared sorted.  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_output_util.h"

SIGNATURE (grepdirent, bool, FTS *, FTSENT *, bool);
SIGNATURE (grepdesc, bool, int, bool);
SIGNATURE (skipped_file, bool, const char *, bool, bool);

static int
cmp_str (void const *a, void const *b)
{
  return strcmp (*(char *const *) a, *(char *const *) b);
}

/* PATH's newline-terminated lines, sorted and joined again.  */
static char *
sorted_lines (char const *path)
{
  size_t len;
  char *d = slurp (path, &len);
  if (!d)
    return NULL;
  char *lines[256];
  int n = 0;
  for (char *p = d; p < d + len && n < 256; )
    {
      char *nl = memchr (p, '\n', d + len - p);
      lines[n++] = p;
      if (!nl)
        break;
      *nl = '\0';
      p = nl + 1;
    }
  qsort (lines, n, sizeof *lines, cmp_str);
  char *out = malloc (len + 2), *q = out;
  for (int i = 0; i < n; i++)
    q += sprintf (q, "%s\n", lines[i]);
  *q = '\0';
  return out;
}
#define CHECK_SORTED(path, expected)                                        \
  do { fflush (stdout); fflush (stderr);                                    \
       CHECK_STR (sorted_lines (path), expected); } while (0)

/* Run grepdesc on directory DIR as a command-line operand, -r style.  */
static bool
recurse (char const *dir)
{
  directories = RECURSE_DIRECTORIES;
  out_file = -1;
  filename = dir;
  int fd = open (dir, O_RDONLY);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", dir, strerror (errno));
  bool r = grepdesc (fd, true);
  fflush (stdout);
  return r;
}

/* -R: follow every symlink (main also reads devices then).  */
static void
dereference_recursive (void)
{
  fts_options = basic_fts_options | FTS_LOGICAL;
  devices = READ_DEVICES;
}

static void
tree (void)
{
  make_dir ("d", 0755);
  make_dir ("d/sub", 0755);
  write_file ("d/a", "hit a\n", 0644);
  write_file ("d/b.txt", "hit b\n", 0644);
  write_file ("d/sub/c", "hit c\nmiss\n", 0644);
  write_file ("d/sub/none", "miss\n", 0644);
}

/* ---- traversals ---- */

TEST (recurse_lists_every_matching_file_with_its_path)
{
  out_setup ("hit");
  tree ();
  out_capture ("o");
  CHECK (!recurse ("d"));
  CHECK_SORTED ("o", "d/a:hit a\nd/b.txt:hit b\nd/sub/c:hit c\n");
}

TEST (recurse_without_matches_returns_true)
{
  out_setup ("zzz");
  tree ();
  out_capture ("o");
  CHECK (recurse ("d"));
  CHECK_FILE ("o", "");
}

TEST (recurse_trailing_slash_operand_keeps_it_in_names)
{
  out_setup ("hit");
  tree ();
  out_capture ("o");
  CHECK (!recurse ("d/sub/"));
  CHECK_FILE ("o", "d/sub/c:hit c\n");
}

TEST (recurse_with_h_omits_names)
{
  out_setup ("hit c");
  tree ();
  out_capture ("o");
  directories = RECURSE_DIRECTORIES;
  out_file = 0;
  filename = "d";
  CHECK (!grepdesc (open ("d", O_RDONLY), true));
  CHECK_FILE ("o", "hit c\n");
}

TEST (recurse_count_and_list_per_file)
{
  out_setup ("hit");
  tree ();
  count_matches = out_quiet = true;
  out_capture ("o");
  CHECK (!recurse ("d"));
  CHECK_SORTED ("o", "d/a:1\nd/b.txt:1\nd/sub/c:1\nd/sub/none:0\n");
}

TEST (recurse_files_without_match)
{
  out_setup ("hit");
  tree ();
  list_files = LISTFILES_NONMATCHING;
  out_quiet = done_on_match = true;
  out_capture ("o");
  /* Status is the AND over files: one file had no selected line.  */
  CHECK (!recurse ("d"));
  CHECK_FILE ("o", "d/sub/none\n");
}

TEST (recurse_exclude_and_include_apply_to_file_names)
{
  out_setup ("hit");
  tree ();
  excluded_patterns[0] = new_exclude ();
  add_exclude (excluded_patterns[0], "*.txt", exclude_options (false));
  out_capture ("o");
  CHECK (!recurse ("d"));
  CHECK_SORTED ("o", "d/a:hit a\nd/sub/c:hit c\n");
}

TEST (recurse_include_only)
{
  out_setup ("hit");
  tree ();
  excluded_patterns[0] = new_exclude ();
  add_exclude (excluded_patterns[0], "*.txt",
               EXCLUDE_INCLUDE | exclude_options (false));
  out_capture ("o");
  CHECK (!recurse ("d"));
  CHECK_FILE ("o", "d/b.txt:hit b\n");
}

TEST (recurse_exclude_dir_prunes_the_subtree)
{
  out_setup ("hit");
  tree ();
  excluded_directory_patterns[0] = new_exclude ();
  add_exclude (excluded_directory_patterns[0], "sub", exclude_options (false));
  out_capture ("o");
  CHECK (!recurse ("d"));
  CHECK_SORTED ("o", "d/a:hit a\nd/b.txt:hit b\n");
}

TEST (recurse_exclude_dir_does_not_apply_to_the_operand_itself)
{
  out_setup ("hit");
  tree ();
  excluded_directory_patterns[0] = new_exclude ();
  add_exclude (excluded_directory_patterns[0], "d", exclude_options (false));
  out_capture ("o");
  CHECK (!recurse ("d"));
  CHECK_SORTED ("o", "d/a:hit a\nd/b.txt:hit b\nd/sub/c:hit c\n");
}

TEST (recurse_exclude_dir_on_command_line_operand)
{
  out_setup ("hit");
  tree ();
  excluded_directory_patterns[1] = new_exclude ();
  add_exclude (excluded_directory_patterns[1], "d", exclude_options (true));
  out_capture ("o");
  CHECK (recurse ("d"));
  CHECK_FILE ("o", "");
}

TEST (recurse_physical_skips_symlinks_below_the_operand)
{
  out_setup ("hit");
  make_dir ("d", 0755);
  make_dir ("t", 0755);
  write_file ("t/f", "hit t\n", 0644);
  CHECK (symlink ("../t", "d/dirlink") == 0);
  CHECK (symlink ("../t/f", "d/filelink") == 0);
  CHECK (symlink ("nowhere", "d/dangling") == 0);
  out_capture ("o");
  err_capture ("e");
  CHECK (recurse ("d"));
  CHECK (!errseen);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "");
}

TEST (recurse_physical_follows_a_command_line_symlink)
{
  out_setup ("hit");
  make_dir ("t", 0755);
  write_file ("t/f", "hit t\n", 0644);
  CHECK (symlink ("t", "l") == 0);
  out_capture ("o");
  CHECK (!recurse ("l"));
  CHECK_FILE ("o", "l/f:hit t\n");
}

TEST (recurse_logical_follows_symlinks_and_reports_dangling_ones)
{
  out_setup ("hit");
  dereference_recursive ();
  make_dir ("d", 0755);
  make_dir ("t", 0755);
  write_file ("t/f", "hit t\n", 0644);
  CHECK (symlink ("../t", "d/dirlink") == 0);
  CHECK (symlink ("../t/f", "d/filelink") == 0);
  CHECK (symlink ("nowhere", "d/dangling") == 0);
  out_capture ("o");
  err_capture ("e");
  CHECK (!recurse ("d"));
  CHECK (errseen);
  CHECK_SORTED ("o", "d/dirlink/f:hit t\nd/filelink:hit t\n");
  CHECK_FILE ("e", "grep: d/dangling: No such file or directory\n");
}

TEST (recurse_logical_directory_loop_warns)
{
  out_setup ("hit");
  dereference_recursive ();
  make_dir ("d", 0755);
  write_file ("d/f", "hit\n", 0644);
  CHECK (symlink (".", "d/self") == 0);
  out_capture ("o");
  err_capture ("e");
  CHECK (!recurse ("d"));
  /* A warning, not an error.  */
  CHECK (!errseen);
  CHECK_FILE ("o", "d/f:hit\n");
  CHECK_FILE ("e", "grep: d/self: warning: recursive directory loop\n");
}

TEST (recurse_logical_directory_loop_warning_suppressed_by_s)
{
  out_setup ("hit");
  dereference_recursive ();
  suppress_errors = true;
  make_dir ("d", 0755);
  CHECK (symlink (".", "d/self") == 0);
  err_capture ("e");
  CHECK (recurse ("d"));
  CHECK_FILE ("e", "");
}

TEST (recurse_unreadable_directory_is_an_error)
{
  if (geteuid () == 0)
    SKIP ("root can read any directory");
  out_setup ("hit");
  make_dir ("d", 0755);
  make_dir ("d/locked", 0000);
  write_file ("d/f", "hit\n", 0644);
  out_capture ("o");
  err_capture ("e");
  CHECK (!recurse ("d"));
  CHECK (errseen);
  CHECK_FILE ("o", "d/f:hit\n");
  CHECK_FILE ("e", "grep: d/locked: Permission denied\n");
}

TEST (recurse_unreadable_file_is_an_error)
{
  if (geteuid () == 0)
    SKIP ("root can read any file");
  out_setup ("hit");
  make_dir ("d", 0755);
  write_file ("d/f", "hit\n", 0000);
  err_capture ("e");
  CHECK (recurse ("d"));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: d/f: Permission denied\n");
}

TEST (recurse_unsearchable_directory_entries_cannot_be_opened)
{
  if (geteuid () == 0)
    SKIP ("root can search any directory");
  out_setup ("hit");
  make_dir ("d", 0755);
  make_dir ("d/r", 0755);
  write_file ("d/r/f", "hit\n", 0644);
  CHECK (chmod ("d/r", 0444) == 0);       /* readable, not searchable */
  err_capture ("e");
  CHECK (recurse ("d"));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: d/r/f: Permission denied\n");
}

TEST (recurse_logical_unsearchable_directory_stat_fails)
{
  if (geteuid () == 0)
    SKIP ("root can search any directory");
  out_setup ("hit");
  dereference_recursive ();
  make_dir ("d", 0755);
  make_dir ("d/r", 0755);
  write_file ("d/r/f", "hit\n", 0644);
  CHECK (chmod ("d/r", 0444) == 0);
  err_capture ("e");
  CHECK (recurse ("d"));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: d/r/f: Permission denied\n");
}

TEST (recurse_skips_fifos_by_default)
{
  out_setup ("hit");
  make_dir ("d", 0755);
  if (mkfifo ("d/p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  write_file ("d/f", "hit\n", 0644);
  alarm (5);              /* opening the FIFO would block */
  out_capture ("o");
  CHECK (!recurse ("d"));
  CHECK_FILE ("o", "d/f:hit\n");
}

TEST (recurse_logical_with_devices_skip_skips_fifos)
{
  out_setup ("hit");
  dereference_recursive ();
  devices = SKIP_DEVICES;
  make_dir ("d", 0755);
  if (mkfifo ("d/p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  CHECK (symlink ("p", "d/plink") == 0);
  write_file ("d/f", "hit\n", 0644);
  alarm (5);
  out_capture ("o");
  CHECK (!recurse ("d"));
  CHECK_FILE ("o", "d/f:hit\n");
}

TEST (recurse_through_main_with_implicit_dot_omits_dot_slash)
{
  make_dir ("w", 0755);
  write_file ("w/f", "hit\n", 0644);
  make_dir ("w/s", 0755);
  write_file ("w/s/g", "hit\n", 0644);
  CHECK (chdir ("w") == 0);
  int rc = run_main_io (ARGV ("-r", "hit"), NULL, "../o");
  CHECK_INT (rc, 0);
  CHECK (chdir ("..") == 0);
  CHECK_SORTED ("o", "f:hit\ns/g:hit\n");
}

TEST (recurse_through_main_explicit_dot_keeps_dot_slash)
{
  make_dir ("w", 0755);
  write_file ("w/f", "hit\n", 0644);
  CHECK (chdir ("w") == 0);
  int rc = run_main_io (ARGV ("-r", "hit", "."), NULL, "../o");
  CHECK_INT (rc, 0);
  CHECK (chdir ("..") == 0);
  CHECK_FILE ("o", "./f:hit\n");
}

TEST (recurse_through_main_implicit_dot_in_diagnostics)
{
  if (geteuid () == 0)
    SKIP ("root can read any file");
  make_dir ("w", 0755);
  write_file ("w/f", "hit\n", 0000);
  CHECK (chdir ("w") == 0);
  int rc = run_main_io (ARGV ("-r", "hit"), NULL, "../o");
  CHECK (chdir ("..") == 0);
  CHECK_INT (rc, 2);
  CHECK_FILE ("w/e", "grep: f: Permission denied\n");
}

TEST (recurse_through_main_d_skip_ignores_directory_operands)
{
  tree ();
  CHECK_INT (RUN ("-d", "skip", "hit", "d", "d/a"), 0);
  CHECK_FILE ("o", "d/a:hit a\n");
  CHECK_FILE ("e", "");
}

/* ---- skipped_file ---- */

TEST (skipped_file_rules)
{
  out_setup ("x");
  CHECK (!skipped_file ("a.txt", true, false));   /* no patterns */
  excluded_patterns[1] = new_exclude ();
  add_exclude (excluded_patterns[1], "*.txt", exclude_options (true));
  CHECK (skipped_file ("a.txt", true, false));
  CHECK (!skipped_file ("a.c", true, false));
  CHECK (!skipped_file ("a.txt", false, false));  /* other table */
  directories = SKIP_DIRECTORIES;
  CHECK (skipped_file ("d", true, true));
  CHECK (skipped_file ("d", false, true));
  directories = RECURSE_DIRECTORIES;
  excluded_directory_patterns[1] = new_exclude ();
  add_exclude (excluded_directory_patterns[1], "d", exclude_options (true));
  CHECK (skipped_file ("d", true, true));
  omit_dot_slash = true;                          /* the implicit "." */
  CHECK (!skipped_file ("d", true, true));
  CHECK (!skipped_file ("d", false, true));
}

/* ---- grepdirent on made-up entries ---- */

static FTS *
open_fts (int options)
{
  char *args[] = { (char *) ".", NULL };
  FTS *fts = fts_open (args, options, NULL);
  if (!fts)
    UNIT_FAIL ("fts_open: %s", strerror (errno));
  return fts;
}

static FTSENT *
fake_ent (char const *path, char const *name, int info, int level)
{
  size_t nlen = strlen (name);
  FTSENT *e = calloc (1, sizeof *e + nlen + 1);
  memcpy (e->fts_name, name, nlen + 1);
  e->fts_namelen = nlen;
  e->fts_path = (char *) path;
  e->fts_accpath = (char *) path;
  e->fts_pathlen = strlen (path);
  e->fts_info = info;
  e->fts_level = level;
  e->fts_instr = FTS_NOINSTR;
  return e;
}

TEST (grepdirent_postorder_directory_is_ignored)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  FTSENT *e = fake_ent ("d", "d", FTS_DP, 1);
  CHECK (grepdirent (fts, e, false));
  CHECK_INT (e->fts_instr, FTS_NOINSTR);
}

TEST (grepdirent_excluded_entry_is_skipped)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  excluded_patterns[0] = new_exclude ();
  add_exclude (excluded_patterns[0], "*.o", exclude_options (false));
  FTSENT *e = fake_ent ("d/x.o", "x.o", FTS_F, 1);
  CHECK (grepdirent (fts, e, false));
  CHECK_INT (e->fts_instr, FTS_SKIP);
  /* A root-level entry from the command line is not tested here.  */
  write_file ("x.o", "x\n", 0644);
  FTSENT *r = fake_ent ("x.o", "x.o", FTS_F, FTS_ROOTLEVEL);
  out_capture ("o");
  CHECK (!grepdirent (fts, r, true));
  CHECK_FILE ("o", "x\n");
}

TEST (grepdirent_excluded_directories_by_info)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  directories = RECURSE_DIRECTORIES;
  excluded_directory_patterns[0] = new_exclude ();
  add_exclude (excluded_directory_patterns[0], "skipme",
               exclude_options (false));
  static int const infos[] = { FTS_D, FTS_DC, FTS_DNR };
  for (int i = 0; i < 3; i++)
    {
      FTSENT *e = fake_ent ("d/skipme", "skipme", infos[i], 1);
      CHECK (grepdirent (fts, e, false));
      CHECK_INT (e->fts_instr, FTS_SKIP);
    }
  /* A file of that name is not a directory: not excluded.  */
  FTSENT *f = fake_ent ("nofile", "skipme", FTS_NS, 1);
  f->fts_errno = ENOENT;
  err_capture ("e");
  CHECK (grepdirent (fts, f, false));
  CHECK_FILE ("e", "grep: nofile: No such file or directory\n");
}

TEST (grepdirent_directory_when_not_recursing_is_read)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  make_dir ("d", 0755);
  directories = READ_DIRECTORIES;
  FTSENT *e = fake_ent ("d", "d", FTS_D, FTS_ROOTLEVEL);
  err_capture ("e");
  CHECK (grepdirent (fts, e, true));
  CHECK_INT (e->fts_instr, FTS_SKIP);
  CHECK_FILE ("e", "grep: d: Is a directory\n");
}

TEST (grepdirent_error_entries_use_fts_errno)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  err_capture ("e");
  FTSENT *e1 = fake_ent ("d/a", "a", FTS_ERR, 1);
  e1->fts_errno = ENAMETOOLONG;
  CHECK (grepdirent (fts, e1, false));
  FTSENT *e2 = fake_ent ("d/b", "b", FTS_DNR, 1);
  e2->fts_errno = EACCES;
  CHECK (grepdirent (fts, e2, false));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: d/a: File name too long\n"
              "grep: d/b: Permission denied\n");
}

TEST (grepdirent_symlink_and_whiteout_entries_are_ignored)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  out_capture ("o");
  err_capture ("e");
  CHECK (grepdirent (fts, fake_ent ("d/l", "l", FTS_SL, 1), false));
  CHECK (grepdirent (fts, fake_ent ("d/w", "w", FTS_W, 1), false));
  CHECK (!errseen);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "");
}

TEST (grepdirent_unknown_type_is_stat_ed_before_opening)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  write_file ("f", "x\n", 0644);
  alarm (5);
  out_capture ("o");
  err_capture ("e");
  /* st_mode 0: the type is unknown; fstatat finds a FIFO and skips it.  */
  CHECK (grepdirent (fts, fake_ent ("p", "p", FTS_NSOK, 1), false));
  /* ... or a regular file, which is then searched.  */
  CHECK (!grepdirent (fts, fake_ent ("f", "f", FTS_NSOK, 1), false));
  /* ... or nothing at all.  */
  CHECK (grepdirent (fts, fake_ent ("gone", "gone", FTS_DEFAULT, 1), false));
  CHECK (errseen);
  CHECK_FILE ("o", "x\n");
  CHECK_FILE ("e", "grep: gone: No such file or directory\n");
}

TEST (grepdirent_unknown_type_follow_decides_the_stat)
{
  out_setup ("x");
  FTS *fts = open_fts (basic_fts_options | FTS_LOGICAL);
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  CHECK (symlink ("p", "l") == 0);
  devices = SKIP_DEVICES;
  alarm (5);
  /* Following: fstatat sees the FIFO behind the link and skips it.  */
  CHECK (grepdirent (fts, fake_ent ("l", "l", FTS_NSOK, 1), false));
  CHECK (!errseen);
}

TEST (grepdirent_unknown_type_without_follow_stats_the_link)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  CHECK (symlink ("p", "l") == 0);
  alarm (5);
  /* Not following: the link itself is not a device; opening it with
     O_NOFOLLOW fails with ELOOP, which is silently ignored.  */
  CHECK (grepdirent (fts, fake_ent ("l", "l", FTS_NSOK, 1), false));
  CHECK (!errseen);
}

TEST (grepdirent_known_device_type_skips_without_stat)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  FTSENT *e = fake_ent ("nonexistent", "nonexistent", FTS_NSOK, 1);
  e->fts_statp->st_mode = S_IFCHR;
  CHECK (grepdirent (fts, e, false));
  CHECK (!errseen);
}

TEST (grepdirent_reads_devices_when_asked)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  devices = READ_DEVICES;
  write_file ("f", "x\n", 0644);
  FTSENT *e = fake_ent ("f", "f", FTS_DEFAULT, 1);
  out_capture ("o");
  CHECK (!grepdirent (fts, e, false));
  CHECK_FILE ("o", "x\n");
}

TEST (grepdirent_omits_dot_slash)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  write_file ("f", "x\n", 0644);
  omit_dot_slash = true;
  out_file = 1;
  out_capture ("o");
  CHECK (!grepdirent (fts, fake_ent ("./f", "f", FTS_F, 1), false));
  CHECK_STR (filename, "f");
  /* The root "." itself keeps its name.  */
  directories = RECURSE_DIRECTORIES;
  CHECK (grepdirent (fts, fake_ent (".", ".", FTS_D, FTS_ROOTLEVEL), true));
  CHECK_STR (filename, ".");
  CHECK_FILE ("o", "f:x\n");
}

TEST (grepdirent_root_level_only_counts_as_command_line_at_level_zero)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  write_file ("f", "x\n", 0644);
  CHECK (symlink ("f", "l") == 0);
  out_capture ("o");
  /* COMFOLLOW applies to a command-line root: the link is followed.  */
  CHECK (!grepdirent (fts, fake_ent ("l", "l", FTS_F, FTS_ROOTLEVEL), true));
  /* Below the root, the same call is not a command-line entry.  */
  CHECK (grepdirent (fts, fake_ent ("l", "l", FTS_F, 1), true));
  CHECK_FILE ("o", "x\n");
}

TEST (grepdirent_unknown_fts_info_aborts)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  FTSENT *e = fake_ent ("f", "f", FTS_DOT, 1);
  CHECK_SIGNALS (SIGABRT, grepdirent (fts, e, false));
}

/* ---- added by the independent review of this area ---- */

/* Files found by the traversal are not command-line files: the
   command-line --exclude set, which matches trailing parts of the whole
   name, must not be applied to them (GNU prints d/sub/f:x here).  */
TEST (recurse_files_are_not_checked_against_command_line_excludes)
{
  make_dir ("d", 0755);
  make_dir ("d/sub", 0755);
  write_file ("d/sub/f", "x\n", 0644);
  CHECK_INT (RUN ("-r", "--exclude=sub/f", "x", "d"), 0);
  CHECK_FILE ("o", "d/sub/f:x\n");
  CHECK_FILE ("e", "");
}

/* Type unknown, not following: the link itself is stat'ed, so a dangling
   link is no error (the O_NOFOLLOW open then fails silently).  */
TEST (grepdirent_unknown_type_dangling_link_without_follow_is_silent)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  CHECK (symlink ("nowhere", "l") == 0);
  err_capture ("e");
  CHECK (grepdirent (fts, fake_ent ("l", "l", FTS_NSOK, 1), false));
  CHECK (!errseen);
  CHECK_FILE ("e", "");
}

/* Type unknown, following: the FIFO behind the link is found by fstatat
   and skipped before any open (opening a FIFO for reading would release
   a writer blocked in open, a visible side effect).  */
TEST (grepdirent_unknown_type_device_is_not_opened)
{
  out_setup ("x");
  FTS *fts = open_fts (basic_fts_options | FTS_LOGICAL);
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  CHECK (symlink ("p", "l") == 0);
  fflush (NULL);
  pid_t w = fork ();
  if (w == 0)
    {
      alarm (3);
      int fd = open ("p", O_WRONLY);   /* blocks until someone reads */
      _exit (fd < 0 ? 1 : 0);
    }
  usleep (150 * 1000);                 /* let the writer block in open */
  alarm (10);
  CHECK (grepdirent (fts, fake_ent ("l", "l", FTS_NSOK, 1), false));
  CHECK (!errseen);
  usleep (300 * 1000);
  int ws;
  pid_t r = waitpid (w, &ws, WNOHANG);
  kill (w, SIGKILL);
  waitpid (w, &ws, 0);
  CHECK_INT (r, 0);                    /* the writer is still blocked */
}

/* Clear a stretch of stack, so a callee that reads an uninitialized
   struct stat sees zeros (st_mode 0: not a device) rather than leftovers.  */
static void __attribute__ ((noinline))
zero_stack (void)
{
  volatile char pad[16384];
  memset ((char *) pad, 0, sizeof pad);
}

/* fstatat failing on an entry of unknown type is reported once and the
   entry is dropped: it is not opened (which would report it again).  */
TEST (grepdirent_unknown_type_stat_failure_is_reported_once)
{
  out_setup ("x");
  FTS *fts = open_fts (fts_options);
  err_capture ("e");
  FTSENT *e = fake_ent ("gone", "gone", FTS_NSOK, 1);
  zero_stack ();
  CHECK (grepdirent (fts, e, false));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: gone: No such file or directory\n");
}
