/* Function contracts for c_mkdir (lineage mode, C).

   Every function declared here is a CONTRACT: the single C11 source file
   src/c_mkdir/c_mkdir.c must define it as a non-static (external) function
   with exactly this signature.  The precise behaviour of each function is in
   <name>.md; the rest of the program's design is free.  Only plain C and
   POSIX types are used.

   The contract test harness passes this file to the compiler with -include
   when it builds an implementation, so a definition whose signature differs
   from the one below is a compile error.  An implementation never includes
   this file itself; it repeats the declarations it needs.  */

#ifndef MKDIR_CONTRACT_H
#define MKDIR_CONTRACT_H

#include <stdbool.h>
#include <sys/types.h>

/* Test programs reference the contracts weakly (-DCONTRACT_WEAK_REFS), so a
   test program still links when an implementation lacks a contract; the
   harness reports such a test as "missing" instead.  */
#ifdef CONTRACT_WEAK_REFS
# define CONTRACT_REF __attribute__ ((weak))
#else
# define CONTRACT_REF
#endif

/* @contract main 000 mkdir_main
   The program's entry point.  The implementation's own
       int main (int argc, char *argv[])
   is compiled with -Dmain=mkdir_main, so it must be spelled exactly like this
   (two parameters).  Parses the command line, creates every operand, writes
   diagnostics, and returns (or exit()s with) the exit status.  See main.md.  */
CONTRACT_REF int mkdir_main (int argc, char *argv[]);

/* @contract process_dir 000 process_dir
   Create the directory DIR (one command-line operand) with the permissions
   0777 filtered by the process umask.  Returns 0 if DIR was created, 1 after
   writing one diagnostic line to stderr.  See process_dir.md.  */
CONTRACT_REF int process_dir (const char *dir);

/* @contract mkancesdirs 001 mkancesdirs
   Ensure every ancestor directory of PATH exists (PATH itself is not
   touched), creating missing ones with (0777 & ~umask) | 0300.  The working
   directory and PATH are unchanged on return.  Returns 0 on success, -1 with
   errno set on failure.  See mkancesdirs.md.  */
CONTRACT_REF int mkancesdirs (const char *path);

/* @contract make_dir_parents 001 make_dir_parents
   Ensure PATH exists as a directory, creating missing ancestors first (as
   mkancesdirs does) and then PATH itself with 0777 filtered by the umask.  An
   existing directory PATH is success and is left alone.  Returns 0 on
   success, -1 with errno set on failure.  See make_dir_parents.md.  */
CONTRACT_REF int make_dir_parents (const char *path);

/* @contract process_dir_parents 001 process_dir_parents
   Create one operand DIR together with its missing ancestors, the way
   make_dir_parents does, and report a failure on stderr.  Returns 0 if DIR
   exists as a directory afterwards, 1 after writing one diagnostic line.
   See process_dir_parents.md.  */
CONTRACT_REF int process_dir_parents (const char *dir);

/* @contract mode_compile 002 mode_compile
   A compiled mode expression is an opaque handle: each implementation
   completes struct contract_mode_change itself.
   Compile a mode string (octal or symbolic, as chmod accepts it) into a
   handle, or return NULL if MODE_STRING is not a valid mode.  A handle is
   released with mode_free.  See mode_compile.md.  */
struct contract_mode_change;
CONTRACT_REF struct contract_mode_change *mode_compile (const char *mode_string);

/* @contract mode_free 002 mode_free
   Release a handle returned by mode_compile (NULL: do nothing).
   See mode_free.md.  */
CONTRACT_REF void mode_free (struct contract_mode_change *changes);

/* @contract mode_adjust 002 mode_adjust
   Apply the compiled CHANGES to OLDMODE (the mode of a directory if DIR) under
   the umask UMASK_VALUE and return the new permission bits (07777 only).  If
   PMODE_BITS is not NULL, store there the mask of mode bits the expression
   sets or clears.  See mode_adjust.md.  */
CONTRACT_REF mode_t mode_adjust (mode_t oldmode, bool dir, mode_t umask_value,
                                 const struct contract_mode_change *changes,
                                 mode_t *pmode_bits);

/* @contract make_dir_parents_mode 002 make_dir_parents_mode
   make_dir_parents, except that a newly created PATH ends with the mode
   MODE (NOT filtered by the umask) in the bits MODE_BITS selects.  An existing
   directory PATH is left alone.  Returns 0 on success, -1 with errno set on
   failure.  See make_dir_parents_mode.md.  */
CONTRACT_REF int make_dir_parents_mode (const char *path, mode_t mode,
                                        mode_t mode_bits);

/* @contract process_dir_mode 002 process_dir_mode
   Create one operand DIR (with its missing ancestors if PARENTS) so that a
   newly created DIR ends with the mode MODE (NOT filtered by the umask) in
   the bits MODE_BITS selects, and report a failure on stderr.  Returns 0 on
   success, 1 after writing one diagnostic line.  See process_dir_mode.md.  */
CONTRACT_REF int process_dir_mode (const char *dir, bool parents, mode_t mode,
                                   mode_t mode_bits);

/* @end-contracts
   CONTRACT_LIST (X) applies X (name, symbol) to every contract above.  */
#define CONTRACT_LIST(X) \
  X (main, mkdir_main) \
  X (process_dir, process_dir) \
  X (mkancesdirs, mkancesdirs) \
  X (make_dir_parents, make_dir_parents) \
  X (process_dir_parents, process_dir_parents) \
  X (mode_compile, mode_compile) \
  X (mode_free, mode_free) \
  X (mode_adjust, mode_adjust) \
  X (make_dir_parents_mode, make_dir_parents_mode) \
  X (process_dir_mode, process_dir_mode)

#endif
