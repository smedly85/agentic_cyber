/* Contract "mode_free" (hidden duals): releasing a handle from mode_compile.  NULL
   does nothing; a release writes nothing, touches no file, and leaves errno,
   the umask and the working directory alone; it gives back everything
   compiling took, also for very long expressions; releasing one handle never
   affects another.  */
#include <malloc.h>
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

/* In a child: release H (or NULL) with errno ERR and umask UM set; exit
   codes say what changed.  */
static int
free_child (char const *s, int err, mode_t um)
{
  struct contract_mode_change *h = s ? must_compile (s) : NULL;
  remember_cwd ();
  umask (um);
  int mk = contract_calls_mkdir, ch = contract_calls_chmod;
  errno = err;
  mode_free (h);
  if (errno != err)
    return 10;
  if (umask (0) != um)
    return 11;
  if (!cwd_is (test_dir))
    return 12;
  if (contract_calls_mkdir != mk || contract_calls_chmod != ch)
    return 13;
  return 0;
}

static void
check_free_child (int rc)
{
  if (rc == 10)
    UNIT_FAIL ("mode_free changed errno");
  if (rc == 11)
    UNIT_FAIL ("mode_free changed the umask");
  if (rc == 12)
    UNIT_FAIL ("mode_free changed the working directory");
  if (rc == 13)
    UNIT_FAIL ("mode_free created a directory or changed a mode");
  CHECK_INT (rc, 0);
  CHECK_STR (mk_out, "");
  CHECK_STR (mk_err, "");
  CHECK_INT (count_entries ("."), 0);
}

CONTRACT_TEST (mode_free_null_does_nothing, "mode_compile,mode_free", "-m")
{
  int rc;
  RUN_CAPTURED (rc, free_child (NULL, ENOEXEC, 0751));
  check_free_child (rc);
  RUN_CAPTURED (rc, free_child (NULL, 0, 0777));
  check_free_child (rc);
  /* repeated NULL releases, between real ones */
  for (int i = 0; i < 7; i++)
    {
      mode_free (NULL);
      mode_free (must_compile ("o-r"));
    }
}

CONTRACT_TEST (mode_free_keeps_process_state, "mode_compile,mode_free", "-m")
{
  static char const *const s[] = { "g=rx,u=rwx,o=x", "0640", "o-X,g+s", "+", "o=g,u-w" };
  for (size_t i = 0; i < sizeof s / sizeof *s; i++)
    {
      int rc;
      RUN_CAPTURED (rc, free_child (s[i], i % 2 ? EPIPE : EAGAIN, 0062));
      check_free_child (rc);
    }
}

/* Releasing one handle leaves every other handle usable, in any order, and
   the same string compiles again afterwards to an equivalent handle.  */
CONTRACT_TEST (mode_free_other_handles_unaffected, "mode_compile,mode_free,mode_adjust", "-m")
{
  static char const *const s[] = { "u-w", "4705", "u=rx,g=,o=r", "o+t", "g+x,a-r" };
  enum { N = sizeof s / sizeof *s };
  struct contract_mode_change *h[N];
  mode_t want[N], wb[N];
  for (int i = 0; i < N; i++)
    {
      h[i] = must_compile (s[i]);
      want[i] = mode_adjust (0555, true, 077, h[i], &wb[i]);
    }
  static int const order[] = { 3, 1, 0, 4, 2 };
  for (int k = 0; k < N; k++)
    {
      mode_free (h[order[k]]);
      h[order[k]] = NULL;
      for (int i = 0; i < N; i++)
        if (h[i])
          {
            mode_t b = 0;
            CHECK_MODE (mode_adjust (0555, true, 077, h[i], &b), want[i]);
            CHECK_MODE (b, wb[i]);
          }
      struct contract_mode_change *again = must_compile (s[order[k]]);
      mode_t b = 0;
      CHECK_MODE (mode_adjust (0555, true, 077, again, &b), want[order[k]]);
      CHECK_MODE (b, wb[order[k]]);
      mode_free (again);
    }
  CHECK_MODE (want[0], 0555);
  CHECK_MODE (wb[0], 0200);
}

/* A handle of a very long expression is released completely too.  */
CONTRACT_TEST (mode_free_long_expression_released, "mode_compile,mode_free,mode_adjust", "-m")
{
  size_t n = 15000, u = strlen ("g-w,");
  char *s = malloc (u * n + 1);
  CHECK (s != NULL);
  for (size_t i = 0; i < n; i++)
    memcpy (s + i * u, "g-w,", u);
  s[u * n - 1] = '\0';          /* drop the trailing comma */
  mode_free (must_compile (s));        /* warm up */
  size_t before = mallinfo2 ().uordblks;
  for (int r = 0; r < 25; r++)
    {
      struct contract_mode_change *h = must_compile (s);
      mode_t b = 0;
      CHECK_MODE (mode_adjust (0676, false, 0, h, &b), 0656);
      CHECK_MODE (b, 0020);
      mode_free (h);
    }
  size_t after = mallinfo2 ().uordblks;
  if (after != before)
    UNIT_FAIL ("%zu bytes still allocated after releasing 25 handles", after - before);
  free (s);
}
