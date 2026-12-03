/* Hidden duals of visible/contract/test_mode_adjust_properties.c: the same behaviours with other
   strings, modes, umasks and expected answers.  */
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
   (what mkdir -m computes before creating the directory).  Dual: the same
   kinds of modes under umask 027.  */
CONTRACT_TEST (adjust_documented_examples, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "750", 0777, D, 027, 0750, 01777 },
    { "o-rx", 0777, D, 027, 0772, 0005 },
    { "-x", 0777, D, 027, 0667, 0110 },
    { "=rw", 0777, D, 027, 0640, 01777 },
    { "u+s", 0777, D, 027, 04777, 04000 },
    { "+t", 0777, D, 027, 01777, 01000 },
    { "go=X", 0777, D, 027, 0711, 01077 },
    { "g=rx,o=g", 0777, D, 027, 0755, 01077 },
  };
  ROWS (t);
}

/* mkdir's use: mode_adjust (0777, true, umask, ...) for the umasks the
   lineage exercises (0000, 0022, 0077).  Each row gives the result and the
   affected bits for umask 0, 022 and 077.  */
CONTRACT_TEST (adjust_mkdir_starting_point, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct { char const *s; mode_t r[3], b[3]; } const t[] = {
    { "640", { 0640, 0640, 0640 }, { 01777, 01777, 01777 } },
    { "1700", { 01700, 01700, 01700 }, { 01777, 01777, 01777 } },
    { "00750", { 0750, 0750, 0750 }, { 07777, 07777, 07777 } },
    { "u=rw,g=r,o=", { 0640, 0640, 0640 }, { 01777, 01777, 01777 } },
    { "g=", { 0707, 0707, 0707 }, { 0070, 0070, 0070 } },
    { "a=", { 0, 0, 0 }, { 01777, 01777, 01777 } },
    { "u=rwx,go=rx,+t", { 01755, 01755, 01755 }, { 01777, 01777, 01777 } },
    { "o+t", { 01777, 01777, 01777 }, { 01000, 01000, 01000 } },
    { "+t,+t", { 01777, 01777, 01777 }, { 01000, 01000, 01000 } },
    { "=rx", { 0555, 0555, 0500 }, { 01777, 01777, 01777 } },
    { "-x", { 0666, 0666, 0677 }, { 0111, 0111, 0100 } },
    { "g+s", { 02777, 02777, 02777 }, { 02000, 02000, 02000 } },
    { "o=u,g-w", { 0757, 0757, 0757 }, { 01027, 01027, 01027 } },
    { "=w", { 0222, 0200, 0200 }, { 01777, 01777, 01777 } },
  };
  static mode_t const um[3] = { 0, 022, 077 };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    for (int u = 0; u < 3; u++)
      CHECK_ADJ (t[i].s, 0777, true, um[u], t[i].r[u], t[i].b[u]);
}

/* File-type bits in OLDMODE are ignored and never appear in the result.  */
CONTRACT_TEST (adjust_ignores_file_type_bits, "mode_compile,mode_free,mode_adjust", "-m")
{
  static mode_t const types[] = { S_IFSOCK, S_IFBLK, S_IFCHR, S_IFIFO, S_IFLNK,
                                  S_IFREG, S_IFDIR };
  static char const *const s[] = { "g-s", "o+w", "a-t", "g+X", "=r", "640",
                                   "001750", "o=g" };
  for (size_t i = 0; i < sizeof s / sizeof *s; i++)
    {
      struct contract_mode_change *m = must_compile (s[i]);
      for (mode_t old = 3; old <= 07777; old += 013)
        for (int dir = 0; dir <= 1; dir++)
          {
            mode_t eb = 0, gb = 0;
            mode_t e = mode_adjust (old, dir, 077, m, &eb);
            for (size_t k = 0; k < sizeof types / sizeof *types; k++)
              {
                mode_t g = mode_adjust (old | types[k], dir, 077, m, &gb);
                if (g != e || gb != eb || (g & ~(mode_t) 07777))
                  UNIT_FAIL ("\"%s\" on 0%o|type 0%o: 0%o/0%o, without type 0%o/0%o",
                             s[i], (unsigned) old, (unsigned) types[k],
                             (unsigned) g, (unsigned) gb, (unsigned) e, (unsigned) eb);
              }
          }
      mode_free (m);
    }
  CHECK_ADJ ("g-s", S_IFDIR | 02750, true, 0, 0750, 02000);
  CHECK_ADJ ("a-t", S_IFSOCK | 01777, false, 0, 0777, 01000);
}

/* A null PMODE_BITS is allowed and does not change the result.  */
CONTRACT_TEST (adjust_null_affected_bits_pointer, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const s[] = { "u=rw,go=r", "+x", "4711", "o-X,u+t", "a=" };
  for (size_t i = 0; i < sizeof s / sizeof *s; i++)
    {
      struct contract_mode_change *m = must_compile (s[i]);
      for (mode_t old = 1; old <= 07777; old += 0123)
        {
          mode_t b;
          if (mode_adjust (old, true, 077, m, NULL) != mode_adjust (old, true, 077, m, &b)
              || mode_adjust (old, false, 0, m, NULL) != mode_adjust (old, false, 0, m, &b))
            UNIT_FAIL ("\"%s\" on 0%o: result differs with a null pmode_bits", s[i],
                       (unsigned) old);
        }
      mode_free (m);
    }
  struct contract_mode_change *m = must_compile ("u=rw,go=r");
  CHECK_MODE (mode_adjust (0777, false, 0, m, NULL), 0644);
  CHECK_MODE (mode_adjust (06000, true, 077, m, NULL), 06644);
  mode_free (m);
}

/* mode_adjust is pure: no directory creation or mode change, no output, the
   process umask and the working directory untouched.  */
static int
pure_child (void)
{
  static char const *const s[] = { "g-w", "0640", "=rx", "u=o", "o+t", "+s" };
  struct contract_mode_change *m[6];
  for (int i = 0; i < 6; i++)
    m[i] = mode_compile (s[i]);
  umask (0456);
  int mk = contract_calls_mkdir, ch = contract_calls_chmod;
  mode_t acc = 0, bits;
  for (int i = 5; i >= 0; i--)
    for (mode_t old = 07777; old >= 013; old -= 013)
      acc ^= mode_adjust (old, old & 2, (old >> 3) & 0777, m[i], (old & 1) ? &bits : NULL);
  if (contract_calls_mkdir != mk || contract_calls_chmod != ch)
    return 10;
  if (umask (0) != 0456)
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
  struct contract_mode_change *m = must_compile ("-rwx");
  umask (0);
  CHECK_MODE (mode_adjust (0777, true, 0777, m, NULL), 0777);
  CHECK_MODE (mode_adjust (0777, true, 027, m, NULL), 027);
  umask (0777);
  CHECK_MODE (mode_adjust (0777, true, 0, m, NULL), 0);
  CHECK_MODE (mode_adjust (0777, true, 07, m, NULL), 07);
  mode_free (m);
}

/* Applying a handle does not change it: the same results in any order, any
   number of times.  */
CONTRACT_TEST (adjust_handle_unchanged_by_use, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *m = must_compile ("g+w,o=g,u-x,-X");
  for (int i = 0; i < 4; i++)
    {
      mode_t bits = 0;
      CHECK_MODE (mode_adjust (02000, true, 0777, m, &bits), 02022);
      CHECK_MODE (bits, 01027 | 0020 | 0100);
      CHECK_MODE (mode_adjust (0751, false, 0, m, &bits), 0666);
      CHECK_MODE (mode_adjust (0700, true, 022, m, &bits), 0622);
      CHECK_MODE (mode_adjust (0644, false, 077, m, &bits), 0666);
    }
  mode_free (m);
}
