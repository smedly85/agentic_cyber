/* grep.c buffer management: reset, fillbuf (page alignment, growth for long
   lines, the file-size cap on growth, reuse of the buffer, read errors, and
   the skip_nuls/SEEK_DATA path over runs of zeros), all_zeros, add_count,
   nlscan, zap_nuls, skip_easy_bytes, initialize_unibyte_mask and the
   non-ASan poison stubs.  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_output_util.h"

SIGNATURE (reset, bool, int, const struct stat *);
SIGNATURE (fillbuf, bool, idx_t, const struct stat *);
SIGNATURE (all_zeros, bool, const char *, idx_t);
SIGNATURE (add_count, intmax_t, intmax_t, idx_t);
SIGNATURE (nlscan, void, const char *);
SIGNATURE (zap_nuls, void, char *, char *, char);
SIGNATURE (skip_easy_bytes, const char *, const char *);
SIGNATURE (initialize_unibyte_mask, void, void);
SIGNATURE (asan_poison, void, const volatile void *, idx_t);
SIGNATURE (clear_asan_poison, void, void);
SIGNATURE (__asan_poison_memory_region, void, const volatile void *, size_t);
SIGNATURE (__asan_unpoison_memory_region, void, const volatile void *, size_t);
SIGNATURE (to_uchar, unsigned char, char);

/* Open NAME after writing LEN copies of byte C into it.  */
static int
open_filled (char const *name, int c, size_t len, struct stat *st)
{
  FILE *f = fopen (name, "w");
  fill_stream (f, c, len);
  fclose (f);
  int fd = open (name, O_RDONLY);
  fstat (fd, st);
  return fd;
}

/* ---- reset ---- */

TEST (reset_regular_file_starts_at_offset_zero_page_aligned)
{
  out_setup ("x");
  write_file ("f", "hello\nworld\n", 0644);
  int fd = open ("f", O_RDONLY);
  lseek (fd, 5, SEEK_SET);   /* ignored for a non-stdin descriptor */
  struct stat st;
  fstat (fd, &st);
  CHECK (reset (fd, &st));
  CHECK (bufbeg == buflim);
  CHECK_INT ((uintptr_t) bufbeg % pagesize, 0);
  CHECK (buffer < bufbeg && bufbeg <= buffer + pagesize);
  CHECK_INT (bufbeg[-1], '\n');
  CHECK_INT (bufdesc, fd);
  CHECK_INT (bufoffset, 0);
  CHECK (!seek_failed);
  CHECK (!seek_data_failed);
}

TEST (reset_sets_eol_sentinel_before_buffer)
{
  out_setup ("x");
  eolbyte = '\0';
  write_file ("f", "a", 0644);
  int fd = open ("f", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  memset (buffer, 'Z', bufalloc);
  CHECK (reset (fd, &st));
  CHECK_INT (bufbeg[-1], 0);
}

TEST (reset_seekable_stdin_starts_at_current_offset)
{
  out_setup ("x");
  set_stdin ("0123456789\n");
  lseek (STDIN_FILENO, 4, SEEK_SET);
  struct stat st;
  fstat (STDIN_FILENO, &st);
  CHECK (reset (STDIN_FILENO, &st));
  CHECK_INT (bufoffset, 4);
  CHECK (!seek_failed);
  CHECK (!seek_data_failed);
}

TEST (reset_pipe_stdin_is_espipe_and_not_an_error)
{
  out_setup ("x");
  int p[2];
  CHECK (pipe (p) == 0);
  dup2 (p[0], STDIN_FILENO);
  struct stat st;
  fstat (STDIN_FILENO, &st);
  err_capture ("e");
  CHECK (reset (STDIN_FILENO, &st));
  CHECK_INT (bufoffset, 0);
  CHECK (seek_failed);
  CHECK (seek_data_failed);
  CHECK (!errseen);
  fflush (stderr);
  CHECK_FILE ("e", "");
}

TEST (reset_closed_stdin_reports_ebadf_and_skips)
{
  out_setup ("x");
  struct stat st = { .st_mode = S_IFREG };
  close (STDIN_FILENO);
  err_capture ("e");
  CHECK (!reset (STDIN_FILENO, &st));
  CHECK (seek_failed);
  CHECK (errseen);
  fflush (stderr);
  CHECK_FILE ("e", "grep: (standard input): Bad file descriptor\n");
}

TEST (reset_closed_stdin_with_s_is_silent_but_still_an_error)
{
  out_setup ("x");
  suppress_errors = true;
  label = NULL;
  filename = "lbl";
  struct stat st = { .st_mode = S_IFREG };
  close (STDIN_FILENO);
  err_capture ("e");
  CHECK (!reset (STDIN_FILENO, &st));
  CHECK (errseen);
  fflush (stderr);
  CHECK_FILE ("e", "");
}

/* ---- fillbuf ---- */

TEST (fillbuf_first_read_fills_from_aligned_start_and_zeroes_a_word_after)
{
  out_setup ("x");
  write_file ("f", "abc\ndef\n", 0644);
  int fd = open ("f", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  memset (buffer, 'Z', bufalloc);
  CHECK (reset (fd, &st));
  char *start = bufbeg;
  CHECK (fillbuf (0, &st));
  CHECK (bufbeg == start);
  CHECK_MEM (bufbeg, buflim - bufbeg, "abc\ndef\n");
  CHECK_INT (bufoffset, 8);
  for (int i = 0; i < uword_size; i++)
    CHECK_INT (buflim[i], 0);
  CHECK_INT (bufbeg[-1], '\n');
}

TEST (fillbuf_reads_good_readsize_at_a_time)
{
  out_setup ("x");
  struct stat st;
  int fd = open_filled ("f", 'a', 3 * good_readsize + 10, &st);
  CHECK (reset (fd, &st));
  CHECK (fillbuf (0, &st));
  CHECK_INT (buflim - bufbeg, good_readsize);
  CHECK_INT (bufoffset, good_readsize);
  CHECK (fillbuf (0, &st));
  CHECK_INT (buflim - bufbeg, good_readsize);
  CHECK_INT (bufoffset, 2 * good_readsize);
  CHECK (fillbuf (0, &st));
  CHECK (fillbuf (0, &st));
  CHECK_INT (buflim - bufbeg, 10);
  CHECK (fillbuf (0, &st));
  CHECK (buflim == bufbeg);
  CHECK_INT (bufoffset, 3 * good_readsize + 10);
}

TEST (fillbuf_keeps_saved_bytes_in_front_of_the_new_read)
{
  out_setup ("x");
  write_file ("f", "first-line\npartial", 0644);
  int fd = open ("f", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  CHECK (reset (fd, &st));
  CHECK (fillbuf (0, &st));
  /* Save "partial" (7 bytes) and read again (EOF): the saved bytes stay
     just before the read position, which is page aligned.  */
  CHECK (fillbuf (7, &st));
  CHECK_MEM (bufbeg, 7, "partial");
  CHECK_INT (buflim - bufbeg, 7);
  /* The byte before the saved data (the sentinel) moved with it.  */
  CHECK_INT (bufbeg[-1], '\n');
}

TEST (fillbuf_grows_buffer_for_a_long_line_and_keeps_alignment)
{
  out_setup ("x");
  struct stat st;
  /* A pipe (no usable size): growth is not capped by the file size.  */
  int p[2];
  CHECK (pipe (p) == 0);
  fstat (p[0], &st);
  CHECK (reset (p[0], &st));
  bufdesc = p[0];
  CHECK (write (p[1], "abcdefgh", 8) == 8);
  CHECK (fillbuf (0, &st));
  CHECK_INT (buflim - bufbeg, 8);
  idx_t old = bufalloc;
  char *oldbuf = buffer;
  /* Pretend the whole buffer content must be kept: save more than fits.  */
  idx_t save = good_readsize;
  buflim = bufbeg + save;    /* bytes beyond 8 are whatever was there */
  memcpy (buflim - 8, "SAVEDEND", 8);
  CHECK (write (p[1], "tail", 4) == 4);
  CHECK (fillbuf (save, &st));
  CHECK (bufalloc > old);
  CHECK (buffer != oldbuf);
  CHECK_INT (bufalloc, old + MAX (old / 2, save + good_readsize - old
                                         + good_readsize + uword_size));
  CHECK_MEM (bufbeg + save - 8, 8, "SAVEDEND");
  CHECK_MEM (bufbeg + save, buflim - bufbeg - save, "tail");
  CHECK_INT ((uintptr_t) (bufbeg + save) % pagesize, 0);
  CHECK (bufbeg - 1 >= buffer);
  CHECK (buflim + uword_size <= buffer + bufalloc);
}

/* What fillbuf (SAVE, ST) will set bufalloc to: its growth rule, with
   xpalloc's (grow by half, but no more than the cap and no less than the
   minimum increment).  *CAPPED is set if the file-size cap decided it.  */
static idx_t
model_bufalloc (idx_t save, struct stat const *st, bool *capped)
{
  idx_t min_after = good_readsize + uword_size;
  *capped = false;
  if (min_after <= buffer + bufalloc - buflim)
    return bufalloc;
  idx_t incr = save + good_readsize - bufalloc + min_after;
  if (incr <= 0)
    return bufalloc;
  idx_t amax = -1;
  if (usable_st_size (st))
    {
      off_t to_be_read = st->st_size - bufoffset;
      if (0 <= to_be_read)
        amax = MAX (to_be_read + save + min_after, bufalloc + incr);
    }
  idx_t n0 = bufalloc, n = n0 + n0 / 2;
  if (0 <= amax && amax < n)
    {
      n = amax;
      *capped = n0 + incr < n;
    }
  if (n - n0 < incr)
    n = n0 + incr;
  return n;
}

/* Read a file of LEN bytes with no newline as one ever-growing line, as
   grep () does, checking every growth against the model; with
   FAKE_SMALL_SIZE the status claims the file is smaller than what has
   been read.  Return how many growths the file-size cap decided.  */
static int
read_one_long_line (idx_t len, bool fake_small_size)
{
  struct stat st;
  int fd = open_filled ("f", 'a', len, &st);
  struct stat used = st;
  if (fake_small_size)
    used.st_size = 10;      /* the file "shrank": to_be_read < 0 */
  CHECK (reset (fd, &used));
  CHECK (fillbuf (0, &used));
  int capped_count = 0;
  for (;;)
    {
      idx_t save = buflim - bufbeg;
      bool capped;
      idx_t expect = model_bufalloc (save, &used, &capped);
      /* Reading in place after buflim needs no move; otherwise the data
         moves (in the same or a new buffer) to a page-aligned read.  */
      bool in_place = (good_readsize + uword_size
                       <= buffer + bufalloc - buflim);
      char *old_buflim = buflim;
      CHECK (fillbuf (save, &used));
      CHECK_INT (bufalloc, expect);
      if (in_place)
        CHECK (bufbeg + save == old_buflim);
      else
        CHECK_INT ((uintptr_t) (bufbeg + save) % pagesize, 0);
      capped_count += capped;
      if (buflim - bufbeg == save)
        break;
    }
  CHECK_INT (buflim - bufbeg, len);
  CHECK_INT (bufoffset, len);
  for (idx_t i = 0; i < len; i++)
    if (bufbeg[i] != 'a')
      UNIT_FAIL ("byte %td of the saved line is %d", i, bufbeg[i]);
  return capped_count;
}

TEST (fillbuf_growth_is_capped_by_the_remaining_file_size)
{
  out_setup ("x");
  CHECK (0 < read_one_long_line (3 * good_readsize + 20000, false));
}

TEST (fillbuf_ignores_file_size_once_read_past_it)
{
  out_setup ("x");
  CHECK_INT (read_one_long_line (3 * good_readsize + 20000, true), 0);
}

TEST (fillbuf_reuses_the_buffer_when_it_is_big_enough_overall)
{
  out_setup ("x");
  struct stat st;
  int fd = open_filled ("f", 'q', 10, &st);
  CHECK (reset (fd, &st));
  /* Grow the buffer first (pipe: uncapped).  */
  bufalloc *= 4;
  buffer = xrealloc (buffer, bufalloc);
  bufbeg = buflim = ALIGN_TO (buffer + 1, pagesize);
  /* Move buflim close to the end so a read no longer fits after it, while
     the saved bytes plus a read fit in the buffer as a whole.  */
  buflim = buffer + bufalloc - good_readsize / 2;
  memcpy (buflim - 4, "KEEP", 4);
  buflim[-5] = '\n';
  char *oldbuf = buffer;
  idx_t old = bufalloc;
  CHECK (fillbuf (4, &st));
  CHECK (buffer == oldbuf);
  CHECK_INT (bufalloc, old);
  CHECK_MEM (bufbeg, 4, "KEEP");
  CHECK_INT (bufbeg[-1], '\n');
  CHECK_MEM (bufbeg + 4, buflim - bufbeg - 4, "qqqqqqqqqq");
  CHECK_INT ((uintptr_t) (bufbeg + 4) % pagesize, 0);
}

TEST (fillbuf_read_error_returns_false_with_errno_and_empty_read)
{
  out_setup ("x");
  make_dir ("d", 0755);
  int fd = open ("d", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  CHECK (reset (fd, &st));
  errno = 0;
  CHECK (!fillbuf (0, &st));
  CHECK_ERRNO (EISDIR);
  CHECK (buflim == bufbeg);
  CHECK_INT (bufoffset, 0);
}

TEST (fillbuf_without_skip_nuls_returns_a_zero_chunk)
{
  out_setup ("x");
  struct stat st;
  int fd = open_filled ("f", 0, 1000, &st);
  CHECK (reset (fd, &st));
  skip_nuls = false;
  CHECK (fillbuf (0, &st));
  CHECK_INT (buflim - bufbeg, 1000);
  CHECK (all_zeros (bufbeg, 1000));
}

TEST (fillbuf_skip_nuls_seeks_over_a_hole_to_the_data)
{
  out_setup ("x");
  int fd = open ("f", O_RDWR | O_CREAT | O_TRUNC, 0644);
  off_t size = 1024 * 1024;
  CHECK (ftruncate (fd, size) == 0);
  CHECK (pwrite (fd, "a\n", 2, size - 2) == 2);
  struct stat st;
  fstat (fd, &st);
  off_t data = lseek (fd, good_readsize, SEEK_DATA);
  if (data < 0 || data <= good_readsize)
    SKIP ("file system reports no hole (SEEK_DATA = %jd)", (intmax_t) data);
  lseek (fd, 0, SEEK_SET);
  CHECK (reset (fd, &st));
  skip_nuls = true;
  totalnl = 0;
  CHECK (fillbuf (0, &st));
  /* The all-zero first read and the hole were counted as NUL "lines".  */
  CHECK_INT (totalnl, data);
  CHECK_INT (bufoffset, data + (buflim - bufbeg));
  CHECK_INT (bufoffset, size);
  CHECK_MEM (buflim - 2, 2, "a\n");
  CHECK (!seek_data_failed);
}

TEST (fillbuf_skip_nuls_trailing_hole_seeks_to_end)
{
  out_setup ("x");
  int fd = open ("f", O_RDWR | O_CREAT | O_TRUNC, 0644);
  off_t size = 1024 * 1024;
  CHECK (ftruncate (fd, size) == 0);
  struct stat st;
  fstat (fd, &st);
  errno = 0;
  if (lseek (fd, good_readsize, SEEK_DATA) >= 0 || errno != ENXIO)
    SKIP ("SEEK_DATA in a trailing hole does not fail with ENXIO here");
  lseek (fd, 0, SEEK_SET);
  CHECK (reset (fd, &st));
  skip_nuls = true;
  totalnl = 0;
  CHECK (fillbuf (0, &st));
  CHECK_INT (totalnl, size);
  CHECK_INT (bufoffset, size);
  CHECK (buflim == bufbeg);
  CHECK (!seek_data_failed);
}

TEST (fillbuf_skip_nuls_dense_zeros_at_eof_disables_seek_data)
{
  out_setup ("x");
  struct stat st;
  int fd = open_filled ("f", 0, good_readsize, &st);
  CHECK (reset (fd, &st));
  skip_nuls = true;
  totalnl = 0;
  CHECK (fillbuf (0, &st));
  /* SEEK_DATA at EOF fails (ENXIO, not inside the file): give up on it.  */
  CHECK (seek_data_failed);
  CHECK_INT (totalnl, good_readsize);
  CHECK (buflim == bufbeg);
  CHECK_INT (bufoffset, good_readsize);
}

TEST (fillbuf_skip_nuls_without_seek_data_reads_through_zeros)
{
  out_setup ("x");
  FILE *f = fopen ("f", "w");
  fill_stream (f, 0, 2 * good_readsize);
  fputs ("x\n", f);
  fclose (f);
  int fd = open ("f", O_RDONLY);
  struct stat st;
  fstat (fd, &st);
  CHECK (reset (fd, &st));
  seek_data_failed = true;
  skip_nuls = true;
  totalnl = 0;
  CHECK (fillbuf (0, &st));
  CHECK_INT (totalnl, 2 * good_readsize);
  CHECK_MEM (bufbeg, buflim - bufbeg, "x\n");
}

/* ---- all_zeros, add_count ---- */

TEST (all_zeros_cases)
{
  char z[8] = { 0 };
  CHECK (all_zeros (z, 0));
  CHECK (all_zeros ("x", 0));
  CHECK (all_zeros (z, 8));
  z[7] = 1;
  CHECK (!all_zeros (z, 8));
  CHECK (all_zeros (z, 7));
  CHECK (!all_zeros ("\0\0a", 3));
  CHECK (!all_zeros ("a\0\0", 3));
}

TEST (add_count_adds_and_saturates_only_by_dying)
{
  CHECK_INT (add_count (0, 0), 0);
  CHECK_INT (add_count (40, 2), 42);
  CHECK_INT (add_count (INTMAX_MAX - 5, 5), INTMAX_MAX);
  CHECK_INT (add_count (INTMAX_MAX, 0), INTMAX_MAX);
  err_capture ("e");
  CHECK_EXITS (EXIT_TROUBLE, add_count (INTMAX_MAX, 1));
  CHECK_FILE ("e", "grep: input is too large to count\n");
}

/* ---- nlscan ---- */

TEST (nlscan_counts_eol_bytes_and_advances_lastnl)
{
  out_setup ("x");
  char buf[] = "a\nb\n\ncd\nef";
  totalnl = 10;
  lastnl = buf;
  nlscan (buf + 5);           /* "a\nb\n\n": 3 newlines */
  CHECK_INT (totalnl, 13);
  CHECK (lastnl == buf + 5);
  nlscan (buf + 5);           /* empty range */
  CHECK_INT (totalnl, 13);
  nlscan (buf + sizeof buf - 1);   /* "cd\nef": 1 more */
  CHECK_INT (totalnl, 14);
  CHECK (lastnl == buf + sizeof buf - 1);
}

TEST (nlscan_uses_eolbyte)
{
  out_setup ("x");
  eolbyte = '\0';
  char buf[] = { 'a', 0, '\n', 0, 'b', 0 };
  totalnl = 0;
  lastnl = buf;
  nlscan (buf + sizeof buf);
  CHECK_INT (totalnl, 3);
}

TEST (nlscan_overflow_dies)
{
  out_setup ("x");
  char buf[] = "\n";
  totalnl = INTMAX_MAX;
  lastnl = buf;
  err_capture ("e");
  CHECK_EXITS (EXIT_TROUBLE, nlscan (buf + 1));
  CHECK_FILE ("e", "grep: input is too large to count\n");
}

/* ---- zap_nuls ---- */

TEST (zap_nuls_turns_nul_runs_into_eol_bytes)
{
  char buf[] = { 'a', 0, 0, 'b', 0, 'c', '\n', 'Z' };
  char *lim = buf + 6;
  *lim = '\n';
  zap_nuls (buf, lim, '\n');
  CHECK_MEM (buf, 7, "a\n\nb\nc\n");
  CHECK_INT (buf[7], 'Z');
}

TEST (zap_nuls_trailing_and_leading_nuls)
{
  char buf[] = { 0, 'x', 0, 0, '\n' };
  zap_nuls (buf, buf + 4, '\n');
  CHECK_MEM (buf, 5, "\nx\n\n\n");
  char clean[] = "abc\n";
  zap_nuls (clean, clean + 3, '\n');
  CHECK_STR (clean, "abc\n");
}

TEST (zap_nuls_is_a_no_op_with_nul_eol)
{
  char buf[] = { 'a', 0, 'b', 0 };
  zap_nuls (buf, buf + 3, '\0');
  CHECK_MEM (buf, 4, "a\0b\0");
}

/* ---- initialize_unibyte_mask, skip_easy_bytes ---- */

TEST (unibyte_mask_is_zero_in_the_c_locale)
{
  out_locale ("C");
  CHECK_INT (unibyte_mask, 0);
}

TEST (unibyte_mask_is_high_bits_in_utf8)
{
  out_locale ("C.UTF-8");
  CHECK (unibyte_mask == (uword) 0x8080808080808080ULL);
}

TEST (skip_easy_bytes_finds_the_first_non_ascii_byte_at_any_alignment)
{
  out_locale ("C.UTF-8");
  _Alignas (16) char buf[64];
  for (int start = 0; start < 8; start++)
    for (int pos = start; pos < 40; pos++)
      {
        memset (buf, 'a', sizeof buf);
        buf[pos] = (char) 0xc3;
        CHECK (skip_easy_bytes (buf + start) == buf + pos);
      }
  memset (buf, 'a', sizeof buf);
  buf[63] = (char) 0x80;      /* the sentinel */
  CHECK (skip_easy_bytes (buf + 3) == buf + 63);
}

TEST (to_uchar_and_poison_stubs)
{
  CHECK_INT (to_uchar ((char) 0xff), 255);
  CHECK_INT (to_uchar ('A'), 65);
  char b[4] = "abc";
  asan_poison (b, 3);
  clear_asan_poison ();
  __asan_poison_memory_region (b, 3);
  __asan_unpoison_memory_region (b, 3);
  CHECK_STR (b, "abc");
}

/* ---- added by the independent review of this area ----
   The buffer's position relative to a page boundary decides where reset
   puts bufbeg (the first page boundary after buffer + 1) and whether the
   first read fits after it; place the buffer to hit the edge cases.  */

/* A buffer of bufalloc bytes whose start is OFF bytes past a page
   boundary, with canary bytes in front of it.  */
static void
place_buffer (idx_t off)
{
  char *region = aligned_alloc (pagesize, bufalloc + 3 * pagesize);
  buffer = region + pagesize + off;
  memset (buffer - 16, 0x5a, 16);
}

static void
check_canary (void)
{
  for (int i = 1; i <= 16; i++)
    CHECK_INT ((unsigned char) buffer[-i], 0x5a);
}

TEST (reset_page_aligned_buffer_starts_one_page_in)
{
  out_setup ("x");
  place_buffer (0);
  struct stat st;
  int fd = open_filled ("f", 'q', 10, &st);
  CHECK (reset (fd, &st));
  CHECK (bufbeg == buffer + pagesize);   /* not buffer itself: the eol */
  CHECK_INT (bufbeg[-1], '\n');          /* sentinel must stay inside */
  check_canary ();
}

TEST (reset_buffer_one_byte_before_a_page_starts_at_that_page)
{
  out_setup ("x");
  place_buffer (pagesize - 1);
  struct stat st;
  int fd = open_filled ("f", 'q', 10, &st);
  CHECK (reset (fd, &st));
  CHECK (bufbeg == buffer + 1);
  CHECK_INT (buffer[0], '\n');
  check_canary ();
}

/* With a page-aligned buffer, the room after bufbeg is exactly
   good_readsize + uword_size: the first read fits in place.  */
TEST (fillbuf_first_read_fits_exactly_without_reallocating)
{
  out_setup ("x");
  place_buffer (0);
  struct stat st;
  int fd = open_filled ("f", 'q', 10, &st);
  CHECK (reset (fd, &st));
  CHECK_INT (buffer + bufalloc - buflim, good_readsize + uword_size);
  char *old = buffer;
  idx_t oldalloc = bufalloc;
  CHECK (fillbuf (0, &st));
  CHECK (buffer == old);
  CHECK_INT (bufalloc, oldalloc);
  CHECK (bufbeg == buffer + pagesize);
  CHECK_MEM (bufbeg, buflim - bufbeg, "qqqqqqqqqq");
  check_canary ();
}
