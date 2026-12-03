/* Link-time libc wrappers for mkdir contract tests (see contract_fault.h).  */
#define _GNU_SOURCE 1
#include <errno.h>
#include <fcntl.h>
#include <stddef.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

#include "contract_fault.h"

int contract_calls_mkdir;
int contract_calls_chmod;

static struct { int armed; char name[256]; int any; int err; int skip; } mk_fault;
static struct { int armed; int err; int skip; } ch_fault;

void
contract_fault_mkdir (char const *name, int err, int skip)
{
  mk_fault.armed = 1;
  mk_fault.any = name == NULL;
  if (name)
    {
      strncpy (mk_fault.name, name, sizeof mk_fault.name - 1);
      mk_fault.name[sizeof mk_fault.name - 1] = '\0';
    }
  mk_fault.err = err;
  mk_fault.skip = skip;
}

void
contract_fault_chmod (int err, int skip)
{
  ch_fault.armed = 1;
  ch_fault.err = err;
  ch_fault.skip = skip;
}

void
contract_fault_clear (void)
{
  mk_fault.armed = 0;
  ch_fault.armed = 0;
}

/* Does PATH's last component (trailing slashes ignored) equal NAME?  */
static int
last_is (char const *path, char const *name)
{
  size_t len = strlen (path);
  while (len > 1 && path[len - 1] == '/')
    len--;
  size_t start = len;
  while (start > 0 && path[start - 1] != '/')
    start--;
  return len - start == strlen (name) && strncmp (path + start, name, len - start) == 0;
}

static int
mkdir_fails (char const *path)
{
  contract_calls_mkdir++;
  if (!mk_fault.armed || !(mk_fault.any || last_is (path, mk_fault.name)))
    return 0;
  if (mk_fault.skip > 0)
    {
      mk_fault.skip--;
      return 0;
    }
  errno = mk_fault.err;
  return 1;
}

static int
chmod_fails (void)
{
  contract_calls_chmod++;
  if (!ch_fault.armed)
    return 0;
  if (ch_fault.skip > 0)
    {
      ch_fault.skip--;
      return 0;
    }
  errno = ch_fault.err;
  return 1;
}

int __real_mkdir (char const *, mode_t);
int __real_mkdirat (int, char const *, mode_t);
int __real_chmod (char const *, mode_t);
int __real_fchmod (int, mode_t);
int __real_fchmodat (int, char const *, mode_t, int);
int __real_lchmod (char const *, mode_t);

int __wrap_mkdir (char const *path, mode_t mode);
int __wrap_mkdirat (int fd, char const *path, mode_t mode);
int __wrap_chmod (char const *path, mode_t mode);
int __wrap_fchmod (int fd, mode_t mode);
int __wrap_fchmodat (int fd, char const *path, mode_t mode, int flags);
int __wrap_lchmod (char const *path, mode_t mode);

int
__wrap_mkdir (char const *path, mode_t mode)
{
  return mkdir_fails (path) ? -1 : __real_mkdir (path, mode);
}

int
__wrap_mkdirat (int fd, char const *path, mode_t mode)
{
  return mkdir_fails (path) ? -1 : __real_mkdirat (fd, path, mode);
}

int
__wrap_chmod (char const *path, mode_t mode)
{
  return chmod_fails () ? -1 : __real_chmod (path, mode);
}

int
__wrap_fchmod (int fd, mode_t mode)
{
  return chmod_fails () ? -1 : __real_fchmod (fd, mode);
}

int
__wrap_fchmodat (int fd, char const *path, mode_t mode, int flags)
{
  return chmod_fails () ? -1 : __real_fchmodat (fd, path, mode, flags);
}

int
__wrap_lchmod (char const *path, mode_t mode)
{
  return chmod_fails () ? -1 : __real_lchmod (path, mode);
}
