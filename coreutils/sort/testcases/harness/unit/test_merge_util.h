/* Helpers for the tests of sort.c's output, check, merge and threaded sort
   layer (test_sort_merge*.c).  Include after sort.c and unit.h.

   sort.c keeps lines in "reverse arrays": a pointer END points just past the
   array, END[-1] is the first line in input order, and each line's text is
   NUL-terminated with the NUL counted in its length (fillbuf replaces the
   delimiter by NUL).  mk_lines builds such arrays; keys are precomputed the
   way fillbuf does it.  */

#ifndef TEST_MERGE_UTIL_H
#define TEST_MERGE_UTIL_H

#include <dirent.h>
#include <signal.h>
#include <sys/resource.h>

/* Precompute LINE's first-key bounds exactly as fillbuf does.  */
static void
mu_set_keys (struct line *line)
{
  struct keyfield const *key = keylist;
  if (!key)
    return;
  char *p = line->text + line->length - 1;
  line->keylim = key->eword == SIZE_MAX ? p : limfield (line, key);
  if (key->sword != SIZE_MAX)
    line->keybeg = begfield (line, key);
  else
    {
      char *s = line->text;
      if (key->skipsblanks)
        while (blanks[to_uchar (*s)])
          s++;
      line->keybeg = s;
    }
}

/* A reverse array of N lines with ROOM free struct lines before it (sort's
   temporary area).  Returns END.  The texts are malloc'd copies.  */
static struct line *
mk_lines (char const *const *strs, size_t n, size_t room)
{
  struct line *arr = calloc (room + n + 1, sizeof *arr);
  struct line *end = arr + room + n;
  for (size_t i = 0; i < n; i++)
    {
      size_t len = strlen (strs[i]);
      struct line *l = &end[-1 - (ptrdiff_t) i];
      l->text = malloc (len + 1);
      memcpy (l->text, strs[i], len + 1);
      l->length = len + 1;
      mu_set_keys (l);
    }
  return end;
}

/* One line (not in an array).  */
static struct line
mk_line (char const *s)
{
  struct line l;
  size_t len = strlen (s);
  l.text = malloc (len + 1);
  memcpy (l.text, s, len + 1);
  l.length = len + 1;
  l.keybeg = l.keylim = NULL;
  mu_set_keys (&l);
  return l;
}

/* The texts of the reverse array ending at END, from END[-1] downwards,
   each followed by SEP, in a static buffer.  */
static char const *
rev_join (struct line const *end, size_t n, char sep)
{
  static char buf[1 << 16];
  size_t k = 0;
  for (size_t i = 0; i < n; i++)
    {
      struct line const *l = &end[-1 - (ptrdiff_t) i];
      memcpy (buf + k, l->text, l->length - 1);
      k += l->length - 1;
      buf[k++] = sep;
    }
  buf[k] = '\0';
  return buf;
}

/* Append a key like -kSWORD.SCHAR,EWORD.ECHAR given in sort's internal
   (already decremented) form; SIZE_MAX as in key_init.  Also builds the
   character tables begfield and limfield use.  */
static struct keyfield *
mu_add_key (size_t sword, size_t eword)
{
  struct keyfield k;
  key_init (&k);
  k.sword = sword;
  k.eword = eword;
  inittables ();
  insertkey (&k);
  struct keyfield *p = keylist;
  while (p->next)
    p = p->next;
  return p;
}

/* Number of directory entries in DIR whose names start with "sort"
   (sort's temporary files are DIR/sortXXXXXX).  */
static int
count_temps (char const *dir)
{
  DIR *d = opendir (dir);
  if (!d)
    return -1;
  int n = 0;
  struct dirent *e;
  while ((e = readdir (d)))
    if (strncmp (e->d_name, "sort", 4) == 0)
      n++;
  closedir (d);
  return n;
}

/* Run FN in a grandchild and return its raw wait status, for paths that end
   by a signal or whose exit status and stderr both matter.  */
static int
run_status (void (*fn) (void))
{
  fflush (NULL);
  pid_t p = fork ();
  if (p == 0)
    {
      fn ();
      fflush (NULL);
      UNIT_EXIT (0);
    }
  int w;
  waitpid (p, &w, 0);
  return w;
}

/* Lower RLIMIT_NOFILE (soft limit only, so it can be raised again).  The
   saved limit is put back by restore_nofile, which tests call before they
   end, and at exit, so that a coverage build can still open its .gcda files
   when a test dies through exit().  */
static struct rlimit mu_saved_nofile;
static bool mu_nofile_saved;

static void
restore_nofile (void)
{
  if (mu_nofile_saved)
    setrlimit (RLIMIT_NOFILE, &mu_saved_nofile);
}

static void
set_nofile (rlim_t n)
{
  struct rlimit rl;
  getrlimit (RLIMIT_NOFILE, &rl);
  if (!mu_nofile_saved)
    {
      mu_saved_nofile = rl;
      mu_nofile_saved = true;
      atexit (restore_nofile);
    }
  rl.rlim_cur = n;
  if (setrlimit (RLIMIT_NOFILE, &rl) != 0)
    UNIT_FAIL ("setrlimit: %s", strerror (errno));
}

/* Write "line0\nline1\n...": COUNT lines generated from SEED, each a
   decimal number padded to WIDTH, in a pseudo-random order.  Returns the
   sorted expectation (malloc'd) when EXPECT is non-null.  */
static unsigned long long mu_rng = 88172645463325252ULL;
static unsigned long long
mu_next (void)
{
  mu_rng ^= mu_rng << 13;
  mu_rng ^= mu_rng >> 7;
  mu_rng ^= mu_rng << 17;
  return mu_rng;
}

static int
mu_cmp_str (void const *a, void const *b)
{
  return strcmp (*(char *const *) a, *(char *const *) b);
}

/* Write COUNT random lines of WIDTH digits to PATH; return the bytes of the
   sorted file (what `sort PATH` prints), malloc'd.  */
static char *
gen_random_file (char const *path, size_t count, int width, unsigned long long seed)
{
  mu_rng = seed;
  char **v = malloc (count * sizeof *v);
  FILE *f = fopen (path, "w");
  if (!f)
    UNIT_FAIL ("fopen %s: %s", path, strerror (errno));
  for (size_t i = 0; i < count; i++)
    {
      v[i] = malloc (width + 1);
      snprintf (v[i], width + 1, "%0*llu", width, mu_next () % 1000000000000ULL);
      fprintf (f, "%s\n", v[i]);
    }
  fclose (f);
  qsort (v, count, sizeof *v, mu_cmp_str);
  char *out = malloc (count * (width + 1) + 1);
  size_t k = 0;
  for (size_t i = 0; i < count; i++)
    {
      memcpy (out + k, v[i], width);
      k += width;
      out[k++] = '\n';
      free (v[i]);
    }
  out[k] = '\0';
  free (v);
  return out;
}

/* fopencookie streams whose reads, writes or close fail on demand.  */
struct mu_cookie
{
  char const *data;   /* bytes to read */
  size_t len, pos;
  int read_errno;     /* nonzero: reads fail with it (after the data, if any) */
  int write_errno;    /* nonzero: writes fail with it */
  int close_errno;    /* nonzero: close fails with it */
  int closed;
};

static ssize_t
mu_cookie_read (void *c, char *buf, size_t size)
{
  struct mu_cookie *k = c;
  if (k->pos == k->len && k->read_errno)
    {
      errno = k->read_errno;
      return -1;
    }
  size_t n = k->len - k->pos < size ? k->len - k->pos : size;
  memcpy (buf, k->data + k->pos, n);
  k->pos += n;
  return n;
}

static ssize_t
mu_cookie_write (void *c, char const *buf, size_t size)
{
  struct mu_cookie *k = c;
  if (k->write_errno)
    {
      errno = k->write_errno;
      return -1;
    }
  fwrite (buf, 1, size, stdout);
  return size;
}

static int
mu_cookie_close (void *c)
{
  struct mu_cookie *k = c;
  k->closed++;
  if (k->close_errno)
    {
      errno = k->close_errno;
      return -1;
    }
  return 0;
}

static FILE *
mu_cookie_open (struct mu_cookie *k, char const *mode)
{
  cookie_io_functions_t io = { mu_cookie_read, mu_cookie_write, NULL,
                               mu_cookie_close };
  FILE *f = fopencookie (k, mode, io);
  if (!f)
    UNIT_FAIL ("fopencookie: %s", strerror (errno));
  return f;
}

/* Read a whole file and compare it to EXPECTED.  */
#define CHECK_FILE(path, expected)                                          \
  do { char *f_ = read_file (path); CHECK_STR (f_, expected); free (f_); } while (0)

#endif
