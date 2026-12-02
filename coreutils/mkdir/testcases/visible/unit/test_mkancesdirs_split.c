/* mkancesdirs.c (gnulib): how FILE is split into ancestor components --
   what MAKE_DIR is called with (FILE truncated at the separator, COMPONENT
   relative to the directory already entered), "." skipped, ".." entered
   but never made, repeated/leading/trailing slashes, absolute names, the
   returned prefix length, the restored FILE and the final working dir.  */
#include "mkancesdirs.c"
#include "unit.h"
#include "test_mkdirp_util.h"

SIGNATURE (mkancesdirs, ptrdiff_t, char *, struct savewd *,
           int (*) (char const *, char const *, void *), void *);

/* Every MAKE_DIR call: "file|component|cwd-relative-to-BASE".  */
static char calls[32][512];
static int ncalls;
static void *seen_arg;

static void
cwd_name (char *buf, size_t n)
{
  char cwd[4096];
  if (!getcwd (cwd, sizeof cwd))
    snprintf (buf, n, "?");
  else if (strcmp (cwd, BASE) == 0)
    snprintf (buf, n, ".");
  else if (strncmp (cwd, BASE, strlen (BASE)) == 0)
    snprintf (buf, n, "%s", cwd + strlen (BASE) + 1);
  else
    snprintf (buf, n, "%s", cwd);
}

static int
mk (char const *file, char const *component, void *arg)
{
  char cwd[4096];
  cwd_name (cwd, sizeof cwd);
  seen_arg = arg;
  if (ncalls < 32)
    snprintf (calls[ncalls++], sizeof calls[0], "%s|%s|%s", file, component, cwd);
  return mkdir (component, 0777);
}

static char *
joined_calls (void)
{
  static char out[32 * 520];
  out[0] = '\0';
  for (int i = 0; i < ncalls; i++)
    strcat (strcat (out, calls[i]), ";");
  return out;
}

/* Run mkancesdirs on NAME from BASE, check the result, the restored name,
   the calls and the final working directory (relative to BASE), then
   restore.  */
static void
run (char const *name, ptrdiff_t want, char const *want_calls,
     char const *want_cwd)
{
  char file[512];
  snprintf (file, sizeof file, "%s", name);
  struct savewd wd;
  savewd_init (&wd);
  ncalls = 0;
  int cookie;
  ptrdiff_t r = mkancesdirs (file, &wd, mk, &cookie);
  CHECK_INT (r, want);
  CHECK_STR (file, name);          /* restored on success */
  CHECK_STR (joined_calls (), want_calls);
  if (ncalls)
    CHECK (seen_arg == &cookie);
  char cwd[4096];
  cwd_name (cwd, sizeof cwd);
  CHECK_STR (cwd, want_cwd);
  CHECK_INT (savewd_restore (&wd, 0), 0);
  CHECK (cwd_is (BASE));
  savewd_finish (&wd);
}

TEST (split_no_slash_makes_nothing)
{
  base_init ();
  run ("c", 0, "", ".");
  run ("", 0, "", ".");
  run (".", 0, "", ".");
  run ("..", 0, "", ".");
  CHECK (!exists ("c"));
}

TEST (split_two_levels)
{
  base_init ();
  run ("a/b/c", 4, "a|a|.;a/b|b|a;", "a/b");
  CHECK (S_ISDIR (file_mode ("a")));
  CHECK (S_ISDIR (file_mode ("a/b")));
  CHECK (!exists ("a/b/c"));
}

TEST (split_existing_ancestors_still_tried)
{
  /* MAKE_DIR is tried before chdir even when the directory exists (it
     fails with EEXIST and is ignored); this works when racing.  */
  base_init ();
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  run ("a/b/c", 4, "a|a|.;a/b|b|a;", "a/b");
}

TEST (split_one_level_and_trailing_slash)
{
  base_init ();
  run ("a/b", 2, "a|a|.;", "a");
  /* Trailing slashes belong to the last component, which is not made.  */
  run ("x/y/", 2, "x|x|.;", "x");
  run ("p/q///", 2, "p|p|.;", "p");
  CHECK (!exists ("x/y"));
  CHECK (!exists ("p/q"));
}

TEST (split_repeated_slashes_collapse)
{
  base_init ();
  run ("a//b///c", 7, "a|a|.;a//b|b|a;", "a/b");
  run ("m//n", 3, "m|m|.;", "m");
}

TEST (split_dot_components_are_skipped)
{
  base_init ();
  run ("./a", 2, "", ".");
  run ("./a/b", 4, "./a|a|.;", "a");
  run ("a/./b", 4, "a|a|.;", "a");
  run ("a/././b/c", 8, "a|a|.;a/././b|b|a;", "a/b");
  run (".//./k", 5, "", ".");
}

TEST (split_dotdot_is_entered_not_made)
{
  base_init ();
  make_dir ("a", 0755);
  /* "a/../b/c": make a, enter a, enter .. (no MAKE_DIR), make b, enter b.  */
  run ("a/../b/c", 7, "a|a|.;a/../b|b|.;", "b");
  CHECK (S_ISDIR (file_mode ("b")));
  CHECK (!exists ("a/b"));
}

TEST (split_leading_dotdot)
{
  base_init ();
  make_dir ("w", 0755);
  CHECK (chdir ("w") == 0);
  char saved[4096];
  snprintf (saved, sizeof saved, "%s", BASE);
  snprintf (BASE, sizeof BASE, "%s/w", saved);
  /* From BASE/w: "../v/z" enters .., makes v there.  */
  char file[] = "../v/z";
  struct savewd wd;
  savewd_init (&wd);
  ncalls = 0;
  CHECK_INT (mkancesdirs (file, &wd, mk, NULL), 5);
  CHECK_STR (file, "../v/z");
  CHECK_INT (ncalls, 1);
  CHECK (strncmp (calls[0], "../v|v|", 7) == 0);
  CHECK (cwd_is (in_base ("../v")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("../v")));
}

TEST (split_names_resembling_dots_are_made)
{
  base_init ();
  run (".a/..b/.../c", 11, ".a|.a|.;.a/..b|..b|.a;.a/..b/...|...|.a/..b;",
       ".a/..b/...");
  CHECK (S_ISDIR (file_mode (".a/..b/...")));
}

TEST (split_absolute_name_first_component_absolute)
{
  /* For "/BASE/n/z" the first component made is the whole "/..." prefix up
     to its first ordinary separator; later ones are relative.  */
  base_init ();
  char name[4352];
  snprintf (name, sizeof name, "%s/n/o/z", BASE);
  /* BASE is "/tmp/mkdir-unit-XXXXXX/<test>".  */
  char const *p1 = strchr (BASE + 1, '/');
  char c1[4096];
  snprintf (c1, sizeof c1, "%.*s", (int) (p1 - BASE), BASE);
  char file[4352];
  snprintf (file, sizeof file, "%s", name);
  struct savewd wd;
  savewd_init (&wd);
  ncalls = 0;
  ptrdiff_t r = mkancesdirs (file, &wd, mk, NULL);
  CHECK_INT (r, (ptrdiff_t) strlen (name) - 1);
  CHECK_STR (file, name);
  CHECK_INT (ncalls, 5);
  /* The first call gets the absolute first component.  */
  char first[4200];
  snprintf (first, sizeof first, "%s|%s|", c1, c1);
  CHECK (strncmp (calls[0], first, strlen (first)) == 0);
  char fourth[4400];
  snprintf (fourth, sizeof fourth, "%s/n|n|.", BASE);
  CHECK_STR (calls[3], fourth);
  char fifth[4400];
  snprintf (fifth, sizeof fifth, "%s/n/o|o|n", BASE);
  CHECK_STR (calls[4], fifth);
  CHECK (cwd_is (in_base ("n/o")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (split_root_level_names)
{
  base_init ();
  /* "/x": the leading slash does not follow an ordinary byte, so it does
     not end a component and the prefix made is empty.  */
  run ("/x", 0, "", ".");
  run ("//x", 0, "", ".");
  run ("/", 0, "", ".");
}

TEST (split_dir_arg_is_passed_through)
{
  base_init ();
  char file[] = "q/r";
  struct savewd wd;
  savewd_init (&wd);
  seen_arg = NULL;
  ncalls = 0;
  static int token;
  CHECK_INT (mkancesdirs (file, &wd, mk, &token), 2);
  CHECK (seen_arg == &token);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (split_uses_and_updates_savewd)
{
  /* The working directory is saved on the first chdir (FD_POST_CHDIR);
     with no ancestors there is no chdir and WD stays INITIAL.  */
  base_init ();
  struct savewd wd;
  savewd_init (&wd);
  char f1[] = "leaf";
  CHECK_INT (mkancesdirs (f1, &wd, mk, NULL), 0);
  CHECK_INT (wd.state, INITIAL_STATE);
  char f2[] = "a/leaf";
  CHECK_INT (mkancesdirs (f2, &wd, mk, NULL), 2);
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK (fd_is (wd.val.fd, BASE));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (split_two_byte_names_are_not_dotdot)
{
  /* Only exactly ".." is skipped; "x." and ".x" are ordinary names.  */
  base_init ();
  run ("x./y", 3, "x.|x.|.;", "x.");
  run (".x/y", 3, ".x|.x|.;", ".x");
  run ("x./.y/z", 6, "x.|x.|.;x./.y|.y|x.;", "x./.y");
  CHECK (S_ISDIR (file_mode ("x./.y")));
}
