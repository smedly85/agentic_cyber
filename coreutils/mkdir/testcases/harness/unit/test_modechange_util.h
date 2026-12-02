/* Shared helpers for the modechange (gnulib lib/modechange.c) unit tests.
   Include after "modechange.c" and "unit.h".

   Besides small wrappers, this header holds an independent reference model of
   chmod-style mode strings (POSIX chmod symbolic modes plus GNU's octal and
   directory rules), written as a single-pass interpreter over the string rather
   than a compile/apply pair. test_modechange_model.c compares it exhaustively
   with mode_compile + mode_adjust; the hand-computed tables in the other files
   are the primary specification. */

#ifndef TEST_MODECHANGE_UTIL_H
#define TEST_MODECHANGE_UTIL_H

#include <stdbool.h>
#include <string.h>

/* Compile S (must be valid), apply it, free it. */
static mode_t
mc_apply (char const *s, mode_t old, bool dir, mode_t umask_value, mode_t *bits)
{
  struct mode_change *m = mode_compile (s);
  if (!m)
    UNIT_FAIL ("mode_compile (\"%s\") unexpectedly returned NULL", s);
  mode_t r = mode_adjust (old, dir, umask_value, m, bits);
  free (m);
  return r;
}

/* Expect S to be accepted / rejected by mode_compile. */
#define CHECK_VALID(s)                                                       \
  do { struct mode_change *m_ = mode_compile (s);                            \
       if (!m_) UNIT_FAIL ("mode_compile (\"%s\") == NULL, expected valid", (s)); \
       free (m_); } while (0)
#define CHECK_INVALID(s)                                                     \
  do { struct mode_change *m_ = mode_compile (s);                            \
       if (m_) UNIT_FAIL ("mode_compile (\"%s\") accepted, expected NULL", (s)); \
     } while (0)

/* Check (mode, bits) of applying S to OLD. */
#define CHECK_ADJ(s, old, dir, um, emode, ebits)                             \
  do { mode_t b_ = 0xdead;                                                   \
       mode_t r_ = mc_apply ((s), (old), (dir), (um), &b_);                  \
       if (r_ != (mode_t) (emode) || b_ != (mode_t) (ebits))                 \
         UNIT_FAIL ("\"%s\" on %04o (%s, umask %04o): mode %04o bits %04o, "  \
                    "expected mode %04o bits %04o", (s), (unsigned) (old),    \
                    (dir) ? "dir" : "file", (unsigned) (um), (unsigned) r_,   \
                    (unsigned) b_, (unsigned) (emode), (unsigned) (ebits));   \
     } while (0)

/* Check one compiled entry. */
#define CHECK_NODE(node, eop, eflag, eaff, eval, ement)                      \
  do { struct mode_change const *n_ = (node);                                \
       CHECK_INT (n_->op, (eop)); CHECK_INT (n_->flag, (eflag));             \
       CHECK_INT (n_->affected, (eaff)); CHECK_INT (n_->value, (eval));      \
       CHECK_INT (n_->mentioned, (ement)); } while (0)

/* ---- reference model ---- */

static bool mdl_isoct (char c) { return c >= '0' && c <= '7'; }

/* Who letter -> bits it selects (u: setuid + user rwx, ...). */
static mode_t
mdl_who (char c)
{
  switch (c)
    {
    case 'u': return 04700;
    case 'g': return 02070;
    case 'o': return 01007;
    case 'a': return 07777;
    default: return 0;
    }
}

/* Apply one action to *CUR / *BITS.  WHO is the clause's who mask (0: none).
   VAL is the requested bits before masking, MENT the bits the action names
   explicitly (decides whether a directory's set-ID bits may change). */
static void
mdl_act (char op, mode_t who, mode_t val, mode_t ment, bool dir, mode_t um,
         mode_t *cur, mode_t *bits)
{
  mode_t keep = dir ? 06000 & ~ment : 0;   /* directory set-ID bits not named */
  val &= (who ? who : (mode_t) ~um) & ~keep & 07777;
  if (op == '+')
    *cur |= val, *bits |= val;
  else if (op == '-')
    *cur &= ~val, *bits |= val;
  else
    {
      mode_t clr = (who ? who : 07777) & ~keep;
      *cur = (*cur & ~clr) | val;
      *bits |= clr;
    }
}

/* Interpret S against OLD.  Returns false if S is not a valid mode string;
   otherwise stores the new mode and the affected-bits mask. */
static bool
mdl_run (char const *s, mode_t old, bool dir, mode_t um, mode_t *out, mode_t *outbits)
{
  mode_t cur = old & 07777, bits = 0;
  size_t n = strlen (s);

  if (n && mdl_isoct (s[0]))
    {
      unsigned long v = 0;
      for (size_t i = 0; i < n; i++)
        {
          if (!mdl_isoct (s[i]))
            return false;
          v = v * 8 + (s[i] - '0');
          if (v > 07777)
            return false;
        }
      /* Fewer than 5 digits: a directory's set-ID bits survive unless set. */
      mode_t ment = n < 5 ? (v & 06000) | 01777 : 07777;
      mdl_act ('=', 07777, v, ment, dir, um, &cur, &bits);
      *out = cur, *outbits = bits;
      return true;
    }

  size_t i = 0;
  for (;;)
    {
      mode_t who = 0;
      while (i < n && strchr ("ugoa", s[i]) && s[i])
        who |= mdl_who (s[i++]);
      if (i == n || !strchr ("+-=", s[i]) || !s[i])
        return false;                       /* every clause needs an operator */
      while (i < n && s[i] && strchr ("+-=", s[i]))
        {
          char op = s[i++];
          if (i < n && mdl_isoct (s[i]))
            {
              unsigned long v = 0;
              while (i < n && mdl_isoct (s[i]))
                {
                  v = v * 8 + (s[i++] - '0');
                  if (v > 07777)
                    return false;
                }
              if (who || (i < n && s[i] != ','))
                return false;               /* octal: no who, ends the clause */
              mdl_act (op, 07777, v, 07777, dir, um, &cur, &bits);
              break;
            }
          if (i < n && (s[i] == 'u' || s[i] == 'g' || s[i] == 'o'))
            {
              int sh = s[i] == 'u' ? 6 : s[i] == 'g' ? 3 : 0;
              mode_t src = (cur >> sh) & 7;
              mode_t val = src * 0111;      /* replicate into u, g and o */
              mode_t ment = (who ? who : 07777) & ((mode_t) 7 << sh);
              mdl_act (op, who, val, ment, dir, um, &cur, &bits);
              i++;
              continue;
            }
          mode_t val = 0;
          bool bigx = false;
          for (; i < n; i++)
            {
              char c = s[i];
              if (c == 'r') val |= 0444;
              else if (c == 'w') val |= 0222;
              else if (c == 'x') val |= 0111;
              else if (c == 's') val |= 06000;
              else if (c == 't') val |= 01000;
              else if (c == 'X') bigx = true;
              else break;
            }
          mode_t ment = who ? who & val : val;
          if (bigx && (dir || (cur & 0111)))
            val |= 0111;
          mdl_act (op, who, val, ment, dir, um, &cur, &bits);
        }
      if (i == n)
        break;
      if (s[i] != ',')
        return false;
      i++;
    }
  *out = cur, *outbits = bits;
  return true;
}

/* UNIT repeated TIMES times, malloc'd (caller frees). */
static char *
repeat_str (char const *unit, size_t times)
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

#endif
