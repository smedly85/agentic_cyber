/* Small helpers behind grep's options: exclude_options () and skipped_file ()
   (--include/--exclude/--exclude-dir, -d skip), skip_devices () and
   is_device_mode () (-D), input_filename () (--label), and the system.h /
   search.h inline helpers: to_uchar (), imbrlen (), mb_clen () and the
   non-ASan stubs asan_poison (), clear_asan_poison (),
   __asan_poison_memory_region () and __asan_unpoison_memory_region ().  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (exclude_options, int, bool);
SIGNATURE (skipped_file, bool, const char *, bool, bool);
SIGNATURE (skip_devices, bool, bool);
SIGNATURE (is_device_mode, bool, mode_t);
SIGNATURE (input_filename, const char *, void);
SIGNATURE (to_uchar, unsigned char, char);
SIGNATURE (imbrlen, ptrdiff_t, const char *, idx_t, mbstate_t *);
SIGNATURE (mb_clen, ptrdiff_t, const char *, idx_t, mbstate_t *);
SIGNATURE (asan_poison, void, const volatile void *, idx_t);
SIGNATURE (clear_asan_poison, void, void);
SIGNATURE (__asan_poison_memory_region, void, const volatile void *, size_t);
SIGNATURE (__asan_unpoison_memory_region, void, const volatile void *, size_t);

/* ---- exclude_options ---- */

TEST (exclude_options_values)
{
  CHECK_INT (exclude_options (true), EXCLUDE_WILDCARDS);
  CHECK_INT (exclude_options (false), EXCLUDE_WILDCARDS | EXCLUDE_ANCHORED);
}

/* ---- skipped_file ---- */

static void
add_like_main (struct exclude **sets, char const *pat, int extra)
{
  for (int cmd = 0; cmd < 2; cmd++)
    {
      if (!sets[cmd])
        sets[cmd] = new_exclude ();
      add_exclude (sets[cmd], pat, extra | exclude_options (cmd));
    }
}

TEST (skipped_file_no_patterns)
{
  CHECK (!skipped_file ("a.c", true, false));
  CHECK (!skipped_file ("a.c", false, false));
  CHECK (!skipped_file ("d", true, true));
  CHECK (!skipped_file ("d", false, true));
}

TEST (skipped_file_exclude_and_include)
{
  add_like_main (excluded_patterns, "*.c", 0);
  CHECK (skipped_file ("a.c", true, false));
  CHECK (skipped_file ("a.c", false, false));
  CHECK (!skipped_file ("a.h", true, false));
  /* Command-line names match after any '/', others only as a whole.  */
  CHECK (skipped_file ("dir/a.c", true, false));
  add_like_main (excluded_patterns, "sub", 0);
  CHECK (skipped_file ("x/sub", true, false));
  CHECK (!skipped_file ("x/sub", false, false));
  CHECK (skipped_file ("sub", false, false));
  /* File patterns never apply to directories.  */
  CHECK (!skipped_file ("sub", false, true));
}

TEST (skipped_file_include_only)
{
  add_like_main (excluded_patterns, "*.c", EXCLUDE_INCLUDE);
  CHECK (!skipped_file ("a.c", false, false));
  CHECK (skipped_file ("a.h", false, false));
  CHECK (skipped_file ("a.h", true, false));
}

TEST (skipped_file_directories)
{
  add_like_main (excluded_directory_patterns, "sub", 0);
  CHECK (skipped_file ("sub", false, true));
  CHECK (skipped_file ("sub", true, true));
  CHECK (skipped_file ("a/sub", true, true));
  CHECK (!skipped_file ("a/sub", false, true));
  CHECK (!skipped_file ("sub", false, false));
  /* The implicit "." of -r is never skipped.  */
  omit_dot_slash = true;
  CHECK (!skipped_file ("sub", true, true));
  CHECK (skipped_file ("sub", false, true));
}

TEST (skipped_file_directories_skip_action)
{
  directories = SKIP_DIRECTORIES;
  CHECK (skipped_file ("d", true, true));
  CHECK (skipped_file ("d", false, true));
  omit_dot_slash = true;
  CHECK (skipped_file (".", true, true));
  CHECK (!skipped_file ("f", true, false));
}

/* ---- devices ---- */

TEST (is_device_mode_types)
{
  CHECK (is_device_mode (S_IFCHR | 0666));
  CHECK (is_device_mode (S_IFBLK | 0600));
  CHECK (is_device_mode (S_IFSOCK | 0777));
  CHECK (is_device_mode (S_IFIFO | 0644));
  CHECK (!is_device_mode (S_IFREG | 0644));
  CHECK (!is_device_mode (S_IFDIR | 0755));
  CHECK (!is_device_mode (S_IFLNK | 0777));
  CHECK (!is_device_mode (0));
}

TEST (is_device_mode_real_files)
{
  struct stat st;
  CHECK (stat ("/dev/null", &st) == 0 && is_device_mode (st.st_mode));
  CHECK (stat (".", &st) == 0 && !is_device_mode (st.st_mode));
  CHECK (mkfifo ("p", 0600) == 0);
  CHECK (stat ("p", &st) == 0 && is_device_mode (st.st_mode));
}

TEST (skip_devices_actions)
{
  CHECK_INT (devices, READ_COMMAND_LINE_DEVICES);
  CHECK (!skip_devices (true));
  CHECK (skip_devices (false));
  devices = READ_DEVICES;
  CHECK (!skip_devices (true));
  CHECK (!skip_devices (false));
  devices = SKIP_DEVICES;
  CHECK (skip_devices (true));
  CHECK (skip_devices (false));
}

TEST (main_devices_in_recursion)
{
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  make_dir ("d", 0755);
  write_file ("d/f", "x\n", 0644);
  if (mkfifo ("d/p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  /* Devices met while recursing are skipped by default (and by -D skip):
     opening the FIFO would block.  */
  CHECK_RUN (RUN ("-r", "x", "d"), 0, "d/f:x\n", "");
  CHECK_RUN (RUN ("-r", "-D", "skip", "x", "d"), 0, "d/f:x\n", "");
}

/* ---- input_filename ---- */

TEST (input_filename_default_and_set)
{
  CHECK (filename == nullptr);
  CHECK_STR (input_filename (), "(standard input)");
  CHECK_STR (filename, "(standard input)");
  filename = "lbl";
  CHECK_STR (input_filename (), "lbl");
  filename = "";
  CHECK_STR (input_filename (), "");
}

/* ---- system.h / search.h ---- */

TEST (to_uchar_values)
{
  CHECK_INT (to_uchar ('a'), 97);
  CHECK_INT (to_uchar ('\0'), 0);
  CHECK_INT (to_uchar ((char) -1), 255);
  CHECK_INT (to_uchar ((char) 0x80), 128);
  for (int i = CHAR_MIN; i <= CHAR_MAX; i++)
    CHECK_INT (to_uchar (i), (unsigned char) i);
}

TEST (asan_stubs_do_nothing)
{
  char buf[16] = "abcdefghijklmno";
  __asan_poison_memory_region (buf, sizeof buf);
  CHECK_STR (buf, "abcdefghijklmno");     /* still readable */
  __asan_unpoison_memory_region (buf, sizeof buf);
  asan_poison (buf, 4);
  buf[0] = 'z';
  clear_asan_poison ();
  CHECK_STR (buf, "zbcdefghijklmno");
  __asan_poison_memory_region (nullptr, 0);
  asan_poison (nullptr, 0);
}

static ptrdiff_t
ib (char const *s, idx_t n)
{
  mbstate_t mbs; mbszero (&mbs);
  return imbrlen (s, n, &mbs);
}

static ptrdiff_t
mc (char const *s, idx_t n)
{
  mbstate_t mbs; mbszero (&mbs);
  return mb_clen (s, n, &mbs);
}

TEST (imbrlen_utf8)
{
  opt_locale ("C.UTF-8");
  CHECK_INT (ib ("a", 1), 1);
  CHECK_INT (ib ("", 1), 0);                  /* the null character */
  CHECK_INT (ib ("\xc3\xa9", 2), 2);
  CHECK_INT (ib ("\xe2\x82\xac", 3), 3);
  CHECK_INT (ib ("\xf0\x9f\x98\x80", 4), 4);
  CHECK_INT (ib ("\xff", 1), -1);
  CHECK_INT (ib ("\x80", 1), -1);
  CHECK_INT (ib ("\xc3(", 2), -1);
  CHECK_INT (ib ("\xc3", 1), -2);
  CHECK_INT (ib ("\xe2\x82", 2), -2);
  /* Only N bytes are looked at.  */
  CHECK_INT (ib ("\xc3\xa9", 1), -2);
}

TEST (imbrlen_keeps_shift_state)
{
  opt_locale ("C.UTF-8");
  mbstate_t mbs; mbszero (&mbs);
  CHECK_INT (imbrlen ("\xe2", 1, &mbs), -2);
  CHECK_INT (imbrlen ("\x82", 1, &mbs), -2);
  CHECK_INT (imbrlen ("\xac" "z", 2, &mbs), 1);
  CHECK (mbsinit (&mbs));
}

TEST (imbrlen_c_locale)
{
  opt_locale ("C");
  CHECK_INT (ib ("a", 1), 1);
  CHECK_INT (ib ("", 1), 0);
  for (int c = 1; c <= UCHAR_MAX; c++)
    {
      char s[1] = { c };
      CHECK_INT (ib (s, 1), localeinfo.sbctowc[c] == WEOF ? -1 : 1);
    }
}

TEST (mb_clen_uses_cache)
{
  opt_locale ("C.UTF-8");
  CHECK_INT (mc ("a", 1), 1);
  /* Unlike mbrlen, the null character has length 1.  */
  CHECK_INT (mc ("", 1), 1);
  CHECK_INT (localeinfo.sbclen[0xff], -1);
  CHECK_INT (mc ("\xff", 1), -1);
  CHECK_INT (mc ("\x80" "a", 2), -1);
  /* Lead bytes are -2 in the cache, so mbrlen decides.  */
  CHECK_INT (localeinfo.sbclen[0xc3], -2);
  CHECK_INT (mc ("\xc3\xa9", 2), 2);
  CHECK_INT (mc ("\xc3", 1), -2);
  CHECK_INT (mc ("\xc3" "a", 2), -1);
  CHECK_INT (mc ("\xe2\x82\xac", 3), 3);
}

TEST (mb_clen_c_locale)
{
  opt_locale ("C");
  for (int c = 0; c <= UCHAR_MAX; c++)
    {
      char s[2] = { c, 'x' };
      CHECK_INT (mc (s, 2), localeinfo.sbclen[c]);
      CHECK (localeinfo.sbclen[c] == 1 || localeinfo.sbclen[c] == -1);
    }
  CHECK_INT (mc ("\xff", 1), localeinfo.sbclen[0xff]);
}
