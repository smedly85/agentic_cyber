/* Syscall fault injection for the copy-file-data tests (included after unit.h).

   Kernel calls on two "trapped" descriptors are intercepted with a seccomp
   filter (SECCOMP_RET_TRAP -> SIGSYS), so a test can make lseek, read, write,
   copy_file_range, fallocate, ftruncate or fadvise64 return any value or errno
   at any call, and can record the arguments cp passed.  This is the only way
   to reach the error and race branches (EIO from SEEK_HOLE, a file that grows
   or shrinks between calls, copy_file_range EINTR/EFBIG, ...) as a normal user.

   Usage:  trap_fds (src, dst);   dup src to TRAP_SRC (100) and dst to TRAP_DST
                                   (102); each has a twin at +1 sharing the same
                                   open file description (same offset)
           trap_install ();       start intercepting calls whose first argument
                                   is TRAP_SRC or TRAP_DST
           trap_hook = fn;        optional: bool fn (struct trap_call *c) may set
                                   c->ret (a result, or -errno) and return true;
                                   otherwise the call is forwarded to the twin fd
   Every trapped call is logged in trap_log[0..trap_n).  */

#ifndef TEST_COPY_FILE_DATA_TRAP_H
#define TEST_COPY_FILE_DATA_TRAP_H

#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <signal.h>
#include <stddef.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <ucontext.h>

enum { TRAP_SRC = 100, TRAP_DST = 102 };

struct trap_call { long nr; long a[6]; long ret; };

#define TRAP_LOG_MAX 4096
static struct trap_call trap_log[TRAP_LOG_MAX];
static int trap_n;
static bool (*trap_hook) (struct trap_call *c);

/* Perform C's call for real on the twin descriptors; return the raw result
   (-errno on failure).  */
static long
trap_forward (struct trap_call const *c)
{
  long a0 = c->a[0] + 1, a2 = c->a[2];
  if (c->nr == SYS_copy_file_range && (a2 == TRAP_SRC || a2 == TRAP_DST))
    a2++;
  long r = syscall (c->nr, a0, c->a[1], a2, c->a[3], c->a[4], c->a[5]);
  return r < 0 ? -errno : r;
}

static void
trap_handler (int sig, siginfo_t *si, void *ucv)
{
  (void) sig;
  int saved = errno;
  ucontext_t *uc = ucv;
  greg_t *g = uc->uc_mcontext.gregs;
  struct trap_call c = { si->si_syscall,
                         { g[REG_RDI], g[REG_RSI], g[REG_RDX],
                           g[REG_R10], g[REG_R8], g[REG_R9] }, 0 };
  if (! (trap_hook && trap_hook (&c)))
    c.ret = trap_forward (&c);
  if (trap_n < TRAP_LOG_MAX)
    trap_log[trap_n++] = c;
  g[REG_RAX] = c.ret;
  errno = saved;
}

static void
trap_install (void)
{
#if defined __x86_64__
  enum { NCALLS = 7 };
  static int const calls[NCALLS] = { SYS_read, SYS_write, SYS_lseek,
                                     SYS_ftruncate, SYS_fallocate,
                                     SYS_copy_file_range, SYS_fadvise64 };
  struct sock_filter f[4 + NCALLS + 5];
  int i = 0;
  f[i++] = (struct sock_filter) BPF_STMT (BPF_LD | BPF_W | BPF_ABS,
                                          offsetof (struct seccomp_data, arch));
  /* not x86-64: jump to the final ALLOW */
  f[i++] = (struct sock_filter) BPF_JUMP (BPF_JMP | BPF_JEQ | BPF_K,
                                          AUDIT_ARCH_X86_64, 0, NCALLS + 6);
  f[i++] = (struct sock_filter) BPF_STMT (BPF_LD | BPF_W | BPF_ABS,
                                          offsetof (struct seccomp_data, nr));
  for (int k = 0; k < NCALLS; k++)   /* match: jump to the argument check */
    f[i++] = (struct sock_filter) BPF_JUMP (BPF_JMP | BPF_JEQ | BPF_K,
                                            calls[k], NCALLS - k, 0);
  f[i++] = (struct sock_filter) BPF_STMT (BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
  f[i++] = (struct sock_filter) BPF_STMT (BPF_LD | BPF_W | BPF_ABS,
                                          offsetof (struct seccomp_data, args[0]));
  f[i++] = (struct sock_filter) BPF_JUMP (BPF_JMP | BPF_JEQ | BPF_K, TRAP_SRC, 1, 0);
  f[i++] = (struct sock_filter) BPF_JUMP (BPF_JMP | BPF_JEQ | BPF_K, TRAP_DST, 0, 1);
  f[i++] = (struct sock_filter) BPF_STMT (BPF_RET | BPF_K, SECCOMP_RET_TRAP);
  f[i++] = (struct sock_filter) BPF_STMT (BPF_RET | BPF_K, SECCOMP_RET_ALLOW);
  struct sock_fprog prog = { (unsigned short) i, f };

  struct sigaction sa;
  memset (&sa, 0, sizeof sa);
  sa.sa_sigaction = trap_handler;
  sa.sa_flags = SA_SIGINFO;
  sigemptyset (&sa.sa_mask);
  if (sigaction (SIGSYS, &sa, NULL) != 0
      || prctl (PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0
      || prctl (PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &prog) != 0)
    SKIP ("seccomp filters are unavailable here: %s", strerror (errno));
#else
  SKIP ("syscall fault injection is implemented for x86-64 only");
#endif
}

/* Dup SRC to TRAP_SRC/TRAP_SRC+1 and DST to TRAP_DST/TRAP_DST+1 (if >= 0). */
static void
trap_fds (int src, int dst)
{
  if (src >= 0 && (dup2 (src, TRAP_SRC) < 0 || dup2 (src, TRAP_SRC + 1) < 0))
    UNIT_FAIL ("dup2: %s", strerror (errno));
  if (dst >= 0 && (dup2 (dst, TRAP_DST) < 0 || dup2 (dst, TRAP_DST + 1) < 0))
    UNIT_FAIL ("dup2: %s", strerror (errno));
}

/* Number of logged calls of syscall NR on descriptor FD.  */
static int
trap_count (long nr, int fd)
{
  int n = 0;
  for (int i = 0; i < trap_n; i++)
    n += trap_log[i].nr == nr && trap_log[i].a[0] == fd;
  return n;
}

/* The Ith (0-based) logged call of NR on FD, or NULL.  */
static struct trap_call const *
trap_nth (long nr, int fd, int i)
{
  for (int k = 0; k < trap_n; k++)
    if (trap_log[k].nr == nr && trap_log[k].a[0] == fd && i-- == 0)
      return &trap_log[k];
  return NULL;
}

#endif

/* ---- file helpers shared by the copy-file-data tests ---- */
#ifndef TEST_COPY_FILE_DATA_FS_H
#define TEST_COPY_FILE_DATA_FS_H

/* Write LEN copies of byte C at offset OFF of FD (pwrite; offset unchanged). */
static void
put_bytes (int fd, off_t off, off_t len, char c)
{
  char blk[4096];
  memset (blk, c, sizeof blk);
  while (len > 0)
    {
      size_t n = len < (off_t) sizeof blk ? (size_t) len : sizeof blk;
      if (pwrite (fd, blk, n, off) != (ssize_t) n)
        UNIT_FAIL ("pwrite: %s", strerror (errno));
      off += n;
      len -= n;
    }
}

/* Create PATH of SIZE bytes (all hole), open it O_RDWR and return the fd.  */
static int
make_sized (char const *path, off_t size)
{
  int fd = open (path, O_RDWR | O_CREAT | O_TRUNC, 0644);
  if (fd < 0 || ftruncate (fd, size) != 0)
    UNIT_FAIL ("make_sized %s: %s", path, strerror (errno));
  return fd;
}

static struct stat
stat_of (char const *path)
{
  struct stat st;
  if (stat (path, &st) != 0)
    UNIT_FAIL ("stat %s: %s", path, strerror (errno));
  return st;
}

static struct stat
fstat_of (int fd)
{
  struct stat st;
  if (fstat (fd, &st) != 0)
    UNIT_FAIL ("fstat %d: %s", fd, strerror (errno));
  return st;
}

/* True if LEN bytes of PATH at OFF all equal C.  */
static bool
region_is (char const *path, off_t off, off_t len, char c)
{
  int fd = open (path, O_RDONLY);
  if (fd < 0)
    return false;
  char blk[4096];
  bool ok = true;
  while (ok && len > 0)
    {
      size_t n = len < (off_t) sizeof blk ? (size_t) len : sizeof blk;
      if (pread (fd, blk, n, off) != (ssize_t) n)
        ok = false;
      for (size_t i = 0; ok && i < n; i++)
        ok = blk[i] == c;
      off += n;
      len -= n;
    }
  close (fd);
  return ok;
}

/* SEEK_HOLE / SEEK_DATA results on PATH from OFF (-1 on failure).  */
static off_t
seek_of (char const *path, off_t off, int whence)
{
  int fd = open (path, O_RDONLY);
  if (fd < 0)
    return -2;
  off_t r = lseek (fd, off, whence);
  close (fd);
  return r;
}

static off_t
fd_pos (int fd)
{
  return lseek (fd, 0, SEEK_CUR);
}

#endif
