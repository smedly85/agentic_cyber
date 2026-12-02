/* grep.c with close, lseek, safe_read and gnulib's fts_open/fts_read/
   fts_close wrapped at compile time (this test TU only), to reach error
   paths no real file system produces on demand: a failing close of an
   input or of a directory before traversal, a read error in the middle of
   a file, a failing seek back after probing for holes, lseek SEEK_END
   failing with EINVAL (Linux /proc) or another errno, fts_open running
   out of memory, fts_read ending with an error, and fts_close failing.  */
#define close t_close
#define lseek t_lseek
#define safe_read t_safe_read
#define rpl_fts_open t_fts_open
#define rpl_fts_read t_fts_read
#define rpl_fts_close t_fts_close
#define xpalloc t_xpalloc
#define main grep_main
#include "grep.c"
#undef main
#undef close
#undef lseek
#undef safe_read
#undef rpl_fts_open
#undef rpl_fts_read
#undef rpl_fts_close
#undef xpalloc
void *xpalloc (void *, idx_t *, idx_t, ptrdiff_t, idx_t);
int close (int);
off_t lseek (int, off_t, int);
ptrdiff_t safe_read (int, void *, idx_t);
FTS *rpl_fts_open (char *const *, int,
                   int (*) (const FTSENT **, const FTSENT **));
FTSENT *rpl_fts_read (FTS *);
int rpl_fts_close (FTS *);
#include "unit.h"
#include "test_output_util.h"

SIGNATURE (grepdesc, bool, int, bool);
SIGNATURE (grep, intmax_t, int, const struct stat *, bool *);
SIGNATURE (file_must_have_nulls, bool, idx_t, int, const struct stat *);
SIGNATURE (finalize_input, void, int, const struct stat *, bool);

/* Injected failures (0 = none).  */
static int close_errno;          /* close () of a descriptor >= 3 */
static int read_ok_calls = -1;   /* safe_read: succeed this many times,
                                    then fail with EIO (-1: never fail) */
static int lseek_set_errno;      /* lseek (..., SEEK_SET) */
static int lseek_end_errno;      /* lseek (..., SEEK_END) */
static bool fts_open_fails;
static int fts_read_end_errno;   /* errno when fts_read reports the end */
static int fts_close_errno;

int
t_close (int fd)
{
  int r = close (fd);
  if (close_errno && 3 <= fd)
    {
      errno = close_errno;
      return -1;
    }
  return r;
}

off_t
t_lseek (int fd, off_t off, int whence)
{
  if (whence == SEEK_SET && lseek_set_errno)
    {
      errno = lseek_set_errno;
      return -1;
    }
  if (whence == SEEK_END && lseek_end_errno)
    {
      errno = lseek_end_errno;
      return -1;
    }
  return lseek (fd, off, whence);
}

ptrdiff_t
t_safe_read (int fd, void *buf, idx_t count)
{
  if (read_ok_calls == 0)
    {
      errno = EIO;
      return -1;
    }
  if (0 < read_ok_calls)
    read_ok_calls--;
  return safe_read (fd, buf, count);
}

FTS *
t_fts_open (char *const *argv, int options,
            int (*compar) (const FTSENT **, const FTSENT **))
{
  if (fts_open_fails)
    {
      errno = ENOMEM;
      return NULL;
    }
  return rpl_fts_open (argv, options, compar);
}

/* Interpose free () to learn whether fts_close frees the buffer that the
   file names handed to grep point into.  */
extern void __libc_free (void *);
static char const *watched;
static bool watched_freed;
void
free (void *p)
{
  if (p && p == watched)
    watched_freed = true;
  __libc_free (p);
}

/* Every FTSENT's fts_path is the FTS's own path buffer.  */
static bool path_is_shared = true;
static char const *fts_path_buf;
static size_t fts_path_len;

FTSENT *
t_fts_read (FTS *fts)
{
  FTSENT *e = rpl_fts_read (fts);
  if (e && e->fts_path != fts->fts_path)
    path_is_shared = false;
  if (!e && fts_read_end_errno)
    errno = fts_read_end_errno;
  return e;
}

int
t_fts_close (FTS *fts)
{
  fts_path_buf = watched = fts->fts_path;
  fts_path_len = fts->fts_pathlen;
  int r = rpl_fts_close (fts);
  if (fts_close_errno)
    {
      errno = fts_close_errno;
      return -1;
    }
  return r;
}

static int
open_ro (char const *name)
{
  int fd = open (name, O_RDONLY);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", name, strerror (errno));
  return fd;
}

static bool
recurse (char const *dir)
{
  directories = RECURSE_DIRECTORIES;
  out_file = -1;
  filename = dir;
  bool r = grepdesc (open_ro (dir), true);
  fflush (stdout);
  return r;
}

/* ---- close failures ---- */

TEST (inject_close_failure_after_search_is_reported)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  filename = "f";
  out_capture ("o");
  err_capture ("e");
  close_errno = EIO;
  CHECK (!grepdesc (open_ro ("f"), true));   /* the match still counts */
  close_errno = 0;
  CHECK (errseen);
  CHECK_FILE ("o", "b\n");
  CHECK_FILE ("e", "grep: f: Input/output error\n");
}

TEST (inject_close_failure_before_traversal_is_reported_and_traversal_continues)
{
  out_setup ("b");
  make_dir ("d", 0755);
  write_file ("d/f", "b\n", 0644);
  out_capture ("o");
  err_capture ("e");
  directories = RECURSE_DIRECTORIES;
  out_file = -1;
  filename = "d";
  int fd = open_ro ("d");
  close_errno = EINTR;
  bool r = grepdesc (fd, true);
  close_errno = 0;
  CHECK (!r);
  /* The traversal's own file descriptors are closed by fts with the
     real close (it is in gnulib, not wrapped); only grep's closes fail:
     the directory before fts_open, then d/f after its search.  */
  CHECK_FILE ("o", "d/f:b\n");
  CHECK_FILE ("e", "grep: d: Interrupted system call\n"
              "grep: d/f: Interrupted system call\n");
}

/* ---- fts failures ---- */

TEST (inject_fts_open_failure_is_memory_exhaustion)
{
  out_setup ("b");
  make_dir ("d", 0755);
  exit_failure = EXIT_TROUBLE;
  err_capture ("e");
  fts_open_fails = true;
  CHECK_EXITS (EXIT_TROUBLE, recurse ("d"));
  CHECK_FILE ("e", "grep: memory exhausted\n");
}

TEST (inject_fts_read_error_at_the_end_is_reported)
{
  out_setup ("b");
  make_dir ("d", 0755);
  write_file ("d/f", "b\n", 0644);
  out_capture ("o");
  err_capture ("e");
  fts_read_end_errno = ENOMEM;
  CHECK (!recurse ("d"));
  CHECK (errseen);
  CHECK_FILE ("o", "d/f:b\n");
  /* Reported against the name in fts's path buffer, which is back to the
     operand at the end of the traversal.  */
  CHECK_FILE ("e", "grep: d: Cannot allocate memory\n");
}

TEST (inject_fts_close_failure_is_reported)
{
  out_setup ("b");
  make_dir ("d", 0755);
  write_file ("d/f", "nothing\n", 0644);
  err_capture ("e");
  fts_close_errno = EBADF;
  CHECK (recurse ("d"));
  CHECK (errseen);
  /* The name comes from freed memory (see the XFAIL below), so only the
     shape of the diagnostic is checked.  */
  size_t len;
  char *d = slurp ("e", &len);
  CHECK (d && 6 < len && memcmp (d, "grep: ", 6) == 0);
  char const *tail = ": Bad file descriptor\n";
  CHECK (strlen (tail) < len
         && strcmp (d + len - strlen (tail), tail) == 0);
}

TEST_XFAIL (inject_fts_close_failure_diagnostic_reads_freed_memory,
            "grep.c:1881-1882: after fts_close fails, suppressible_error "
            "prints input_filename (), but filename was set by grepdirent "
            "(grep.c:1678) to ent->fts_path, which is fts's own path buffer, "
            "freed by that fts_close: a use after free")
{
  out_setup ("b");
  make_dir ("d", 0755);
  write_file ("d/f", "nothing\n", 0644);
  err_capture ("e");
  fts_close_errno = EBADF;
  CHECK (recurse ("d"));
  CHECK (errseen);
  /* The premises: names point into fts's path buffer, and fts_close
     freed that buffer.  */
  CHECK (path_is_shared);
  CHECK (watched_freed);
  /* The defect: the diagnostic's name was read from that freed buffer.  */
  CHECK (!(fts_path_buf <= filename && filename <= fts_path_buf + fts_path_len));
}

/* ---- read errors ---- */

TEST (inject_read_error_mid_file_keeps_earlier_output)
{
  out_setup ("x");
  out_compile (1, "^line000001$|^line015000$");
  FILE *f = fopen ("f", "w");
  for (int i = 0; i < 20000; i++)
    fprintf (f, "line%06d\n", i);
  fclose (f);
  int fd = open_ro ("f");
  struct stat st;
  fstat (fd, &st);
  filename = "f";
  out_capture ("o");
  err_capture ("e");
  read_ok_calls = 1;
  bool eof = false;
  CHECK_INT (grep (fd, &st, &eof), 1);
  read_ok_calls = -1;
  CHECK (!eof);
  CHECK (errseen);
  CHECK_FILE ("o", "line000001\n");
  CHECK_FILE ("e", "grep: f: Input/output error\n");
}

TEST (inject_read_error_with_pending_context_and_residue)
{
  out_setup ("x");
  out_compile (0, "hit");
  out_after = 3;
  FILE *f = fopen ("f", "w");
  fill_stream (f, 'a', good_readsize - 6);
  fputs ("\nhit\nnext-is-cut", f);
  fclose (f);
  int fd = open_ro ("f");
  struct stat st;
  fstat (fd, &st);
  filename = "f";
  out_capture ("o");
  err_capture ("e");
  read_ok_calls = 1;
  bool eof = false;
  CHECK_INT (grep (fd, &st, &eof), 1);
  read_ok_calls = -1;
  /* The partial last line read before the error is not printed.  */
  CHECK_FILE ("o", "hit\n");
  CHECK_FILE ("e", "grep: f: Input/output error\n");
}

TEST (inject_read_error_at_first_read)
{
  out_setup ("x");
  write_file ("f", "x\n", 0644);
  int fd = open_ro ("f");
  struct stat st;
  fstat (fd, &st);
  filename = "f";
  err_capture ("e");
  read_ok_calls = 0;
  bool eof = false;
  CHECK_INT (grep (fd, &st, &eof), 0);
  read_ok_calls = -1;
  CHECK (!eof);
  CHECK_FILE ("e", "grep: f: Input/output error\n");
}

/* ---- seek failures ---- */

TEST (inject_failed_seek_back_after_hole_probe_is_reported)
{
  out_setup ("x");
  int fd = open ("f", O_RDWR | O_CREAT | O_TRUNC, 0644);
  CHECK (write (fd, "abc\n", 4) == 4);
  CHECK (ftruncate (fd, 1024 * 1024) == 0);
  struct stat st;
  fstat (fd, &st);
  if (lseek (fd, 4, SEEK_HOLE) >= st.st_size)
    SKIP ("file system reports no holes");
  seek_failed = false;
  filename = "f";
  err_capture ("e");
  lseek_set_errno = EIO;
  bool r = file_must_have_nulls (4, fd, &st);
  lseek_set_errno = 0;
  /* The hole was still found.  */
  CHECK (r);
  CHECK (errseen);
  CHECK_FILE ("e", "grep: f: Input/output error\n");
}

TEST (inject_seek_end_einval_is_ignored_for_stdin)
{
  out_setup ("b");
  set_stdin ("0123456789");
  struct stat st;
  fstat (STDIN_FILENO, &st);
  seek_failed = false;
  outleft = 1;
  err_capture ("e");
  lseek_end_errno = EINVAL;
  finalize_input (STDIN_FILENO, &st, false);
  lseek_end_errno = 0;
  /* Neither drained nor reported (the Linux /proc case).  */
  CHECK (!errseen);
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 0);
  CHECK_FILE ("e", "");
}

TEST (inject_seek_end_other_error_drains_stdin)
{
  out_setup ("b");
  set_stdin ("0123456789");
  struct stat st;
  fstat (STDIN_FILENO, &st);
  seek_failed = false;
  outleft = 1;
  err_capture ("e");
  lseek_end_errno = ESPIPE;
  finalize_input (STDIN_FILENO, &st, false);
  lseek_end_errno = 0;
  CHECK (!errseen);
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 10);   /* read to EOF */
  CHECK_FILE ("e", "");
}

/* ---- added by the independent review of this area: fillbuf growth ----
   xpalloc is wrapped (this TU only) to count calls and, on request, to
   return a block placed at a chosen page offset with canary bytes in
   front, so the byte sentinel that fillbuf moves in front of the saved
   bytes can be seen to stay inside the new buffer.  */
static int xpalloc_calls;
static void *xpalloc_last;
static idx_t xpalloc_last_s;
static idx_t xpalloc_place = -1;   /* -1: pass through; else (new + place)
                                      is a multiple of the page size */
enum { CANARY = 0x5a };

void *
t_xpalloc (void *pa, idx_t *pn, idx_t n_incr_min, ptrdiff_t n_max, idx_t s)
{
  xpalloc_calls++;
  xpalloc_last_s = s;
  void *p = xpalloc (pa, pn, n_incr_min, n_max, s);
  if (xpalloc_place < 0)
    return xpalloc_last = p;
  free (p);
  char *region = aligned_alloc (pagesize, *pn * s + 3 * pagesize);
  char *nb = region + pagesize + (pagesize - xpalloc_place % pagesize) % pagesize;
  memset (nb - 16, CANARY, 16);
  return xpalloc_last = nb;
}

/* Put SAVE bytes "0123..." ending at BUFLIM, preceded by an eol byte.  */
static void
put_saved (idx_t save)
{
  for (idx_t i = 0; i < save; i++)
    buflim[i - save] = '0' + i % 10;
  buflim[-save - 1] = '\n';
}

static void
check_saved (idx_t save)
{
  CHECK_INT (bufbeg[-1], '\n');
  for (idx_t i = 0; i < save; i++)
    if (bufbeg[i] != '0' + i % 10)
      UNIT_FAIL ("saved byte %td is %d", i, bufbeg[i]);
  CHECK_MEM (bufbeg + save, buflim - bufbeg - save, "data\n");
  CHECK_INT ((uintptr_t) (bufbeg + save) % pagesize, 0);
}

static int
fill_setup (struct stat *st)
{
  out_setup ("x");
  write_file ("f", "data\n", 0644);
  int fd = open_ro ("f");
  fstat (fd, st);
  CHECK (reset (fd, st));
  return fd;
}

static void
grow_into_placed_buffer (idx_t save, idx_t place)
{
  struct stat st;
  fill_setup (&st);
  buflim = buffer + bufalloc - 16;      /* no room for a read after it */
  put_saved (save);
  xpalloc_place = place;
  CHECK (fillbuf (save, &st));
  CHECK_INT (xpalloc_calls, 1);
  CHECK (buffer == xpalloc_last);
  for (int i = 1; i <= 16; i++)
    CHECK_INT ((unsigned char) buffer[-i], CANARY);
  CHECK (buffer < bufbeg);
  /* The read starts at the first page boundary after new + 1 + save.  */
  CHECK (bufbeg + save == ALIGN_TO (buffer + 1 + save, pagesize));
  check_saved (save);
}

TEST (inject_fillbuf_growth_with_saved_bytes_ending_at_a_page_boundary)
{
  /* new + save is page aligned: the read must start a page later, not at
     new + save, or the sentinel would land at new[-1].  */
  grow_into_placed_buffer (1000, 1000);
}

TEST (inject_fillbuf_growth_with_the_read_exactly_one_byte_in)
{
  /* new + 1 + save is page aligned: the read starts right there, and
     exactly save + 1 bytes (the sentinel included) are moved to new.  */
  grow_into_placed_buffer (1000, 1001);
}

/* incr_min == 0: the saved bytes plus a read fit the buffer exactly, so
   fillbuf slides them down without allocating.  */
TEST (inject_fillbuf_exact_fit_reuses_the_buffer)
{
  struct stat st;
  fill_setup (&st);
  idx_t save = 100;
  free (buffer);
  bufalloc = save + 2 * good_readsize + uword_size;
  buffer = ximalloc (bufalloc);
  buflim = buffer + bufalloc - good_readsize;
  put_saved (save);
  char *old = buffer;
  CHECK (fillbuf (save, &st));
  CHECK_INT (xpalloc_calls, 0);
  CHECK (buffer == old);
  CHECK_INT (bufalloc, save + 2 * good_readsize + uword_size);
  check_saved (save);
}

/* incr_min == 1: one byte short, so a new buffer is allocated, becomes
   the buffer, and the old one is freed.  */
TEST (inject_fillbuf_one_byte_short_allocates_and_frees_the_old_buffer)
{
  struct stat st;
  fill_setup (&st);
  idx_t save = 100;
  free (buffer);
  bufalloc = save + 2 * good_readsize + uword_size - 1;
  buffer = ximalloc (bufalloc);
  buflim = buffer + bufalloc - good_readsize;
  put_saved (save);
  watched = buffer;
  watched_freed = false;
  CHECK (fillbuf (save, &st));
  CHECK_INT (xpalloc_calls, 1);
  CHECK_INT (xpalloc_last_s, 1);         /* bufalloc counts bytes */
  CHECK (buffer == xpalloc_last);
  CHECK (watched_freed);
  check_saved (save);
}
