/* mkancesdirs.c (gnulib): how FILE is split into ancestor components
   (hidden dual of test_mkancesdirs_split.c) -- what MAKE_DIR is called
   with, "." skipped, ".." entered but never made, repeated/leading/trailing
   slashes, absolute names, the returned prefix length, the restored FILE
   and the final working directory.  */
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
  return mkdir (component, 0700);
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

static void
run (char const *name, ptrdiff_t want, char const *want_calls,
     char const *want_cwd)
{
  char file[512];
  snprintf (file, sizeof file, "%s", name);
  struct savewd wd;
  savewd_init (&wd);
  ncalls = 0;
  long cookie;
  ptrdiff_t r = mkancesdirs (file, &wd, mk, &cookie);
  CHECK_INT (r, want);
  CHECK_STR (file, name);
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
  run ("leaf", 0, "", ".");
  run ("..", 0, "", ".");
  run ("-x", 0, "", ".");
  run (".", 0, "", ".");
  run ("", 0, "", ".");
  CHECK (!exists ("leaf"));
  CHECK (!exists ("-x"));
}

TEST (split_two_levels)
{
  base_init ();
  run ("k/l/m/n", 6, "k|k|.;k/l|l|k;k/l/m|m|k/l;", "k/l/m");
  CHECK (S_ISDIR (file_mode ("k")));
  CHECK (S_ISDIR (file_mode ("k/l/m")));
  CHECK_INT (file_mode ("k/l") & 07777, 0700);
  CHECK (!exists ("k/l/m/n"));
}

TEST (split_existing_ancestors_still_tried)
{
  base_init ();
  make_dir ("e1", 0755);
  make_dir ("e1/e2", 0711);
  run ("e1/e2/e3", 6, "e1|e1|.;e1/e2|e2|e1;", "e1/e2");
  CHECK_INT (file_mode ("e1/e2") & 07777, 0711);
}

TEST (split_one_level_and_trailing_slash)
{
  base_init ();
  run ("s/t", 2, "s|s|.;", "s");
  run ("u/v//", 2, "u|u|.;", "u");
  run ("ww/z/", 3, "ww|ww|.;", "ww");
  CHECK (!exists ("u/v"));
  CHECK (!exists ("ww/z"));
}

TEST (split_repeated_slashes_collapse)
{
  base_init ();
  run ("c///d//e", 7, "c|c|.;c///d|d|c;", "c/d");
  run ("g///h", 4, "g|g|.;", "g");
}

TEST (split_dot_components_are_skipped)
{
  base_init ();
  run ("././k", 4, "", ".");
  run ("./m/n", 4, "./m|m|.;", "m");
  run ("m2/./n", 5, "m2|m2|.;", "m2");
  run ("p/./././q/r", 10, "p|p|.;p/./././q|q|p;", "p/q");
  run ("./././/k", 7, "", ".");
}

TEST (split_dotdot_is_entered_not_made)
{
  base_init ();
  make_dir ("dir1", 0755);
  run ("dir1/../dir2/z", 13, "dir1|dir1|.;dir1/../dir2|dir2|.;", "dir2");
  CHECK (S_ISDIR (file_mode ("dir2")));
  CHECK (!exists ("dir1/dir2"));
}

TEST (split_leading_dotdot)
{
  base_init ();
  make_dir ("sub", 0755);
  make_dir ("sub/inner", 0755);
  CHECK (chdir ("sub/inner") == 0);
  char saved[4096];
  snprintf (saved, sizeof saved, "%s", BASE);
  snprintf (BASE, sizeof BASE, "%s/sub/inner", saved);
  /* From BASE/sub/inner: "../../made/z" enters .. twice, makes "made".  */
  char file[] = "../../made/z";
  struct savewd wd;
  savewd_init (&wd);
  ncalls = 0;
  CHECK_INT (mkancesdirs (file, &wd, mk, NULL), 11);
  CHECK_STR (file, "../../made/z");
  CHECK_INT (ncalls, 1);
  CHECK (strncmp (calls[0], "../../made|made|", 16) == 0);
  CHECK (cwd_is (in_base ("../../made")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
  CHECK (S_ISDIR (file_mode ("../../made")));
}

TEST (split_names_resembling_dots_are_made)
{
  base_init ();
  run ("..x/.y./..../z", 13,
       "..x|..x|.;..x/.y.|.y.|..x;..x/.y./....|....|..x/.y.;",
       "..x/.y./....");
  CHECK (S_ISDIR (file_mode ("..x/.y./....")));
}

TEST (split_absolute_name_first_component_absolute)
{
  base_init ();
  char name[4352];
  snprintf (name, sizeof name, "%s/p/q/r/z", BASE);
  /* BASE's own components are made (and entered) first.  */
  int depth = 0;
  for (char const *s = BASE; *s; s++)
    depth += *s == '/';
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
  CHECK_INT (ncalls, depth + 3);
  char first[4200];
  snprintf (first, sizeof first, "%s|%s|", c1, c1);
  CHECK (strncmp (calls[0], first, strlen (first)) == 0);
  char want[4400];
  snprintf (want, sizeof want, "%s/p|p|.", BASE);
  CHECK_STR (calls[depth], want);
  snprintf (want, sizeof want, "%s/p/q|q|p", BASE);
  CHECK_STR (calls[depth + 1], want);
  snprintf (want, sizeof want, "%s/p/q/r|r|p/q", BASE);
  CHECK_STR (calls[depth + 2], want);
  CHECK (cwd_is (in_base ("p/q/r")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (split_root_level_names)
{
  base_init ();
  run ("/usr", 0, "", ".");
  run ("///zz", 0, "", ".");
  run ("//", 0, "", ".");
}

TEST (split_dir_arg_is_passed_through)
{
  base_init ();
  char file[] = "aa/bb/cc";
  struct savewd wd;
  savewd_init (&wd);
  seen_arg = NULL;
  ncalls = 0;
  static char token[4];
  CHECK_INT (mkancesdirs (file, &wd, mk, token), 6);
  CHECK_INT (ncalls, 2);
  CHECK (seen_arg == token);
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (split_uses_and_updates_savewd)
{
  base_init ();
  struct savewd wd;
  savewd_init (&wd);
  char f1[] = "only";
  CHECK_INT (mkancesdirs (f1, &wd, mk, NULL), 0);
  CHECK_INT (wd.state, INITIAL_STATE);
  char f2[] = "sub/only";
  CHECK_INT (mkancesdirs (f2, &wd, mk, NULL), 4);
  CHECK_INT (wd.state, FD_POST_CHDIR_STATE);
  CHECK (fd_is (wd.val.fd, BASE));
  CHECK (cwd_is (in_base ("sub")));
  savewd_restore (&wd, 0);
  savewd_finish (&wd);
}

TEST (split_two_byte_names_are_not_dotdot)
{
  base_init ();
  run ("q./r", 3, "q.|q.|.;", "q.");
  run (".q/r", 3, ".q|.q|.;", ".q");
  run (".q/q./r", 6, ".q|.q|.;.q/q.|q.|.q;", ".q/q.");
  CHECK (S_ISDIR (file_mode (".q/q.")));
}
