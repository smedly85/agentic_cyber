/* modechange.c (gnulib): exhaustive differential checks of mode_compile +
   mode_adjust against the independent reference model in
   test_modechange_util.h (hidden dual of test_modechange_model.c) -- validity
   and (new mode, affected bits) for every string up to length 4 over the
   mode-string alphabet, every old mode, files and directories, several umasks;
   plus a deterministic pseudo-random sweep of longer grammar-shaped strings.  */
#include "modechange.c"
#include "unit.h"
#include "test_modechange_util.h"

SIGNATURE (mode_compile, struct mode_change *, char const *);
SIGNATURE (mode_adjust, mode_t, mode_t, bool, mode_t, struct mode_change const *, mode_t *);

static char const ALPHA[] = "aogu=-+tsXxwr,168";
#define NALPHA (sizeof ALPHA - 1)
static mode_t const UMASKS[] = { 0, 077, 0777, 06077, 02252 };

static long compared, valid_seen;

/* Compare one string on the given old modes. */
static void
diff_one (char const *s, mode_t const *olds, size_t nold, size_t step, int numasks)
{
  struct mode_change *m = mode_compile (s);
  mode_t mm, mb;
  bool mv = mdl_run (s, 0, false, 0, &mm, &mb);
  if (!!m != mv)
    UNIT_FAIL ("\"%s\": mode_compile %s, model %s", s, m ? "accepts" : "rejects",
               mv ? "accepts" : "rejects");
  if (!m)
    return;
  valid_seen++;
  for (size_t k = 0; k < nold; k += step)
    for (int dir = 0; dir <= 1; dir++)
      for (int u = 0; u < numasks; u++)
        {
          mode_t old = olds ? olds[k] : (mode_t) (07777 - k);
          mode_t um = UMASKS[u];
          mode_t gb, gm = mode_adjust (old, dir, um, m, &gb);
          mdl_run (s, old, dir, um, &mm, &mb);
          if (gm != mm || gb != mb)
            UNIT_FAIL ("\"%s\" on %04o %s umask %04o: got %04o/%04o, model %04o/%04o",
                       s, (unsigned) old, dir ? "dir" : "file", (unsigned) um,
                       (unsigned) gm, (unsigned) gb, (unsigned) mm, (unsigned) mb);
          compared++;
        }
  free (m);
}

/* Enumerate all strings of length LEN over ALPHA. */
static void
sweep (size_t len, size_t step, int numasks)
{
  size_t idx[8] = { 0 };
  char s[9];
  for (;;)
    {
      for (size_t i = 0; i < len; i++)
        s[i] = ALPHA[idx[i]];
      s[len] = '\0';
      diff_one (s, NULL, 010000, step, numasks);
      size_t i = 0;
      while (i < len && ++idx[i] == NALPHA)
        idx[i++] = 0;
      if (i == len)
        break;
    }
}

TEST (model_len_0_to_2_all_modes)
{
  for (size_t len = 0; len <= 2; len++)
    sweep (len, 1, 5);
  fprintf (stderr, "    len<=2: %ld valid strings, %ld comparisons\n", valid_seen, compared);
  CHECK (valid_seen > 50 && compared > 1000000);
}

TEST (model_len_3)
{
  sweep (3, 9, 5);         /* every 9th old mode: odd step, all residues of each bit */
  fprintf (stderr, "    len 3: %ld valid strings, %ld comparisons\n", valid_seen, compared);
  CHECK (valid_seen > 300 && compared > 1000000);
}

TEST (model_len_4)
{
  sweep (4, 0435, 3);       /* 15 old modes per string, validity for all */
  fprintf (stderr, "    len 4: %ld valid strings, %ld comparisons\n", valid_seen, compared);
  CHECK (valid_seen > 3000);
}

TEST (model_selected_long_strings_all_modes)
{
  static char const *const t[] = {
    "u=rw,g=r,o=x", "a-rwX", "ug+w", "o+t,g-s,u+s", "go=s", "a+st",
    "o=g,g=u,u=o", "ug=o+w", "-X", "-X,o+x", "o-x,a=X", "a=w-X+w",
    "=600,g+r,-004", "-w=640", "+7777,-6", "u=,o=,g=", "=t,+s", "a+s-X",
    "6", "640", "0640", "00640", "4711", "2000", "06000", "1700", "01700",
    "go-rw,u+rwx,-t", "o=rwxt,g=rxs,u=rwxs", "-,=", "o=u=g=u", "o-x+w=r-X+t=s",
  };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    diff_one (t[i], NULL, 010000, 1, 5);
}

/* Deterministic generator of grammar-shaped strings with occasional noise. */
static unsigned long rng = 0x9e3779b97f4a7c15UL;
static unsigned
rnd (unsigned n)
{
  rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
  return rng % n;
}

static void
gen (char *s, size_t cap)
{
  size_t n = 0;
  int clauses = 1 + rnd (4);
  for (int c = 0; c < clauses && n + 12 < cap; c++)
    {
      if (c)
        s[n++] = ',';
      int whos = rnd (3);
      for (int w = 0; w < whos; w++)
        s[n++] = "aogu"[rnd (4)];
      int ops = 1 + rnd (3);
      for (int o = 0; o < ops && n + 8 < cap; o++)
        {
          s[n++] = "=-+"[rnd (3)];
          switch (rnd (6))
            {
            case 0:
              s[n++] = "ogu"[rnd (3)];
              break;
            case 1:
              for (int d = rnd (5) + 1; d > 0; d--)
                s[n++] = '0' + rnd (8);
              break;
            default:
              for (int p = rnd (4); p > 0; p--)
                s[n++] = "tsXxwr"[rnd (6)];
            }
        }
    }
  if (rnd (8) == 0)                     /* noise: replace a random byte */
    s[rnd (n)] = "aogu=-+tsXxwr,16 8q#"[rnd (20)];
  s[n] = '\0';
}

TEST (model_random_grammar_strings)
{
  static mode_t const olds[] = { 07777, 0, 0711, 0640, 02711, 01700, 0222, 0070,
                                 0007, 0700, 02000, 04000, 01000, 0124, 02525 };
  char s[64];
  for (int i = 0; i < 200000; i++)
    {
      gen (s, sizeof s);
      diff_one (s, olds, sizeof olds / sizeof *olds, 1, 5);
    }
  fprintf (stderr, "    random: %ld valid strings, %ld comparisons\n", valid_seen, compared);
  CHECK (valid_seen > 50000);
}
