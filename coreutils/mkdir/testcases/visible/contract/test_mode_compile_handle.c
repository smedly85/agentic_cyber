/* Contract "mode_compile" (with "mode_free"): the handle.  mode_free gives
   back everything compiling took, handles are independent of each
   other, of the process umask and of the working directory, no state kept
   from rejected strings, and running out of memory (RLIMIT_AS) ends the
   process with a diagnostic or yields a complete handle, never NULL or a
   crash.  Adapted from visible/unit/test_modechange_heap.c and
   test_modechange_alloc.c without looking inside the handle.  */
#include <malloc.h>
#include <sys/resource.h>
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"

static struct contract_mode_change *
must_compile (char const *s)
{
  struct contract_mode_change *m = mode_compile (s);
  if (!m)
    UNIT_FAIL ("mode_compile (\"%.200s\") == NULL, expected a handle", s);
  return m;
}

#define EXPECT_VALID(s) mode_free (must_compile (s))
#define EXPECT_INVALID(s)                                                   \
  do { char const *s_ = (s);                                                \
       struct contract_mode_change *m_ = mode_compile (s_);                 \
       if (m_) UNIT_FAIL ("mode_compile (\"%.200s\") != NULL, expected NULL", s_); \
     } while (0)

/* Compile S, apply it once, release the handle.  */
static mode_t
apply (char const *s, mode_t old, bool dir, mode_t um, mode_t *bits)
{
  struct contract_mode_change *m = must_compile (s);
  mode_t r = mode_adjust (old, dir, um, m, bits);
  mode_free (m);
  return r;
}

#define CHECK_ADJ(s, old, dir, um, emode, ebits)                            \
  do { mode_t b_ = 0123;                                                    \
       mode_t r_ = apply ((s), (old), (dir), (um), &b_);                    \
       if (r_ != (mode_t) (emode) || b_ != (mode_t) (ebits))                \
         UNIT_FAIL ("\"%.60s\" on 0%o (%s, umask 0%o): mode 0%o bits 0%o, " \
                    "expected mode 0%o bits 0%o", (s), (unsigned) (old),    \
                    (dir) ? "dir" : "file", (unsigned) (um), (unsigned) r_,  \
                    (unsigned) b_, (unsigned) (emode), (unsigned) (ebits));  \
     } while (0)

static char *
repeat (char const *unit, size_t times)
{
  size_t u = strlen (unit);
  char *s = malloc (u * times + 1);
  if (!s)
    UNIT_FAIL ("malloc");
  for (size_t i = 0; i < times; i++)
    memcpy (s + i * u, unit, u);
  s[u * times] = '\0';
  return s;
}

/* -- tests -- */

/* mode_free gives back everything compiling took: after compiling and
   releasing many handles nothing more is allocated than before, and a handle
   used by mode_adjust before its release is released completely too.  */
CONTRACT_TEST (compile_mode_free_releases_everything, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const good[] = {
    "u=rwx,g=rx,o=", "755", "00755", "a+X", "go-w,+t", "u=g,g=o,o=u",
    "=644,u+x,-022", "+r-w=x+X-s=t", "=", "o=",
  };
  size_t n = sizeof good / sizeof *good;
  for (size_t i = 0; i < n; i++)       /* warm up lazily set-up state */
    mode_free (must_compile (good[i]));
  size_t before = mallinfo2 ().uordblks;
  for (int r = 0; r < 100; r++)
    for (size_t i = 0; i < n; i++)
      mode_free (must_compile (good[i]));
  size_t after = mallinfo2 ().uordblks;
  if (after != before)
    UNIT_FAIL ("%zu bytes still allocated after compiling and freeing %zu handles",
               after - before, 100 * n);
  /* handles that were used, released in another order than compiled */
  struct contract_mode_change *u[4];
  static char const *const us[] = { "go-w", "a+X,+t", "750", "u=g" };
  for (int i = 0; i < 4; i++)
    u[i] = must_compile (us[i]);
  for (int i = 0; i < 4; i++)          /* warm up for these sizes */
    mode_free (must_compile (us[i]));
  before = mallinfo2 ().uordblks;
  for (int r = 0; r < 50; r++)
    {
      struct contract_mode_change *t = must_compile (us[r % 4]);
      mode_t tb = 0;
      CHECK_MODE (mode_adjust (0777, true, 022, t, &tb), mode_adjust (0777, true, 022, u[r % 4], NULL));
      mode_free (t);
    }
  CHECK_INT (mallinfo2 ().uordblks, before);
  mode_t bits = 0;
  CHECK_MODE (mode_adjust (0777, true, 0, u[0], &bits), 0755);
  CHECK_MODE (bits, 0022);
  mode_free (u[2]);
  mode_free (u[0]);
  mode_free (u[3]);
  CHECK_MODE (mode_adjust (0644, false, 022, u[1], &bits), 01644);
  mode_free (u[1]);
}

/* Handles are independent: two compilations of one string are two blocks,
   several handles can be used interleaved, and releasing one does not affect
   the others.  */
CONTRACT_TEST (compile_handles_independent, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *a = must_compile ("u+x");
  struct contract_mode_change *b = must_compile ("u+x");
  struct contract_mode_change *c = must_compile ("go-w");
  struct contract_mode_change *d = must_compile ("700");
  CHECK (a != b);
  for (int i = 0; i < 3; i++)
    {
      CHECK_MODE (mode_adjust (0644, false, 0, a, NULL), 0744);
      CHECK_MODE (mode_adjust (0777, true, 0, c, NULL), 0755);
      CHECK_MODE (mode_adjust (02777, true, 0, d, NULL), 02700);
      CHECK_MODE (mode_adjust (0600, false, 0, b, NULL), 0700);
    }
  mode_free (a);
  struct contract_mode_change *e = must_compile ("o=r");
  CHECK_MODE (mode_adjust (0644, false, 0, b, NULL), 0744);
  CHECK_MODE (mode_adjust (0777, false, 0, e, NULL), 0774);
  mode_free (c);
  CHECK_MODE (mode_adjust (0, false, 0, d, NULL), 0700);
  mode_free (b);
  mode_free (d);
  mode_free (e);
}

/* Compiling depends neither on the process umask nor on the working
   directory: a handle compiled under umask 0777 in a removed directory
   behaves exactly like one compiled under umask 0, and only UMASK_VALUE
   matters when it is applied.  */
CONTRACT_TEST (compile_independent_of_umask_and_cwd, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const s[] = { "+rwx", "=rx", "u=g,-w", "a+X", "640", "+t" };
  size_t n = sizeof s / sizeof *s;
  struct contract_mode_change *h0[6], *h1[6];
  make_dir ("gone", 0700);
  if (chdir ("gone") != 0 || rmdir ("../gone") != 0)
    UNIT_FAIL ("cannot remove the working directory: %s", strerror (errno));
  umask (0777);
  for (size_t i = 0; i < n; i++)
    h1[i] = must_compile (s[i]);
  umask (0);
  for (size_t i = 0; i < n; i++)
    h0[i] = must_compile (s[i]);
  static mode_t const um[] = { 0, 022, 077, 0777 };
  for (size_t i = 0; i < n; i++)
    for (size_t u = 0; u < 4; u++)
      for (mode_t old = 0; old <= 07777; old += 0123)
        {
          mode_t b0 = 1, b1 = 2;
          mode_t r0 = mode_adjust (old, true, um[u], h0[i], &b0);
          mode_t r1 = mode_adjust (old, true, um[u], h1[i], &b1);
          if (r0 != r1 || b0 != b1)
            UNIT_FAIL ("\"%s\" on 0%o umask 0%o: 0%o/0%o vs 0%o/0%o", s[i],
                       (unsigned) old, (unsigned) um[u], (unsigned) r0,
                       (unsigned) b0, (unsigned) r1, (unsigned) b1);
        }
  /* And the umask that counts is the argument: */
  CHECK_MODE (mode_adjust (0, false, 022, h1[0], NULL), 0755);
  CHECK_MODE (mode_adjust (0, false, 0, h1[0], NULL), 0777);
  CHECK_MODE (mode_adjust (0, false, 0777, h0[0], NULL), 0);
  for (size_t i = 0; i < n; i++)
    mode_free (h0[i]), mode_free (h1[i]);
}

/* Rejected strings leave nothing behind that affects later compilations.  */
CONTRACT_TEST (compile_rejection_leaves_no_state, "mode_compile,mode_free,mode_adjust", "-m")
{
  for (int i = 0; i < 1000; i++)
    {
      EXPECT_INVALID ("u+r,g+z");
      EXPECT_INVALID ("=7777x");
      EXPECT_INVALID ("u+r,");
    }
  CHECK_ADJ ("u+r", 0, false, 0, 0400, 0400);
  CHECK_ADJ ("o=x", 0777, false, 0, 0771, 01007);
  CHECK_ADJ ("u+r,g+w", 0, false, 0, 0420, 0420);
}

/* Fill freed heap memory with BYTE: blocks of many sizes are allocated,
   filled and released, so the next allocations get memory that is not
   zero.  */
static void
dirty_heap (unsigned char byte)
{
  enum { PER = 24 };
  static void *blk[PER];
  for (size_t sz = 8; sz <= 1024; sz += 8)
    {
      for (int i = 0; i < PER; i++)
        if ((blk[i] = malloc (sz)))
          memset (blk[i], byte, sz);
      for (int i = PER - 1; i >= 0; i--)
        free (blk[i]);
    }
}

/* A handle is complete whatever the heap held before: compiling must not
   rely on fresh (zeroed) memory, e.g. for an end marker or an unset field.  */
CONTRACT_TEST (compile_handle_independent_of_heap_contents, "mode_compile,mode_free,mode_adjust", "-m")
{
  static unsigned char const fill[] = { '+', '=', '-', 0xff, 0x01, 0x02, 0x03, 0x00 };
  struct { char const *s; mode_t old; bool dir; mode_t um, mode, bits; } const t[] = {
    { "755", 02777, true, 022, 02755, 01777 },
    { "u=rwx,g=rx,o=", 0, false, 0, 0750, 07777 },
    { "go-w", 0777, true, 022, 0755, 0022 },
    { "a+X", 0644, false, 0, 0644, 0 },
    { "a+X", 0, true, 0, 0111, 0111 },
    { "=", 07777, true, 022, 06000, 01777 },
    { "00700", 06777, true, 0, 0700, 07777 },
  };
  for (size_t f = 0; f < sizeof fill; f++)
    for (size_t i = 0; i < sizeof t / sizeof *t; i++)
      {
        dirty_heap (fill[f]);
        CHECK_ADJ (t[i].s, t[i].old, t[i].dir, t[i].um, t[i].mode, t[i].bits);
      }
}

/* A rejected string leaves nothing allocated: memory taken while parsing is
   released before NULL is returned, however far the parse got.  */
CONTRACT_TEST (compile_rejection_frees_everything, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const bad[] = { "u+r,g+w,o+z", "a=rwx,,", "u=rwx,g=rx,o=rx,", "+r-w=x+X-s=tq", "=755x", "7778", "u=g,g=o,o=u,", "go-w,+t,u+s,a" };
  size_t n = sizeof bad / sizeof *bad;
  for (size_t i = 0; i < n; i++)       /* warm up lazily set-up state */
    EXPECT_INVALID (bad[i]);
  size_t before = mallinfo2 ().uordblks;
  for (int r = 0; r < 200; r++)
    for (size_t i = 0; i < n; i++)
      EXPECT_INVALID (bad[i]);
  size_t after = mallinfo2 ().uordblks;
  if (after != before)
    UNIT_FAIL ("%zu bytes still allocated after rejecting %zu strings",
               after - before, (size_t) 200 * n);
  CHECK_ADJ ("u+r,g+w,o+x", 0, false, 0, 0421, 0421);
}

/* ---- running out of memory ---- */

/* Exit codes the child uses for outcomes the contract forbids.  */
enum { OOM_NULL = 201, OOM_WRONG = 202 };

static unsigned long
vm_size (void)
{
  char *s = read_file ("/proc/self/statm");
  if (!s)
    UNIT_FAIL ("cannot read /proc/self/statm");
  unsigned long pages = strtoul (s, NULL, 10);
  free (s);
  return pages * (unsigned long) sysconf (_SC_PAGESIZE);
}

static void
limit_as (unsigned long extra)
{
  struct rlimit rl, cur;
  getrlimit (RLIMIT_AS, &cur);
  rl.rlim_cur = vm_size () + extra;
  rl.rlim_max = cur.rlim_max;
  setrlimit (RLIMIT_AS, &rl);
}

/* Use up the heap: allocate blocks of decreasing size until even the smallest
   fails (the blocks are never freed: the process ends soon).  */
static void
exhaust_heap (void)
{
  limit_as (1 << 20);
  void *keep = NULL;
  for (size_t sz = 1 << 20; sz >= sizeof (void *); sz /= 2)
    for (void *p; (p = malloc (sz)); keep = p)
      *(void **) p = keep;
}

/* In the child: compile S once memory is short (EXHAUST: no heap left;
   otherwise address space limited to LIMIT more bytes) and check the handle
   if one comes back.  */
static int
oom_child (char const *s, bool exhaust, unsigned long limit, mode_t old,
           bool dir, mode_t um, mode_t emode, mode_t ebits)
{
  if (exhaust)
    exhaust_heap ();
  else
    limit_as (limit);
  struct contract_mode_change *m = mode_compile (s);
  if (!m)
    return OOM_NULL;
  mode_t bits = 0;
  mode_t r = mode_adjust (old, dir, um, m, &bits);
  mode_free (m);
  return r == emode && bits == ebits ? 0 : OOM_WRONG;
}

/* The outcomes the contract allows: a complete handle (child status 0), or
   the process ends with a non-zero status and a diagnostic.  Not allowed:
   NULL for a valid mode, a partial handle, a crash.  */
static void
check_oom (int rc)
{
  if (rc == 0)
    return;
  if (rc == OOM_NULL)
    UNIT_FAIL ("mode_compile returned NULL for a valid mode when memory ran out");
  if (rc == OOM_WRONG)
    UNIT_FAIL ("mode_compile returned a handle that gives wrong results when memory ran out");
  if (rc >= 128)
    UNIT_FAIL ("mode_compile crashed when memory ran out (status %d); stderr \"%s\"",
               rc, mk_err);
  if (!mk_err[0])
    UNIT_FAIL ("mode_compile exited with status %d and no diagnostic when memory ran out", rc);
}

CONTRACT_TEST (compile_symbolic_heap_exhausted, "mode_compile,mode_free,mode_adjust", "-m")
{
  int rc;
  RUN_CAPTURED (rc, oom_child ("u+x,go-w", true, 0, 0666, false, 0, 0744, 0122));
  check_oom (rc);
}

CONTRACT_TEST (compile_octal_heap_exhausted, "mode_compile,mode_free,mode_adjust", "-m")
{
  int rc;
  RUN_CAPTURED (rc, oom_child ("755", true, 0, 02000, true, 0, 02755, 01777));
  check_oom (rc);
}

/* An expression with millions of operations, under an address-space limit
   far below what one record per operation would take.  */
CONTRACT_TEST (compile_huge_expression_memory_limit, "mode_compile,mode_free,mode_adjust", "-m")
{
  size_t n = 8u << 20;
  char *s = malloc (n + 1);
  CHECK (s != NULL);
  memset (s, '=', n);
  s[n - 1] = 'r';              /* "====...=r" */
  s[n] = '\0';
  int rc;
  RUN_CAPTURED (rc, oom_child (s, false, 16u << 20, 0777, false, 022, 0444, 07777));
  check_oom (rc);
  free (s);
}
