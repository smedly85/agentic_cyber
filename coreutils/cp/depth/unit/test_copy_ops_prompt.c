/* overwrite_ok (copy.c): interactive overwrite prompts.  */
#include "copy.c"
#include "unit.h"
#include "test_copy_ops_common.h"

SIGNATURE (overwrite_ok, bool, struct cp_options const *, char const *, int,
           char const *, struct stat const *);

/* Ask about DST (lstat'ed) with stdin ANSWER; return the answer and
   store the prompt text in *PROMPT.  */
static bool
ask (struct cp_options const *x, char const *dst, char const *answer,
     char **prompt)
{
  struct stat sb = ops_lstat (dst);
  set_stdin (answer);
  ops_capture ();
  bool r = overwrite_ok (x, dst, AT_FDCWD, dst, &sb);
  *prompt = ops_grab ("err");
  CHECK_STR (ops_grab ("out"), "");
  return r;
}

TEST (copy_ops_prompt_writable_yes)
{
  struct cp_options x; ops_opts (&x);
  write_file ("d", "keep", 0644);
  char *p;
  CHECK (ask (&x, "d", "y\n", &p));
  CHECK_STR (p, "cp: overwrite 'd'? ");
  /* the prompt does not touch the file */
  CHECK_STR (read_file ("d"), "keep");
  CHECK_INT (PERM ("d"), 0644);
}

TEST (copy_ops_prompt_writable_answers)
{
  static struct { char const *in; bool yes; } const cases[] = {
    { "y\n", true }, { "Y\n", true }, { "yes\n", true }, { "YES please\n", true },
    { "y", true },                           /* no trailing newline */
    { "n\n", false }, { "N\n", false }, { "no\n", false },
    { "\n", false }, { "", false },          /* empty line, EOF */
    { "maybe\n", false }, { " y\n", false }, { "x\ny\n", false },
  };
  struct cp_options x; ops_opts (&x);
  write_file ("d", "keep", 0644);
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
      char *p;
      bool r = ask (&x, "d", cases[i].in, &p);
      if (r != cases[i].yes)
        UNIT_FAIL ("answer \"%s\": got %d", cases[i].in, r);
      CHECK_STR (p, "cp: overwrite 'd'? ");
    }
}

TEST (copy_ops_prompt_consumes_one_line_per_question)
{
  struct cp_options x; ops_opts (&x);
  write_file ("d", "keep", 0644);
  struct stat sb = ops_lstat ("d");
  set_stdin ("no thanks\ny\n");
  ops_capture ();
  CHECK (!overwrite_ok (&x, "d", AT_FDCWD, "d", &sb));
  CHECK (overwrite_ok (&x, "d", AT_FDCWD, "d", &sb));
  CHECK (!overwrite_ok (&x, "d", AT_FDCWD, "d", &sb));     /* EOF */
  CHECK_STR (ops_grab ("err"),
             "cp: overwrite 'd'? cp: overwrite 'd'? cp: overwrite 'd'? ");
}

TEST (copy_ops_prompt_unwritable_copy_mode)
{
  struct cp_options x; ops_opts (&x);
  if (geteuid () == 0)
    SKIP ("root can write any file");
  write_file ("d", "keep", 0444);
  char *p;
  CHECK (ask (&x, "d", "y\n", &p));
  CHECK_STR (p, "cp: unwritable 'd' (mode 0444, r--r--r--); try anyway? ");
  CHECK (!ask (&x, "d", "n\n", &p));
  CHECK_STR (p, "cp: unwritable 'd' (mode 0444, r--r--r--); try anyway? ");
  CHECK_INT (PERM ("d"), 0444);
  CHECK_STR (read_file ("d"), "keep");
}

TEST (copy_ops_prompt_unwritable_replace_variants)
{
  if (geteuid () == 0)
    SKIP ("root can write any file");
  write_file ("d", "keep", 0444);
  for (int v = 0; v < 3; v++)
    {
      struct cp_options x; ops_opts (&x);
      if (v == 0) x.move_mode = true;
      if (v == 1) x.unlink_dest_before_opening = true;
      if (v == 2) x.unlink_dest_after_failed_open = true;
      char *p;
      CHECK (ask (&x, "d", "y\n", &p));
      CHECK_STR (p, "cp: replace 'd', overriding mode 0444 (r--r--r--)? ");
      CHECK (!ask (&x, "d", "\n", &p));
    }
}

TEST (copy_ops_prompt_mode_strings)
{
  static struct { mode_t mode; char const *text; } const cases[] = {
    { 0000, "cp: unwritable 'd' (mode 0000, ---------); try anyway? " },
    { 0555, "cp: unwritable 'd' (mode 0555, r-xr-xr-x); try anyway? " },
    { 04555, "cp: unwritable 'd' (mode 4555, r-sr-xr-x); try anyway? " },
    { 01544, "cp: unwritable 'd' (mode 1544, r-xr--r-T); try anyway? " },
    { 02474, "cp: unwritable 'd' (mode 2474, r--rwsr--); try anyway? " },
    { 02444, "cp: unwritable 'd' (mode 2444, r--r-Sr--); try anyway? " },
    { 04455, "cp: unwritable 'd' (mode 4455, r-Sr-xr-x); try anyway? " },
    { 01555, "cp: unwritable 'd' (mode 1555, r-xr-xr-t); try anyway? " },
    { 0077, "cp: unwritable 'd' (mode 0077, ---rwxrwx); try anyway? " },
  };
  if (geteuid () == 0)
    SKIP ("root can write any file");
  struct cp_options x; ops_opts (&x);
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
      unlink ("d");
      write_file ("d", "", cases[i].mode);
      if (PERM ("d") != cases[i].mode)
        SKIP ("cannot set mode %o here", (unsigned) cases[i].mode);
      char *p;
      CHECK (!ask (&x, "d", "n\n", &p));
      CHECK_STR (p, cases[i].text);
    }
}

TEST (copy_ops_prompt_mode_from_dst_sb_not_disk)
{
  /* The mode printed comes from DST_SB; writability from the file.  */
  if (geteuid () == 0)
    SKIP ("root can write any file");
  struct cp_options x; ops_opts (&x);
  write_file ("d", "", 0400);
  struct stat sb = ops_lstat ("d");
  sb.st_mode = S_IFREG | 0640;
  set_stdin ("y\n");
  ops_capture ();
  CHECK (overwrite_ok (&x, "d", AT_FDCWD, "d", &sb));
  CHECK_STR (ops_grab ("err"),
             "cp: unwritable 'd' (mode 0640, rw-r-----); try anyway? ");
}

TEST (copy_ops_prompt_symlink_always_writable)
{
  /* S_ISLNK in dst_sb: plain overwrite prompt, no access check (the
     name need not even exist).  */
  struct cp_options x; ops_opts (&x);
  x.move_mode = true;
  struct stat sb = { 0 };
  sb.st_mode = S_IFLNK | 0777;
  set_stdin ("n\n");
  ops_capture ();
  CHECK (!overwrite_ok (&x, "no/such/link", AT_FDCWD, "no/such/link", &sb));
  CHECK_STR (ops_grab ("err"), "cp: overwrite 'no/such/link'? ");
  /* a real symlink to an unwritable file */
  write_file ("ro", "", 0444);
  ops_symlink ("ro", "lnk");
  char *p;
  CHECK (ask (&x, "lnk", "y\n", &p));
  CHECK_STR (p, "cp: overwrite 'lnk'? ");
}

TEST (copy_ops_prompt_nonexistent_regular_is_unwritable)
{
  if (geteuid () == 0)
    SKIP ("root can write any file");
  struct cp_options x; ops_opts (&x);
  struct stat sb = { 0 };
  sb.st_mode = S_IFREG | 0644;
  set_stdin ("y\n");
  ops_capture ();
  CHECK (overwrite_ok (&x, "gone", AT_FDCWD, "gone", &sb));
  CHECK_STR (ops_grab ("err"),
             "cp: unwritable 'gone' (mode 0644, rw-r--r--); try anyway? ");
}

TEST (copy_ops_prompt_directory_and_fifo)
{
  struct cp_options x; ops_opts (&x);
  make_dir ("dir", 0755);
  char *p;
  CHECK (!ask (&x, "dir", "n\n", &p));
  CHECK_STR (p, "cp: overwrite 'dir'? ");
  if (mkfifo ("fifo", 0444) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  if (geteuid () == 0)
    SKIP ("root can write any file");
  CHECK (ask (&x, "fifo", "y\n", &p));
  CHECK_STR (p, "cp: unwritable 'fifo' (mode 0444, r--r--r--); try anyway? ");
}

TEST (copy_ops_prompt_uses_dirfd_and_quotes_dst_name)
{
  if (geteuid () == 0)
    SKIP ("root can write any file");
  struct cp_options x; ops_opts (&x);
  make_dir ("sub", 0755);
  write_file ("sub/f", "", 0644);
  write_file ("f", "", 0444);           /* same relname, unwritable: unused */
  int dfd = open ("sub", O_RDONLY | O_DIRECTORY);
  struct stat sb = ops_lstat ("sub/f");
  set_stdin ("y\n");
  ops_capture ();
  CHECK (overwrite_ok (&x, "a dir/it's", dfd, "f", &sb));
  CHECK_STR (ops_grab ("err"), "cp: overwrite \"a dir/it's\"? ");
  /* and the other way round */
  chmod ("sub/f", 0444);
  chmod ("f", 0644);
  sb = ops_lstat ("sub/f");
  set_stdin ("y\n");
  ops_capture ();
  CHECK (overwrite_ok (&x, "sub/f", dfd, "f", &sb));
  CHECK_STR (ops_grab ("err"),
             "cp: unwritable 'sub/f' (mode 0444, r--r--r--); try anyway? ");
  close (dfd);
}

TEST (copy_ops_prompt_unwritable_via_parent_dir_permissions)
{
  /* faccessat W_OK on a writable file in a 0555 dir still succeeds:
     only the file's own permission matters.  */
  struct cp_options x; ops_opts (&x);
  make_dir ("ro", 0755);
  write_file ("ro/f", "", 0644);
  chmod ("ro", 0555);
  char *p;
  CHECK (ask (&x, "ro/f", "y\n", &p));
  CHECK_STR (p, "cp: overwrite 'ro/f'? ");
}

TEST (copy_ops_prompt_program_name_used)
{
  struct cp_options x; ops_opts (&x);
  write_file ("d", "", 0644);
  struct stat sb = ops_lstat ("d");
  char const *saved = program_name;
  program_name = "mv";
  set_stdin ("y\n");
  ops_capture ();
  CHECK (overwrite_ok (&x, "d", AT_FDCWD, "d", &sb));
  CHECK_STR (ops_grab ("err"), "mv: overwrite 'd'? ");
  program_name = saved;
}
