/* Contract "mode_adjust" (with "mode_compile"): properties of the function
   itself.  The documented example table, mkdir's starting point (0777, a
   directory) under the umasks the lineage exercises, file-type bits in the old
   mode, a null pmode_bits, purity (no file system calls, no output, process
   umask and working directory untouched), the umask argument rather than the
   process umask, and handles unchanged by use.  */
#include "contract.h"
#include "contract_unit.h"
#include "contract_util.h"
#include "contract_fault.h"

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

/* Apply the compiled M (from string S) and compare mode and affected bits;
   the bits output starts out as garbage so that it must be written.  */
#define CHECK_RAW(s, m, old, dir, um, emode, ebits)                         \
  do { mode_t b_ = 0123;                                                    \
       mode_t r_ = mode_adjust ((old), (dir), (um), (m), &b_);              \
       if (r_ != (mode_t) (emode) || b_ != (mode_t) (ebits))                \
         UNIT_FAIL ("\"%.60s\" on 0%o (%s, umask 0%o): mode 0%o bits 0%o, " \
                    "expected mode 0%o bits 0%o", (s), (unsigned) (old),    \
                    (dir) ? "dir" : "file", (unsigned) (um), (unsigned) r_,  \
                    (unsigned) b_, (unsigned) (emode), (unsigned) (ebits));  \
     } while (0)

/* Compile S, check one application, release the handle.  */
#define CHECK_ADJ(s, old, dir, um, emode, ebits)                            \
  do { struct contract_mode_change *h_ = must_compile (s);                  \
       CHECK_RAW ((s), h_, (old), (dir), (um), (emode), (ebits));           \
       mode_free (h_); } while (0)

enum { F = 0, D = 1 };
struct row { char const *s; mode_t old; bool dir; mode_t um; mode_t mode, bits; };

static void
check_rows (struct row const *t, size_t n)
{
  for (size_t i = 0; i < n; i++)
    CHECK_ADJ (t[i].s, t[i].old, t[i].dir, t[i].um, t[i].mode, t[i].bits);
}
#define ROWS(t) check_rows (t, sizeof t / sizeof *t)

/* -- tests -- */

/* The example table of mode_adjust.md: a directory, old mode 0777, umask 022
   (what mkdir -m computes before creating the directory).  */
CONTRACT_TEST (adjust_documented_examples, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "700", 0777, D, 022, 0700, 01777 },
    { "go-w", 0777, D, 022, 0755, 0022 },
    { "-w", 0777, D, 022, 0577, 0200 },
    { "=rx", 0777, D, 022, 0555, 01777 },
    { "g+s", 0777, D, 022, 02777, 02000 },
    { "+t", 0777, D, 022, 01777, 01000 },
    { "a=X", 0777, D, 022, 0111, 01777 },
    { "u=rw,g=u", 0777, D, 022, 0667, 0770 },
  };
  ROWS (t);
}

/* mkdir's use: mode_adjust (0777, true, umask, ...) for the umasks the
   lineage exercises (0000, 0022, 0077).  Each row gives the result and the
   affected bits for umask 0, 022 and 077.  */
CONTRACT_TEST (adjust_mkdir_starting_point, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct { char const *s; mode_t r[3], b[3]; } const t[] = {
    { "755", { 0755, 0755, 0755 }, { 01777, 01777, 01777 } },
    { "1777", { 01777, 01777, 01777 }, { 01777, 01777, 01777 } },
    { "02755", { 02755, 02755, 02755 }, { 07777, 07777, 07777 } },
    { "u=rwx,go=", { 0700, 0700, 0700 }, { 01777, 01777, 01777 } },
    { "o=", { 0770, 0770, 0770 }, { 01007, 01007, 01007 } },
    { "=", { 0, 0, 0 }, { 01777, 01777, 01777 } },
    { "a=rwx,+t", { 01777, 01777, 01777 }, { 01777, 01777, 01777 } },
    { "+t", { 01777, 01777, 01777 }, { 01000, 01000, 01000 } },
    { "a+t", { 01777, 01777, 01777 }, { 01000, 01000, 01000 } },
    { "=rwx", { 0777, 0755, 0700 }, { 01777, 01777, 01777 } },
    { "-w", { 0555, 0577, 0577 }, { 0222, 0200, 0200 } },
    { "+s", { 06777, 06777, 06777 }, { 06000, 06000, 06000 } },
    { "g=u,o-rwx", { 0770, 0770, 0770 }, { 077, 077, 077 } },
    { "=X", { 0111, 0111, 0100 }, { 01777, 01777, 01777 } },
  };
  static mode_t const um[3] = { 0, 022, 077 };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    for (int u = 0; u < 3; u++)
      CHECK_ADJ (t[i].s, 0777, true, um[u], t[i].r[u], t[i].b[u]);
}

/* File-type bits in OLDMODE are ignored and never appear in the result.  */
CONTRACT_TEST (adjust_ignores_file_type_bits, "mode_compile,mode_free,mode_adjust", "-m")
{
  static mode_t const types[] = { S_IFDIR, S_IFREG, S_IFLNK, S_IFIFO, S_IFCHR,
                                  S_IFBLK, S_IFSOCK };
  static char const *const s[] = { "u+s", "a-w", "o+t", "u+r", "=X", "755",
                                   "00700", "g=u" };
  for (size_t i = 0; i < sizeof s / sizeof *s; i++)
    {
      struct contract_mode_change *m = must_compile (s[i]);
      for (mode_t old = 0; old <= 07777; old += 017)
        for (int dir = 0; dir <= 1; dir++)
          {
            mode_t eb = 0, gb = 0;
            mode_t e = mode_adjust (old, dir, 022, m, &eb);
            for (size_t k = 0; k < sizeof types / sizeof *types; k++)
              {
                mode_t g = mode_adjust (old | types[k], dir, 022, m, &gb);
                if (g != e || gb != eb || (g & ~(mode_t) 07777))
                  UNIT_FAIL ("\"%s\" on 0%o|type 0%o: 0%o/0%o, without type 0%o/0%o",
                             s[i], (unsigned) old, (unsigned) types[k],
                             (unsigned) g, (unsigned) gb, (unsigned) e, (unsigned) eb);
              }
          }
      mode_free (m);
    }
  CHECK_ADJ ("u+s", S_IFDIR | 0755, true, 0, 04755, 04000);
  CHECK_ADJ ("o+t", S_IFIFO | 0644, false, 0, 01644, 01000);
}

/* A null PMODE_BITS is allowed and does not change the result.  */
CONTRACT_TEST (adjust_null_affected_bits_pointer, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const s[] = { "u=rwx,go=rx", "-w", "2755", "a+X,o-t", "=" };
  for (size_t i = 0; i < sizeof s / sizeof *s; i++)
    {
      struct contract_mode_change *m = must_compile (s[i]);
      for (mode_t old = 0; old <= 07777; old += 0111)
        {
          mode_t b;
          if (mode_adjust (old, true, 022, m, NULL) != mode_adjust (old, true, 022, m, &b)
              || mode_adjust (old, false, 077, m, NULL) != mode_adjust (old, false, 077, m, &b))
            UNIT_FAIL ("\"%s\" on 0%o: result differs with a null pmode_bits", s[i],
                       (unsigned) old);
        }
      mode_free (m);
    }
  struct contract_mode_change *m = must_compile ("u=rwx,go=rx");
  CHECK_MODE (mode_adjust (0, false, 0, m, NULL), 0755);
  CHECK_MODE (mode_adjust (07777, true, 0, m, NULL), 06755);
  mode_free (m);
}

/* mode_adjust is pure: no directory creation or mode change, no output, the
   process umask and the working directory untouched.  */
static int
pure_child (void)
{
  static char const *const s[] = { "u+x", "755", "=rwx", "go=u", "+t", "a=X" };
  struct contract_mode_change *m[6];
  for (int i = 0; i < 6; i++)
    m[i] = mode_compile (s[i]);
  umask (0123);
  int mk = contract_calls_mkdir, ch = contract_calls_chmod;
  mode_t acc = 0, bits;
  for (int i = 0; i < 6; i++)
    for (mode_t old = 0; old <= 07777; old += 07)
      acc ^= mode_adjust (old, old & 1, old & 0777, m[i], (old & 2) ? &bits : NULL);
  if (contract_calls_mkdir != mk || contract_calls_chmod != ch)
    return 10;
  if (umask (0) != 0123)
    return 11;
  return acc == (mode_t) -1 ? 12 : 0;
}

CONTRACT_TEST (adjust_is_pure, "mode_compile,mode_adjust", "-m")
{
  int rc;
  RUN_CAPTURED (rc, pure_child ());
  if (rc == 10)
    UNIT_FAIL ("mode_adjust created a directory or changed a mode");
  if (rc == 11)
    UNIT_FAIL ("mode_adjust changed the process umask");
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_INT (count_entries ("."), 0);
}

/* UMASK_VALUE, not the process umask, filters who-less operations.  */
CONTRACT_TEST (adjust_uses_umask_argument, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *m = must_compile ("+rwx");
  umask (0777);
  CHECK_MODE (mode_adjust (0, false, 0, m, NULL), 0777);
  CHECK_MODE (mode_adjust (0, false, 022, m, NULL), 0755);
  umask (0);
  CHECK_MODE (mode_adjust (0, false, 0777, m, NULL), 0);
  CHECK_MODE (mode_adjust (0, false, 077, m, NULL), 0700);
  mode_free (m);
}

/* Applying a handle does not change it: the same results in any order, any
   number of times.  */
CONTRACT_TEST (adjust_handle_unchanged_by_use, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *m = must_compile ("u+x,g=u,o-rwx,+X");
  for (int i = 0; i < 5; i++)
    {
      mode_t bits = 0;
      CHECK_MODE (mode_adjust (0640, false, 022, m, &bits), 0771);
      CHECK_MODE (bits, 02070 | 0100 | 0007 | 0111);
      CHECK_MODE (mode_adjust (0600, true, 022, m, &bits), 0771);
      CHECK_MODE (mode_adjust (0, false, 0, m, &bits), 0111);
      CHECK_MODE (mode_adjust (02000, true, 0777, m, &bits), 02110);
    }
  mode_free (m);
}
