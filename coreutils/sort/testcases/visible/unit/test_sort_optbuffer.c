/* sort.c: the input buffer: initbuf, buffer_linelim, fillbuf (line table,
   key precomputation, supplied final delimiter, partial lines carried
   between calls, growth for long lines, read errors), and sort_buffer_size
   (the size estimate from the inputs).  GNU 9.11 has no line_aligned_size,
   default_initial_sort_size, input_size_buffer_bytes, sort_buffer_policy,
   try_growbuf or maybe_growbuf (later upstream refactorings); their 9.11
   counterparts are initbuf's rounding, sort_buffer_size and fillbuf's
   xpalloc growth, tested here.  default_sort_size and the -S cases of
   sort_buffer_size are in test_sort_optlimits.c.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (initbuf, void, struct buffer *, size_t, size_t);
SIGNATURE (buffer_linelim, struct line *, struct buffer const *);
SIGNATURE (fillbuf, bool, struct buffer *, FILE *, char const *);
SIGNATURE (sort_buffer_size, size_t, FILE *const *, size_t, char *const *, size_t, size_t);

#define LS sizeof (struct line)

/* ---------- initbuf ---------- */

TEST (initbuf_rounds_up_to_line_multiple)
{
  static struct { size_t in, out; } const t[] = {
    { 0, LS }, { 1, LS }, { LS - 1, LS }, { LS, 2 * LS }, { LS + 1, 2 * LS },
    { 1000, 1024 }, { 4096, 4096 + LS },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      struct buffer b;
      memset (&b, 0x5a, sizeof b);
      initbuf (&b, 48, t[i].in);
      CHECK (b.buf != NULL);
      if ((size_t) b.alloc != t[i].out)
        UNIT_FAIL ("initbuf (%zu): alloc %td, expected %zu", t[i].in, b.alloc, t[i].out);
      CHECK_INT (b.line_bytes, 48);
      CHECK_INT (b.used, 0);
      CHECK_INT (b.left, 0);
      CHECK_INT (b.nlines, 0);
      CHECK (!b.eof);
      CHECK ((uintptr_t) b.buf % alignof (struct line) == 0);
      free (b.buf);
    }
}

TEST (initbuf_halves_until_malloc_succeeds)
{
  struct rlimit rl = { 256 << 20, 256 << 20 };
  if (setrlimit (RLIMIT_AS, &rl) != 0)
    SKIP ("setrlimit RLIMIT_AS: %s", strerror (errno));
  struct buffer b;
  initbuf (&b, 48, (size_t) 1 << 40);
  CHECK (b.buf != NULL);
  CHECK ((size_t) b.alloc < (size_t) 256 << 20);
  CHECK ((size_t) b.alloc > (size_t) 16 << 20);
  CHECK_INT (b.alloc % LS, 0);
  /* the whole buffer is usable */
  memset (b.buf, 1, b.alloc);
  CHECK (buffer_linelim (&b) == (struct line *) (b.buf + b.alloc));
}

TEST (initbuf_dies_when_nothing_fits)
{
  struct rlimit rl = { 64 << 20, 64 << 20 };
  if (setrlimit (RLIMIT_AS, &rl) != 0)
    SKIP ("setrlimit RLIMIT_AS: %s", strerror (errno));
  /* halving stops once alloc <= line_bytes + 1 */
  int rc;
  struct buffer b;
  initialize_exit_failure (SORT_FAILURE);   /* as main does */
  RUN_FN (rc, initbuf (&b, (size_t) 1 << 30, (size_t) 1 << 31));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: memory exhausted\n");
  CHECK_STR (run_out, "");
}

/* Address space in use now, from /proc/self/status (VmSize), in bytes.  */
static size_t
vm_size (void)
{
  char *s = read_file ("/proc/self/status");
  char *p = s ? strstr (s, "VmSize:") : NULL;
  size_t kb = p ? strtoul (p + 7, NULL, 10) : 0;
  free (s);
  if (!kb)
    SKIP ("no VmSize in /proc/self/status");
  return kb * 1024;
}

/* Limit the address space to what is in use plus HEADROOM.  */
static void
limit_as (size_t headroom)
{
  size_t lim = vm_size () + headroom;
  struct rlimit rl = { lim, lim };
  if (setrlimit (RLIMIT_AS, &rl) != 0)
    SKIP ("setrlimit RLIMIT_AS: %s", strerror (errno));
}

TEST (initbuf_halving_sequence)
{
  /* Each failed size is halved, then rounded up to the next multiple of
     sizeof (struct line) (which always adds at least one): the result is
     the first value of that sequence that malloc accepts.  */
  limit_as ((size_t) 48 << 20);
  struct buffer b;
  initbuf (&b, 48, (size_t) 1 << 32);
  size_t a = ((size_t) 1 << 32) + LS - ((size_t) 1 << 32) % LS;
  bool found = false;
  for (int i = 0; i < 40 && !found; i++)
    {
      found = (size_t) b.alloc == a;
      a /= 2;
      a += LS - a % LS;
    }
  if (!found)
    UNIT_FAIL ("alloc %td is not in the halving sequence", b.alloc);
  CHECK ((size_t) b.alloc <= (size_t) 48 << 20);
  CHECK ((size_t) b.alloc > (size_t) 12 << 20);   /* not halved too far */
}

/* initbuf (LINE_BYTES, ALLOC) where ALLOC rounds up to 2 * HALF and
   malloc fails for it but would succeed for HALF.  */
static int
initbuf_near_die (size_t line_bytes, size_t half)
{
  int rc;
  limit_as (half + half / 2);
  initialize_exit_failure (SORT_FAILURE);
  struct buffer b;
  RUN_FN (rc, (initbuf (&b, line_bytes, 2 * half - 1),
               printf ("%td", b.alloc)));
  return rc;
}

TEST (initbuf_dies_once_halved_to_line_bytes_plus_one)
{
  /* 2 * half - 1 rounds up to 2 * half (a multiple of LS) and fails;
     half <= line_bytes + 1 means no smaller allocation is tried.  */
  size_t half = 41943040;          /* 40 MiB, a multiple of LS / 2 */
  CHECK_INT ((2 * half) % LS, 0);
  CHECK_INT (initbuf_near_die (half - 1, half), 2);
  CHECK_STR (run_err, "sort: memory exhausted\n");
  CHECK_STR (run_out, "");
  /* one byte more room than line_bytes + 1: it is tried, rounded up */
  CHECK_INT (initbuf_near_die (half - 2, half), 0);
  CHECK_STR (run_err, "");
  char want[32];
  snprintf (want, sizeof want, "%zu", half + LS - half % LS);
  CHECK_STR (run_out, want);
}

/* ---------- buffer_linelim ---------- */

TEST (buffer_linelim_is_end_of_allocation)
{
  struct buffer b;
  initbuf (&b, LS, 100);
  CHECK ((char *) buffer_linelim (&b) == b.buf + b.alloc);
  CHECK ((char *) buffer_linelim (&b) == b.buf + 128);
  /* it only reads buf and alloc */
  struct buffer c = { .buf = (char *) 64, .alloc = 32 };
  CHECK ((uintptr_t) buffer_linelim (&c) == 96);
}

/* ---------- fillbuf ---------- */

static FILE *
open_text (char const *name, char const *data, size_t n)
{
  int fd = open (name, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0 || write (fd, data, n) != (ssize_t) n)
    UNIT_FAIL ("write %s", name);
  close (fd);
  FILE *fp = fopen (name, "r");
  if (!fp)
    UNIT_FAIL ("fopen %s", name);
  return fp;
}

/* Line I of the table (0 = first line read).  */
static struct line *
nth (struct buffer const *b, size_t i)
{
  return buffer_linelim (b) - 1 - i;
}

TEST (fillbuf_splits_lines)
{
  FILE *fp = open_text ("in", "a\nbb\n\nccc", 9);
  struct buffer b;
  initbuf (&b, LS, 4096);
  CHECK (fillbuf (&b, fp, "in"));
  CHECK_INT (b.nlines, 4);
  CHECK (b.eof);
  CHECK_INT (b.left, 0);
  CHECK_INT (b.used, 10);           /* a newline was supplied */
  CHECK_STR (nth (&b, 0)->text, "a");
  CHECK_INT (nth (&b, 0)->length, 2);
  CHECK_STR (nth (&b, 1)->text, "bb");
  CHECK_INT (nth (&b, 1)->length, 3);
  CHECK_STR (nth (&b, 2)->text, "");
  CHECK_INT (nth (&b, 2)->length, 1);
  CHECK_STR (nth (&b, 3)->text, "ccc");
  CHECK_INT (nth (&b, 3)->length, 4);
  /* lines are contiguous and NUL-delimited in the buffer */
  CHECK (nth (&b, 0)->text == b.buf);
  CHECK (memcmp (b.buf, "a\0bb\0\0ccc\0", 10) == 0);
  /* no key: keybeg/keylim untouched (not computed) */
  CHECK (!fillbuf (&b, fp, "in"));   /* at EOF already */
  CHECK_INT (b.nlines, 4);
  fclose (fp);
}

TEST (fillbuf_final_newline_kept_as_is)
{
  FILE *fp = open_text ("in", "x\ny\n", 4);
  struct buffer b;
  initbuf (&b, LS, 4096);
  CHECK (fillbuf (&b, fp, "in"));
  CHECK_INT (b.nlines, 2);
  CHECK_INT (b.used, 4);
  CHECK_STR (nth (&b, 1)->text, "y");
}

TEST (fillbuf_empty_input)
{
  FILE *fp = open_text ("in", "", 0);
  struct buffer b;
  initbuf (&b, LS, 4096);
  CHECK (!fillbuf (&b, fp, "in"));
  CHECK (b.eof);
  CHECK_INT (b.nlines, 0);
  CHECK (!fillbuf (&b, fp, "in"));
}

TEST (fillbuf_zero_terminated)
{
  eolchar = '\0';
  FILE *fp = open_text ("in", "b\nx\0a", 5);
  struct buffer b;
  initbuf (&b, LS, 4096);
  CHECK (fillbuf (&b, fp, "in"));
  CHECK_INT (b.nlines, 2);
  CHECK_STR (nth (&b, 0)->text, "b\nx");
  CHECK_INT (nth (&b, 0)->length, 4);
  CHECK_STR (nth (&b, 1)->text, "a");
  CHECK_INT (nth (&b, 1)->length, 2);
}

TEST (fillbuf_precomputes_first_key)
{
  inittables ();
  tab = TAB_DEFAULT;
  struct keyfield k = mkkey (1, 0, 1, 0);  /* -k2,2 */
  insertkey (&k);
  FILE *fp = open_text ("in", "ab  cd ef\nx\n", 12);
  struct buffer b;
  initbuf (&b, LS, 4096);
  CHECK (fillbuf (&b, fp, "in"));
  struct line *l = nth (&b, 0);
  CHECK_INT (l->keybeg - l->text, 2);
  CHECK_INT (l->keylim - l->text, 6);
  l = nth (&b, 1);
  CHECK_INT (l->keybeg - l->text, 1);
  CHECK_INT (l->keylim - l->text, 1);
}

TEST (fillbuf_key_open_end_and_line_start)
{
  inittables ();
  tab = TAB_DEFAULT;
  /* -k1b: no start field, end of line: keybeg skips blanks, keylim = end */
  struct keyfield k = mkkey (SIZE_MAX, 0, SIZE_MAX, 0);
  k.skipsblanks = true;
  insertkey (&k);
  FILE *fp = open_text ("in", "  ab c\n\t\n", 9);
  struct buffer b;
  initbuf (&b, LS, 4096);
  CHECK (fillbuf (&b, fp, "in"));
  struct line *l = nth (&b, 0);
  CHECK_INT (l->keybeg - l->text, 2);
  CHECK_INT (l->keylim - l->text, 6);
  l = nth (&b, 1);
  CHECK_INT (l->keybeg - l->text, 1);  /* stops at the NUL */
  CHECK_INT (l->keylim - l->text, 1);
  /* without -b the key starts at the line start */
  keylist->skipsblanks = false;
  fp = open_text ("in2", "  ab\n", 5);
  initbuf (&b, LS, 4096);
  CHECK (fillbuf (&b, fp, "in2"));
  CHECK (nth (&b, 0)->keybeg == nth (&b, 0)->text);
}

TEST (fillbuf_updates_merge_buffer_size)
{
  size_t before = merge_buffer_size;
  CHECK_INT (before, 256 * 1024);
  char line[300 * 1024];
  memset (line, 'x', sizeof line - 1);
  line[sizeof line - 1] = '\n';
  FILE *fp = open_text ("in", line, sizeof line);
  struct buffer b;
  initbuf (&b, LS, 1024 * 1024);
  CHECK (fillbuf (&b, fp, "in"));
  CHECK_INT (merge_buffer_size, sizeof line + MIN_MERGE_BUFFER_SIZE);
  /* short lines never lower it */
  fp = open_text ("in2", "a\n", 2);
  initbuf (&b, LS, 1024);
  CHECK (fillbuf (&b, fp, "in2"));
  CHECK_INT (merge_buffer_size, sizeof line + MIN_MERGE_BUFFER_SIZE);
}

TEST (fillbuf_grows_for_a_long_line)
{
  char data[5000];
  memset (data, 'q', sizeof data);
  FILE *fp = open_text ("in", data, sizeof data);   /* one line, no newline */
  struct buffer b;
  initbuf (&b, LS, 100);
  CHECK_INT (b.alloc, 128);
  CHECK (fillbuf (&b, fp, "in"));
  CHECK_INT (b.nlines, 1);
  CHECK_INT (nth (&b, 0)->length, sizeof data + 1);
  CHECK ((size_t) b.alloc > sizeof data);
  /* grown step by step (about half again each time), not overshooting */
  CHECK ((size_t) b.alloc <= (sizeof data + 2) * 2);
  CHECK_INT (b.alloc % LS, 0);
  CHECK (memcmp (nth (&b, 0)->text, data, sizeof data) == 0);
  CHECK (nth (&b, 0)->text[sizeof data] == '\0');
}

TEST (fillbuf_carries_partial_line_between_calls)
{
  /* A small buffer: each call returns the complete lines it has and keeps
     the partial last one (buf->left bytes) for the next call.  */
  char data[4000];
  size_t n = 0;
  for (int i = 0; n < sizeof data - 200; i++)
    n += sprintf (data + n, "%0*d\n", 40 + i * 37 % 60, i);
  data[n++] = 'e';                         /* no final newline */
  FILE *fp = open_text ("in", data, n);
  struct buffer b;
  initbuf (&b, LS, 512);
  char out[8000];
  size_t m = 0;
  int calls = 0, partial = 0;
  while (fillbuf (&b, fp, "in"))
    {
      calls++;
      partial += b.left != 0;
      for (size_t i = 0; i < b.nlines; i++)
        m += sprintf (out + m, "%s\n", nth (&b, i)->text);
      CHECK (b.left == 0 || !b.eof);
    }
  CHECK (calls > 3);
  CHECK (partial > 0);
  data[n] = '\n';
  CHECK_INT (m, n + 1);
  CHECK (memcmp (out, data, n + 1) == 0);
  CHECK (b.eof);
}

TEST (fillbuf_moves_carried_partial_line_to_the_front)
{
  /* Lines of distinct letters, so a partial line that is not moved to
     the start of the buffer (or moved from the wrong place) shows up.  */
  char data[3000];
  size_t n = 0;
  for (int i = 0; n < sizeof data - 100; i++)
    {
      int len = 20 + i * 13 % 50;
      memset (data + n, 'a' + i % 26, len);
      data[n + len - 1] = 'A' + i % 26;
      n += len;
      data[n++] = '\n';
    }
  FILE *fp = open_text ("in", data, n);
  struct buffer b;
  initbuf (&b, LS, 512);
  char out[6000];
  size_t m = 0;
  int moved = 0;
  while (fillbuf (&b, fp, "in"))
    {
      /* every call's lines start at the beginning of the buffer */
      CHECK (nth (&b, 0)->text == b.buf);
      if (m && data[m - 1] == '\n' && b.buf[0] != data[m])
        UNIT_FAIL ("call starts with '%c', expected '%c'", b.buf[0], data[m]);
      for (size_t i = 0; i < b.nlines; i++)
        {
          struct line const *l = nth (&b, i);
          CHECK_INT (strlen (l->text) + 1, l->length);
          m += sprintf (out + m, "%s\n", l->text);
        }
      moved += b.left != 0;
    }
  CHECK (moved > 2);
  CHECK_INT (m, n);
  CHECK (memcmp (out, data, n) == 0);
}

/* Read all of DATA (N bytes) through a buffer of ALLOC bytes with
   LINE_BYTES per line, checking after every call that the text and the
   line table do not overlap and that the buffer was filled as far as
   fillbuf's worst-case reserve allows; return the number of lines.  */
static size_t
fill_all (char const *data, size_t n, size_t line_bytes, size_t alloc)
{
  FILE *fp = open_text ("in", data, n);
  struct buffer b;
  initbuf (&b, line_bytes, alloc);
  size_t lines = 0, m = 0;
  while (fillbuf (&b, fp, "in"))
    {
      size_t table = b.nlines * line_bytes;
      if (b.used + table > (size_t) b.alloc)
        UNIT_FAIL ("alloc %td: text %td + table %zu overlap", b.alloc, b.used, table);
      size_t room = b.alloc - b.used - table;
      if (!b.eof && room > line_bytes + 1)
        UNIT_FAIL ("alloc %td lb %zu: returned with %zu bytes free",
                   b.alloc, line_bytes, room);
      for (size_t i = 0; i < b.nlines; i++)
        {
          struct line const *l = nth (&b, i);
          size_t len = l->length - 1;
          if (memcmp (l->text, data + m, len) != 0 || l->text[len] != '\0')
            UNIT_FAIL ("alloc %td: line %zu differs", b.alloc, lines);
          m += len + 1;
          lines++;
        }
    }
  fclose (fp);
  if (m != n + (n && data[n - 1] != '\n'))
    UNIT_FAIL ("alloc %zu: read %zu bytes of %zu", alloc, m, n);
  return lines;
}

TEST (fillbuf_never_overlaps_line_table)
{
  static char nl[600], xs[600], mixed[601], nlz[601];
  memset (nl, '\n', sizeof nl);
  memcpy (nlz, nl, sizeof nl);
  nlz[sizeof nl] = 'z';                   /* the worst case: one last byte */
  for (size_t i = 0; i < sizeof xs; i += 2)
    xs[i] = 'a' + i / 2 % 26, xs[i + 1] = '\n';
  memcpy (mixed, xs, sizeof xs);
  mixed[sizeof xs] = 'z';                 /* no final newline */
  for (size_t lb = LS; lb <= LS + 17; lb += 17)
    for (size_t alloc = 3 * LS; alloc <= 40 * LS; alloc += LS + 3)
      {
        CHECK_INT (fill_all (nl, sizeof nl, lb, alloc), sizeof nl);
        CHECK_INT (fill_all (xs, sizeof xs, lb, alloc), sizeof xs / 2);
        CHECK_INT (fill_all (mixed, sizeof mixed, lb, alloc), sizeof xs / 2 + 1);
        CHECK_INT (fill_all (nlz, sizeof nlz, lb, alloc), sizeof nl + 1);
      }
}

TEST (fillbuf_eof_with_carried_partial_line)
{
  /* The last call sees only the carried bytes, then EOF: a newline is
     supplied for them.  */
  FILE *fp = open_text ("in", "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\nzz", 50);
  struct buffer b;
  initbuf (&b, LS, 100);   /* 128 bytes: room for 1 line of 47 + part */
  CHECK (fillbuf (&b, fp, "in"));
  size_t got = b.nlines;
  CHECK (got >= 1);
  CHECK_INT (strlen (nth (&b, 0)->text), 47);
  if (got == 1)
    {
      CHECK (fillbuf (&b, fp, "in"));
      CHECK_INT (b.nlines, 1);
    }
  CHECK_STR (nth (&b, b.nlines - 1)->text, "zz");
  CHECK (!fillbuf (&b, fp, "in"));
}

TEST (fillbuf_concatenates_after_left_reset)
{
  /* sort () sets buf.left = buf.used after EOF to append the next file:
     fillbuf then keeps everything and continues after it.  */
  FILE *a = open_text ("a", "x\n", 2), *c = open_text ("c", "y", 1);
  struct buffer b;
  initbuf (&b, LS, 4096);
  CHECK (fillbuf (&b, a, "a"));
  CHECK_INT (b.nlines, 1);
  b.left = b.used;
  b.eof = false;
  CHECK (fillbuf (&b, c, "c"));
  CHECK_INT (b.nlines, 2);
  CHECK_STR (nth (&b, 0)->text, "x");
  CHECK_STR (nth (&b, 1)->text, "y");
}

TEST (fillbuf_concatenation_keeps_room_for_kept_lines)
{
  /* After EOF, sort () keeps the lines read so far (left = used) and
     appends the next file: the room for the new text must leave out the
     line table entries already in use.  */
  static char more[400];
  for (size_t i = 0; i < sizeof more; i += 2)
    more[i] = 'a' + i / 2 % 26, more[i + 1] = '\n';
  for (size_t alloc = 8 * LS; alloc <= 24 * LS; alloc += LS)
    {
      FILE *a = open_text ("a", "p\nq\nr\ns\n", 8);
      FILE *c = open_text ("c", more, sizeof more);
      struct buffer b;
      initbuf (&b, LS, alloc);
      CHECK (fillbuf (&b, a, "a"));
      CHECK_INT (b.nlines, 4);
      fclose (a);
      b.left = b.used;
      b.eof = false;
      CHECK (fillbuf (&b, c, "c"));
      if (b.used + b.nlines * LS > (size_t) b.alloc)
        UNIT_FAIL ("alloc %zu: text %td + %zu lines overlap", alloc, b.used, b.nlines);
      CHECK (b.nlines > 4);
      CHECK_STR (nth (&b, 0)->text, "p");
      CHECK_STR (nth (&b, 3)->text, "s");
      for (size_t i = 4; i < b.nlines; i++)
        {
          char want[2] = { more[2 * (i - 4)], 0 };
          CHECK_STR (nth (&b, i)->text, want);
        }
      fclose (c);
    }
}

TEST (fillbuf_read_error)
{
  make_dir ("d", 0755);
  FILE *fp = fopen ("d", "r");
  if (!fp)
    SKIP ("fopen of a directory: %s", strerror (errno));
  struct buffer b;
  initbuf (&b, LS, 4096);
  int rc;
  RUN_FN (rc, fillbuf (&b, fp, "d"));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: read failed: d: Is a directory\n");
  CHECK_STR (run_out, "");
  /* the name is reported as given */
  RUN_FN (rc, fillbuf (&b, fp, "-"));
  CHECK_STR (run_err, "sort: read failed: -: Is a directory\n");
}

TEST (fillbuf_through_main_on_unreadable_input)
{
  make_dir ("d", 0755);
  CHECK_INT (RUN ("d"), 2);
  CHECK_STR (run_err, "sort: read failed: d: Is a directory\n");
}

/* ---------- sort_buffer_size ---------- */

static void
sized (char const *name, off_t size)
{
  int fd = open (name, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0 || ftruncate (fd, size) != 0)
    UNIT_FAIL ("ftruncate %s: %s", name, strerror (errno));
  close (fd);
}

TEST (sort_buffer_size_by_file_size)
{
  sized ("a", 100);
  sized ("b", 1000);
  char *files[] = { (char *) "a", (char *) "b" };
  /* (line_bytes + 1) + 1, plus size * (line_bytes + 1) + 1 per file */
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 50 + 4901);
  CHECK_INT (sort_buffer_size (NULL, 0, files, 2, 48), 50 + 4901 + 49001);
  CHECK_INT (sort_buffer_size (NULL, 0, files, 0, 48), 50);
  CHECK_INT (sort_buffer_size (NULL, 0, files + 1, 1, 32), 34 + 33001);
}

TEST (sort_buffer_size_uses_open_streams_first)
{
  sized ("a", 100);
  sized ("b", 10);
  FILE *fa = fopen ("a", "r");
  char *files[] = { (char *) "nosuch", (char *) "b" };
  /* fps[0] is used for file 0 (its name is not stat'ed), stat for file 1 */
  CHECK_INT (sort_buffer_size (&fa, 1, files, 2, 48), 50 + 4901 + 491);
  fclose (fa);
}

TEST (sort_buffer_size_dash_is_stdin)
{
  sized ("a", 200);
  int fd = open ("a", O_RDONLY);
  dup2 (fd, STDIN_FILENO);
  close (fd);
  char *files[] = { (char *) "-" };
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 50 + 9801);
}

TEST (sort_buffer_size_unknown_size_guesses)
{
  /* empty files, pipes and devices have no usable size: 128 KiB is assumed */
  sized ("e", 0);
  char *files[] = { (char *) "e", (char *) "/dev/null" };
  size_t guess = (size_t) 128 * 1024 * 49 + 1;
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 50 + guess);
  CHECK_INT (sort_buffer_size (NULL, 0, files, 2, 48), 50 + 2 * guess);
  int p[2];
  CHECK (pipe (p) == 0);
  dup2 (p[0], STDIN_FILENO);
  char *dash[] = { (char *) "-" };
  CHECK_INT (sort_buffer_size (NULL, 0, dash, 1, 48), 50 + guess);
}

TEST (sort_buffer_size_stat_failure)
{
  char *files[] = { (char *) "nosuch" };
  int rc;
  RUN_FN (rc, sort_buffer_size (NULL, 0, files, 1, 48));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: stat failed: nosuch: No such file or directory\n");
  make_dir ("d", 0700);
  write_file ("d/f", "", 0644);
  chmod ("d", 0);
  char *f2[] = { (char *) "d/f" };
  if (geteuid () == 0)
    SKIP ("root can stat inside an unsearchable directory");
  RUN_FN (rc, sort_buffer_size (NULL, 0, f2, 1, 48));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: stat failed: d/f: Permission denied\n");
  chmod ("d", 0700);
}

TEST (sort_buffer_size_fstat_failure)
{
  /* a closed stream descriptor */
  FILE *fp = fopen ("/dev/null", "r");
  close (fileno (fp));
  char *files[] = { (char *) "x" };
  int rc;
  RUN_FN (rc, sort_buffer_size (&fp, 1, files, 1, 48));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: stat failed: x: Bad file descriptor\n");
}

TEST (sort_buffer_size_bounded_by_sort_size)
{
  sort_size = 1000;
  sized ("a", 100);
  char *files[] = { (char *) "a" };
  /* 50 + 4901 would exceed it: the bound is returned */
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 1000);
}

TEST (sort_buffer_size_overflow_returns_bound)
{
  sort_size = 1 << 20;
  sized ("big", (off_t) 1 << 60);   /* sparse */
  char *files[] = { (char *) "big" };
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 1 << 20);
  /* the file_size * per-byte product overflows */
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 1 << 10), 1 << 20);
}

TEST (sort_buffer_size_one_byte_file_is_sized)
{
  /* a file of one byte has a usable size (only 0 means unknown) */
  sized ("one", 1);
  char *files[] = { (char *) "one" };
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 50 + 50);
}

TEST (sort_buffer_size_bound_boundary)
{
  /* size 50 + worst case 4901 against a bound of 4950: the remaining
     room (4900) is not enough, so the bound is returned; with a bound
     of 4952 (room 4902) the estimate itself is.  */
  sized ("a", 100);
  char *files[] = { (char *) "a" };
  sort_size = 4950;
  int rc;
  RUN_FN (rc, printf ("%zu", sort_buffer_size (NULL, 0, files, 1, 48)));
  CHECK_INT (rc, 0);
  CHECK_STR (run_out, "4950");
  sort_size = 4951;   /* room 4901 == worst case: still the bound */
  RUN_FN (rc, printf ("%zu", sort_buffer_size (NULL, 0, files, 1, 48)));
  CHECK_STR (run_out, "4951");
  sort_size = 4952;
  RUN_FN (rc, printf ("%zu", sort_buffer_size (NULL, 0, files, 1, 48)));
  CHECK_STR (run_out, "4951");
}

TEST (sort_buffer_size_bound_fixed_at_first_use)
{
  /* the bound is computed once per process (a static) */
  sort_size = 1000;
  sized ("a", 100);
  char *files[] = { (char *) "a" };
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 1000);
  sort_size = 2000;
  CHECK_INT (sort_buffer_size (NULL, 0, files, 1, 48), 1000);
  /* an input of unknown size returns sort_size itself, though */
  sized ("e", 0);
  char *e[] = { (char *) "e" };
  CHECK_INT (sort_buffer_size (NULL, 0, e, 1, 48), 2000);
}
