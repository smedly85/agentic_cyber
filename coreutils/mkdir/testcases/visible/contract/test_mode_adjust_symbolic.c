/* Contract "mode_adjust" (with "mode_compile"): symbolic modes, hand-checked
   against GNU Coreutils 9.11 chmod rules.  Who letters versus the umask, set-ID
   and sticky bits in the umask, s and t per class, directory set-ID
   preservation, X, copy operands, left-to-right evaluation, empty operations
   and every old mode for simple operations; result and affected bits.
   Adapted from visible/unit/test_modechange_adjust.c.  */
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
    { "u+x", 0644, F, 022, 0744, 0100 },
    { "g+w", 0644, F, 0777, 0664, 0020 },
    { "o-r", 0644, F, 0, 0640, 0004 },
    { "a+rwx", 0, F, 0777, 0777, 0777 },
    { "a-rwx", 0777, F, 0, 0, 0777 },
    { "u=rw", 0777, F, 0, 0677, 04700 },
    { "g=", 0777, F, 0, 0707, 02070 },
    { "o=x", 0777, F, 0, 0771, 01007 },
    { "ug=r", 06777, F, 0, 0447, 06770 },
    { "a=", 07777, F, 0, 0, 07777 },
    { "u-x", 0644, F, 0, 0644, 0100 },
    { "u+r", 0400, F, 0, 0400, 0400 },
    { "go-w", 0777, D, 022, 0755, 0022 },
    { "ug+rw", 0, D, 0777, 0660, 0660 },
  };
  ROWS (t);
}

/* Without who letters the value is restricted to the bits not in the umask,
   for +, - and = alike; = still replaces every bit.  */
CONTRACT_TEST (adjust_whoness_filtered_by_umask, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "+x", 0644, F, 022, 0755, 0111 },
    { "+x", 0644, F, 077, 0744, 0100 },
    { "+w", 0444, F, 022, 0644, 0200 },
    { "-w", 0666, F, 022, 0466, 0200 },
    { "-r", 0444, F, 0777, 0444, 0 },
    { "=r", 0777, F, 022, 0444, 07777 },
    { "=rw", 07777, F, 022, 0644, 07777 },
    { "=rwx", 0, F, 027, 0750, 07777 },
    { "=", 0777, F, 022, 0, 07777 },
    { "+rwx", 0, F, 0, 0777, 0777 },
    { "+rwx", 0, F, 0777, 0, 0 },
    { "=rwx", 0, D, 077, 0700, 01777 },
    { "-rwx", 0777, D, 022, 0022, 0755 },
  };
  ROWS (t);
}

/* Set-ID and sticky bits in the umask filter who-less s and t too, but not
   who-qualified ones.  */
CONTRACT_TEST (adjust_umask_special_bits, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "+s", 0755, F, 022, 06755, 06000 },
    { "+s", 0755, F, 04000, 02755, 02000 },
    { "+s", 0755, F, 06000, 0755, 0 },
    { "+t", 0755, D, 0, 01755, 01000 },
    { "+t", 0755, D, 01000, 0755, 0 },
    { "=rwxst", 0, F, 07777, 0, 07777 },
    { "a+st", 0, F, 07777, 07000, 07000 },
    { "+st", 0, D, 07022, 0, 0 },
  };
  ROWS (t);
}

/* s means set-user-ID for u and set-group-ID for g, nothing for o; t means
   sticky for o (and a, or no who), nothing for u and g.  */
CONTRACT_TEST (adjust_s_and_t_per_class, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "u+s", 0755, F, 0, 04755, 04000 },
    { "g+s", 0755, F, 0, 02755, 02000 },
    { "o+s", 0755, F, 0, 0755, 0 },
    { "ug+s", 0755, F, 0, 06755, 06000 },
    { "a+s", 0755, F, 0, 06755, 06000 },
    { "u+t", 0755, F, 0, 0755, 0 },
    { "g+t", 0755, F, 0, 0755, 0 },
    { "o+t", 0755, F, 0, 01755, 01000 },
    { "a+t", 0755, F, 0, 01755, 01000 },
    { "a-st", 07755, F, 0, 0755, 07000 },
    { "u-s", 07755, F, 0, 03755, 04000 },
    { "o-t", 07755, F, 0, 06755, 01000 },
    { "g+s", 0755, D, 0, 02755, 02000 },
    { "u-s", 04755, D, 0, 0755, 04000 },
    { "a+t", 0777, D, 022, 01777, 01000 },
    { "+t", 0777, D, 022, 01777, 01000 },
  };
  ROWS (t);
}

/* On a directory, an operation that does not name a set-ID bit (s within its
   who mask, or s with no who) leaves it alone, and does not count it as
   affected; on a file = clears it like any other bit.  */
CONTRACT_TEST (adjust_dir_setid_kept_unless_named, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "u=", 04755, D, 0, 04055, 00700 },
    { "u=", 04755, F, 0, 00055, 04700 },
    { "u=s", 04755, D, 0, 04055, 04700 },
    { "u=s", 00755, D, 0, 04055, 04700 },
    { "g=rx", 02775, D, 0, 02755, 00070 },
    { "a=", 06777, D, 0, 06000, 01777 },
    { "a=", 07777, F, 0, 0, 07777 },
    { "=rw", 07777, D, 022, 06644, 01777 },
    { "=", 07777, D, 022, 06000, 01777 },
    { "a=rwx", 06000, D, 0, 06777, 01777 },
    { "a=rwxs", 0, D, 0, 06777, 07777 },
    { "a=rwxs", 06000, D, 0, 06777, 07777 },
    { "u=rwx,g=rx,o=", 06777, D, 0, 06750, 01777 },
    { "u=rwx,g=rx,o=", 06777, F, 0, 00750, 07777 },
    { "=s", 0, D, 022, 06000, 07777 },
    { "g=s", 06777, D, 0, 06707, 02070 },
    { "a-x", 06777, D, 0, 06666, 0111 },
    { "o=rwx", 06000, D, 0, 06007, 01007 },
    { "g=u", 02750, D, 0, 02770, 00070 },
    { "g=o", 02705, D, 0, 02755, 00070 },
  };
  ROWS (t);
}

/* X is x when the file is a directory or some execute bit is set in the mode
   as it stands at that operation; otherwise nothing.  */
CONTRACT_TEST (adjust_capital_x, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "+X", 0644, F, 022, 0644, 0 },
    { "+X", 0744, F, 022, 0755, 0111 },
    { "+X", 0644, D, 022, 0755, 0111 },
    { "+X", 0, D, 022, 0111, 0111 },
    { "u+X", 0001, F, 0, 0101, 0100 },
    { "g+X", 0001, F, 0, 0011, 0010 },
    { "a-X", 0755, F, 0, 0644, 0111 },
    { "a-X", 0644, F, 0, 0644, 0 },
    { "a-X", 0644, D, 0, 0644, 0111 },
    { "=X", 0711, F, 0, 0111, 07777 },
    { "=X", 0600, F, 0, 0, 07777 },
    { "u=X", 0644, F, 0, 0044, 04700 },
    { "a+rX", 0600, F, 0, 0644, 0444 },
    { "a+rX", 0610, F, 0, 0755, 0555 },
    { "a+rX", 0600, D, 0, 0755, 0555 },
    { "u-x,a+X", 0100, F, 0, 0, 0100 },
    { "u+x,a+X", 0, F, 0, 0111, 0111 },
    { "u+x+X", 0, F, 0, 0100, 0100 },
    { "a=r+X", 0111, F, 0, 0444, 07777 },
    { "a=X", 0777, D, 022, 0111, 01777 },
  };
  ROWS (t);
}

/* Copy operands take the source class's r, w, x from the mode as it stands
   (never special bits) and apply them to the selected classes.  */
CONTRACT_TEST (adjust_copy_operands, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "g=u", 0750, F, 0, 0770, 02070 },
    { "g=u", 02750, F, 0, 0770, 02070 },
    { "o=u", 0640, F, 0, 0646, 01007 },
    { "u=o", 0647, F, 0, 0747, 04700 },
    { "go-u", 0777, F, 0, 0700, 0077 },
    { "go+u", 0500, F, 0, 0555, 0055 },
    { "+g", 0470, F, 022, 0775, 0755 },
    { "=g", 0050, F, 027, 0550, 07777 },
    { "u=r,g=u", 0777, F, 0, 0447, 06770 },
    { "g=u", 04700, F, 0, 04770, 02070 },
    { "a=u", 07500, F, 0, 0555, 07777 },
    { "u=u", 0123, F, 0, 0123, 04700 },
    { "o-o", 0777, F, 0, 0770, 0007 },
    { "u=g,g=o,o=u", 0421, F, 0, 0212, 07777 },
    { "o=u", 0750, D, 0, 0757, 01007 },
    { "u=rw,g=u", 0777, D, 022, 0667, 0770 },
  };
  ROWS (t);
}

/* Operations apply left to right, each to the mode the previous ones made.  */
CONTRACT_TEST (adjust_left_to_right, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "u=rwx,u-w", 0, F, 0, 0500, 04700 },
    { "u-w,u=rwx", 0, F, 0, 0700, 04700 },
    { "a=,u+r,g=u,o=g", 0777, F, 0, 0444, 07777 },
    { "=644,u+x,-022", 0, F, 0, 0744, 07777 },
    { "+x,-x,+x", 0, F, 022, 0111, 0111 },
    { "go=,+r", 0777, D, 077, 0700, 01477 },
    { "u+x,go=u", 0600, F, 0, 0777, 03177 },
    { "o=t,o=", 0, D, 0, 0, 01007 },
  };
  ROWS (t);
}

/* Operations with no permissions: + and - change nothing and affect nothing;
   = clears the selected classes.  */
CONTRACT_TEST (adjust_empty_operations, "mode_compile,mode_free,mode_adjust", "-m")
{
  static struct row const t[] = {
    { "u+", 0644, F, 0, 0644, 0 },
    { "u-", 0644, F, 0, 0644, 0 },
    { "-", 07777, D, 0, 07777, 0 },
    { "+", 0, F, 0, 0, 0 },
    { "go=+-", 0777, F, 0, 0700, 03077 },
    { "o=", 0777, D, 022, 0770, 01007 },
    { "=", 0777, D, 022, 0, 01777 },
  };
  ROWS (t);
}

/* For every old mode, file or directory: single-class operations behave as
   set operations on the class mask; the directory rules hold everywhere.  */
CONTRACT_TEST (adjust_every_old_mode, "mode_compile,mode_free,mode_adjust", "-m")
{
  struct contract_mode_change *ur = must_compile ("u+r"), *gw = must_compile ("g-w"),
    *ox = must_compile ("o=x"), *at = must_compile ("a+t"), *ae = must_compile ("a="),
    *oc = must_compile ("644"), *ol = must_compile ("00644"), *bx = must_compile ("+X");
  for (mode_t old = 0; old <= 07777; old++)
    for (int dir = 0; dir <= 1; dir++)
      {
        mode_t keep = dir ? old & 06000 : 0;
        CHECK_RAW ("u+r", ur, old, dir, 0777, old | 0400, 0400);
        CHECK_RAW ("g-w", gw, old, dir, 0, old & ~020, 020);
        CHECK_RAW ("o=x", ox, old, dir, 0, (old & ~01007) | 01, 01007);
        CHECK_RAW ("a+t", at, old, dir, 0, old | 01000, 01000);
        CHECK_RAW ("a=", ae, old, dir, 0, keep, dir ? 01777 : 07777);
        CHECK_RAW ("644", oc, old, dir, 0, keep | 0644, dir ? 01777 : 07777);
        CHECK_RAW ("00644", ol, old, dir, 0, 0644, 07777);
        mode_t x = (dir || (old & 0111)) ? 0111 : 0;
        CHECK_RAW ("+X", bx, old, dir, 0, old | x, x);
      }
  mode_free (ur), mode_free (gw), mode_free (ox), mode_free (at), mode_free (ae), mode_free (oc), mode_free (ol), mode_free (bx);
}
