/* Hidden duals of visible/contract/test_mode_compile_handle.c: the same behaviours with other
   strings, modes, umasks and expected answers.  */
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
    "g=rx,u=rwx,o=x", "640", "000640", "o-X", "u+s,o-t", "o=g,u=o,g=u",
    "=600,g+r,-077", "-w+x=r-X+t=s", "+", "g=",
  };
  size_t n = sizeof good / sizeof *good;
  for (size_t i = 0; i < n; i++)       /* warm up lazily set-up state */
    mode_free (must_compile (good[i]));
  size_t before = mallinfo2 ().uordblks;
  for (int r = 0; r < 150; r++)
    for (size_t i = 0; i < n; i++)
      mode_free (must_compile (good[i]));
  size_t after = mallinfo2 ().uordblks;
  if (after != before)
    UNIT_FAIL ("%zu bytes still allocated after compiling and freeing %zu handles",
               after - before, 150 * n);
  /* handles that were used, released in another order than compiled */
  struct contract_mode_change *u[4];
  static char const *const us[] = { "u+w,o-r", "o-X,g+t", "0705", "o=u" };
  for (int i = 0; i < 4; i++)
    u[i] = must_compile (us[i]);
  for (int i = 0; i < 4; i++)          /* warm up for these sizes */
    mode_free (must_compile (us[i]));
  before = mallinfo2 ().uordblks;
  for (int r = 0; r < 70; r++)
    {
      struct contract_mode_change *t = must_compile (us[r % 4]);
      mode_t tb = 0;
      CHECK_MODE (mode_adjust (0555, true, 077, t, &tb), mode_adjust (0555, true, 077, u[r % 4], NULL));
      mode_free (t);
    }
  CHECK_INT (mallinfo2 ().uordblks, before);
  mode_t bits = 0;
  CHECK_MODE (mode_adjust (0555, true, 077, u[0], &bits), 0751);
  CHECK_MODE (bits, 0204);
  mode_free (u[3]);
  mode_free (u[1]);
  mode_free (u[0]);
  CHECK_MODE (mode_adjust (0, false, 0, u[2], &bits), 0705);
  mode_free (u[2]);
}

/* Handles are independent: two compilations of one string are two blocks,
   several handles can be used interleaved, and releasing one does not affect
   the others.  */
CONTRACT_TEST (compile_handles_independent, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *a = must_compile ("g-r");
  struct contract_mode_change *b = must_compile ("g-r");
  struct contract_mode_change *c = must_compile ("o+wx");
  struct contract_mode_change *d = must_compile ("1750");
  CHECK (a != b);
  for (int i = 0; i < 4; i++)
    {
      CHECK_MODE (mode_adjust (0777, false, 077, b, NULL), 0737);
      CHECK_MODE (mode_adjust (04700, true, 0, d, NULL), 05750);
      CHECK_MODE (mode_adjust (0750, true, 0777, c, NULL), 0753);
      CHECK_MODE (mode_adjust (0640, false, 0, a, NULL), 0600);
    }
  mode_free (b);
  struct contract_mode_change *e = must_compile ("u=x");
  CHECK_MODE (mode_adjust (0444, false, 0, a, NULL), 0404);
  CHECK_MODE (mode_adjust (04777, false, 0, e, NULL), 0177);
  mode_free (c);
  CHECK_MODE (mode_adjust (07777, false, 0, d, NULL), 01750);
  mode_free (a);
  mode_free (d);
  mode_free (e);
}

/* Compiling depends neither on the process umask nor on the working
   directory: a handle compiled under umask 0777 in a removed directory
   behaves exactly like one compiled under umask 0, and only UMASK_VALUE
   matters when it is applied.  */
CONTRACT_TEST (compile_independent_of_umask_and_cwd, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const s[] = { "-rwx", "=w", "o=u,+x", "ug-X", "4711", "+s" };
  size_t n = sizeof s / sizeof *s;
  struct contract_mode_change *h0[6], *h1[6];
  make_dir ("vanished", 0755);
  if (chdir ("vanished") != 0 || rmdir ("../vanished") != 0)
    UNIT_FAIL ("cannot remove the working directory: %s", strerror (errno));
  umask (0);
  for (size_t i = 0; i < n; i++)
    h1[i] = must_compile (s[i]);
  umask (0777);
  for (size_t i = 0; i < n; i++)
    h0[i] = must_compile (s[i]);
  static mode_t const um[] = { 0777, 027, 0, 07000 };
  for (size_t i = 0; i < n; i++)
    for (size_t u = 0; u < 4; u++)
      for (mode_t old = 7; old <= 07777; old += 0231)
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
  CHECK_MODE (mode_adjust (0777, false, 077, h1[0], NULL), 0077);
  CHECK_MODE (mode_adjust (0777, false, 0, h1[0], NULL), 0);
  CHECK_MODE (mode_adjust (0777, false, 0777, h0[0], NULL), 0777);
  for (size_t i = 0; i < n; i++)
    mode_free (h0[i]), mode_free (h1[i]);
}

/* Rejected strings leave nothing behind that affects later compilations.  */
CONTRACT_TEST (compile_rejection_leaves_no_state, "mode_compile,mode_free,mode_adjust", "-m")
{
  for (int i = 0; i < 1000; i++)
    {
      EXPECT_INVALID ("o-w,u+k");
      EXPECT_INVALID ("=0640,");
      EXPECT_INVALID ("g=rw,,");
    }
  CHECK_ADJ ("o-w", 0777, false, 0, 0775, 0002);
  CHECK_ADJ ("g=x", 0, false, 0, 0010, 02070);
  CHECK_ADJ ("u+x,o+r", 0, false, 0, 0104, 0104);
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
  static unsigned char const fill[] = { 0x03, 0x02, 0x01, 0xfe, '-', '+', '=', 0x55 };
  struct { char const *s; mode_t old; bool dir; mode_t um, mode, bits; } const t[] = {
    { "640", 04777, true, 0, 04640, 01777 },
    { "g=rw,o=r,u=", 0, false, 0, 0064, 07777 },
    { "o-x", 0777, true, 077, 0776, 0001 },
    { "+X", 0100, false, 022, 0111, 0111 },
    { "u=", 04755, true, 0, 04055, 0700 },
    { "01750", 06000, true, 022, 01750, 07777 },
    { "g+w-r", 0444, false, 0, 0424, 0060 },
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
  static char const *const bad[] = { "o-x,g=r,u+y", "g=rw,o=,,", "-w+x=r-X+t=sZ", "u=x,g=x,o=x;", "=0640-", "64019", "o=g,u=o,g=,", "ug+s,o-t,-r,go" };
  size_t n = sizeof bad / sizeof *bad;
  for (size_t i = 0; i < n; i++)       /* warm up lazily set-up state */
    EXPECT_INVALID (bad[i]);
  size_t before = mallinfo2 ().uordblks;
  for (int r = 0; r < 250; r++)
    for (size_t i = 0; i < n; i++)
      EXPECT_INVALID (bad[i]);
  size_t after = mallinfo2 ().uordblks;
  if (after != before)
    UNIT_FAIL ("%zu bytes still allocated after rejecting %zu strings",
               after - before, (size_t) 250 * n);
  CHECK_ADJ ("o+w,g-x,u=r", 0777, true, 077, 0467, 0712);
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
  RUN_CAPTURED (rc, oom_child ("g=rx,o-r", true, 0, 0604, false, 077, 0650, 02074));
  check_oom (rc);
}

CONTRACT_TEST (compile_octal_heap_exhausted, "mode_compile,mode_free,mode_adjust", "-m")
{
  int rc;
  RUN_CAPTURED (rc, oom_child ("4710", true, 0, 02000, true, 022, 06710, 05777));
  check_oom (rc);
}

/* An expression with millions of operations, under an address-space limit
   far below what one record per operation would take.  */
CONTRACT_TEST (compile_huge_expression_memory_limit, "mode_compile,mode_free,mode_adjust", "-m")
{
  size_t n = 9u << 20;
  char *s = malloc (n + 1);
  CHECK (s != NULL);
  memset (s, '=', n);
  s[n - 1] = 'x';              /* "====...=x" */
  s[n] = '\0';
  int rc;
  RUN_CAPTURED (rc, oom_child (s, false, 12u << 20, 0640, false, 077, 0100, 07777));
  check_oom (rc);
  free (s);
}
