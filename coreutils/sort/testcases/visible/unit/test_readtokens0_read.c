/* readtokens0.c (gnulib), which sort uses for --files0-from:
   readtokens0_init, readtokens0_free, save_token and readtokens0.  */
#include "readtokens0.c"
#include "unit.h"

SIGNATURE (readtokens0_init, void, struct Tokens *);
SIGNATURE (readtokens0_free, void, struct Tokens *);
SIGNATURE (save_token, void, struct Tokens *);
SIGNATURE (readtokens0, bool, FILE *, struct Tokens *);

/* A stream holding the N bytes at DATA.  */
static FILE *
stream_of (char const *data, size_t n)
{
  FILE *f = fopen ("in", "w+");
  if (!f || fwrite (data, 1, n, f) != n)
    UNIT_FAIL ("stream_of: %s", strerror (errno));
  rewind (f);
  return f;
}

static void
check_tok (struct Tokens const *t, size_t i, char const *s, size_t len)
{
  if (t->tok_len[i] != len || memcmp (t->tok[i], s, len) != 0 || t->tok[i][len] != '\0')
    UNIT_FAIL ("token %zu is not the expected %zu bytes", i, len);
}

/* ---- readtokens0_init / readtokens0_free ---- */

TEST (readtokens0_init_starts_empty)
{
  struct Tokens t;
  memset (&t, 0xA5, sizeof t);
  readtokens0_init (&t);
  CHECK_INT (t.n_tok, 0);
  CHECK (t.tok == NULL);
  CHECK (t.tok_len == NULL);
  CHECK_INT (obstack_object_size (&t.o_data), 0);
  CHECK_INT (obstack_object_size (&t.o_tok), 0);
  CHECK_INT (obstack_object_size (&t.o_tok_len), 0);
  readtokens0_free (&t);
}

TEST (readtokens0_free_after_reading_and_reuse)
{
  struct Tokens t;
  readtokens0_init (&t);
  FILE *f = stream_of ("a\0b\0", 4);
  CHECK (readtokens0 (f, &t));
  readtokens0_free (&t);
  /* The structure can be initialized and used again.  */
  readtokens0_init (&t);
  rewind (f);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 2);
  check_tok (&t, 1, "b", 1);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_free_right_after_init)
{
  struct Tokens t;
  readtokens0_init (&t);
  readtokens0_free (&t);
}

/* ---- save_token ---- */

TEST (save_token_finishes_the_current_token)
{
  struct Tokens t;
  readtokens0_init (&t);
  obstack_grow (&t.o_data, "xyz", 4);
  save_token (&t);
  CHECK_INT (t.n_tok, 1);
  CHECK_INT (obstack_object_size (&t.o_data), 0);
  CHECK_INT (obstack_object_size (&t.o_tok), sizeof (char *));
  CHECK_INT (obstack_object_size (&t.o_tok_len), sizeof (size_t));
  char **toks = obstack_base (&t.o_tok);
  size_t *lens = obstack_base (&t.o_tok_len);
  CHECK_STR (toks[0], "xyz");
  /* The length leaves out the terminating NUL.  */
  CHECK_INT (lens[0], 3);
  obstack_1grow (&t.o_data, '\0');
  save_token (&t);
  CHECK_INT (t.n_tok, 2);
  toks = obstack_base (&t.o_tok);
  lens = obstack_base (&t.o_tok_len);
  CHECK_STR (toks[1], "");
  CHECK_INT (lens[1], 0);
  CHECK_STR (toks[0], "xyz");
  readtokens0_free (&t);
}

/* ---- readtokens0 ---- */

TEST (readtokens0_empty_input_has_no_tokens)
{
  struct Tokens t;
  readtokens0_init (&t);
  FILE *f = stream_of ("", 0);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 0);
  CHECK (t.tok != NULL);
  CHECK (t.tok[0] == NULL);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_splits_on_nul_and_terminates_the_list)
{
  struct Tokens t;
  readtokens0_init (&t);
  FILE *f = stream_of ("a\0bc\0def\0", 9);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 3);
  check_tok (&t, 0, "a", 1);
  check_tok (&t, 1, "bc", 2);
  check_tok (&t, 2, "def", 3);
  CHECK (t.tok[3] == NULL);
  CHECK (feof (f));
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_final_nul_is_optional)
{
  struct Tokens t;
  readtokens0_init (&t);
  FILE *f = stream_of ("one\0two", 7);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 2);
  check_tok (&t, 1, "two", 3);
  CHECK (t.tok[2] == NULL);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_single_token_without_nul)
{
  struct Tokens t;
  readtokens0_init (&t);
  FILE *f = stream_of ("solo", 4);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 1);
  check_tok (&t, 0, "solo", 4);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_keeps_empty_tokens)
{
  struct Tokens t;
  readtokens0_init (&t);
  FILE *f = stream_of ("\0\0x\0\0", 5);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 4);
  check_tok (&t, 0, "", 0);
  check_tok (&t, 1, "", 0);
  check_tok (&t, 2, "x", 1);
  check_tok (&t, 3, "", 0);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_lone_nul_is_one_empty_token)
{
  struct Tokens t;
  readtokens0_init (&t);
  FILE *f = stream_of ("\0", 1);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 1);
  check_tok (&t, 0, "", 0);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_keeps_every_other_byte)
{
  struct Tokens t;
  readtokens0_init (&t);
  char const data[] = "a b\nc\t\xff\x80\x01\0-\0";
  FILE *f = stream_of (data, sizeof data - 1);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 2);
  check_tok (&t, 0, "a b\nc\t\xff\x80\x01", 9);
  check_tok (&t, 1, "-", 1);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_long_token)
{
  enum { N = 300000 };
  char *data = malloc (N + 3);
  for (size_t i = 0; i < N; i++)
    data[i] = 'a' + i % 26;
  data[N] = '\0';
  data[N + 1] = 'z';
  data[N + 2] = '\0';
  struct Tokens t;
  readtokens0_init (&t);
  FILE *f = stream_of (data, N + 3);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 2);
  check_tok (&t, 0, data, N);
  check_tok (&t, 1, "z", 1);
  readtokens0_free (&t);
  fclose (f);
  free (data);
}

TEST (readtokens0_many_tokens)
{
  enum { N = 20000 };
  FILE *f = fopen ("in", "w+");
  for (int i = 0; i < N; i++)
    fprintf (f, "f%d%c", i, '\0');
  rewind (f);
  struct Tokens t;
  readtokens0_init (&t);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, N);
  for (int i = 0; i < N; i++)
    {
      char want[16];
      int n = snprintf (want, sizeof want, "f%d", i);
      check_tok (&t, i, want, n);
    }
  CHECK (t.tok[N] == NULL);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_reads_from_the_current_position)
{
  struct Tokens t;
  readtokens0_init (&t);
  FILE *f = stream_of ("skip\0keep\0", 10);
  CHECK (fseek (f, 5, SEEK_SET) == 0);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 1);
  check_tok (&t, 0, "keep", 4);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_read_error_returns_false)
{
  make_dir ("d", 0755);
  FILE *f = fopen ("d", "r");
  CHECK (f);
  struct Tokens t;
  readtokens0_init (&t);
  CHECK (!readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 0);
  CHECK (t.tok && t.tok[0] == NULL);
  readtokens0_free (&t);
  fclose (f);
}

/* A stream that yields DATA, then fails.  */
struct failing { char const *data; size_t n; bool done; };

static ssize_t
failing_read (void *cookie, char *buf, size_t size)
{
  struct failing *c = cookie;
  if (c->done)
    {
      errno = EIO;
      return -1;
    }
  c->done = true;
  size_t n = c->n < size ? c->n : size;
  memcpy (buf, c->data, n);
  return n;
}

TEST (readtokens0_error_after_data_keeps_the_partial_token)
{
  struct failing c = { "ab\0cd", 5, false };
  cookie_io_functions_t io = { failing_read, NULL, NULL, NULL };
  FILE *f = fopencookie (&c, "r", io);
  CHECK (f);
  struct Tokens t;
  readtokens0_init (&t);
  CHECK (!readtokens0 (f, &t));
  CHECK (ferror (f));
  CHECK_INT (t.n_tok, 2);
  check_tok (&t, 0, "ab", 2);
  /* The unterminated "cd" is saved as a token, NUL-terminated.  */
  check_tok (&t, 1, "cd", 2);
  CHECK (t.tok[2] == NULL);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_error_right_after_a_nul_adds_nothing)
{
  struct failing c = { "ab\0", 3, false };
  cookie_io_functions_t io = { failing_read, NULL, NULL, NULL };
  FILE *f = fopencookie (&c, "r", io);
  struct Tokens t;
  readtokens0_init (&t);
  CHECK (!readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 1);
  check_tok (&t, 0, "ab", 2);
  readtokens0_free (&t);
  fclose (f);
}

TEST (readtokens0_pipe_input)
{
  int p[2];
  CHECK_INT (pipe (p), 0);
  CHECK_INT (write (p[1], "x\0y", 3), 3);
  close (p[1]);
  FILE *f = fdopen (p[0], "r");
  struct Tokens t;
  readtokens0_init (&t);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 2);
  check_tok (&t, 1, "y", 1);
  readtokens0_free (&t);
  fclose (f);
}

/* ---- added by the independent check of this area ---- */

#include <malloc.h>

/* Leave 0xA5 bytes in the memory the next obstack chunks are carved from.  */
static void
dirty_heap (void)
{
  enum { N = 96 * 1024 };
  char *p = malloc (N);
  memset (p, 0xA5, N);
  free (p);
}

TEST (readtokens0_terminates_the_list_on_reused_memory)
{
  FILE *e = stream_of ("", 0);
  FILE *f = fopen ("in2", "w+");
  fwrite ("a\0", 1, 2, f);
  rewind (f);
  dirty_heap ();
  struct Tokens t;
  readtokens0_init (&t);
  CHECK (readtokens0 (e, &t));
  CHECK_INT (t.n_tok, 0);
  CHECK (t.tok[0] == NULL);
  readtokens0_free (&t);
  dirty_heap ();
  readtokens0_init (&t);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 1);
  CHECK (t.tok[1] == NULL);
  readtokens0_free (&t);
  fclose (e);
  fclose (f);
}

TEST (readtokens0_free_releases_every_obstack)
{
  FILE *f = stream_of ("first\0second\0third", 18);
  setvbuf (f, NULL, _IONBF, 0);
  size_t before = mallinfo2 ().uordblks;
  struct Tokens t;
  readtokens0_init (&t);
  CHECK (readtokens0 (f, &t));
  CHECK_INT (t.n_tok, 3);
  CHECK (mallinfo2 ().uordblks > before);
  readtokens0_free (&t);
  CHECK_INT (mallinfo2 ().uordblks, before);
  fclose (f);
}
