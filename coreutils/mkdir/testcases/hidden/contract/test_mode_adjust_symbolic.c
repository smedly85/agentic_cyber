/* Hidden duals of visible/contract/test_mode_adjust_symbolic.c: the same behaviours with other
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

/* With who letters, + sets, - clears and = replaces the selected bits; the
   umask plays no part; affected bits are the value (+, -) or the who mask (=),
   and count even when nothing changed.  */
CONTRACT_TEST (adjust_who_qualified_operations, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "g+x", 0600, F, 077, 0610, 0010 },
    { "o+w", 0640, F, 0777, 0642, 0002 },
    { "u-w", 0640, F, 0, 0440, 0200 },
    { "a+rw", 0, F, 0777, 0666, 0666 },
    { "a-rw", 0777, F, 0, 0111, 0666 },
    { "g=rx", 0777, F, 0, 0757, 02070 },
    { "u=", 0777, F, 0, 0077, 04700 },
    { "o=w", 0, F, 0, 0002, 01007 },
    { "go=x", 07777, F, 0, 04711, 03077 },
    { "ugo=", 0755, F, 022, 0, 07777 },
    { "g-r", 0600, F, 0, 0600, 0040 },
    { "o+x", 0001, F, 0, 0001, 0001 },
    { "ug-x", 0777, D, 077, 0667, 0110 },
    { "o+rwx", 0700, D, 0777, 0707, 0007 },
  };
  ROWS (t);
}

/* Without who letters the value is restricted to the bits not in the umask,
   for +, - and = alike; = still replaces every bit.  */
CONTRACT_TEST (adjust_whoness_filtered_by_umask, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "+r", 0200, F, 022, 0644, 0444 },
    { "+r", 0200, F, 027, 0640, 0440 },
    { "+w", 0555, F, 077, 0755, 0200 },
    { "-x", 0777, F, 022, 0666, 0111 },
    { "-w", 0222, F, 0777, 0222, 0 },
    { "=x", 0777, F, 077, 0100, 07777 },
    { "=rx", 06777, F, 027, 0550, 07777 },
    { "=rw", 0, F, 0, 0666, 07777 },
    { "=", 0644, F, 0777, 0, 07777 },
    { "+wx", 0, F, 0, 0333, 0333 },
    { "+wx", 0, F, 0333, 0, 0 },
    { "=rx", 0, D, 022, 0555, 01777 },
    { "-rw", 0777, D, 077, 0177, 0600 },
  };
  ROWS (t);
}

/* Set-ID and sticky bits in the umask filter who-less s and t too, but not
   who-qualified ones.  */
CONTRACT_TEST (adjust_umask_special_bits, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "+s", 0700, F, 077, 06700, 06000 },
    { "+s", 0700, F, 02000, 04700, 04000 },
    { "+s", 0700, F, 06077, 0700, 0 },
    { "+t", 0700, D, 077, 01700, 01000 },
    { "+t", 0700, D, 01077, 0700, 0 },
    { "=st", 0777, F, 07000, 0, 07777 },
    { "ug+s,o+t", 0, F, 07777, 07000, 07000 },
    { "+ts", 0, D, 07777, 0, 0 },
  };
  ROWS (t);
}

/* s means set-user-ID for u and set-group-ID for g, nothing for o; t means
   sticky for o (and a, or no who), nothing for u and g.  */
CONTRACT_TEST (adjust_s_and_t_per_class, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "u+s", 0700, F, 077, 04700, 04000 },
    { "g+s", 0710, F, 077, 02710, 02000 },
    { "o+s", 0700, F, 0, 0700, 0 },
    { "gu+s", 0700, F, 0, 06700, 06000 },
    { "a+s", 0700, F, 077, 06700, 06000 },
    { "u-t", 01700, F, 0, 01700, 0 },
    { "g-t", 01700, F, 0, 01700, 0 },
    { "o-t", 01700, F, 0, 0700, 01000 },
    { "a-t", 01700, F, 0, 0700, 01000 },
    { "a+st", 0700, F, 0, 07700, 07000 },
    { "g-s", 07700, F, 0, 05700, 02000 },
    { "o+t", 06700, F, 0, 07700, 01000 },
    { "u+s", 0700, D, 077, 04700, 04000 },
    { "g-s", 02750, D, 0, 0750, 02000 },
    { "o+t", 0755, D, 077, 01755, 01000 },
    { "+t", 0700, D, 077, 01700, 01000 },
  };
  ROWS (t);
}

/* On a directory, an operation that does not name a set-ID bit (s within its
   who mask, or s with no who) leaves it alone, and does not count it as
   affected; on a file = clears it like any other bit.  */
CONTRACT_TEST (adjust_dir_setid_kept_unless_named, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "g=", 02775, D, 0, 02705, 00070 },
    { "g=", 02775, F, 0, 00705, 02070 },
    { "g=s", 02775, D, 0, 02705, 02070 },
    { "g=s", 00775, D, 0, 02705, 02070 },
    { "u=rx", 04755, D, 0, 04555, 00700 },
    { "ug=", 06750, D, 0, 06000, 00770 },
    { "ug=", 06750, F, 0, 0, 06770 },
    { "=rx", 06777, D, 077, 06500, 01777 },
    { "=", 04755, D, 0, 04000, 01777 },
    { "ug=rwx", 02000, D, 0, 02770, 00770 },
    { "ug=rwxs", 0, D, 0, 06770, 06770 },
    { "g=rxs", 02000, D, 0, 02050, 02070 },
    { "u=rw,g=r,o=r", 06000, D, 0, 06644, 01777 },
    { "u=rw,g=r,o=r", 06000, F, 0, 0644, 07777 },
    { "=s", 06777, D, 0, 06000, 07777 },
    { "u=s", 06777, D, 0, 06077, 04700 },
    { "a-r", 06777, D, 0, 06333, 0444 },
    { "o=", 04000, D, 0, 04000, 01007 },
    { "u=g", 04750, D, 0, 04550, 00700 },
    { "u=o", 04705, D, 0, 04505, 00700 },
  };
  ROWS (t);
}

/* X is x when the file is a directory or some execute bit is set in the mode
   as it stands at that operation; otherwise nothing.  */
CONTRACT_TEST (adjust_capital_x, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "+X", 0600, F, 077, 0600, 0 },
    { "+X", 0610, F, 077, 0710, 0100 },
    { "+X", 0600, D, 077, 0700, 0100 },
    { "+X", 0, D, 0, 0111, 0111 },
    { "o+X", 0010, F, 0, 0011, 0001 },
    { "u+X", 0010, F, 0, 0110, 0100 },
    { "go-X", 0711, F, 0, 0700, 0011 },
    { "go-X", 0600, F, 0, 0600, 0 },
    { "go-X", 0600, D, 0, 0600, 0011 },
    { "=X", 0700, F, 022, 0111, 07777 },
    { "=X", 0666, F, 022, 0, 07777 },
    { "g=X", 0600, F, 0, 0600, 02070 },
    { "a+wX", 0400, F, 0, 0622, 0222 },
    { "a+wX", 0401, F, 0, 0733, 0333 },
    { "a+wX", 0400, D, 0, 0733, 0333 },
    { "o-x,a+X", 0001, F, 0, 0, 0001 },
    { "g+x,a+X", 0, F, 0, 0111, 0111 },
    { "o+x+X", 0, F, 0, 0001, 0001 },
    { "a=w+X", 0100, F, 0, 0222, 07777 },
    { "go=X", 0700, D, 077, 0711, 01077 },
  };
  ROWS (t);
}

/* Copy operands take the source class's r, w, x from the mode as it stands
   (never special bits) and apply them to the selected classes.  */
CONTRACT_TEST (adjust_copy_operands, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "o=g", 0750, F, 0, 0755, 01007 },
    { "o=g", 01750, F, 0, 0755, 01007 },
    { "u=g", 0570, F, 0, 0770, 04700 },
    { "g=o", 0703, F, 0, 0733, 02070 },
    { "ug-o", 0777, F, 0, 0007, 0770 },
    { "ug+o", 0005, F, 0, 0555, 0550 },
    { "+u", 0700, F, 077, 0700, 0700 },
    { "=u", 0500, F, 022, 0555, 07777 },
    { "g=r,o=g", 0777, F, 0, 0744, 03077 },
    { "o=g", 02050, F, 0, 02055, 01007 },
    { "a=g", 07050, F, 0, 0555, 07777 },
    { "g=g", 0456, F, 0, 0456, 02070 },
    { "g-g", 0777, F, 0, 0707, 0070 },
    { "o=g,g=u,u=o", 0124, F, 0, 0212, 07777 },
    { "g=u", 0705, D, 0, 0775, 00070 },
    { "o=rx,u=o", 0777, D, 077, 0575, 01707 },
  };
  ROWS (t);
}

/* Operations apply left to right, each to the mode the previous ones made.  */
CONTRACT_TEST (adjust_left_to_right, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "g=rwx,g-x", 0, F, 0, 0060, 02070 },
    { "g-x,g=rwx", 0, F, 0, 0070, 02070 },
    { "a=,g+w,o=g,u=o", 0777, F, 0, 0222, 07777 },
    { "=600,g+r,-077", 0, F, 0, 0600, 07777 },
    { "-w,+w,-w", 0777, F, 077, 0577, 0200 },
    { "u=,+x", 0777, D, 022, 0177, 0711 },
    { "g+w,uo=g", 0040, F, 0, 0666, 05727 },
    { "u=s,u=", 0, D, 0, 04000, 04700 },      /* the set-user-ID bit u=s named survives u= */
  };
  ROWS (t);
}

/* Operations with no permissions: + and - change nothing and affect nothing;
   = clears the selected classes.  */
CONTRACT_TEST (adjust_empty_operations, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "g+", 0750, F, 0, 0750, 0 },
    { "o-", 0757, F, 0, 0757, 0 },
    { "+", 07777, D, 077, 07777, 0 },
    { "-", 0, F, 0, 0, 0 },
    { "uo=-+", 0777, F, 0, 0070, 05707 },
    { "g=", 0777, D, 077, 0707, 0070 },
    { "=", 07777, F, 077, 0, 07777 },
  };
  ROWS (t);
}

/* For every old mode, file or directory: single-class operations behave as
   set operations on the class mask; the directory rules hold everywhere.  */
CONTRACT_TEST (adjust_every_old_mode, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *gx = must_compile ("g+x"), *or = must_compile ("o-r"),
    *uw = must_compile ("u=w"), *os = must_compile ("o-t"), *ue = must_compile ("ugo="),
    *oc = must_compile ("0751"), *ol = must_compile ("000751"), *bx = must_compile ("a-X");
  for (mode_t old = 07777;; old--)
    {
      for (int dir = 0; dir <= 1; dir++)
        {
          mode_t keep = dir ? old & 06000 : 0;
          CHECK_RAW ("g+x", gx, old, dir, 0777, old | 010, 010);
          CHECK_RAW ("o-r", or, old, dir, 0, old & ~04, 04);
          CHECK_RAW ("u=w", uw, old, dir, 0, (old & ~(dir ? 0700 : 04700)) | 0200,
                     dir ? 0700 : 04700);
          CHECK_RAW ("o-t", os, old, dir, 0, old & ~01000, 01000);
          CHECK_RAW ("ugo=", ue, old, dir, 0, keep, dir ? 01777 : 07777);
          CHECK_RAW ("0751", oc, old, dir, 0, keep | 0751, dir ? 01777 : 07777);
          CHECK_RAW ("000751", ol, old, dir, 0, 0751, 07777);
          mode_t x = (dir || (old & 0111)) ? 0111 : 0;
          CHECK_RAW ("a-X", bx, old, dir, 0, old & ~x, x);
        }
      if (old == 0)
        break;
    }
  mode_free (gx), mode_free (or), mode_free (uw), mode_free (os), mode_free (ue), mode_free (oc), mode_free (ol), mode_free (bx);
}
