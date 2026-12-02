/* sort.c random ordering (-R) and string transformation: link_libcrypto,
   random_md5_state_init, xstrxfrm and compare_random, plus link_failure and
   symbol_address where they are compiled (only when sort dlopens libcrypto;
   this build has no OpenSSL, so -R uses gnulib's md5 and link_libcrypto is
   empty).

   Expected -R results are computed independently: the hash of a key is
   MD5 (first 16 bytes of the --random-source file || key), and in a hard
   LC_COLLATE locale MD5 (seed || strxfrm (part) || '\0' ...) over the key's
   NUL-separated parts.

   Fault injection, in this test TU only (every other call reaches the real
   function): strxfrm (errno, or a transform that expands more than the
   3x guess, as real locales such as en_US.UTF-8 do; the images only have
   C, C.utf8 and POSIX), malloc (compare_random's fallback to its stack
   buffer), randread_new/randread_free (open and close failures without a
   real device error), and md5_finish_ctx (an MD5 collision, so the
   tiebreaker runs).  */
#include <config.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include "md5.h"
#include "randread.h"

static int xfrm_errno;          /* nonzero: strxfrm sets errno to this */
static int xfrm_expand;         /* > 1: strxfrm writes each byte this often */
static int xfrm_calls;
static int malloc_fail;         /* nonzero: malloc returns NULL */
static int malloc_calls;
static int randread_new_errno;  /* nonzero: randread_new fails with it */
static int randread_free_errno; /* nonzero: randread_free fails with it */
static int md5_collide;         /* nonzero: every digest is all zeros */

static size_t
t_strxfrm (char *restrict dest, char const *restrict src, size_t n)
{
  xfrm_calls++;
  if (xfrm_expand > 1)
    {
      size_t len = strlen (src), need = len * xfrm_expand;
      if (need < n)
        {
          for (size_t i = 0; i < len; i++)
            memset (dest + i * xfrm_expand, src[i], xfrm_expand);
          dest[need] = '\0';
        }
      return need;
    }
  size_t r = strxfrm (dest, src, n);
  if (xfrm_errno)
    errno = xfrm_errno;
  return r;
}

static void *
t_malloc (size_t n)
{
  malloc_calls++;
  return malloc_fail ? NULL : malloc (n);
}

static struct randread_source *
t_randread_new (char const *name, size_t bound)
{
  if (randread_new_errno)
    {
      errno = randread_new_errno;
      return NULL;
    }
  return randread_new (name, bound);
}

static int
t_randread_free (struct randread_source *s)
{
  int r = randread_free (s);
  if (randread_free_errno)
    {
      errno = randread_free_errno;
      return -1;
    }
  return r;
}

static void *
t_md5_finish_ctx (struct md5_ctx *ctx, void *restrict resbuf)
{
  md5_finish_ctx (ctx, resbuf);
  if (md5_collide)
    memset (resbuf, 0, MD5_DIGEST_SIZE);
  return resbuf;
}

#define strxfrm t_strxfrm
#define malloc t_malloc
#define randread_new t_randread_new
#define randread_free t_randread_free
#define md5_finish_ctx t_md5_finish_ctx
#define main sort_main
#include "sort.c"
#undef main
#undef strxfrm
#undef malloc
#undef randread_new
#undef randread_free
#undef md5_finish_ctx
#include <malloc.h>
#include "unit.h"
#include "test_compare_util.h"

SIGNATURE (link_libcrypto, void, void);
SIGNATURE (random_md5_state_init, void, char const *);
SIGNATURE (xstrxfrm, size_t, char *restrict, char const *restrict, size_t);
SIGNATURE (compare_random, int, char *restrict, size_t, char *restrict, size_t);
#if DLOPEN_LIBCRYPTO && HAVE_OPENSSL_MD5
SIGNATURE (link_failure, void, void);
SIGNATURE (symbol_address, void *, void *, char const *);
#endif

static char const seed1[] = "0123456789abcdefTRAILING-BYTES-NOT-USED";
static char const seed2[] = "fedcba9876543210";

/* Sign of memcmp of MD5 (seed[0..16) || parts...), the parts given as
   (pointer, length) pairs ending with a null pointer.  */
static void
digest (char const *seed, unsigned char out[MD5_DIGEST_SIZE], ...)
{
  struct md5_ctx c;
  md5_init_ctx (&c);
  md5_process_bytes (seed, 16, &c);
  va_list ap;
  va_start (ap, out);
  char const *p;
  while ((p = va_arg (ap, char const *)))
    md5_process_bytes (p, va_arg (ap, size_t), &c);
  va_end (ap);
  uint32_t d[4];
  md5_finish_ctx (&c, d);
  memcpy (out, d, sizeof d);
}

static int
expected_c (char const *seed, char const *a, size_t la, char const *b, size_t lb)
{
  unsigned char da[16], db[16];
  digest (seed, da, a, la, (char *) NULL);
  digest (seed, db, b, lb, (char *) NULL);
  return cmp_sign (memcmp (da, db, 16));
}

static int
cr (char const *a, size_t la, char const *b, size_t lb)
{
  /* compare_random wants writable keys followed by a NUL.  */
  char *x = malloc (la + 1), *y = malloc (lb + 1);
  memcpy (x, a, la); x[la] = '\0';
  memcpy (y, b, lb); y[lb] = '\0';
  int r = compare_random (x, la, y, lb);
  CHECK (memcmp (x, a, la) == 0 && memcmp (y, b, lb) == 0);
  free (x);
  free (y);
  return cmp_sign (r);
}

static void
seed_file (char const *name, char const *seed)
{
  write_file (name, seed, 0644);
}

/* ---- link_libcrypto, link_failure, symbol_address ---- */

TEST (link_libcrypto_without_openssl_is_a_no_op)
{
#if DLOPEN_LIBCRYPTO && HAVE_OPENSSL_MD5
  SKIP ("this build dlopens libcrypto; link_failure/symbol_address need tests");
#else
  errno = 1234;
  link_libcrypto ();
  CHECK_ERRNO (1234);
  link_libcrypto ();
  /* -R still works: md5 is gnulib's.  */
  seed_file ("seed", seed1);
  random_md5_state_init ("seed");
  CHECK_INT (cr ("a", 1, "b", 1), expected_c (seed1, "a", 1, "b", 1));
#endif
}

/* ---- random_md5_state_init ---- */

TEST (md5_state_from_random_source)
{
  cmp_locale ("C");
  seed_file ("seed", seed1);
  random_md5_state_init ("seed");
  /* The state is MD5 after the first 16 bytes of the file.  */
  struct md5_ctx c;
  md5_init_ctx (&c);
  md5_process_bytes (seed1, 16, &c);
  uint32_t d1[4], d2[4];
  struct md5_ctx s = random_md5_state;
  md5_finish_ctx (&c, d1);
  md5_finish_ctx (&s, d2);
  CHECK (memcmp (d1, d2, sizeof d1) == 0);
  /* Reading again with the same file gives the same state.  */
  random_md5_state_init ("seed");
  s = random_md5_state;
  md5_finish_ctx (&s, d2);
  CHECK (memcmp (d1, d2, sizeof d1) == 0);
}

TEST (md5_state_from_getrandom)
{
  cmp_locale ("C");
  random_md5_state_init (NULL);
  /* Unpredictable, but compare_random is then antisymmetric and reflexive.  */
  char const *w[] = { "alpha", "beta", "gamma", "delta", "" };
  for (int i = 0; i < 5; i++)
    for (int j = 0; j < 5; j++)
      {
        int r = cr (w[i], strlen (w[i]), w[j], strlen (w[j]));
        CHECK_INT (r, -cr (w[j], strlen (w[j]), w[i], strlen (w[i])));
        if (i == j)
          CHECK_INT (r, 0);
        else
          CHECK (r != 0);
      }
}

TEST (md5_state_open_failure)
{
  initialize_exit_failure (SORT_FAILURE);
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, random_md5_state_init ("missing"));
  cmp_file_is ("err", "sort: open failed: missing: No such file or directory\n");
}

TEST (md5_state_unreadable_source)
{
  if (geteuid () == 0)
    SKIP ("root can read a mode-000 file");
  initialize_exit_failure (SORT_FAILURE);
  write_file ("locked", "0123456789abcdef", 0);
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, random_md5_state_init ("locked"));
  cmp_file_is ("err", "sort: open failed: locked: Permission denied\n");
}

TEST (md5_state_getrandom_failure)
{
  initialize_exit_failure (SORT_FAILURE);
  randread_new_errno = ENOSYS;
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, random_md5_state_init (NULL));
  cmp_file_is ("err", "sort: open failed: getrandom: Function not implemented\n");
}

TEST (md5_state_short_source)
{
  initialize_exit_failure (SORT_FAILURE);
  write_file ("short", "only15bytes....", 0644);
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, random_md5_state_init ("short"));
  cmp_file_is ("err", "sort: 'short': end of file\n");
}

TEST (md5_state_directory_source)
{
  initialize_exit_failure (SORT_FAILURE);
  make_dir ("dir", 0755);
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, random_md5_state_init ("dir"));
  cmp_file_is ("err", "sort: 'dir': read error: Is a directory\n");
}

TEST (md5_state_close_failure)
{
  initialize_exit_failure (SORT_FAILURE);
  seed_file ("seed", seed1);
  randread_free_errno = EIO;
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, random_md5_state_init ("seed"));
  cmp_file_is ("err", "sort: close failed: seed: Input/output error\n");
}

TEST (md5_state_dev_null_is_short)
{
  initialize_exit_failure (SORT_FAILURE);
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, random_md5_state_init ("/dev/null"));
  cmp_file_is ("err", "sort: '/dev/null': end of file\n");
}

/* ---- xstrxfrm ---- */

TEST (xstrxfrm_c_locale_copies)
{
  cmp_locale ("C");
  char buf[16];
  errno = EINVAL;           /* a stale errno is not an error */
  CHECK_INT (xstrxfrm (buf, "hello", sizeof buf), 5);
  CHECK_STR (buf, "hello");
  CHECK_ERRNO (0);
  CHECK_INT (xstrxfrm (NULL, "hello", 0), 5);   /* size query */
  CHECK_INT (xstrxfrm (buf, "", sizeof buf), 0);
}

TEST (xstrxfrm_utf8_locale)
{
  cmp_locale ("C.UTF-8");
  char buf[64];
  size_t n = xstrxfrm (buf, "b\xc3\xa9", sizeof buf);
  CHECK (n < sizeof buf);
  CHECK_INT (strlen (buf), n);
  char buf2[64];
  size_t m = xstrxfrm (buf2, "ba", sizeof buf2);
  CHECK (strcmp (buf2, buf) < 0);     /* "ba" < "bé" */
  CHECK_INT (xstrxfrm (NULL, "b\xc3\xa9", 0), n);
  (void) m;
}

TEST (xstrxfrm_failure_exits)
{
  cmp_locale ("C");
  xfrm_errno = EILSEQ;
  capture (stderr, "err");
  char buf[16];
  CHECK_EXITS (SORT_FAILURE, xstrxfrm (buf, "bad\001key", sizeof buf));
  cmp_file_is ("err",
               "sort: string transformation failed: "
               "Invalid or incomplete multibyte or wide character\n"
               "sort: set LC_ALL='C' to work around the problem\n"
               "sort: the original string was 'bad\\001key'\n");
}

/* ---- compare_random ---- */

TEST (random_c_locale_matches_md5)
{
  cmp_locale ("C");
  CHECK (!hard_LC_COLLATE);
  char const *w[] = { "", "a", "b", "apple", "Apple", "apple ", "10", "9",
                      "a\0b", "zz", "\xff\xfe" };
  size_t wl[] = { 0, 1, 1, 5, 5, 6, 2, 1, 3, 2, 2 };
  for (int s = 0; s < 2; s++)
    {
      char const *seed = s ? seed2 : seed1;
      seed_file ("seed", seed);
      random_md5_state_init ("seed");
      for (int i = 0; i < 11; i++)
        for (int j = 0; j < 11; j++)
          {
            int got = cr (w[i], wl[i], w[j], wl[j]);
            int exp = i == j ? 0 : expected_c (seed, w[i], wl[i], w[j], wl[j]);
            if (got != exp)
              UNIT_FAIL ("seed %d: compare_random (%d, %d) == %d, expected %d",
                         s, i, j, got, exp);
          }
    }
}

TEST (random_order_depends_on_seed)
{
  /* Some pair of keys must be ordered differently by the two seeds.  */
  cmp_locale ("C");
  char key[2][8];
  bool flipped = false;
  for (int i = 0; i < 50 && !flipped; i++)
    {
      snprintf (key[0], sizeof key[0], "k%d", i);
      snprintf (key[1], sizeof key[1], "k%d", i + 1);
      seed_file ("seed", seed1);
      random_md5_state_init ("seed");
      int r1 = cr (key[0], strlen (key[0]), key[1], strlen (key[1]));
      seed_file ("seed", seed2);
      random_md5_state_init ("seed");
      int r2 = cr (key[0], strlen (key[0]), key[1], strlen (key[1]));
      flipped = r1 != r2;
    }
  CHECK (flipped);
}

TEST (random_collision_falls_back_to_bytes)
{
  cmp_locale ("C");
  seed_file ("seed", seed1);
  random_md5_state_init ("seed");
  md5_collide = 1;
  CHECK_INT (cr ("abc", 3, "abd", 3), -1);
  CHECK_INT (cr ("abd", 3, "abc", 3), 1);
  CHECK_INT (cr ("ab", 2, "abc", 3), -1);   /* shorter first */
  CHECK_INT (cr ("abc", 3, "ab", 2), 1);
  CHECK_INT (cr ("abc", 3, "abc", 3), 0);
  CHECK_INT (cr ("", 0, "", 0), 0);
  CHECK_INT (cr ("\xff", 1, "a", 1), 1);    /* bytes compare unsigned */
}

/* Expected -R result in a hard locale: each NUL-separated part of the key
   is transformed (with T) and hashed with its NUL.  */
static int
expected_xfrm (char const *seed, size_t (*t) (char *, char const *, size_t),
               char const *a, size_t la, char const *b, size_t lb)
{
  unsigned char d[2][16];
  for (int k = 0; k < 2; k++)
    {
      char const *s = k ? b : a, *lim = s + (k ? lb : la);
      struct md5_ctx c;
      md5_init_ctx (&c);
      md5_process_bytes (seed, 16, &c);
      for (; s < lim; s += strlen (s) + 1)
        {
          size_t n = t (NULL, s, 0);
          char *x = malloc (n + 1);
          t (x, s, n + 1);
          md5_process_bytes (x, n + 1, &c);
          free (x);
        }
      uint32_t dd[4];
      md5_finish_ctx (&c, dd);
      memcpy (d[k], dd, 16);
    }
  return cmp_sign (memcmp (d[0], d[1], 16));
}

static size_t
real_xfrm (char *d, char const *s, size_t n)
{
  return strxfrm (d, s, n);
}

static size_t
expand_xfrm (char *d, char const *s, size_t n)
{
  return t_strxfrm (d, s, n);
}

TEST (random_hard_locale_hashes_transformed_parts)
{
  cmp_locale ("C.UTF-8");
  CHECK (hard_LC_COLLATE);
  seed_file ("seed", seed2);
  random_md5_state_init ("seed");
  char const *w[] = { "", "a", "b\xc3\xa9", "x\0y", "x\0z", "\0", "abc\0\0d" };
  size_t wl[] = { 0, 1, 3, 3, 3, 1, 6 };
  for (int i = 0; i < 7; i++)
    for (int j = 0; j < 7; j++)
      {
        int got = cr (w[i], wl[i], w[j], wl[j]);
        int exp = i == j ? 0 : expected_xfrm (seed2, real_xfrm, w[i], wl[i], w[j], wl[j]);
        if (got != exp)
          UNIT_FAIL ("compare_random (%d, %d) == %d, expected %d", i, j, got, exp);
      }
}

TEST (random_hard_locale_collision_tiebreak)
{
  cmp_locale ("C.UTF-8");
  seed_file ("seed", seed1);
  random_md5_state_init ("seed");
  md5_collide = 1;
  /* One part: the transformed keys break the tie.  */
  CHECK_INT (cr ("abc", 3, "abd", 3), -1);
  CHECK_INT (cr ("ab", 2, "abc", 3), -1);
  CHECK_INT (cr ("abc", 3, "abc", 3), 0);
  /* Several parts: the first part that differs decides, even when a later
     part would order the keys the other way.  */
  CHECK_INT (cr ("x\0b", 3, "y\0a", 3), -1);
  CHECK_INT (cr ("y\0a", 3, "x\0b", 3), 1);
  CHECK_INT (cr ("x\0b", 3, "x\0a", 3), 1);
  CHECK_INT (cr ("x\0a", 3, "xy\0a", 4), -1);  /* shorter part first */
  CHECK_INT (cr ("xy\0a", 4, "x\0a", 3), 1);
}

TEST (random_hard_locale_long_keys_use_heap)
{
  /* 3 * (lena + lenb) + 2 > 4000: compare_random mallocs its buffer.  */
  cmp_locale ("C.UTF-8");
  seed_file ("seed", seed1);
  random_md5_state_init ("seed");
  size_t n = 1500;
  char *a = malloc (n), *b = malloc (n);
  memset (a, 'q', n);
  memset (b, 'q', n);
  b[n - 1] = 'r';
  malloc_calls = 0;
  int got = cr (a, n, b, n);
  CHECK_INT (malloc_calls, 1);     /* the buffer (cr's copies are not counted) */
  CHECK_INT (got, expected_xfrm (seed1, real_xfrm, a, n, b, n));
  CHECK_INT (cr (a, n, a, n), 0);
  free (a);
  free (b);
}

TEST (random_malloc_failure_uses_stack_then_xmalloc)
{
  cmp_locale ("C.UTF-8");
  seed_file ("seed", seed2);
  random_md5_state_init ("seed");
  /* Keys whose transforms fit the 4000-byte stack buffer, but whose guess
     does not: the failed malloc is tolerated.  */
  size_t n = 1500;
  char *a = malloc (n + 1), *b = malloc (n + 1);
  memset (a, 'm', n); a[n] = 0;
  memset (b, 'm', n); b[n] = 0;
  b[0] = 'l';
  malloc_fail = 1;
  malloc_calls = 0;
  int got = compare_random (a, n, b, n);
  CHECK_INT (malloc_calls, 1);
  malloc_fail = 0;
  CHECK_INT (cmp_sign (got), expected_xfrm (seed2, real_xfrm, a, n, b, n));
  free (a);
  free (b);
  /* Keys too big for the stack buffer: after the failed malloc the second
     key no longer fits (and then neither does the first), so the buffer is
     reallocated with xmalloc and both are transformed again.  */
  for (size_t len = 2500; len <= 4500; len += 2000)
    {
      a = malloc (len + 1), b = malloc (len + 1);
      memset (a, 'k', len); a[len] = 0;
      memset (b, 'k', len); b[len] = 0;
      a[len - 1] = 'j';
      malloc_fail = 1;
      xfrm_calls = 0;
      got = compare_random (a, len, b, len);
      malloc_fail = 0;
      CHECK (xfrm_calls >= 4);
      CHECK_INT (cmp_sign (got), expected_xfrm (seed2, real_xfrm, a, len, b, len));
      free (a);
      free (b);
    }
}

TEST (random_expanding_transform_reallocates)
{
  /* A locale whose transform is more than 3x the key: the first guess is
     too small, the buffer is regrown, and the keys are transformed again
     into it.  Short keys stay on the stack, long ones go to the heap.  */
  cmp_locale ("C.UTF-8");
  seed_file ("seed", seed1);
  random_md5_state_init ("seed");
  xfrm_expand = 8;
  char const *w[] = { "a", "b", "a\0b", "ab" };
  size_t wl[] = { 1, 1, 3, 2 };
  for (int i = 0; i < 4; i++)
    for (int j = 0; j < 4; j++)
      {
        int exp = i == j ? 0 : expected_xfrm (seed1, expand_xfrm, w[i], wl[i], w[j], wl[j]);
        CHECK_INT (cr (w[i], wl[i], w[j], wl[j]), exp);
      }
  size_t n = 400;   /* 8 * 400 * 2 > 4000 and > 3 * 800 + 2 */
  char *a = malloc (n), *b = malloc (n);
  memset (a, 'e', n);
  memset (b, 'e', n);
  a[0] = 'f';
  int exp = expected_xfrm (seed1, expand_xfrm, a, n, b, n);
  xfrm_calls = 0;
  CHECK_INT (cr (a, n, b, n), exp);
  CHECK_INT (xfrm_calls, 4);         /* both keys, then both again */
  md5_collide = 1;
  CHECK_INT (cr (a, n, b, n), 1);    /* tiebreak on the expanded bytes */
  free (a);
  free (b);
}

TEST (random_hard_locale_transform_failure)
{
  cmp_locale ("C.UTF-8");
  seed_file ("seed", seed1);
  random_md5_state_init ("seed");
  xfrm_errno = EINVAL;
  capture (stderr, "err");
  CHECK_EXITS (SORT_FAILURE, cr ("key", 3, "other", 5));
  cmp_file_is ("err",
               "sort: string transformation failed: Invalid argument\n"
               "sort: set LC_ALL='C' to work around the problem\n"
               /* the locale's quotation marks: U+2018, U+2019 */
               "sort: the original string was \u2018key\u2019\n");
}

/* ---- gaps found by mutation testing ---- */

static size_t
heap_in_use (void)
{
  return mallinfo2 ().uordblks;
}

TEST (random_frees_every_buffer)
{
  /* compare_random leaves the heap as it found it, also when a part's
     transform outgrows the stack buffer (xmalloc), the next part then
     wants a bigger buffer than that, and malloc fails for it.  */
  cmp_locale ("C.UTF-8");
  seed_file ("seed", seed1);
  random_md5_state_init ("seed");
  size_t n = 3000, len = n + 2;
  char *a = malloc (len + 1), *b = malloc (len + 1);
  memset (a, 'x', n); a[n] = 0; a[n + 1] = 'y'; a[len] = 0;
  memset (b, 'x', n); b[n] = 0; b[n + 1] = 'z'; b[len] = 0;
  b[n - 1] = 'w';
  int exp = expected_xfrm (seed1, real_xfrm, a, len, b, len);
  for (int fail = 0; fail <= 1; fail++)
    {
      size_t before = heap_in_use ();
      malloc_fail = fail;
      malloc_calls = 0;
      int got = compare_random (a, len, b, len);
      malloc_fail = 0;
      CHECK (malloc_calls >= 1);
      CHECK_INT (cmp_sign (got), exp);
      CHECK_INT (heap_in_use (), before);
    }
  free (a);
  free (b);
}

/* How often the keys are transformed shows how compare_random sizes its
   buffer: the first guess is 3 * (lena + lenb) + 2 bytes (at least 1.5
   times the 4000-byte stack buffer when that is too small); transforms
   that fill it exactly are kept; one that does not fit makes it grow to
   1.5 times what the current part needs, and the part is transformed
   again.  The fake transform (xfrm_expand) makes the sizes exact.  */
static void
xfrm_count_is (char const *a, size_t la, char const *b, size_t lb,
               int expand, int calls)
{
  xfrm_expand = expand;
  int exp = expected_xfrm (seed2, expand_xfrm, a, la, b, lb);
  xfrm_calls = 0;
  int got = cr (a, la, b, lb);
  if (xfrm_calls != calls)
    UNIT_FAIL ("%d transforms of %zu+%zu bytes (x%d), expected %d",
               xfrm_calls, la, lb, expand, calls);
  CHECK_INT (got, exp);
  xfrm_expand = 0;
}

TEST (random_transforms_filling_the_buffer_exactly)
{
  cmp_locale ("C.UTF-8");
  seed_file ("seed", seed2);
  random_md5_state_init ("seed");
  /* 1999 + 1 bytes each: exactly the 4000-byte stack buffer.  */
  xfrm_count_is ("a", 1, "b", 1, 1999, 2);
  xfrm_count_is ("b", 1, "a", 1, 1999, 2);
  /* One more byte each does not fit: both again, into a bigger buffer.  */
  xfrm_count_is ("a", 1, "b", 1, 2000, 4);
  /* The first key alone fills the buffer and the second is empty.  */
  xfrm_count_is ("a", 1, "", 0, 3999, 1);
  xfrm_count_is ("", 0, "a", 1, 3999, 1);
}

TEST (random_first_guess_is_at_least_one_and_a_half_stack_buffers)
{
  cmp_locale ("C.UTF-8");
  seed_file ("seed", seed2);
  random_md5_state_init ("seed");
  /* 700 + 700 bytes: a guess of 4202 bytes, so 6000 are allocated, and
     the 2801-byte transforms fit without a second round.  */
  char a[701], b[701];
  memset (a, 'g', 700); a[700] = 0;
  memset (b, 'g', 700); b[700] = 0;
  b[350] = 'h';
  malloc_calls = 0;
  xfrm_count_is (a, 700, b, 700, 4, 2);
  CHECK_INT (malloc_calls, 1);
}

TEST (random_regrown_buffer_has_room_to_spare)
{
  cmp_locale ("C.UTF-8");
  seed_file ("seed", seed2);
  random_md5_state_init ("seed");
  /* First parts: 2101 + 2101 bytes do not fit the stack buffer, so it
     grows to 1.5 * 4202 = 6303 bytes; the second parts (2101 + 4201)
     then fit in it: 2 + 2 + 2 transforms.  */
  xfrm_count_is ("x\0y", 3, "x\0yy", 4, 2100, 6);
  xfrm_count_is ("x\0yy", 4, "x\0y", 3, 2100, 6);
}
