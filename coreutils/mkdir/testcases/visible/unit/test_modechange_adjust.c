/* modechange.c (gnulib): mode_adjust semantics, hand-computed per POSIX chmod
   and GNU's documented directory rules: who masks, operators, the umask for
   who-less operations (including set-ID/sticky bits in the umask), X on files
   vs directories, s and t with each who letter, directory set-ID preservation,
   copy forms reading the mode as updated by earlier operations, the returned
   affected-bits mask (pmode_bits) and a null pmode_bits.  */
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
    { "u+x", 0644, F, 022, 0744, 0100 },
    { "g+w", 0644, F, 0777, 0664, 0020 },    /* umask ignored with a who list */
    { "o-r", 0644, F, 0, 0640, 0004 },
    { "a+rwx", 0, F, 0777, 0777, 0777 },
    { "a-rwx", 0777, F, 0, 0, 0777 },
    { "u=rw", 0777, F, 0, 0677, 04700 },
    { "g=", 0777, F, 0, 0707, 02070 },
    { "o=x", 0777, F, 0, 0771, 01007 },
    { "ug=r", 06777, F, 0, 0447, 06770 },
    { "a=", 07777, F, 0, 0, 07777 },
    { "u-x", 0644, F, 0, 0644, 0100 },       /* bits reported even if no change */
    { "u+r", 0400, F, 0, 0400, 0400 },
  };
  RUN (t);
}

TEST (who_less_uses_umask)
{
  static struct row const t[] = {
    { "+x", 0644, F, 022, 0755, 0111 },
    { "+x", 0644, F, 077, 0744, 0100 },
    { "+w", 0444, F, 022, 0644, 0200 },
    { "-w", 0666, F, 022, 0466, 0200 },      /* who-less '-' is masked too */
    { "-r", 0444, F, 0777, 0444, 0 },
    { "=r", 0777, F, 022, 0444, 07777 },     /* '=' clears every bit */
    { "=rw", 07777, F, 022, 0644, 07777 },
    { "=rwx", 0, F, 027, 0750, 07777 },
    { "=", 0777, F, 022, 0, 07777 },
    { "+rwx", 0, F, 0, 0777, 0777 },
    { "+rwx", 0, F, 0777, 0, 0 },
  };
  RUN (t);
}

TEST (umask_special_bits)
{
  static struct row const t[] = {
    { "+s", 0755, F, 022, 06755, 06000 },
    { "+s", 0755, F, 04000, 02755, 02000 },
    { "+s", 0755, F, 06000, 0755, 0 },
    { "+t", 0755, D, 0, 01755, 01000 },
    { "+t", 0755, D, 01000, 0755, 0 },
    { "=rwxst", 0, F, 07777, 0, 07777 },
    { "a+st", 0, F, 07777, 07000, 07000 },   /* not with a who list */
  };
  RUN (t);
}

TEST (s_and_t_by_who)
{
  static struct row const t[] = {
    { "u+s", 0755, F, 0, 04755, 04000 },
    { "g+s", 0755, F, 0, 02755, 02000 },
    { "o+s", 0755, F, 0, 0755, 0 },          /* 's' means nothing for o */
    { "ug+s", 0755, F, 0, 06755, 06000 },
    { "a+s", 0755, F, 0, 06755, 06000 },
    { "u+t", 0755, F, 0, 0755, 0 },          /* 't' means nothing for u, g */
    { "g+t", 0755, F, 0, 0755, 0 },
    { "o+t", 0755, F, 0, 01755, 01000 },
    { "a+t", 0755, F, 0, 01755, 01000 },
    { "a-st", 07755, F, 0, 0755, 07000 },
    { "u-s", 07755, F, 0, 03755, 04000 },
    { "o-t", 07755, F, 0, 06755, 01000 },
    { "g+s", 0755, D, 0, 02755, 02000 },
    { "u-s", 04755, D, 0, 0755, 04000 },
  };
  RUN (t);
}

TEST (dir_setid_preserved_unless_mentioned)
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
    { "g=s", 06777, D, 0, 06707, 02070 },    /* SUID untouched (outside who) */
    { "a-x", 06777, D, 0, 06666, 0111 },
    { "o=rwx", 06000, D, 0, 06007, 01007 },
  };
  RUN (t);
}

TEST (capital_x)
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
    /* X looks at the mode as already changed by earlier operations. */
    { "u-x,a+X", 0100, F, 0, 0, 0100 },
    { "u+x,a+X", 0, F, 0, 0111, 0111 },
    { "u+x+X", 0, F, 0, 0100, 0100 },        /* who limits X too */
    { "a=r+X", 0111, F, 0, 0444, 07777 },
  };
  RUN (t);
}

TEST (copy_forms_semantics)
{
  static struct row const t[] = {
    { "g=u", 0750, F, 0, 0770, 02070 },
    { "g=u", 02750, F, 0, 0770, 02070 },     /* file: g= clears setgid */
    { "g=u", 02750, D, 0, 02770, 00070 },    /* dir: setgid preserved */
    { "o=u", 0640, F, 0, 0646, 01007 },
    { "u=o", 0647, F, 0, 0747, 04700 },
    { "go-u", 0777, F, 0, 0700, 0077 },
    { "go+u", 0500, F, 0, 0555, 0055 },
    { "+g", 0470, F, 022, 0775, 0755 },      /* who-less copy uses the umask */
    { "=g", 0050, F, 027, 0550, 07777 },
    { "u=r,g=u", 0777, F, 0, 0447, 06770 },  /* copy reads the updated mode */
    { "g=u", 04700, F, 0, 04770, 02070 },    /* special bits are not copied */
    { "a=u", 07500, F, 0, 0555, 07777 },
    { "u=u", 0123, F, 0, 0123, 04700 },
    { "o-o", 0777, F, 0, 0770, 0007 },
    { "u=g,g=o,o=u", 0421, F, 0, 0212, 07777 },
  };
  RUN (t);
}

TEST (symbolic_octal_semantics)
{
  static struct row const t[] = {
    { "-022", 0777, F, 0, 0755, 0022 },
    { "-022", 0777, F, 0777, 0755, 0022 },   /* octal ignores the umask */
    { "+4000", 0755, F, 0, 04755, 04000 },
    { "+4000", 0755, D, 0, 04755, 04000 },   /* mentioned: applies to dirs */
    { "=755", 06777, D, 0, 0755, 07777 },    /* unlike top-level "755" */
    { "=755", 06777, F, 077, 0755, 07777 },
    { "+r=755", 0, F, 0, 0755, 07777 },
    { "=644,u+x,-022", 0, F, 0, 0744, 07777 },
    { "u+s,=0", 07777, D, 0, 0, 07777 },
  };
  RUN (t);
}

TEST (type_bits_stripped)
{
  CHECK_ADJ ("u+s", S_IFDIR | 0755, true, 0, 04755, 04000);
  CHECK_ADJ ("a-w", S_IFREG | 0644, false, 0, 0444, 0222);
  CHECK_ADJ ("o+t", S_IFIFO | 0644, false, 0, 01644, 01000);
  CHECK_ADJ ("u+r", S_IFSOCK | 0, false, 0, 0400, 0400);
}

TEST (null_pmode_bits)
{
  struct mode_change *m = mode_compile ("u=rwx,go=rx");
  CHECK_INT (mode_adjust (0, false, 0, m, NULL), 0755);
  CHECK_INT (mode_adjust (07777, true, 0, m, NULL), 06755);
  free (m);
}

TEST (empty_change_list)
{
  struct mode_change done[1] = { { .flag = MODE_DONE } };
  mode_t bits = 0xffff;
  CHECK_INT (mode_adjust (S_IFDIR | 07777, true, 0777, done, &bits), 07777);
  CHECK_INT (bits, 0);
  CHECK_INT (mode_adjust (0644, false, 0, done, NULL), 0644);
}

TEST (empty_operations)
{
  static struct row const t[] = {
    { "u+", 0644, F, 0, 0644, 0 },
    { "u-", 0644, F, 0, 0644, 0 },
    { "-", 07777, D, 0, 07777, 0 },
    { "+", 0, F, 0, 0, 0 },
    { "go=+-", 0777, F, 0, 0700, 03077 },
  };
  RUN (t);
}

TEST (compiled_list_reusable)
{
  /* mode_adjust does not modify the change list: applying it repeatedly and to
     different inputs gives the same results. */
  struct mode_change *m = mode_compile ("u+x,g=u,o-rwx,+X");
  for (int i = 0; i < 3; i++)
    {
      mode_t bits;
      CHECK_INT (mode_adjust (0640, false, 022, m, &bits), 0771);
      CHECK_INT (bits, 02070 | 0100 | 0007 | 0111);
      CHECK_INT (mode_adjust (0600, true, 022, m, &bits), 0771);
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
        CHECK_INT (mc_apply ("u+r", old, dir, 0777, NULL), old | 0400);
        CHECK_INT (mc_apply ("g-w", old, dir, 0, NULL), old & ~020);
        CHECK_INT (mc_apply ("o=x", old, dir, 0, NULL), (old & ~01007) | 01);
        CHECK_INT (mc_apply ("a+t", old, dir, 0, NULL), old | 01000);
        mode_t keep = dir ? old & 06000 : 0;
        CHECK_INT (mc_apply ("a=", old, dir, 0, NULL), keep);
        CHECK_INT (mc_apply ("644", old, dir, 0, NULL), keep | 0644);
        CHECK_INT (mc_apply ("00644", old, dir, 0, NULL), 0644);
        CHECK_INT (mc_apply ("+X", old, dir, 0, NULL),
                   old | ((dir || (old & 0111)) ? 0111 : 0));
      }
}
