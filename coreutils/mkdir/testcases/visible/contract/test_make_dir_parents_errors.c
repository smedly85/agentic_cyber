/* Contract "make_dir_parents": failures -- -1 and the errno of the first
   operation that failed (EEXIST for a non-directory PATH, ENOTDIR for a
   non-directory ancestor, the errno of a failed creation, EACCES for an
   unsearchable ancestor), ancestors made before the failure stay, nothing on
   stdout, at most one line on stderr, umask and working directory unchanged.
   Adapted from visible/unit/test_mkdir-p_errors.c, test_mkdir-p_existing.c
   and test_mkdir-p_inject.c.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

static int
count_lines (char const *s)
{
  int n = 0;
  for (; *s; s++)
    n += *s == '\n';
  return n;
}

/* PATH exists and is not a directory: EEXIST, also when called
   again, and the entry is left as it was.  */
CONTRACT_TEST (mdp_err_existing_nondirectories, "make_dir_parents", "-p")
{
  write_file ("plain", "keep me", 0640);
  CHECK (symlink ("plain", "tofile") == 0);
  CHECK (symlink ("nowhere", "dangling") == 0);
  CHECK (mkfifo ("pipe", 0600) == 0);
  char const *names[] = { "plain", "plain/", "tofile", "dangling", "dangling/", "pipe" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    for (int round = 0; round < 2; round++)
      {
        errno = 0;
        int rc = make_dir_parents (names[i]);
        if (rc != -1 || errno != EEXIST)
          UNIT_FAIL ("make_dir_parents (\"%s\", round %d) == %d, errno %s; expected -1, EEXIST",
                     names[i], round, rc, strerror (errno));
      }
  CHECK_STR (read_file ("plain"), "keep me");
  CHECK_MODE (PERM ("plain"), 0640);
  CHECK (S_ISLNK (file_mode ("dangling")) && !exists ("nowhere"));
  CHECK (S_ISLNK (file_mode ("tofile")));
  CHECK (S_ISFIFO (file_mode ("pipe")));
  CHECK_INT (count_entries ("."), 4);
}

/* An ancestor exists and is not a directory: ENOTDIR; nothing is created
   below or beside it.  */
CONTRACT_TEST (mdp_err_ancestor_not_directory, "make_dir_parents", "-p")
{
  make_dir ("sub", 0755);
  write_file ("sub/f", "x", 0644);
  CHECK (symlink ("f", "sub/lf") == 0);
  CHECK (mkfifo ("sub/ff", 0600) == 0);
  char const *names[] = { "sub/f/x", "sub/f/x/y/z", "sub/lf/x", "sub/ff/x/", "./sub//f/./x" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    {
      errno = 0;
      int rc = make_dir_parents (names[i]);
      if (rc != -1 || errno != ENOTDIR)
        UNIT_FAIL ("make_dir_parents (\"%s\") == %d, errno %s; expected -1, ENOTDIR",
                   names[i], rc, strerror (errno));
    }
  CHECK_INT (count_entries ("sub"), 3);
  CHECK_INT (count_entries ("."), 1);
  CHECK_STR (read_file ("sub/f"), "x");
}

/* An ancestor is a dangling symlink: failure, and the symlink's target is
   not created.  */
CONTRACT_TEST (mdp_err_dangling_ancestor, "make_dir_parents", "-p")
{
  CHECK (symlink ("ghost", "dl") == 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("dl/x/y"), -1);
  CHECK (errno != 0);
  CHECK (!exists ("ghost"));
  CHECK_INT (count_entries ("."), 1);
}

/* The parent of a missing PATH (or of a missing ancestor) is not writable:
   EACCES, nothing created in it.  */
CONTRACT_TEST (mdp_err_unwritable_parent, "make_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("base", 0755);
  make_dir ("base/ro", 0555);
  errno = 0;
  CHECK_INT (make_dir_parents ("base/ro/new"), -1);
  CHECK_ERRNO (EACCES);
  errno = 0;
  CHECK_INT (make_dir_parents ("base/ro/x/y/z"), -1);
  CHECK_ERRNO (EACCES);
  CHECK_INT (count_entries ("base/ro"), 0);
  /* new ancestors made before the failure stay */
  CHECK (chmod ("base/ro", 0755) == 0);
  make_dir ("base/ro/lock", 0500);
  errno = 0;
  CHECK_INT (make_dir_parents ("base/ro/n1/../lock/n2/n3"), -1);
  CHECK_ERRNO (EACCES);
  CHECK (IS_DIR ("base/ro/n1"));
  CHECK_INT (count_entries ("base/ro/lock"), 0);
}

/* An existing ancestor cannot be searched: EACCES, also when PATH exists. */
CONTRACT_TEST (mdp_err_unsearchable_ancestor, "make_dir_parents", "-p")
{
  if (geteuid () == 0)
    SKIP ("needs a normal user");
  make_dir ("ns", 0755);
  make_dir ("ns/there", 0755);
  CHECK (chmod ("ns", 0600) == 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("ns/x/y"), -1);
  CHECK_ERRNO (EACCES);
  errno = 0;
  CHECK_INT (make_dir_parents ("ns/x"), -1);
  CHECK_ERRNO (EACCES);
  errno = 0;
  CHECK_INT (make_dir_parents ("ns/there"), -1);
  CHECK_ERRNO (EACCES);
  make_dir ("zero", 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("zero/a/b"), -1);
  CHECK_ERRNO (EACCES);
  CHECK (chmod ("ns", 0755) == 0);
  CHECK_INT (count_entries ("ns"), 1);
}

/* mkdir fails (read-only file system, no space, quota, link limit, ...):
   that errno; ancestors made before stay, nothing after them is made.  */
CONTRACT_TEST (mdp_err_injected_mkdir_errnos, "make_dir_parents", "-p")
{
  contract_fault_mkdir ("m1", EPERM, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("m1/m2/m3"), -1);
  CHECK_ERRNO (EPERM);
  CHECK_INT (count_entries ("."), 0);
  contract_fault_clear ();
  contract_fault_mkdir ("m2", EMLINK, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("m1/m2/m3"), -1);
  CHECK_ERRNO (EMLINK);
  CHECK (IS_DIR ("m1") && count_entries ("m1") == 0);
  contract_fault_clear ();
  contract_fault_mkdir ("m3", EDQUOT, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("m1/m2/m3"), -1);
  CHECK_ERRNO (EDQUOT);
  CHECK (IS_DIR ("m1/m2") && count_entries ("m1/m2") == 0);
  contract_fault_clear ();
  contract_fault_mkdir ("m3", EPERM, 0);
  errno = 0;
  CHECK_INT (make_dir_parents ("m1/m2/m3"), -1);
  CHECK_ERRNO (EPERM);
  CHECK (count_entries ("m1/m2") == 0);
  contract_fault_clear ();
  CHECK_INT (make_dir_parents ("m1/m2/m3"), 0);
  CHECK (IS_DIR ("m1/m2/m3"));
}

/* A component longer than NAME_MAX: ENAMETOOLONG, as PATH or as ancestor. */
CONTRACT_TEST (mdp_err_name_too_long, "make_dir_parents", "-p")
{
  char longname[300], path[400];
  memset (longname, 'n', 256);
  longname[256] = '\0';
  errno = 0;
  CHECK_INT (make_dir_parents (longname), -1);
  CHECK_ERRNO (ENAMETOOLONG);
  snprintf (path, sizeof path, "ok/%s/leaf", longname);
  errno = 0;
  CHECK_INT (make_dir_parents (path), -1);
  CHECK_ERRNO (ENAMETOOLONG);
  CHECK (IS_DIR ("ok") && count_entries ("ok") == 0);
  /* NAME_MAX itself is fine */
  longname[255] = '\0';
  snprintf (path, sizeof path, "ok/%s", longname);
  CHECK_INT (make_dir_parents (path), 0);
  CHECK (IS_DIR (path));
}

/* The empty name cannot be created: ENOENT.  */
CONTRACT_TEST (mdp_err_empty_name, "make_dir_parents", "-p")
{
  errno = 0;
  CHECK_INT (make_dir_parents (""), -1);
  CHECK_ERRNO (ENOENT);
  CHECK_INT (count_entries ("."), 0);
}

/* After a failure: nothing on stdout, at most one line on stderr, umask,
   working directory and PATH unchanged.  */
CONTRACT_TEST (mdp_err_state_after_failure, "make_dir_parents", "-p")
{
  umask (0026);
  remember_cwd ();
  write_file ("wall", "", 0644);
  CHECK (symlink ("wall", "wl") == 0);
  char path2[] = "fresh/deep/../../wl/x";
  int rc;
  RUN_CAPTURED (rc, make_dir_parents (path2) == -1
                    && errno == ENOTDIR ? 3 : 4);
  CHECK_INT (rc, 3);
  CHECK_STR (mk_out, "");
  CHECK (count_lines (mk_err) <= 1);
  /* again in this process */
  errno = 0;
  CHECK_INT (make_dir_parents (path2), -1);
  CHECK_ERRNO (ENOTDIR);
  CHECK_STR (path2, "fresh/deep/../../wl/x");
  CHECK (cwd_is (test_dir));
  CHECK_MODE (cur_umask (), 0026);
  CHECK (IS_DIR ("fresh/deep"));
  CHECK_MODE (PERM ("fresh"), 0751);
  CHECK_MODE (PERM ("fresh/deep"), 0751);
}

/* PATH is a symlink loop: -1 with EEXIST or ELOOP, also when
   called again; an ancestor that is a symlink loop: -1 with ELOOP or
   EEXIST.  Nothing is created.  */
CONTRACT_TEST (mdp_err_symlink_loop, "make_dir_parents", "-p")
{
  CHECK (symlink ("ring", "ring") == 0);
  CHECK (symlink ("y2", "y1") == 0);
  CHECK (symlink ("y1", "y2") == 0);
  char const *names[] = { "ring", "ring/", "y1", "y2/sub/leaf", "./ring/x" };
  for (size_t i = 0; i < sizeof names / sizeof *names; i++)
    for (int round = 0; round < 2; round++)
      {
        errno = 0;
        int rc = make_dir_parents (names[i]);
        if (rc != -1 || (errno != EEXIST && errno != ELOOP))
          UNIT_FAIL ("make_dir_parents (\"%s\", round %d) == %d, errno %s; expected -1, EEXIST or ELOOP",
                     names[i], round, rc, strerror (errno));
      }
  CHECK_INT (count_entries ("."), 3);
}

/* The errno a caller leaves before the call does not matter.  */
CONTRACT_TEST (mdp_incoming_errno_ignored, "make_dir_parents,mkancesdirs", "-p")
{
  int const in[] = { ENOENT, ENOTDIR, EEXIST, EACCES };
  char name[64];
  for (int i = 0; i < 4; i++)
    {
      snprintf (name, sizeof name, "solo%d", i);
      errno = in[i];
      CHECK_INT (make_dir_parents (name), 0);
      CHECK (IS_DIR (name));
      errno = in[i];
      CHECK_INT (make_dir_parents (name), 0);
      snprintf (name, sizeof name, "deep%d/leaf", i);
      errno = in[i];
      CHECK_INT (make_dir_parents (name), 0);
      CHECK (IS_DIR (name));
      errno = in[i];
      CHECK_INT (mkancesdirs ("lone"), 0);
      snprintf (name, sizeof name, "anc%d/leaf", i);
      errno = in[i];
      CHECK_INT (mkancesdirs (name), 0);
    }
  CHECK_INT (count_entries ("."), 12);
}

