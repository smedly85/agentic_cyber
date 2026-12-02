/* copy.c small helpers: is_ancestor, errno_unsupported, is_terminal_error,
   subst_suffix, copy_debug_string, copy_debug_sparse_string, emit_debug,
   emit_verbose.  */
#include "copy.c"
#include "unit.h"

SIGNATURE (is_ancestor, bool, const struct stat *, const struct dir_list *);
SIGNATURE (errno_unsupported, bool, int);
SIGNATURE (is_terminal_error, bool, int);
SIGNATURE (subst_suffix, char *, char const *, char const *, char const *);
SIGNATURE (copy_debug_string, char const *, enum copy_debug_val);
SIGNATURE (copy_debug_sparse_string, char const *, enum copy_debug_val);
SIGNATURE (emit_debug, void, const struct cp_options *);
SIGNATURE (emit_verbose, void, char const *, char const *, char const *,
           char const *);

/* ---------------- is_ancestor ---------------- */

static struct stat
st_of (ino_t ino, dev_t dev)
{
  struct stat st;
  memset (&st, 0, sizeof st);
  st.st_ino = ino;
  st.st_dev = dev;
  return st;
}

TEST (is_ancestor_empty_list)
{
  struct stat st = st_of (1, 1);
  CHECK (!is_ancestor (&st, NULL));
}

TEST (is_ancestor_single_entry)
{
  struct dir_list d = { NULL, 10, 3 };
  struct stat same = st_of (10, 3), other_ino = st_of (11, 3),
              other_dev = st_of (10, 4), both = st_of (11, 4);
  CHECK (is_ancestor (&same, &d));
  CHECK (!is_ancestor (&other_ino, &d));
  CHECK (!is_ancestor (&other_dev, &d));
  CHECK (!is_ancestor (&both, &d));
  /* list not modified */
  CHECK (d.parent == NULL && d.st_ino == 10 && d.st_dev == 3);
}

TEST (is_ancestor_walks_whole_chain)
{
  struct dir_list root = { NULL, 2, 1 };
  struct dir_list mid = { &root, 100, 1 };
  struct dir_list leaf = { &mid, 200, 7 };
  struct stat r = st_of (2, 1), m = st_of (100, 1), l = st_of (200, 7);
  struct stat mix1 = st_of (2, 7), mix2 = st_of (200, 1), none = st_of (3, 1);
  CHECK (is_ancestor (&r, &leaf));      /* last element */
  CHECK (is_ancestor (&m, &leaf));
  CHECK (is_ancestor (&l, &leaf));      /* first element */
  CHECK (!is_ancestor (&mix1, &leaf));  /* ino of one, dev of another */
  CHECK (!is_ancestor (&mix2, &leaf));
  CHECK (!is_ancestor (&none, &leaf));
  /* starting in the middle does not see later (child) entries */
  CHECK (!is_ancestor (&l, &mid));
  CHECK (is_ancestor (&r, &mid));
}

TEST (is_ancestor_real_directories)
{
  make_dir ("a", 0755);
  make_dir ("a/b", 0755);
  write_file ("a/b/f", "", 0644);
  struct stat sa, sb, sf, sdot;
  CHECK (stat ("a", &sa) == 0 && stat ("a/b", &sb) == 0
         && stat ("a/b/f", &sf) == 0 && stat (".", &sdot) == 0);
  struct dir_list la = { NULL, sa.st_ino, sa.st_dev };
  struct dir_list lb = { &la, sb.st_ino, sb.st_dev };
  CHECK (is_ancestor (&sa, &lb));       /* copying a into a/b: loop */
  CHECK (is_ancestor (&sb, &lb));
  CHECK (!is_ancestor (&sf, &lb));
  CHECK (!is_ancestor (&sdot, &lb));
  /* a symlink resolving to an ancestor is detected via stat */
  CHECK (symlink ("..", "a/b/up") == 0);
  struct stat sup;
  CHECK (stat ("a/b/up", &sup) == 0);
  CHECK (is_ancestor (&sup, &lb));
}

/* ---------------- errno_unsupported / is_terminal_error ---------------- */

TEST (errno_unsupported_values)
{
  CHECK (errno_unsupported (ENOTSUP));
  CHECK (errno_unsupported (EOPNOTSUPP));
  CHECK (errno_unsupported (ENODATA));
  int no[] = { 0, -1, EPERM, ENOENT, EIO, ENOSYS, EINVAL, ENOTTY, EACCES,
               ENOMEM, ENOSPC, EXDEV, E2BIG, INT_MAX, INT_MIN };
  for (size_t i = 0; i < sizeof no / sizeof *no; i++)
    CHECK (!errno_unsupported (no[i]));
}

TEST (errno_unsupported_does_not_touch_errno)
{
  errno = EXDEV;
  CHECK (errno_unsupported (ENODATA));
  CHECK_ERRNO (EXDEV);
}

TEST (is_terminal_error_values)
{
  CHECK (is_terminal_error (EIO));
  CHECK (is_terminal_error (ENOMEM));
  CHECK (is_terminal_error (ENOSPC));
  CHECK (is_terminal_error (EDQUOT));
  int no[] = { 0, -1, EPERM, ENOENT, EBADF, EINVAL, EXDEV, ENOTSUP, ENOSYS,
               EOPNOTSUPP, ENOTTY, EFBIG, EINTR, EAGAIN, EROFS, ENODATA,
               INT_MAX, INT_MIN };
  for (size_t i = 0; i < sizeof no / sizeof *no; i++)
    CHECK (!is_terminal_error (no[i]));
  errno = EINTR;
  CHECK (is_terminal_error (EIO));
  CHECK_ERRNO (EINTR);
}

/* ---------------- subst_suffix ---------------- */

TEST (subst_suffix_replaces_suffix)
{
  char const *s = "file.txt";
  char *r = subst_suffix (s, s + 4, ".bak");
  CHECK_STR (r, "file.bak");
  CHECK (r != s);
  CHECK_STR (s, "file.txt");            /* input untouched */
  free (r);
}

TEST (subst_suffix_append_at_end)
{
  char const *s = "dir/f";
  char *r = subst_suffix (s, s + strlen (s), "~");
  CHECK_STR (r, "dir/f~");
  free (r);
}

TEST (subst_suffix_whole_string)
{
  char const *s = "abc";
  char *r = subst_suffix (s, s, "xyz/q");
  CHECK_STR (r, "xyz/q");
  free (r);
}

TEST (subst_suffix_empty_newsuffix_truncates)
{
  char const *s = "abcdef";
  char *r = subst_suffix (s, s + 2, "");
  CHECK_STR (r, "ab");
  CHECK_INT (strlen (r), 2);
  free (r);
  char *e = subst_suffix ("", "", "");
  CHECK_STR (e, "");
  free (e);
}

TEST (subst_suffix_longer_and_shorter)
{
  char const *s = "a/b/c";
  char *r1 = subst_suffix (s, s + 4, "very-long-component-name");
  CHECK_STR (r1, "a/b/very-long-component-name");
  char *r2 = subst_suffix (s, s + 1, "");
  CHECK_STR (r2, "a");
  CHECK (r1 != r2);
  free (r1);
  free (r2);
}

TEST (subst_suffix_ignores_bytes_after_suffix_start)
{
  /* Only the prefix [str, suffix) is copied, even if str has embedded data
     after the suffix pointer.  */
  char buf[] = "keep\0junk";
  char *r = subst_suffix (buf, buf + 2, "XY");
  CHECK_STR (r, "keXY");
  free (r);
}

TEST (subst_suffix_large)
{
  size_t n = 100000;
  char *big = malloc (n + 1);
  memset (big, 'q', n);
  big[n] = '\0';
  char *r = subst_suffix (big, big + n - 1, "END");
  CHECK_INT (strlen (r), n - 1 + 3);
  CHECK (memcmp (r, big, n - 1) == 0);
  CHECK_STR (r + n - 1, "END");
  free (r);
  free (big);
}

/* ---------------- copy_debug_string / copy_debug_sparse_string ---------- */

TEST (copy_debug_string_values)
{
  CHECK_STR (copy_debug_string (COPY_DEBUG_NO), "no");
  CHECK_STR (copy_debug_string (COPY_DEBUG_YES), "yes");
  CHECK_STR (copy_debug_string (COPY_DEBUG_AVOIDED), "avoided");
  CHECK_STR (copy_debug_string (COPY_DEBUG_UNSUPPORTED), "unsupported");
  CHECK_STR (copy_debug_string (COPY_DEBUG_UNKNOWN), "unknown");
  /* static strings: same pointer each time */
  CHECK (copy_debug_string (COPY_DEBUG_NO) == copy_debug_string (COPY_DEBUG_NO));
}

TEST (copy_debug_sparse_string_values)
{
  CHECK_STR (copy_debug_sparse_string (COPY_DEBUG_NO), "no");
  CHECK_STR (copy_debug_sparse_string (COPY_DEBUG_YES), "zeros");
  CHECK_STR (copy_debug_sparse_string (COPY_DEBUG_EXTERNAL), "SEEK_HOLE");
  CHECK_STR (copy_debug_sparse_string (COPY_DEBUG_EXTERNAL_INTERNAL),
             "SEEK_HOLE + zeros");
  CHECK_STR (copy_debug_sparse_string (COPY_DEBUG_UNKNOWN), "unknown");
}

/* ---------------- emit_debug ---------------- */

TEST (emit_debug_prints_for_data_copy)
{
  struct cp_options x;
  cp_options_default (&x);
  x.data_copy_required = true;
  capture (stdout, "out");
  /* the static copy_debug starts zeroed: all unknown */
  emit_debug (&x);
  copy_debug.offload = COPY_DEBUG_YES;
  copy_debug.reflink = COPY_DEBUG_UNSUPPORTED;
  copy_debug.sparse_detection = COPY_DEBUG_EXTERNAL_INTERNAL;
  emit_debug (&x);
  copy_debug.offload = COPY_DEBUG_AVOIDED;
  copy_debug.reflink = COPY_DEBUG_NO;
  copy_debug.sparse_detection = COPY_DEBUG_YES;
  emit_debug (&x);
  copy_debug.offload = COPY_DEBUG_UNSUPPORTED;
  copy_debug.reflink = COPY_DEBUG_AVOIDED;
  copy_debug.sparse_detection = COPY_DEBUG_EXTERNAL;
  emit_debug (&x);
  copy_debug.offload = COPY_DEBUG_NO;
  copy_debug.reflink = COPY_DEBUG_YES;
  copy_debug.sparse_detection = COPY_DEBUG_NO;
  emit_debug (&x);
  fflush (stdout);
  CHECK_STR (read_file ("out"),
             "copy offload: unknown, reflink: unknown, sparse detection: unknown\n"
             "copy offload: yes, reflink: unsupported, sparse detection: SEEK_HOLE + zeros\n"
             "copy offload: avoided, reflink: no, sparse detection: zeros\n"
             "copy offload: unsupported, reflink: avoided, sparse detection: SEEK_HOLE\n"
             "copy offload: no, reflink: yes, sparse detection: no\n");
  /* emit_debug does not reset the recorded state */
  CHECK_INT (copy_debug.offload, COPY_DEBUG_NO);
  CHECK_INT (copy_debug.reflink, COPY_DEBUG_YES);
  CHECK_INT (copy_debug.sparse_detection, COPY_DEBUG_NO);
}

TEST (emit_debug_silent_for_links_and_attributes_only)
{
  struct cp_options x;
  cp_options_default (&x);
  copy_debug.offload = COPY_DEBUG_YES;
  copy_debug.reflink = COPY_DEBUG_YES;
  copy_debug.sparse_detection = COPY_DEBUG_YES;
  capture (stdout, "out");
  capture (stderr, "err");
  x.data_copy_required = false;         /* --attributes-only */
  emit_debug (&x);
  x.data_copy_required = true;
  x.hard_link = true;                   /* -l */
  emit_debug (&x);
  x.hard_link = false;
  x.symbolic_link = true;               /* -s */
  emit_debug (&x);
  x.hard_link = true;
  emit_debug (&x);
  fflush (NULL);
  CHECK_STR (read_file ("out"), "");
  CHECK_STR (read_file ("err"), "");
}

/* ---------------- emit_verbose ---------------- */

TEST (emit_verbose_plain)
{
  capture (stdout, "out");
  emit_verbose ("%s -> %s", "src", "dst", NULL);
  fflush (stdout);
  CHECK_STR (read_file ("out"), "'src' -> 'dst'\n");
}

TEST (emit_verbose_with_backup)
{
  capture (stdout, "out");
  emit_verbose ("%s -> %s", "a", "b", "b~");
  fflush (stdout);
  CHECK_STR (read_file ("out"), "'a' -> 'b' (backup: 'b~')\n");
}

TEST (emit_verbose_quotes_special_names)
{
  capture (stdout, "out");
  emit_verbose ("%s -> %s", "with space", "it's", "new\nline");
  emit_verbose ("renamed %s -> %s", "", "-x", NULL);
  fflush (stdout);
  CHECK_STR (read_file ("out"),
             "'with space' -> \"it's\" (backup: 'new'$'\\n''line')\n"
             "renamed '' -> '-x'\n");
}

TEST (emit_verbose_other_formats)
{
  capture (stdout, "out");
  emit_verbose ("%s => %s", "x", "y", NULL);
  emit_verbose ("copied %s to %s", "a/b", "c/d", "c/d.~1~");
  fflush (stdout);
  CHECK_STR (read_file ("out"),
             "'x' => 'y'\ncopied 'a/b' to 'c/d' (backup: 'c/d.~1~')\n");
}

TEST (emit_verbose_writes_nothing_to_stderr)
{
  capture (stdout, "out");
  capture (stderr, "err");
  emit_verbose ("%s -> %s", "s", "d", "bk");
  fflush (NULL);
  CHECK_STR (read_file ("err"), "");
  CHECK_STR (read_file ("out"), "'s' -> 'd' (backup: 'bk')\n");
}
