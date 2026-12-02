/* cp-hash.c: hash_init, remember_copied, src_to_dest_lookup, forget_created,
   src_to_dest_hash, src_to_dest_compare, src_to_dest_free.

   malloc and free are interposed (forwarding to glibc's __libc_malloc and
   __libc_free) so that tests can make an allocation fail and can see which
   blocks a function frees.  */
#include "cp-hash.c"
#include "unit.h"

SIGNATURE (hash_init, void, void);
SIGNATURE (remember_copied, char *, char const *, ino_t, dev_t);
SIGNATURE (src_to_dest_lookup, char *, ino_t, dev_t);
SIGNATURE (forget_created, void, ino_t, dev_t);
SIGNATURE (src_to_dest_hash, size_t, void const *, size_t);
SIGNATURE (src_to_dest_compare, bool, void const *, void const *);
SIGNATURE (src_to_dest_free, void, void *);

/* ---- allocation interposition ---- */

extern void *__libc_malloc (size_t);
extern void __libc_free (void *);

/* Successful mallocs left before ONE failing malloc; -1: never fail.  Only
   one allocation fails, so the exit path (and gcov's dump) can allocate.  */
static int malloc_fail_after = -1;
#define TRACK_MAX 65536
static void *mallocs[TRACK_MAX], *frees[TRACK_MAX];
static int n_mallocs, n_frees;
static bool tracking;

void *
malloc (size_t n)
{
  if (malloc_fail_after == 0)
    {
      malloc_fail_after = -1;
      errno = ENOMEM;
      return NULL;
    }
  if (malloc_fail_after > 0)
    malloc_fail_after--;
  void *p = __libc_malloc (n);
  if (tracking && n_mallocs < TRACK_MAX)
    mallocs[n_mallocs++] = p;
  return p;
}

void
free (void *p)
{
  if (tracking && p && n_frees < TRACK_MAX)
    frees[n_frees++] = p;
  __libc_free (p);
}

static void
track (void)
{
  n_mallocs = n_frees = 0;
  tracking = true;
}

static bool
was_freed (void const *p)
{
  for (int i = 0; i < n_frees; i++)
    if (frees[i] == p)
      return true;
  return false;
}

/* The table entry (not just its name) for INO/DEV, or NULL.  */
static struct Src_to_dest *
entry_of (ino_t ino, dev_t dev)
{
  struct Src_to_dest probe = { ino, dev, NULL };
  return hash_lookup (src_to_dest, &probe);
}

/* ---------------- hash_init ---------------- */

TEST (hash_init_creates_empty_table)
{
  CHECK (src_to_dest == NULL);
  hash_init ();
  CHECK (src_to_dest != NULL);
  CHECK_INT (hash_get_n_entries (src_to_dest), 0);
  /* INITIAL_TABLE_SIZE 103 with the default tuning (growth threshold 0.8)
     gives next_prime (103 / 0.8) = 131 buckets */
  CHECK_INT (hash_get_n_buckets (src_to_dest), 131);
  CHECK_INT (hash_get_n_buckets_used (src_to_dest), 0);
  CHECK (hash_table_ok (src_to_dest));
  CHECK (src_to_dest_lookup (0, 0) == NULL);
  CHECK (src_to_dest_lookup (42, 7) == NULL);
}

TEST (hash_init_again_starts_over)
{
  hash_init ();
  Hash_table *first = src_to_dest;
  CHECK (remember_copied ("x", 1, 1) == NULL);
  hash_init ();
  CHECK (src_to_dest != NULL);
  CHECK (src_to_dest != first);
  CHECK_INT (hash_get_n_entries (src_to_dest), 0);
  CHECK (src_to_dest_lookup (1, 1) == NULL);
  CHECK (remember_copied ("y", 1, 1) == NULL);
  CHECK_STR (src_to_dest_lookup (1, 1), "y");
}

TEST (hash_init_installs_cp_callbacks)
{
  hash_init ();
  /* the data freer is src_to_dest_free: freeing the table frees each
     entry's name and the entry itself */
  CHECK (remember_copied ("one", 1, 9) == NULL);
  CHECK (remember_copied ("two", 2, 9) == NULL);
  struct Src_to_dest *e1 = entry_of (1, 9), *e2 = entry_of (2, 9);
  char *n1 = e1->name, *n2 = e2->name;
  track ();
  hash_free (src_to_dest);
  tracking = false;
  CHECK (was_freed (n1) && was_freed (e1));
  CHECK (was_freed (n2) && was_freed (e2));
}

TEST (hash_init_out_of_memory_dies)
{
  capture (stderr, "err");
  malloc_fail_after = 0;
  CHECK_EXITS (EXIT_FAILURE, hash_init ());
  malloc_fail_after = -1;
  CHECK_STR (read_file ("err"), "cp: memory exhausted\n");
  CHECK (src_to_dest == NULL);   /* only the child ran it */
}

/* ---------------- remember_copied ---------------- */

TEST (remember_copied_new_key_returns_null_and_stores_copy)
{
  hash_init ();
  char name[] = "dst/file";
  CHECK (remember_copied (name, 42, 7) == NULL);
  CHECK_INT (hash_get_n_entries (src_to_dest), 1);
  char *stored = src_to_dest_lookup (42, 7);
  CHECK_STR (stored, "dst/file");
  CHECK (stored != name);                /* a private copy */
  name[0] = 'X';
  CHECK_STR (src_to_dest_lookup (42, 7), "dst/file");
  struct Src_to_dest *e = entry_of (42, 7);
  CHECK_INT (e->st_ino, 42);
  CHECK_INT (e->st_dev, 7);
  CHECK (e->name == stored);
}

TEST (remember_copied_existing_key_returns_first_name)
{
  hash_init ();
  CHECK (remember_copied ("first", 5, 3) == NULL);
  char *stored = src_to_dest_lookup (5, 3);
  track ();
  char *r = remember_copied ("second", 5, 3);
  tracking = false;
  CHECK (r == stored);
  CHECK_STR (r, "first");
  CHECK_INT (hash_get_n_entries (src_to_dest), 1);
  CHECK_STR (src_to_dest_lookup (5, 3), "first");
  /* the rejected entry and its name copy are freed, the stored one is not */
  CHECK_INT (n_mallocs, 2);
  CHECK_INT (n_frees, 2);
  CHECK (was_freed (mallocs[0]) && was_freed (mallocs[1]));
  CHECK (!was_freed (stored));
  /* a third time still reports the original */
  CHECK (remember_copied ("third", 5, 3) == stored);
}

TEST (remember_copied_key_is_ino_and_dev)
{
  hash_init ();
  CHECK (remember_copied ("a", 42, 7) == NULL);
  CHECK (remember_copied ("b", 42, 8) == NULL);   /* other device */
  CHECK (remember_copied ("c", 43, 7) == NULL);   /* other inode */
  CHECK_INT (hash_get_n_entries (src_to_dest), 3);
  CHECK_STR (src_to_dest_lookup (42, 7), "a");
  CHECK_STR (src_to_dest_lookup (42, 8), "b");
  CHECK_STR (src_to_dest_lookup (43, 7), "c");
  CHECK (src_to_dest_lookup (43, 8) == NULL);
}

TEST (remember_copied_bucket_collisions)
{
  hash_init ();
  size_t nb = hash_get_n_buckets (src_to_dest);
  CHECK (remember_copied ("p", 3, 1) == NULL);
  CHECK (remember_copied ("q", 3 + nb, 1) == NULL);
  CHECK (remember_copied ("r", 3 + 2 * nb, 1) == NULL);
  CHECK_INT (hash_get_n_buckets_used (src_to_dest), 1);
  CHECK_INT (hash_get_max_bucket_length (src_to_dest), 3);
  CHECK_STR (src_to_dest_lookup (3, 1), "p");
  CHECK_STR (src_to_dest_lookup (3 + nb, 1), "q");
  CHECK_STR (src_to_dest_lookup (3 + 2 * nb, 1), "r");
  CHECK (remember_copied ("dup", 3 + nb, 1) != NULL);
  CHECK_STR (remember_copied ("dup", 3 + nb, 1), "q");
}

TEST (remember_copied_edge_values)
{
  hash_init ();
  CHECK (remember_copied ("", 0, 0) == NULL);
  CHECK_STR (src_to_dest_lookup (0, 0), "");
  ino_t big_ino = (ino_t) -1;
  dev_t big_dev = (dev_t) -1;
  CHECK (remember_copied ("max", big_ino, big_dev) == NULL);
  CHECK_STR (src_to_dest_lookup (big_ino, big_dev), "max");
  CHECK (src_to_dest_lookup (big_ino, 0) == NULL);
  char longname[5000];
  memset (longname, 'n', sizeof longname - 1);
  longname[sizeof longname - 1] = '\0';
  CHECK (remember_copied (longname, 9, 9) == NULL);
  CHECK_STR (src_to_dest_lookup (9, 9), longname);
}

TEST (remember_copied_many_entries_grow_table)
{
  hash_init ();
  char name[32];
  for (int i = 0; i < 5000; i++)
    {
      snprintf (name, sizeof name, "f%d", i);
      CHECK (remember_copied (name, i * 7 + 1, i % 3) == NULL);
    }
  CHECK_INT (hash_get_n_entries (src_to_dest), 5000);
  CHECK (hash_get_n_buckets (src_to_dest) > 131);   /* rehashed */
  CHECK (hash_table_ok (src_to_dest));
  for (int i = 0; i < 5000; i++)
    {
      snprintf (name, sizeof name, "f%d", i);
      CHECK_STR (src_to_dest_lookup (i * 7 + 1, i % 3), name);
      CHECK (src_to_dest_lookup (i * 7 + 1, (i + 1) % 3) == NULL);
    }
}

TEST (remember_copied_out_of_memory_for_entry_dies)
{
  hash_init ();
  capture (stderr, "err");
  malloc_fail_after = 0;     /* xmalloc of the entry fails */
  CHECK_EXITS (EXIT_FAILURE, remember_copied ("x", 1, 1));
  malloc_fail_after = -1;
  CHECK_STR (read_file ("err"), "cp: memory exhausted\n");
  CHECK_INT (hash_get_n_entries (src_to_dest), 0);
}

TEST (remember_copied_hash_insert_failure_dies)
{
  hash_init ();
  size_t nb = hash_get_n_buckets (src_to_dest);
  CHECK (remember_copied ("first", 5, 1) == NULL);
  capture (stderr, "err");
  /* entry and name allocations succeed; the overflow node that
     hash_insert needs for the colliding key does not */
  malloc_fail_after = 2;
  CHECK_EXITS (EXIT_FAILURE, remember_copied ("second", 5 + nb, 1));
  malloc_fail_after = -1;
  CHECK_STR (read_file ("err"), "cp: memory exhausted\n");
}

/* ---------------- src_to_dest_lookup ---------------- */

TEST (src_to_dest_lookup_returns_table_pointer)
{
  hash_init ();
  CHECK (src_to_dest_lookup (1, 2) == NULL);
  CHECK (remember_copied ("n", 1, 2) == NULL);
  char *a = src_to_dest_lookup (1, 2);
  char *b = src_to_dest_lookup (1, 2);
  CHECK (a == b);
  CHECK (a == entry_of (1, 2)->name);
  CHECK (src_to_dest_lookup (2, 1) == NULL);   /* ino/dev not swapped */
  CHECK_INT (hash_get_n_entries (src_to_dest), 1);
}

/* ---------------- forget_created ---------------- */

TEST (forget_created_removes_and_frees)
{
  hash_init ();
  CHECK (remember_copied ("gone", 11, 4) == NULL);
  CHECK (remember_copied ("kept", 12, 4) == NULL);
  struct Src_to_dest *e = entry_of (11, 4);
  char *name = e->name;
  track ();
  forget_created (11, 4);
  tracking = false;
  CHECK_INT (n_frees, 2);
  CHECK (frees[0] == name);
  CHECK (frees[1] == e);
  CHECK (src_to_dest_lookup (11, 4) == NULL);
  CHECK_STR (src_to_dest_lookup (12, 4), "kept");
  CHECK_INT (hash_get_n_entries (src_to_dest), 1);
  /* the key can be remembered afresh */
  CHECK (remember_copied ("again", 11, 4) == NULL);
  CHECK_STR (src_to_dest_lookup (11, 4), "again");
}

TEST (forget_created_absent_key_is_noop)
{
  hash_init ();
  forget_created (1, 1);   /* empty table */
  CHECK (remember_copied ("x", 1, 1) == NULL);
  track ();
  forget_created (1, 2);   /* same inode, other device */
  forget_created (2, 1);
  tracking = false;
  CHECK_INT (n_frees, 0);
  CHECK_STR (src_to_dest_lookup (1, 1), "x");
  CHECK_INT (hash_get_n_entries (src_to_dest), 1);
  forget_created (1, 1);
  forget_created (1, 1);   /* twice */
  CHECK_INT (hash_get_n_entries (src_to_dest), 0);
}

TEST (forget_created_among_collisions)
{
  hash_init ();
  size_t nb = hash_get_n_buckets (src_to_dest);
  CHECK (remember_copied ("p", 3, 1) == NULL);
  CHECK (remember_copied ("q", 3 + nb, 1) == NULL);
  CHECK (remember_copied ("r", 3 + 2 * nb, 1) == NULL);
  forget_created (3 + nb, 1);
  CHECK_STR (src_to_dest_lookup (3, 1), "p");
  CHECK (src_to_dest_lookup (3 + nb, 1) == NULL);
  CHECK_STR (src_to_dest_lookup (3 + 2 * nb, 1), "r");
  forget_created (3, 1);
  CHECK (src_to_dest_lookup (3, 1) == NULL);
  CHECK_STR (src_to_dest_lookup (3 + 2 * nb, 1), "r");
  CHECK_INT (hash_get_n_entries (src_to_dest), 1);
  CHECK (hash_table_ok (src_to_dest));
}

/* ---------------- src_to_dest_hash ---------------- */

TEST (src_to_dest_hash_is_ino_mod_size)
{
  struct Src_to_dest e = { 10, 99, NULL };
  CHECK_INT (src_to_dest_hash (&e, 103), 10);
  e.st_ino = 103;
  CHECK_INT (src_to_dest_hash (&e, 103), 0);
  e.st_ino = 205;
  CHECK_INT (src_to_dest_hash (&e, 103), 102);
  e.st_ino = 0;
  CHECK_INT (src_to_dest_hash (&e, 131), 0);
  e.st_ino = 123456789;
  CHECK_INT (src_to_dest_hash (&e, 1), 0);
  CHECK_INT (src_to_dest_hash (&e, 131), 123456789 % 131);
}

TEST (src_to_dest_hash_ignores_device_and_name)
{
  struct Src_to_dest a = { 77, 1, (char *) "x" }, b = { 77, 2, NULL };
  CHECK_INT (src_to_dest_hash (&a, 131), src_to_dest_hash (&b, 131));
}

TEST (src_to_dest_hash_large_inode_unsigned)
{
  struct Src_to_dest e = { (ino_t) -1, 0, NULL };
  CHECK (src_to_dest_hash (&e, 131) == (size_t) ((uintmax_t) (ino_t) -1 % 131));
  CHECK (src_to_dest_hash (&e, 131) < 131);
  e.st_ino = (ino_t) 1 << 63;
  CHECK (src_to_dest_hash (&e, 1000003) == (size_t) (((uintmax_t) 1 << 63) % 1000003));
}

/* ---------------- src_to_dest_compare ---------------- */

TEST (src_to_dest_compare_keys)
{
  struct Src_to_dest a = { 5, 6, (char *) "a" };
  struct Src_to_dest b = { 5, 6, (char *) "different name" };
  struct Src_to_dest c = { 5, 7, (char *) "a" };
  struct Src_to_dest d = { 4, 6, (char *) "a" };
  struct Src_to_dest z1 = { 0, 0, NULL }, z2 = { 0, 0, NULL };
  CHECK (src_to_dest_compare (&a, &a));
  CHECK (src_to_dest_compare (&a, &b));
  CHECK (src_to_dest_compare (&b, &a));
  CHECK (!src_to_dest_compare (&a, &c));
  CHECK (!src_to_dest_compare (&c, &a));
  CHECK (!src_to_dest_compare (&a, &d));
  CHECK (!src_to_dest_compare (&d, &c));
  CHECK (src_to_dest_compare (&z1, &z2));
  struct Src_to_dest m1 = { (ino_t) -1, (dev_t) -1, NULL };
  struct Src_to_dest m2 = { (ino_t) -1, (dev_t) -1, NULL };
  CHECK (src_to_dest_compare (&m1, &m2));
  m2.st_dev = (dev_t) -2;
  CHECK (!src_to_dest_compare (&m1, &m2));
}

/* ---------------- src_to_dest_free ---------------- */

TEST (src_to_dest_free_frees_name_then_entry)
{
  struct Src_to_dest *e = xmalloc (sizeof *e);
  e->name = xstrdup ("name");
  e->st_ino = 1;
  e->st_dev = 1;
  char *name = e->name;
  track ();
  src_to_dest_free (e);
  tracking = false;
  CHECK_INT (n_frees, 2);
  CHECK (frees[0] == name);
  CHECK (frees[1] == e);
}

TEST (src_to_dest_free_null_name)
{
  struct Src_to_dest *e = xmalloc (sizeof *e);
  e->name = NULL;
  track ();
  src_to_dest_free (e);
  tracking = false;
  CHECK_INT (n_frees, 1);
  CHECK (frees[0] == e);
}
