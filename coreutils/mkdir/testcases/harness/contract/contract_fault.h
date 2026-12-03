/* Fault injection at the libc boundary for mkdir contract tests.

   Every contract test binary is linked with contract_wrap.o and
       -Wl,--wrap=mkdir,--wrap=mkdirat,--wrap=chmod,--wrap=fchmod,
             --wrap=fchmodat,--wrap=lchmod
   so these libc calls made by ANY object in the program (the implementation
   under test, GNU's objects, the test itself) go through wrappers that pass
   the call on unless a fault is armed.  This works the same for every
   implementation as long as it creates directories and changes modes through
   libc (not raw syscall(2)), which is all the contracts assume.  Arm faults
   only after the test's own set-up is done.  */
#ifndef MKDIR_CONTRACT_FAULT_H
#define MKDIR_CONTRACT_FAULT_H

/* Make mkdir/mkdirat fail with ERR (without creating anything) when the last
   component of the path, ignoring trailing slashes, is NAME; NAME NULL: every
   call.  The first SKIP matching calls still go through.  */
void contract_fault_mkdir (char const *name, int err, int skip);

/* Make every chmod-family call (chmod, fchmod, fchmodat, lchmod) fail with
   ERR without changing anything; the first SKIP calls still go through.  */
void contract_fault_chmod (int err, int skip);

/* Disarm every fault.  */
void contract_fault_clear (void);

/* Calls seen so far (whether or not they failed).  */
extern int contract_calls_mkdir;   /* mkdir + mkdirat */
extern int contract_calls_chmod;   /* chmod + fchmod + fchmodat + lchmod */

#endif
