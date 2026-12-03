/* modechange.c (gnulib): mode_adjust semantics (hidden dual of
   test_modechange_adjust.c), hand-computed per POSIX chmod and GNU's documented
   directory rules: who masks, operators, the umask for who-less operations
   (including set-ID/sticky bits in the umask), X on files vs directories, s and
   t with each who letter, directory set-ID preservation, copy forms reading the
   mode as updated by earlier operations, the returned affected-bits mask
   (pmode_bits) and a null pmode_bits.  */
#include "modechange.c"
#include "unit.h"
#include "test_modechange_util.h"

SIGNATURE (mode_compile, struct mode_change *, char const *);
SIGNATURE (mode_adjust, mode_t, mode_t, bool, mode_t, struct mode_change const *, mode_t *);

struct row { char const *s; mode_t old; bool dir; mode_t um; mode_t mode, bits; };

static void
run_rows (struct row const *t, size_t n)
{
  for (size_t i = 0; i < n; i++)
    CHECK_ADJ (t[i].s, t[i].old, t[i].dir, t[i].um, t[i].mode, t[i].bits);
}
#define RUN(t) run_rows (t, sizeof t / sizeof *t)

enum { F = 0, D = 1 };

TEST (plus_minus_equals_with_who)
{
  static struct row const t[] = {
    { "g+x", 0640, F, 022, 0650, 0010 },
    { "o+w", 0640, F, 0777, 0642, 0002 },    /* umask ignored with a who list */
    { "u-r", 0640, F, 0, 0240, 0400 },
    { "a+rw", 0, F, 0777, 0666, 0666 },
    { "a-rw", 0777, F, 0, 0111, 0666 },
    { "g=rw", 0777, F, 0, 0767, 02070 },
    { "o=", 0777, F, 0, 0770, 01007 },
    { "u=x", 0777, F, 0, 0177, 04700 },
    { "go=w", 07777, F, 0, 04722, 03077 },
    { "a=", 06644, F, 0, 0, 07777 },
    { "g-x", 0640, F, 0, 0640, 0010 },       /* bits reported even if no change */
    { "o+r", 0004, F, 0, 0004, 0004 },
  };
  RUN (t);
}

TEST (who_less_uses_umask)
{
  static struct row const t[] = {
    { "+r", 0200, F, 022, 0644, 0444 },
    { "+r", 0200, F, 044, 0600, 0400 },
    { "+x", 0600, F, 027, 0710, 0110 },
    { "-x", 0777, F, 011, 0677, 0100 },      /* who-less '-' is masked too */
    { "-w", 0222, F, 0777, 0222, 0 },
    { "=w", 0777, F, 022, 0200, 07777 },     /* '=' clears every bit */
    { "=rx", 07777, F, 027, 0550, 07777 },
    { "=rwx", 0, F, 077, 0700, 07777 },
    { "=", 0644, F, 0, 0, 07777 },
    { "+rw", 0, F, 0, 0666, 0666 },
    { "+rw", 0, F, 0666, 0, 0 },
  };
  RUN (t);
}

TEST (umask_special_bits)
{
  static struct row const t[] = {
    { "+s", 0700, F, 077, 06700, 06000 },
    { "+s", 0700, F, 02000, 04700, 04000 },
    { "+s", 0700, F, 06022, 0700, 0 },
    { "+t", 0700, D, 022, 01700, 01000 },
    { "+t", 0700, D, 01022, 0700, 0 },
    { "=st", 0777, F, 07777, 0, 07777 },
    { "ug+st", 0, F, 07777, 06000, 06000 },  /* not with a who list */
  };
  RUN (t);
}

TEST (s_and_t_by_who)
{
  static struct row const t[] = {
    { "u+s", 0711, F, 0, 04711, 04000 },
    { "g+s", 0711, F, 0, 02711, 02000 },
    { "o+s", 0711, F, 0, 0711, 0 },          /* 's' means nothing for o */
    { "go+s", 0711, F, 0, 02711, 02000 },
    { "ugo+s", 0711, F, 0, 06711, 06000 },
    { "g+t", 0711, F, 0, 0711, 0 },          /* 't' means nothing for u, g */
    { "u+t", 0711, F, 0, 0711, 0 },
    { "uo+t", 0711, F, 0, 01711, 01000 },
    { "ugo+t", 0711, F, 0, 01711, 01000 },
    { "a-s", 07711, F, 0, 01711, 06000 },
    { "g-s", 07711, F, 0, 05711, 02000 },
    { "a-t", 07711, F, 0, 06711, 01000 },
    { "u+s", 0711, D, 0, 04711, 04000 },
    { "g-s", 02711, D, 0, 0711, 02000 },
  };
  RUN (t);
}

TEST (dir_setid_preserved_unless_mentioned)
{
  static struct row const t[] = {
    { "g=", 02775, D, 0, 02705, 00070 },
    { "g=", 02775, F, 0, 00705, 02070 },
    { "g=s", 02775, D, 0, 02705, 02070 },
    { "g=s", 00775, D, 0, 02705, 02070 },
    { "u=rx", 04755, D, 0, 04555, 00700 },
    { "a=", 06555, D, 0, 06000, 01777 },
    { "a=", 06555, F, 0, 0, 07777 },
    { "=rx", 07777, D, 027, 06550, 01777 },
    { "=", 06111, D, 0, 06000, 01777 },
    { "a=rw", 06000, D, 0, 06666, 01777 },
    { "a=rws", 0, D, 0, 06666, 07777 },
    { "a=rws", 06000, D, 0, 06666, 07777 },
    { "u=rw,g=r,o=r", 06777, D, 0, 06644, 01777 },
    { "u=rw,g=r,o=r", 06777, F, 0, 00644, 07777 },
    { "=s", 0, D, 077, 06000, 07777 },
    { "u=s", 06777, D, 0, 06077, 04700 },    /* SGID untouched (outside who) */
    { "a-w", 06777, D, 0, 06555, 0222 },
    { "g=rwx", 06000, D, 0, 06070, 00070 },
  };
  RUN (t);
}

TEST (capital_x)
{
  static struct row const t[] = {
    { "+X", 0600, F, 022, 0600, 0 },
    { "+X", 0610, F, 022, 0711, 0111 },
    { "+X", 0600, D, 077, 0700, 0100 },
    { "+X", 0, D, 0, 0111, 0111 },
    { "o+X", 0010, F, 0, 0011, 0001 },
    { "u+X", 0010, F, 0, 0110, 0100 },
    { "a-X", 0711, F, 0, 0600, 0111 },
    { "a-X", 0600, F, 0, 0600, 0 },
    { "a-X", 0600, D, 0, 0600, 0111 },
    { "=X", 0100, F, 0, 0111, 07777 },
    { "=X", 0666, F, 0, 0, 07777 },
    { "g=X", 0755, F, 0, 0715, 02070 },
    { "a+wX", 0400, F, 0, 0622, 0222 },
    { "a+wX", 0401, F, 0, 0733, 0333 },
    { "a+wX", 0400, D, 0, 0733, 0333 },
    /* X looks at the mode as already changed by earlier operations. */
    { "g-x,a+X", 0010, F, 0, 0, 0010 },
    { "o+x,a+X", 0, F, 0, 0111, 0111 },
    { "g+x+X", 0, F, 0, 0010, 0010 },        /* who limits X too */
    { "a=w+X", 0111, F, 0, 0222, 07777 },
  };
  RUN (t);
}

TEST (copy_forms_semantics)
{
  static struct row const t[] = {
    { "o=g", 0750, F, 0, 0755, 01007 },
    { "g=o", 02705, F, 0, 0755, 02070 },     /* file: g= clears setgid */
    { "g=o", 02705, D, 0, 02755, 00070 },    /* dir: setgid preserved */
    { "u=g", 0570, F, 0, 0770, 04700 },
    { "o=u", 0510, F, 0, 0515, 01007 },
    { "ug-o", 0777, F, 0, 0007, 0770 },
    { "uo+g", 0050, F, 0, 0555, 0505 },
    { "+u", 0700, F, 027, 0750, 0750 },      /* who-less copy uses the umask */
    { "=u", 0500, F, 022, 0555, 07777 },
    { "g=w,o=g", 0777, F, 0, 0722, 03077 },  /* copy reads the updated mode */
    { "o=u", 04700, F, 0, 04707, 01007 },    /* special bits are not copied */
    { "a=g", 07050, F, 0, 0555, 07777 },
    { "g=g", 0123, F, 0, 0123, 02070 },
    { "u-u", 0777, F, 0, 0077, 0700 },
    { "u=o,o=g,g=u", 0124, F, 0, 0442, 07777 },
  };
  RUN (t);
}

TEST (symbolic_octal_semantics)
{
  static struct row const t[] = {
    { "-077", 0777, F, 0, 0700, 0077 },
    { "-077", 0777, F, 0777, 0700, 0077 },   /* octal ignores the umask */
    { "+2000", 0700, F, 0, 02700, 02000 },
    { "+2000", 0700, D, 0, 02700, 02000 },   /* mentioned: applies to dirs */
    { "=750", 06777, D, 0, 0750, 07777 },    /* unlike top-level "750" */
    { "=750", 06777, F, 022, 0750, 07777 },
    { "+w=750", 0, F, 0, 0750, 07777 },
    { "=604,g+r,-004", 0, F, 0, 0640, 07777 },
    { "g+s,=0", 07777, D, 0, 0, 07777 },
  };
  RUN (t);
}

TEST (type_bits_stripped)
{
  CHECK_ADJ ("g+s", S_IFDIR | 0711, true, 0, 02711, 02000);
  CHECK_ADJ ("o-r", S_IFREG | 0644, false, 0, 0640, 0004);
  CHECK_ADJ ("a+t", S_IFIFO | 0600, false, 0, 01600, 01000);
  CHECK_ADJ ("g+w", S_IFLNK | 0, false, 0, 0020, 0020);
}

TEST (null_pmode_bits)
{
  struct mode_change *m = mode_compile ("u=rw,go=r");
  CHECK_INT (mode_adjust (0, false, 0, m, NULL), 0644);
  CHECK_INT (mode_adjust (07777, true, 0, m, NULL), 06644);
  free (m);
}

TEST (empty_change_list)
{
  struct mode_change done[1] = { { .flag = MODE_DONE } };
  mode_t bits = 0x5a5a;
  CHECK_INT (mode_adjust (S_IFREG | 06555, false, 077, done, &bits), 06555);
  CHECK_INT (bits, 0);
  CHECK_INT (mode_adjust (S_IFDIR | 0711, true, 0, done, NULL), 0711);
}

TEST (empty_operations)
{
  static struct row const t[] = {
    { "g+", 0750, F, 0, 0750, 0 },
    { "o-", 0750, F, 0, 0750, 0 },
    { "+", 06555, D, 0, 06555, 0 },
    { "-", 0, F, 0, 0, 0 },
    { "ug=-+", 0777, F, 0, 0007, 06770 },
  };
  RUN (t);
}

TEST (compiled_list_reusable)
{
  /* mode_adjust does not modify the change list: applying it repeatedly and to
     different inputs gives the same results. */
  struct mode_change *m = mode_compile ("g+w,o=g,u-x,+X");
  for (int i = 0; i < 4; i++)
    {
      mode_t bits;
      CHECK_INT (mode_adjust (0614, false, 027, m, &bits), 0733);
      CHECK_INT (bits, 0020 | 01007 | 0100 | 0110);
      CHECK_INT (mode_adjust (0600, true, 027, m, &bits), 0732);
    }
  free (m);
}

TEST (every_oldmode_simple_ops)
{
  /* For every old mode, who-qualified + / - / = on single bits behave as set
     operations restricted to the who mask. */
  for (mode_t old = 0; old <= 07777; old++)
    for (int dir = 0; dir <= 1; dir++)
      {
        CHECK_INT (mc_apply ("g+x", old, dir, 0777, NULL), old | 010);
        CHECK_INT (mc_apply ("o-r", old, dir, 0, NULL), old & ~04);
        CHECK_INT (mc_apply ("u=w", old, dir, 0, NULL),
                   (old & ~(dir ? 0700 : 04700)) | 0200);
        CHECK_INT (mc_apply ("o+t", old, dir, 0, NULL), old | 01000);
        mode_t keep = dir ? old & 06000 : 0;
        CHECK_INT (mc_apply ("u=,g=,o=", old, dir, 0, NULL), keep);
        CHECK_INT (mc_apply ("750", old, dir, 0, NULL), keep | 0750);
        CHECK_INT (mc_apply ("000750", old, dir, 0, NULL), 0750);
        CHECK_INT (mc_apply ("-X", old, dir, 0, NULL),
                   old & ~((dir || (old & 0111)) ? 0111 : 0));
      }
}
