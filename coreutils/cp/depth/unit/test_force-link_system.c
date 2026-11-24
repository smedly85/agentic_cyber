/* system.h helpers (via force-link.c): dot_or_dotdot, is_nul, is_ENOTSUP.  */
#include "force-link.c"
#include "unit.h"

#include <dirent.h>

SIGNATURE (dot_or_dotdot, bool, char const *);
SIGNATURE (is_nul, bool, void const *, size_t);
SIGNATURE (is_ENOTSUP, bool, int);

/* ================= dot_or_dotdot ================= */

TEST (dot_or_dotdot_true_cases)
{
  CHECK (dot_or_dotdot ("."));
  CHECK (dot_or_dotdot (".."));
  CHECK (dot_or_dotdot ("./"));
  CHECK (dot_or_dotdot ("../"));
  CHECK (dot_or_dotdot (".//"));
  CHECK (dot_or_dotdot ("./anything"));     /* only the first component matters */
  CHECK (dot_or_dotdot ("../x/y"));
}

TEST (dot_or_dotdot_false_cases)
{
  CHECK (!dot_or_dotdot (""));
  CHECK (!dot_or_dotdot ("a"));
  CHECK (!dot_or_dotdot ("/"));
  CHECK (!dot_or_dotdot ("/."));
  CHECK (!dot_or_dotdot (".a"));
  CHECK (!dot_or_dotdot ("..a"));
  CHECK (!dot_or_dotdot ("..."));
  CHECK (!dot_or_dotdot (".hidden"));
  CHECK (!dot_or_dotdot ("a."));
  CHECK (!dot_or_dotdot (". "));
  CHECK (!dot_or_dotdot ("..\\"));          /* backslash is not a slash here */
}

TEST (dot_or_dotdot_does_not_read_past_terminator)
{
  /* "." followed by NUL: must stop at index 1.  Put it at the end of a page-sized
     malloc'd buffer region and check with exact-size allocations.  */
  char *one = malloc (2);
  memcpy (one, ".", 2);
  CHECK (dot_or_dotdot (one));
  char *two = malloc (3);
  memcpy (two, "..", 3);
  CHECK (dot_or_dotdot (two));
  char *x = malloc (1);
  x[0] = '\0';
  CHECK (!dot_or_dotdot (x));
  free (one);
  free (two);
  free (x);
}

TEST (dot_or_dotdot_dirent_names)
{
  /* Real readdir names: "." and ".." are recognized, other entries not.  */
  write_file (".x", "", 0600);
  write_file ("..y", "", 0600);
  make_dir ("d", 0700);
  DIR *d = opendir (".");
  CHECK (d != NULL);
  int dots = 0, others = 0;
  for (struct dirent *e; (e = readdir (d)); )
    {
      if (dot_or_dotdot (e->d_name))
        {
          dots++;
          CHECK (!strcmp (e->d_name, ".") || !strcmp (e->d_name, ".."));
        }
      else
        others++;
    }
  closedir (d);
  CHECK_INT (dots, 2);
  CHECK_INT (others, 3);
}

/* ================= is_nul ================= */

TEST (is_nul_zero_length)
{
  CHECK (is_nul ("x", 0));          /* nonzero byte but length 0 */
  char z = 0;
  CHECK (is_nul (&z, 0));
}

TEST (is_nul_single_byte)
{
  char z = 0, o = 1;
  CHECK (is_nul (&z, 1));
  CHECK (!is_nul (&o, 1));
  unsigned char hi = 0x80;
  CHECK (!is_nul (&hi, 1));
}

/* All-zero buffers of every length up to 70, plus block-size boundaries.  */
TEST (is_nul_all_zero_various_lengths)
{
  static unsigned char buf[65536 + 1];
  memset (buf, 0, sizeof buf);
  for (size_t n = 0; n <= 70; n++)
    if (!is_nul (buf, n))
      UNIT_FAIL ("is_nul of %zu zeros returned false", n);
  size_t sizes[] = { 511, 512, 513, 4095, 4096, 4097, 65535, 65536, 65537 };
  for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++)
    if (!is_nul (buf, sizes[i]))
      UNIT_FAIL ("is_nul of %zu zeros returned false", sizes[i]);
}

/* A single nonzero byte at every position must be detected, for lengths that
   exercise the bytewise prefix and the memeq tail.  */
TEST (is_nul_detects_every_nonzero_position)
{
  static unsigned char buf[200];
  size_t lens[] = { 1, 2, 15, 16, 17, 31, 32, 33, 47, 48, 49, 64, 65, 100, 128, 129, 200 };
  for (size_t li = 0; li < sizeof lens / sizeof *lens; li++)
    {
      size_t n = lens[li];
      for (size_t pos = 0; pos < n; pos++)
        {
          memset (buf, 0, sizeof buf);
          buf[pos] = (pos & 1) ? 0xff : 0x01;
          if (is_nul (buf, n))
            UNIT_FAIL ("len %zu: nonzero at %zu not detected", n, pos);
          /* Nonzero byte just past the length is ignored.  */
          memset (buf, 0, sizeof buf);
          if (n < sizeof buf)
            {
              buf[n] = 7;
              if (!is_nul (buf, n))
                UNIT_FAIL ("len %zu: byte past the end was read", n);
            }
        }
    }
}

TEST (is_nul_large_last_byte_nonzero)
{
  size_t n = 1 << 20;
  unsigned char *buf = calloc (n, 1);
  CHECK (is_nul (buf, n));
  buf[n - 1] = 1;
  CHECK (!is_nul (buf, n));
  buf[n - 1] = 0;
  buf[n / 2] = 1;
  CHECK (!is_nul (buf, n));
  buf[n / 2] = 0;
  buf[16] = 1;
  CHECK (!is_nul (buf, n));
  CHECK (is_nul (buf, 16));
  /* Unaligned start.  */
  buf[16] = 0;
  CHECK (is_nul (buf + 3, n - 3));
  buf[n - 1] = 9;
  CHECK (!is_nul (buf + 3, n - 3));
  CHECK (is_nul (buf + 3, n - 4));
  free (buf);
}

TEST (is_nul_does_not_modify_buffer)
{
  unsigned char buf[40];
  memset (buf, 0, sizeof buf);
  buf[39] = 0x5a;
  unsigned char copy[40];
  memcpy (copy, buf, sizeof buf);
  CHECK (!is_nul (buf, 40));
  CHECK (is_nul (buf, 39));
  CHECK (memcmp (buf, copy, sizeof buf) == 0);
}

TEST (is_nul_file_hole_read)
{
  /* Data read back from a hole is all NUL.  */
  int fd = open ("sparse", O_RDWR | O_CREAT | O_TRUNC, 0600);
  CHECK (fd >= 0);
  CHECK_INT (ftruncate (fd, 8192), 0);
  CHECK_INT (pwrite (fd, "X", 1, 8191), 1);
  unsigned char buf[8192];
  CHECK_INT (pread (fd, buf, sizeof buf, 0), 8192);
  CHECK (is_nul (buf, 8191));
  CHECK (!is_nul (buf, 8192));
  close (fd);
}

/* ================= is_ENOTSUP ================= */

TEST (is_ENOTSUP_values)
{
  CHECK (is_ENOTSUP (ENOTSUP));
  CHECK (is_ENOTSUP (EOPNOTSUPP));
  CHECK (!is_ENOTSUP (0));
  CHECK (!is_ENOTSUP (-EOPNOTSUPP));
  CHECK (!is_ENOTSUP (EINVAL));
  CHECK (!is_ENOTSUP (ENOSYS));
  CHECK (!is_ENOTSUP (ENODATA));
  CHECK (!is_ENOTSUP (ENOTTY));
  CHECK (!is_ENOTSUP (EPERM));
  CHECK (!is_ENOTSUP (EOPNOTSUPP + 1));
  CHECK (!is_ENOTSUP (EOPNOTSUPP - 1));
}

TEST (is_ENOTSUP_does_not_touch_errno)
{
  errno = EBADF;
  CHECK (is_ENOTSUP (EOPNOTSUPP));
  CHECK_ERRNO (EBADF);
}
