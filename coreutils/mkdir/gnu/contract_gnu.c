/* The function contracts of coreutils/mkdir/contracts/contract.h, implemented
   with GNU mkdir's real functions, so that GNU coreutils 9.11 is the reference
   implementation of every contract.

   This file is glue only: each contract sets up the state GNU's main() would
   have set up (options, umask, a saved working directory) and calls GNU's own
   function; the behaviour comes from mkdir.c and the vendored gnulib modules.

   Build (see coreutils/mkdir/testcases/harness/contract/Makefile): GNU's
   functions whose names the contracts reuse are renamed with -D so that the
   contract symbols can have the neutral signatures:
     -Dmake_dir_parents=gnu_make_dir_parents -Dmkancesdirs=gnu_mkancesdirs
     -Dmode_compile=gnu_mode_compile -Dmode_adjust=gnu_mode_adjust
   (on this file and on lib/{mkdir-p,mkancesdirs,modechange}.c).  mkdir.c is
   included below, so its static process_dir and make_ancestor are reachable;
   its main becomes mkdir_main, the "main" contract.  The program is linked
   with -Wl,--wrap=error so the errno that GNU reports in a diagnostic can be
   returned by make_dir_parents and make_dir_parents_mode.

   The contracts specify correct behaviour.  Where GNU 9.11 deviates (see
   coreutils/mkdir/contracts/README.md, "GNU 9.11 deviations"), this adapter
   does NOT paper over it: the GNU result is what the tests see, and the tests
   of that behaviour are CONTRACT_TEST_GNU_BUG, strict expected failures for
   this target only.  */

#define main mkdir_main
#define process_dir gnu_process_dir
#include "mkdir.c"
#undef main
#undef process_dir

#include <stdarg.h>

#include "mkancesdirs.h"
#include "xalloc.h"

/* The contract declarations use the plain names.  */
#undef make_dir_parents
#undef mkancesdirs
#undef mode_compile
#undef mode_adjust
#include "contract.h"

/* ---- errno of the last diagnostic ---- */

/* The errnum of the most recent error () call (0 if it had none).  */
static int contract_gnu_errnum;

void __real_error (int status, int errnum, char const *format, ...);
void __wrap_error (int status, int errnum, char const *format, ...);

void
__wrap_error (int status, int errnum, char const *format, ...)
{
  contract_gnu_errnum = errnum;
  va_list ap;
  va_start (ap, format);
  char *msg;
  if (vasprintf (&msg, format, ap) < 0)
    msg = NULL;
  va_end (ap);
  __real_error (status, errnum, "%s", msg ? msg : format);
  free (msg);
}

/* The contracts other than main write diagnostics as "mkdir: ..." even when
   main never ran (GNU's main sets the program name from argv[0]).  */
static void adapter_program_name (void) __attribute__ ((constructor));
static void
adapter_program_name (void)
{
  set_program_name ("mkdir");
}

/* ---- shared set-up ---- */

/* Options exactly as GNU's main builds them for -p (if PARENTS) and a mode
   whose result is MODE / MODE_BITS, for a process whose umask is UMASK_VALUE.
   Contract MODE is never filtered by the umask; GNU's main achieves this with
   umask_self = umask & ~mode (with no -m and MODE = 0777 & ~umask this is the
   unchanged umask, as in GNU).  */
static void
adapter_init (struct mkdir_options *o, bool parents, mode_t mode,
              mode_t mode_bits, mode_t umask_value)
{
  memset (o, 0, sizeof *o);
  o->make_ancestor_function = parents ? make_ancestor : NULL;
  o->umask_ancestor = umask_value & ~(S_IWUSR | S_IXUSR);
  o->umask_self = umask_value & ~mode;
  o->mode = mode;
  o->mode_bits = mode_bits;
  o->set_security_context = NULL;
  o->created_directory_format = NULL;
}

/* GNU's announce callback; mkdir only uses it to print with -v.  */
static void
adapter_quiet (char const *dir, void *options)
{
  (void) dir;
  (void) options;
}

/* Restore the working directory a GNU function may have left elsewhere.
   When the working directory could not be opened (e.g. it is unreadable),
   savewd forked a child to do the work: the child exits here with STATUS and
   the parent gets STATUS back as the result.  */
static int
adapter_restore (struct savewd *wd, int status)
{
  int r = savewd_restore (wd, status);
  savewd_finish (wd);
  return r;
}

/* True if *WD is a parent whose forked child did the work.  */
static bool
adapter_delegated (struct savewd const *wd)
{
  return wd->state == FORKING_STATE && 0 < wd->val.child;
}

/* GNU's process_dir for one operand, as main calls it.  */
static int
adapter_process_dir (const char *dir, bool parents, mode_t mode,
                     mode_t mode_bits)
{
  mode_t umask_value = umask (0);
  struct mkdir_options o;
  adapter_init (&o, parents, mode, mode_bits, umask_value);
  umask (o.umask_self);
  char *copy = xstrdup (dir);
  struct savewd wd;
  savewd_init (&wd);
  int ret = gnu_process_dir (copy, &wd, &o);
  bool delegated = adapter_delegated (&wd);
  /* a forked child exits with RET; the parent gets the child's RET */
  int status = adapter_restore (&wd, ret);
  if (delegated)
    ret = status;
  free (copy);
  umask (umask_value);
  return ret;
}

/* GNU's make_dir_parents as mkdir -p calls it (existing PATH preserved).  */
static int
adapter_make_dir_parents (const char *path, mode_t mode, mode_t mode_bits)
{
  mode_t umask_value = umask (0);
  struct mkdir_options o;
  adapter_init (&o, true, mode, mode_bits, umask_value);
  umask (o.umask_self);
  char *copy = xstrdup (path);
  struct savewd wd;
  savewd_init (&wd);
  contract_gnu_errnum = 0;
  bool ok = gnu_make_dir_parents (copy, &wd, make_ancestor, &o,
                                  mode, adapter_quiet, mode_bits,
                                  (uid_t) -1, (gid_t) -1, true);
  int err = ok ? 0 : contract_gnu_errnum ? contract_gnu_errnum : EIO;
  bool delegated = adapter_delegated (&wd);
  /* a forked child exits with ERR; the parent gets the child's ERR */
  int status = adapter_restore (&wd, err);
  if (delegated)
    err = status, ok = status == 0;
  free (copy);
  umask (umask_value);
  if (ok)
    return 0;
  errno = err;
  return -1;
}

static mode_t
adapter_default_mode (void)
{
  mode_t umask_value = umask (0);
  umask (umask_value);
  return S_IRWXUGO & ~umask_value;
}

/* ---- checkpoint 000 ---- */

/* main: mkdir.c's main, renamed to mkdir_main above.  */

int
process_dir (const char *dir)
{
  return adapter_process_dir (dir, false, adapter_default_mode (), 0);
}

/* ---- checkpoint 001 ---- */

/* GNU's make_ancestor for mkancesdirs: the umask for ancestors.  */
int
mkancesdirs (const char *path)
{
  mode_t umask_value = umask (0);
  umask (umask_value);
  struct mkdir_options o;
  adapter_init (&o, true, S_IRWXUGO & ~umask_value, 0, umask_value);
  char *copy = xstrdup (path);
  struct savewd wd;
  savewd_init (&wd);
  ptrdiff_t r = gnu_mkancesdirs (copy, &wd, make_ancestor, &o);
  int err = r == -1 ? (errno ? errno : EIO) : 0;
  bool delegated = adapter_delegated (&wd);
  /* a forked child exits with ERR; the parent (r == -2) gets the child's ERR */
  int status = adapter_restore (&wd, err);
  if (delegated)
    err = status, r = status == 0 ? 0 : -1;
  free (copy);
  if (0 <= r || r < -1)
    return 0;
  errno = err;
  return -1;
}

int
make_dir_parents (const char *path)
{
  return adapter_make_dir_parents (path, adapter_default_mode (), 0);
}

int
process_dir_parents (const char *dir)
{
  return adapter_process_dir (dir, true, adapter_default_mode (), 0);
}

/* ---- checkpoint 002 ---- */

/* GNU's compiled mode is one malloc'd array: the handle is that array.  */
struct contract_mode_change *
mode_compile (const char *mode_string)
{
  return (struct contract_mode_change *) gnu_mode_compile (mode_string);
}

void
mode_free (struct contract_mode_change *changes)
{
  free (changes);
}

mode_t
mode_adjust (mode_t oldmode, bool dir, mode_t umask_value,
             const struct contract_mode_change *changes, mode_t *pmode_bits)
{
  return gnu_mode_adjust (oldmode, dir, umask_value,
                          (struct mode_change const *) changes, pmode_bits);
}

int
make_dir_parents_mode (const char *path, mode_t mode, mode_t mode_bits)
{
  return adapter_make_dir_parents (path, mode, mode_bits);
}

int
process_dir_mode (const char *dir, bool parents, mode_t mode, mode_t mode_bits)
{
  return adapter_process_dir (dir, parents, mode, mode_bits);
}
