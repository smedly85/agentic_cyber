/* sort.c temporary files without a compressor: add_temp_dir,
   create_temp_file, maybe_create_temp, create_temp and zaptemp.  The
   --compress-program paths of maybe_create_temp and zaptemp are in
   test_sort_proc.c.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_io_util.h"

SIGNATURE (add_temp_dir, void, char const *);
SIGNATURE (create_temp_file, struct tempnode *, int *, bool);
SIGNATURE (maybe_create_temp, struct tempnode *, FILE **, bool);
SIGNATURE (create_temp, struct tempnode *, FILE **);
SIGNATURE (zaptemp, void, char const *);

/* ---- add_temp_dir ---- */

TEST (add_temp_dir_appends_in_order)
{
  CHECK_INT (temp_dir_count, 0);
  add_temp_dir ("a");
  CHECK_INT (temp_dir_count, 1);
  CHECK (temp_dir_alloc >= 1);
  add_temp_dir ("b");
  add_temp_dir ("a");
  CHECK_INT (temp_dir_count, 3);
  CHECK_STR (temp_dirs[0], "a");
  CHECK_STR (temp_dirs[1], "b");
  CHECK_STR (temp_dirs[2], "a");
}

TEST (add_temp_dir_keeps_the_pointer)
{
  char const *dir = "some/dir";
  add_temp_dir (dir);
  CHECK (temp_dirs[0] == dir);
}

TEST (add_temp_dir_grows_for_many_dirs)
{
  static char names[200][8];
  for (int i = 0; i < 200; i++)
    {
      snprintf (names[i], sizeof names[i], "d%d", i);
      add_temp_dir (names[i]);
      CHECK (temp_dir_count <= temp_dir_alloc);
    }
  CHECK_INT (temp_dir_count, 200);
  for (int i = 0; i < 200; i++)
    CHECK (temp_dirs[i] == names[i]);
}

/* ---- create_temp_file ---- */

TEST (create_temp_file_makes_a_private_file_in_the_dir)
{
  umask (0);
  add_temp_dir (".");
  int fd = -5;
  struct tempnode *n = create_temp_file (&fd, false);
  CHECK (n);
  CHECK (fd > 2);
  CHECK (fd_cloexec (fd));
  CHECK_INT (strlen (n->name), strlen ("./sortXXXXXX"));
  CHECK (strncmp (n->name, "./sort", 6) == 0);
  CHECK (strcmp (n->name + 6, "XXXXXX") != 0);
  CHECK (S_ISREG (file_mode (n->name)));
  CHECK_INT (file_mode (n->name) & 07777, 0600);
  CHECK (n->next == NULL);
  CHECK (temphead == n);
  CHECK (temptail == &n->next);
  int fl = fcntl (fd, F_GETFL);
  CHECK_INT (fl & O_ACCMODE, O_RDWR);
  write_all (fd, "abc");
  char *c = read_file (n->name);
  CHECK_STR (c, "abc");
  free (c);
}

TEST (create_temp_file_appends_to_the_list)
{
  add_temp_dir (".");
  int fd;
  struct tempnode *a = create_temp_file (&fd, false);
  close (fd);
  struct tempnode *b = create_temp_file (&fd, false);
  close (fd);
  struct tempnode *c = create_temp_file (&fd, true);
  close (fd);
  CHECK (temphead == a && a->next == b && b->next == c && c->next == NULL);
  CHECK (temptail == &c->next);
  CHECK (strcmp (a->name, b->name) != 0 && strcmp (b->name, c->name) != 0);
  CHECK_INT (sort_files_in ("."), 3);
}

TEST (create_temp_file_rotates_through_the_dirs)
{
  make_dir ("d1", 0700);
  make_dir ("d2", 0700);
  add_temp_dir ("d1");
  add_temp_dir ("d2");
  char const *want[] = { "d1/sort", "d2/sort", "d1/sort", "d2/sort", "d1/sort" };
  for (int i = 0; i < 5; i++)
    {
      int fd;
      struct tempnode *n = create_temp_file (&fd, false);
      CHECK (strncmp (n->name, want[i], 7) == 0);
      close (fd);
    }
  CHECK_INT (sort_files_in ("d1"), 3);
  CHECK_INT (sort_files_in ("d2"), 2);
}

TEST (create_temp_file_keeps_a_trailing_slash)
{
  make_dir ("d", 0700);
  add_temp_dir ("d/");
  int fd;
  struct tempnode *n = create_temp_file (&fd, false);
  CHECK (strncmp (n->name, "d//sort", 7) == 0);
  CHECK (exists (n->name));
}

TEST (create_temp_file_absolute_dir)
{
  char cwd[4096];
  CHECK (getcwd (cwd, sizeof cwd));
  add_temp_dir (cwd);
  int fd;
  struct tempnode *n = create_temp_file (&fd, false);
  CHECK (strncmp (n->name, cwd, strlen (cwd)) == 0);
  CHECK (strncmp (n->name + strlen (cwd), "/sort", 5) == 0);
}

TEST (create_temp_file_missing_dir_dies)
{
  add_temp_dir ("nodir");
  int fd;
  CHECK_EXITS (SORT_FAILURE, (io_err (), create_temp_file (&fd, false)));
  CHECK_ERR ("sort: cannot create temporary file in 'nodir': No such file or directory\n");
  /* Surviving fd exhaustion does not cover other errors.  */
  CHECK_EXITS (SORT_FAILURE, (io_err (), create_temp_file (&fd, true)));
  CHECK_ERR ("sort: cannot create temporary file in 'nodir': No such file or directory\n");
}

TEST (create_temp_file_not_a_directory_dies)
{
  write_file ("f", "", 0644);
  add_temp_dir ("f");
  int fd;
  CHECK_EXITS (SORT_FAILURE, (io_err (), create_temp_file (&fd, false)));
  CHECK_ERR ("sort: cannot create temporary file in 'f': Not a directory\n");
}

TEST (create_temp_file_unwritable_dir_dies)
{
  if (geteuid () == 0)
    SKIP ("root can create files in a mode-555 directory");
  make_dir ("ro dir", 0555);
  add_temp_dir ("ro dir");
  int fd;
  CHECK_EXITS (SORT_FAILURE, (io_err (), create_temp_file (&fd, true)));
  CHECK_ERR ("sort: cannot create temporary file in 'ro dir': Permission denied\n");
}

TEST (create_temp_file_survives_fd_exhaustion)
{
  add_temp_dir (".");
  limit_fds (max_open_fd () + 1);
  int fd = 7;
  CHECK (create_temp_file (&fd, true) == NULL);
  CHECK_INT (fd, -1);
  CHECK_ERRNO (EMFILE);
  CHECK (temphead == NULL);
  CHECK (temptail == &temphead);
  limit_fds (max_open_fd () + 64);
  CHECK_INT (sort_files_in ("."), 0);
  unlimit_fds ();
}

TEST (create_temp_file_fd_exhaustion_dies_unless_asked_to_survive)
{
  add_temp_dir (".");
  int fd;
  CHECK_EXITS (SORT_FAILURE, (io_err (), limit_fds (max_open_fd () + 1),
                              create_temp_file (&fd, false)));
  CHECK_ERR ("sort: cannot create temporary file in '.': Too many open files\n");
}

TEST (create_temp_file_failure_still_advances_the_dir_index)
{
  make_dir ("ok", 0700);
  add_temp_dir ("ok");
  add_temp_dir (".");
  int fd;
  limit_fds (max_open_fd () + 1);
  CHECK (create_temp_file (&fd, true) == NULL);
  limit_fds (max_open_fd () + 8);
  struct tempnode *n = create_temp_file (&fd, false);
  CHECK (strncmp (n->name, "./sort", 6) == 0);
  unlimit_fds ();
}

TEST (create_temp_file_restores_the_signal_mask)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGTERM);
  add_temp_dir (".");
  int fd;
  create_temp_file (&fd, false);
  sigset_t cur;
  pthread_sigmask (SIG_SETMASK, NULL, &cur);
  CHECK (!sigismember (&cur, SIGTERM));
}

/* ---- maybe_create_temp / create_temp without a compressor ---- */

TEST (maybe_create_temp_returns_a_writable_stream)
{
  add_temp_dir (".");
  FILE *fp = NULL;
  struct tempnode *n = maybe_create_temp (&fp, false);
  CHECK (n && fp);
  CHECK_INT (n->state, UNCOMPRESSED);
  CHECK (temphead == n);
  CHECK (fileno (fp) > 2);
  fputs ("line\n", fp);
  CHECK_INT (fclose (fp), 0);
  char *c = read_file (n->name);
  CHECK_STR (c, "line\n");
  free (c);
  CHECK (proctab == NULL);
  CHECK_INT (nprocs, 0);
}

TEST (maybe_create_temp_survives_fd_exhaustion)
{
  add_temp_dir (".");
  limit_fds (max_open_fd () + 1);
  FILE *fp = (FILE *) 1;
  CHECK (maybe_create_temp (&fp, true) == NULL);
  CHECK (fp == (FILE *) 1);
  CHECK (temphead == NULL);
  unlimit_fds ();
}

TEST (maybe_create_temp_dies_on_fd_exhaustion_unless_surviving)
{
  add_temp_dir (".");
  FILE *fp;
  CHECK_EXITS (SORT_FAILURE, (io_err (), limit_fds (max_open_fd () + 1),
                              maybe_create_temp (&fp, false)));
  CHECK_ERR ("sort: cannot create temporary file in '.': Too many open files\n");
}

TEST (create_temp_is_maybe_create_temp_without_surviving)
{
  add_temp_dir (".");
  FILE *fp;
  struct tempnode *n = create_temp (&fp);
  CHECK (n && fp);
  CHECK_INT (n->state, UNCOMPRESSED);
  fputs ("x", fp);
  fclose (fp);
  char *c = read_file (n->name);
  CHECK_STR (c, "x");
  free (c);
  CHECK_EXITS (SORT_FAILURE, (io_err (), limit_fds (max_open_fd () + 1), create_temp (&fp)));
  CHECK_ERR ("sort: cannot create temporary file in '.': Too many open files\n");
}

TEST (create_temp_missing_dir_dies)
{
  add_temp_dir ("gone");
  FILE *fp;
  CHECK_EXITS (SORT_FAILURE, (io_err (), create_temp (&fp)));
  CHECK_ERR ("sort: cannot create temporary file in 'gone': No such file or directory\n");
}

/* ---- zaptemp ---- */

static struct tempnode *
mk (void)
{
  int fd;
  struct tempnode *n = create_temp_file (&fd, false);
  close (fd);
  n->state = UNCOMPRESSED;
  return n;
}

TEST (zaptemp_removes_the_head)
{
  add_temp_dir (".");
  struct tempnode *a = mk (), *b = mk ();
  char an[64];
  snprintf (an, sizeof an, "%s", a->name);
  zaptemp (a->name);
  CHECK (!exists (an));
  CHECK (exists (b->name));
  CHECK (temphead == b);
  CHECK (temptail == &b->next);
}

TEST (zaptemp_removes_a_middle_node)
{
  add_temp_dir (".");
  struct tempnode *a = mk (), *b = mk (), *c = mk ();
  char bn[64];
  snprintf (bn, sizeof bn, "%s", b->name);
  zaptemp (b->name);
  CHECK (!exists (bn));
  CHECK (temphead == a && a->next == c && c->next == NULL);
  CHECK (temptail == &c->next);
}

TEST (zaptemp_removes_the_tail_and_moves_temptail)
{
  add_temp_dir (".");
  struct tempnode *a = mk (), *b = mk ();
  zaptemp (b->name);
  CHECK (a->next == NULL);
  CHECK (temptail == &a->next);
  /* The next temp file is appended after a.  */
  struct tempnode *c = mk ();
  CHECK (a->next == c);
  CHECK_INT (temp_count (), 2);
}

TEST (zaptemp_last_node_empties_the_list)
{
  add_temp_dir (".");
  struct tempnode *a = mk ();
  zaptemp (a->name);
  CHECK (temphead == NULL);
  CHECK (temptail == &temphead);
  struct tempnode *b = mk ();
  CHECK (temphead == b);
  CHECK_INT (sort_files_in ("."), 1);
}

TEST (zaptemp_matches_by_pointer_not_by_text)
{
  add_temp_dir (".");
  struct tempnode *a = mk (), *b = mk ();
  /* Give b the same text as a; zaptemp (b->name) must still remove b.  */
  char an[64];
  snprintf (an, sizeof an, "%s", a->name);
  CHECK_INT (rename (b->name, "sort-moved"), 0);
  strcpy (b->name, an);
  zaptemp (b->name);
  CHECK (temphead == a && a->next == NULL);
  CHECK (!exists (an));
}

TEST (zaptemp_unlink_failure_warns_and_still_drops_the_node)
{
  add_temp_dir (".");
  struct tempnode *a = mk (), *b = mk ();
  char an[64];
  snprintf (an, sizeof an, "%s", a->name);
  CHECK_INT (unlink (a->name), 0);
  capture (stderr, "err");
  zaptemp (a->name);
  char want[160];
  snprintf (want, sizeof want, "sort: warning: cannot remove: %s: No such file or directory\n", an);
  CHECK_ERR (want);
  CHECK (temphead == b);
}

TEST (zaptemp_unlink_permission_failure_warns)
{
  if (geteuid () == 0)
    SKIP ("root can unlink in a mode-555 directory");
  make_dir ("d", 0700);
  add_temp_dir ("d");
  struct tempnode *a = mk ();
  char an[64];
  snprintf (an, sizeof an, "%s", a->name);
  CHECK_INT (chmod ("d", 0500), 0);
  capture (stderr, "err");
  zaptemp (a->name);
  char want[160];
  snprintf (want, sizeof want, "sort: warning: cannot remove: %s: Permission denied\n", an);
  CHECK_ERR (want);
  CHECK (temphead == NULL);
  chmod ("d", 0700);
  CHECK (exists (an));
}

TEST (zaptemp_restores_the_signal_mask)
{
  sigemptyset (&caught_signals);
  sigaddset (&caught_signals, SIGINT);
  add_temp_dir (".");
  struct tempnode *a = mk ();
  zaptemp (a->name);
  sigset_t cur;
  pthread_sigmask (SIG_SETMASK, NULL, &cur);
  CHECK (!sigismember (&cur, SIGINT));
}

/* ---- added by the independent check of this area ---- */

#include <malloc.h>

/* Make the next malloc (SIZE) (SIZE <= 128) return a chunk whose bytes after
   the first 8 are 0x5a: fill eight chunks, free them (seven go to the tcache,
   which clears a field on reuse, the eighth to a fastbin), then take the
   seven tcache chunks back.  */
static void *dirty_held[7];
static void
dirty_next_small_malloc (size_t size)
{
  void *p[8];
  for (int i = 0; i < 8; i++)
    {
      p[i] = malloc (size);
      memset (p[i], 0x5a, size);
    }
  for (int i = 0; i < 8; i++)
    free (p[i]);
  for (int i = 0; i < 7; i++)
    dirty_held[i] = malloc (size);
}

TEST (maybe_create_temp_marks_a_reused_node_uncompressed)
{
  add_temp_dir (".");
  dirty_next_small_malloc (FLEXSIZEOF (struct tempnode, name, sizeof "./sortXXXXXX"));
  FILE *fp;
  struct tempnode *n = maybe_create_temp (&fp, false);
  CHECK (n->next == NULL);
  CHECK_INT (n->state, UNCOMPRESSED);
}

TEST (create_temp_file_sets_next_on_a_reused_node)
{
  add_temp_dir (".");
  dirty_next_small_malloc (FLEXSIZEOF (struct tempnode, name, sizeof "./sortXXXXXX"));
  int fd;
  struct tempnode *n = create_temp_file (&fd, false);
  CHECK (n->next == NULL);
  CHECK (temphead == n);
}

/* A directory whose path is long enough that a tempnode for it is bigger
   than the largest tcache chunk, so freeing it shows in mallinfo2.  */
static char const *
long_dir (void)
{
  static char path[1400];
  char comp[251];
  memset (comp, 'd', 250);
  comp[250] = '\0';
  path[0] = '\0';
  for (int i = 0; i < 5; i++)
    {
      if (i)
        strcat (path, "/");
      strcat (path, comp);
      make_dir (path, 0700);
    }
  return path;
}

static size_t
heap_in_use (void)
{
  return mallinfo2 ().uordblks;
}

TEST (create_temp_file_frees_the_node_when_it_survives_exhaustion)
{
  add_temp_dir (long_dir ());
  limit_fds (max_open_fd () + 1);
  int fd;
  size_t before = heap_in_use ();
  CHECK (create_temp_file (&fd, true) == NULL);
  CHECK_INT (heap_in_use (), before);
  unlimit_fds ();
}

TEST (zaptemp_frees_the_node)
{
  add_temp_dir (long_dir ());
  struct tempnode *a = mk ();
  size_t before = heap_in_use ();
  zaptemp (a->name);
  CHECK (heap_in_use () + 1000 < before);
}
