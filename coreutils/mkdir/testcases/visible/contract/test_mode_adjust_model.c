/* Contracts "mode_compile" and "mode_adjust": differential checks against an
   independent reference model of the chmod grammar and semantics: validity of
   every short string over the mode alphabet, and (result, affected bits) on
   every old mode, files and directories, several umasks, for every short
   string, selected long ones and pseudo-random grammar-shaped strings.
   Adapted from visible/unit/test_modechange_model.c (the model is from
   harness/unit/test_modechange_util.h).  */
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

/* An independent reference model of the chmod mode-string grammar and of
   mode_adjust's semantics (mode_adjust.md), written as a single-pass
   interpreter over the string; the tests compare the implementation with it
   exhaustively.  */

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


/* Alphabet, umasks and pseudo-random seed of the sweeps.  */
static char const ALPHA[] = "ugoa+-=rwxXst,078";
#define NALPHA (sizeof ALPHA - 1)
static mode_t const UMASKS[] = { 0, 022, 0777, 07022, 05505 };
#define NUMASKS ((int) (sizeof UMASKS / sizeof *UMASKS))
static unsigned long rng = 88172645463325252UL;

static long compared, valid_seen;

/* Compare validity of S, and (if valid) the result and affected bits on every
   STEP-th old mode starting at FIRST (or on OLDS), files and directories, the
   first NUM umasks.  */
static void
diff_one (char const *s, mode_t const *olds, size_t nold, size_t first,
          size_t step, int num)
{
  struct contract_mode_change *m = mode_compile (s);
  mode_t mm, mb;
  bool mv = mdl_run (s, 0, false, 0, &mm, &mb);
  if (!!m != mv)
    UNIT_FAIL ("\"%s\": mode_compile %s, the grammar %s it", s,
               m ? "accepts" : "rejects", mv ? "accepts" : "rejects");
  if (!m || step == 0)
    {
      mode_free (m);
      return;
    }
  valid_seen++;
  for (size_t k = first; k < nold; k += step)
    for (int dir = 0; dir <= 1; dir++)
      for (int u = 0; u < num; u++)
        {
          mode_t old = olds ? olds[k] : (mode_t) k;
          mode_t um = UMASKS[u];
          mode_t gb = 0123, gm = mode_adjust (old, dir, um, m, &gb);
          mdl_run (s, old, dir, um, &mm, &mb);
          if (gm != mm || gb != mb)
            UNIT_FAIL ("\"%s\" on 0%o %s umask 0%o: got 0%o bits 0%o, expected 0%o bits 0%o",
                       s, (unsigned) old, dir ? "dir" : "file", (unsigned) um,
                       (unsigned) gm, (unsigned) gb, (unsigned) mm, (unsigned) mb);
          compared++;
        }
  mode_free (m);
}

/* Every string of length LEN over ALPHA.  */
static void
sweep (size_t len, size_t first, size_t step, int num)
{
  size_t idx[8] = { 0 };
  char s[9];
  for (;;)
    {
      for (size_t i = 0; i < len; i++)
        s[i] = ALPHA[idx[i]];
      s[len] = '\0';
      diff_one (s, NULL, 010000, first, step, num);
      size_t i = 0;
      while (i < len && ++idx[i] == NALPHA)
        idx[i++] = 0;
      if (i == len)
        break;
    }
}

static unsigned
rnd (unsigned n)
{
  rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
  return rng % n;
}

/* A grammar-shaped string, with occasional noise.  */
static void
gen (char *s, size_t cap)
{
  size_t n = 0;
  int clauses = 1 + rnd (3);
  for (int c = 0; c < clauses && n + 12 < cap; c++)
    {
      if (c)
        s[n++] = ',';
      int whos = rnd (3);
      for (int w = 0; w < whos; w++)
        s[n++] = "ugoa"[rnd (4)];
      int ops = 1 + rnd (3);
      for (int o = 0; o < ops && n + 8 < cap; o++)
        {
          s[n++] = "+-="[rnd (3)];
          switch (rnd (6))
            {
            case 0:
              s[n++] = "ugo"[rnd (3)];
              break;
            case 1:
              for (int d = rnd (5) + 1; d > 0; d--)
                s[n++] = '0' + rnd (8);
              break;
            default:
              for (int p = rnd (4); p > 0; p--)
                s[n++] = "rwxXst"[rnd (6)];
            }
        }
    }
  if (rnd (8) == 0)
    s[rnd (n)] = "ugoa+-=rwxXst,0789 z"[rnd (20)];
  s[n] = '\0';
}

/* Validity: every string of length 0 to 4 over the alphabet.  */
CONTRACT_TEST (compile_validity_matches_grammar, "mode_compile,mode_free", "-m")
{
  for (size_t len = 0; len <= 4; len++)
    sweep (len, 0, 0, 0);
}

/* Every string of length 0 to 2: every old mode, all umasks; length 3: a
   seventh of the old modes (every residue of each bit).  */
CONTRACT_TEST (adjust_matches_model_short_strings, "mode_compile,mode_free,mode_adjust", "-m")
{
  for (size_t len = 0; len <= 2; len++)
    sweep (len, 0, 1, NUMASKS);
  sweep (3, 0, 7, NUMASKS);
  CHECK (valid_seen > 300 && compared > 1000000);
}

/* Selected longer strings: every old mode, all umasks.  */
CONTRACT_TEST (adjust_matches_model_selected_strings, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const t[] = {
    "u=rwx,g=rx,o=", "a+rwX", "go-w", "u+s,g+s,o+t", "ug=s", "a=st",
    "u=g,g=o,o=u", "go=u-w", "=X", "+X,u-x", "u-x,a+X", "a=r+X-r",
    "=644,u+x,-022", "+r=755", "-7777,+1", "o=,u=,g=", "=s,+t", "a-s+X",
    "0", "755", "0755", "00755", "2755", "4000", "07777", "1777", "01777",
    "ug+rw,o-rwx,+t", "u=rwxs,g=rxs,o=rxt", "=,+", "a=u=g=o", "u+r-w=x+X-s=t",
  };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    {
      long before = valid_seen;
      diff_one (t[i], NULL, 010000, 0, 1, NUMASKS);
      if (valid_seen == before)
        UNIT_FAIL ("\"%s\" should be valid", t[i]);
    }
}

/* Pseudo-random grammar-shaped strings (some made invalid).  */
CONTRACT_TEST (adjust_matches_model_random_strings, "mode_compile,mode_free,mode_adjust", "-m")
{
  static mode_t const olds[] = { 0, 07777, 0755, 0644, 06755, 01777, 0111, 0700, 0070, 0007, 04000, 02000, 01000, 0421, 05252 };
  char s[64];
  for (int i = 0; i < 100000; i++)
    {
      gen (s, sizeof s);
      diff_one (s, olds, sizeof olds / sizeof *olds, 0, 1, NUMASKS);
    }
  CHECK (valid_seen > 100000 / 4);
}
