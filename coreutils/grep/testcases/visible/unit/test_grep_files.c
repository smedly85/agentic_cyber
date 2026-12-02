/* grep.c per-file driver: grepdesc (fstat failure, device and --exclude
   skipping, -r on a non-directory, input==output detection, -c/-l/-L
   output and status, --line-buffered, closing), grepfile (open errors,
   O_NOFOLLOW, O_NONBLOCK for skipped devices), finalize_input and
   drain_input (stdin left positioned after the last selected line, pipes
   drained, splice to /dev/null), grep_command_line_arg (stdin, --label),
   open_symlink_nofollow_error, skip_devices and is_device_mode.  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_output_util.h"

SIGNATURE (grepdesc, bool, int, bool);
SIGNATURE (grepfile, bool, int, const char *, bool, bool);
SIGNATURE (finalize_input, void, int, const struct stat *, bool);
SIGNATURE (drain_input, bool, int, const struct stat *);
SIGNATURE (grep_command_line_arg, bool, const char *);
SIGNATURE (open_symlink_nofollow_error, bool, int);
SIGNATURE (skip_devices, bool, bool);
SIGNATURE (is_device_mode, bool, mode_t);

static bool
fd_is_open (int fd)
{
  return 0 <= fcntl (fd, F_GETFD);
}

static int
open_ro (char const *name)
{
  int fd = open (name, O_RDONLY);
  if (fd < 0)
    UNIT_FAIL ("open %s: %s", name, strerror (errno));
  return fd;
}

/* ---- is_device_mode, skip_devices, open_symlink_nofollow_error ---- */

TEST (is_device_mode_cases)
{
  CHECK (is_device_mode (S_IFCHR | 0666));
  CHECK (is_device_mode (S_IFBLK | 0660));
  CHECK (is_device_mode (S_IFSOCK | 0777));
  CHECK (is_device_mode (S_IFIFO | 0600));
  CHECK (!is_device_mode (S_IFREG | 0644));
  CHECK (!is_device_mode (S_IFDIR | 0755));
  CHECK (!is_device_mode (S_IFLNK | 0777));
  CHECK (!is_device_mode (0));
}

TEST (skip_devices_by_policy)
{
  devices = READ_COMMAND_LINE_DEVICES;
  CHECK (!skip_devices (true));
  CHECK (skip_devices (false));
  devices = READ_DEVICES;
  CHECK (!skip_devices (true));
  CHECK (!skip_devices (false));
  devices = SKIP_DEVICES;
  CHECK (skip_devices (true));
  CHECK (skip_devices (false));
}

TEST (open_symlink_nofollow_error_cases)
{
  CHECK (open_symlink_nofollow_error (ELOOP));
  CHECK (open_symlink_nofollow_error (EMLINK));
  CHECK (!open_symlink_nofollow_error (ENOENT));
  CHECK (!open_symlink_nofollow_error (EACCES));
  CHECK (!open_symlink_nofollow_error (0));
}

/* ---- grepdesc ---- */

TEST (grepdesc_match_returns_false_and_closes)
{
  out_setup ("b");
  write_file ("f", "a\nb\n", 0644);
  int fd = open_ro ("f");
  filename = "f";
  out_capture ("o");
  CHECK (!grepdesc (fd, true));
  CHECK (!fd_is_open (fd));
  CHECK_FILE ("o", "b\n");
}

TEST (grepdesc_no_match_returns_true)
{
  out_setup ("z");
  write_file ("f", "a\nb\n", 0644);
  filename = "f";
  out_capture ("o");
  CHECK (grepdesc (open_ro ("f"), true));
  CHECK_FILE ("o", "");
}

TEST (grepdesc_fstat_failure_reports_and_also_close_failure)
{
  out_setup ("b");
  filename = "gone";
  err_capture ("e");
  CHECK (grepdesc (77, true));
  CHECK (errseen);
  /* fstat fails with EBADF, then closing the bad descriptor fails too.  */
  CHECK_FILE ("e", "grep: gone: Bad file descriptor\n"
              "grep: gone: Bad file descriptor\n");
}

TEST (grepdesc_stdin_is_not_closed)
{
  out_setup ("b");
  set_stdin ("b\n");
  filename = NULL;
  out_capture ("o");
  CHECK (!grepdesc (STDIN_FILENO, true));
  CHECK (fd_is_open (STDIN_FILENO));
  CHECK_FILE ("o", "b\n");
}

TEST (grepdesc_skips_a_fifo_under_devices_skip)
{
  out_setup ("b");
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  int fd = open ("p", O_RDONLY | O_NONBLOCK);
  devices = SKIP_DEVICES;
  filename = "p";
  out_capture ("o");
  CHECK (grepdesc (fd, true));
  CHECK (!fd_is_open (fd));
  CHECK (!errseen);
  CHECK_FILE ("o", "");
}

TEST (grepdesc_skips_a_non_command_line_device_by_default)
{
  out_setup ("b");
  int fd = open ("/dev/null", O_RDONLY);
  if (fd < 0)
    SKIP ("no /dev/null");
  filename = "/dev/null";
  CHECK (grepdesc (fd, false));
  CHECK (!fd_is_open (fd));
}

TEST (grepdesc_reads_a_command_line_device_by_default)
{
  out_setup ("b");
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK (write (p[1], "b\n", 2) == 2);
  close (p[1]);
  filename = "pipe";
  out_capture ("o");
  CHECK (!grepdesc (p[0], true));
  CHECK_FILE ("o", "b\n");
}

TEST (grepdesc_excluded_command_line_file_is_skipped)
{
  out_setup ("b");
  write_file ("a.txt", "b\n", 0644);
  excluded_patterns[1] = new_exclude ();
  add_exclude (excluded_patterns[1], "*.txt", exclude_options (true));
  filename = "a.txt";
  out_capture ("o");
  CHECK (grepdesc (open_ro ("a.txt"), true));
  /* Not a command-line argument: the command-line patterns do not apply.  */
  CHECK (!grepdesc (open_ro ("a.txt"), false));
  CHECK_FILE ("o", "b\n");
}

TEST (grepdesc_excluded_stdin_is_still_read)
{
  out_setup ("b");
  excluded_patterns[1] = new_exclude ();
  add_exclude (excluded_patterns[1], "*", exclude_options (true));
  set_stdin ("b\n");
  filename = "x";
  out_capture ("o");
  CHECK (!grepdesc (STDIN_FILENO, true));
  CHECK_FILE ("o", "b\n");
}

TEST (grepdesc_recursive_on_a_regular_file_prints_no_name)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  directories = RECURSE_DIRECTORIES;
  out_file = -1;
  filename = "f";
  out_capture ("o");
  CHECK (!grepdesc (open_ro ("f"), true));
  CHECK_INT (out_file, 0);
  CHECK_FILE ("o", "b\n");
}

TEST (grepdesc_recursive_on_a_directory_prints_names)
{
  out_setup ("b");
  make_dir ("d", 0755);
  write_file ("d/f", "b\n", 0644);
  directories = RECURSE_DIRECTORIES;
  out_file = -1;
  filename = "d";
  out_capture ("o");
  int fd = open_ro ("d");
  CHECK (!grepdesc (fd, true));
  CHECK_INT (out_file, 1);
  CHECK (!fd_is_open (fd));
  CHECK_FILE ("o", "d/f:b\n");
}

TEST (grepdesc_skip_directories_when_not_on_command_line)
{
  out_setup ("b");
  make_dir ("d", 0755);
  directories = SKIP_DIRECTORIES;
  filename = "d";
  err_capture ("e");
  int fd = open_ro ("d");
  CHECK (grepdesc (fd, false));
  CHECK (!fd_is_open (fd));
  CHECK (!errseen);
  CHECK_FILE ("e", "");
}

TEST (grepdesc_read_directories_reports_eisdir)
{
  out_setup ("b");
  make_dir ("d", 0755);
  filename = "d";
  err_capture ("e");
  CHECK (grepdesc (open_ro ("d"), true));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: d: Is a directory\n");
}

/* Stdout is the regular file OUT; record it as main () does.  */
static void
stdout_is (char const *out)
{
  fflush (stdout);
  int fd = open (out, O_WRONLY | O_APPEND | O_CREAT, 0644);
  dup2 (fd, STDOUT_FILENO);
  close (fd);
  fstat (STDOUT_FILENO, &out_stat);
}

TEST (grepdesc_input_is_also_the_output)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  stdout_is ("f");
  filename = "f";
  err_capture ("e");
  int fd = open_ro ("f");
  CHECK (grepdesc (fd, true));
  CHECK (errseen);
  CHECK (!fd_is_open (fd));
  CHECK_FILE ("e", "grep: f: input file is also the output\n");
  CHECK_FILE ("f", "b\n");
}

TEST (grepdesc_input_is_also_the_output_silent_with_s)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  stdout_is ("f");
  suppress_errors = true;
  filename = "f";
  err_capture ("e");
  CHECK (grepdesc (open_ro ("f"), true));
  CHECK (errseen);
  CHECK_FILE ("e", "");
}

TEST (grepdesc_input_is_output_allowed_when_it_cannot_loop)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  stdout_is ("f");
  filename = "f";
  err_capture ("e");
  max_count = 1;                       /* -m1 */
  CHECK (!grepdesc (open_ro ("f"), true));
  max_count = INTMAX_MAX;
  out_quiet = done_on_match = true;    /* -q-like */
  CHECK (!grepdesc (open_ro ("f"), true));
  out_quiet = false;
  list_files = LISTFILES_MATCHING;     /* -l */
  CHECK (!grepdesc (open_ro ("f"), true));
  CHECK (!errseen);
  CHECK_FILE ("e", "");
  CHECK_FILE ("f", "b\nb\nf\n");
}

TEST (grepdesc_other_file_with_regular_stdout_is_fine)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  stdout_is ("out");
  filename = "f";
  CHECK (!grepdesc (open_ro ("f"), true));
  CHECK_FILE ("out", "b\n");
}

TEST (grepdesc_count_with_and_without_filename)
{
  out_setup ("b");
  write_file ("f", "b\nb\nc\n", 0644);
  write_file ("g", "c\n", 0644);
  count_matches = out_quiet = true;
  out_capture ("o");
  filename = "f";
  CHECK (!grepdesc (open_ro ("f"), true));
  out_file = 1;
  filename = "g";
  CHECK (grepdesc (open_ro ("g"), true));
  filename_mask = 0;
  filename = "f";
  CHECK (!grepdesc (open_ro ("f"), true));
  color_option = 1;
  filename_mask = ~0;
  CHECK (!grepdesc (open_ro ("f"), true));
  CHECK_FILE ("o", "2\ng:0\nf\0" "2\n"
              "\33[35m\33[Kf\33[m\33[K\33[36m\33[K:\33[m\33[K2\n");
}

TEST (grepdesc_count_line_buffered_flushes)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  count_matches = out_quiet = line_buffered = true;
  out_capture ("o");
  setvbuf (stdout, NULL, _IOFBF, 1 << 16);
  filename = "f";
  CHECK (!grepdesc (open_ro ("f"), true));
  size_t len;
  char *d = slurp ("o", &len);
  CHECK_MEM (d, len, "1\n");
}

TEST (grepdesc_files_with_matches)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  write_file ("g", "c\n", 0644);
  list_files = LISTFILES_MATCHING;
  out_quiet = done_on_match = true;
  out_capture ("o");
  filename = "f";
  CHECK (!grepdesc (open_ro ("f"), true));
  filename = "g";
  CHECK (grepdesc (open_ro ("g"), true));
  filename_mask = 0;
  filename = "f";
  CHECK (!grepdesc (open_ro ("f"), true));
  CHECK_FILE ("o", "f\nf\0");
}

TEST (grepdesc_files_without_match)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  write_file ("g", "c\n", 0644);
  list_files = LISTFILES_NONMATCHING;
  out_quiet = done_on_match = true;
  out_capture ("o");
  filename = "f";
  CHECK (!grepdesc (open_ro ("f"), true));   /* a line was selected */
  filename = "g";
  CHECK (grepdesc (open_ro ("g"), true));    /* listed, but status 1 */
  CHECK_FILE ("o", "g\n");
}

TEST (grepdesc_list_files_line_buffered_flushes)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  list_files = LISTFILES_MATCHING;
  out_quiet = done_on_match = line_buffered = true;
  out_capture ("o");
  setvbuf (stdout, NULL, _IOFBF, 1 << 16);
  filename = "f";
  CHECK (!grepdesc (open_ro ("f"), true));
  size_t len;
  char *d = slurp ("o", &len);
  CHECK_MEM (d, len, "f\n");
}

TEST (grepdesc_list_files_leaves_stdin_where_reading_stopped)
{
  out_setup ("b");
  set_stdin ("b\nmore\n");
  list_files = LISTFILES_MATCHING;
  out_quiet = done_on_match = true;
  out_capture ("o");
  filename = NULL;
  CHECK (!grepdesc (STDIN_FILENO, true));
  /* No finalize_input for -l/-L: the offset is wherever the read ended.  */
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 7);
  CHECK_FILE ("o", "(standard input)\n");
}

/* ---- finalize_input and drain_input through grepdesc on stdin ---- */

TEST (grepdesc_stdin_max_count_leaves_offset_after_last_selected_line)
{
  out_setup ("b");
  set_stdin ("a\nb1\nb2\nc\n");
  max_count = 1;
  out_capture ("o");
  CHECK (!grepdesc (STDIN_FILENO, true));
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 5);
  CHECK_FILE ("o", "b1\n");
}

TEST (grepdesc_stdin_max_count_with_trailing_context)
{
  out_setup ("b");
  set_stdin ("b1\nx\ny\nz\n");
  max_count = 1;
  out_after = 1;
  out_capture ("o");
  CHECK (!grepdesc (STDIN_FILENO, true));
  /* The offset is after the last selected line, not after the context.  */
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 3);
  CHECK_FILE ("o", "b1\nx\n");
}

TEST (grepdesc_stdin_offset_is_relative_to_the_starting_offset)
{
  out_setup ("b");
  set_stdin ("skip\na\nb1\nb2\n");
  lseek (STDIN_FILENO, 5, SEEK_SET);
  max_count = 1;
  out_capture ("o");
  CHECK (!grepdesc (STDIN_FILENO, true));
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 10);
  CHECK_FILE ("o", "b1\n");
}

TEST (grepdesc_stdin_binary_early_stop_seeks_to_end)
{
  out_setup ("b");
  write_data (".in", "b\0\nb\nrest\n", 11, 0644);
  freopen (".in", "r", stdin);
  out_capture ("o");
  err_capture ("e");
  CHECK (!grepdesc (STDIN_FILENO, true));
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 11);
  CHECK_FILE ("e", "grep: (standard input): binary file matches\n");
}

TEST (finalize_input_cases_on_a_seekable_stdin)
{
  out_setup ("b");
  set_stdin ("0123456789");
  struct stat st;
  fstat (STDIN_FILENO, &st);
  seek_failed = false;
  /* Not stdin: nothing happens.  */
  int fd = open_ro (".unit-stdin");
  outleft = 0;
  bufoffset = 9;
  after_last_match = 2;
  finalize_input (fd, &st, false);
  CHECK_INT (lseek (fd, 0, SEEK_CUR), 0);
  /* outleft == 0: seek back to after the last selected line.  */
  finalize_input (STDIN_FILENO, &st, false);
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 2);
  /* ... unless already there, or seeking is not possible.  */
  lseek (STDIN_FILENO, 7, SEEK_SET);
  bufoffset = after_last_match = 3;
  finalize_input (STDIN_FILENO, &st, false);
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 7);
  bufoffset = 9;
  seek_failed = true;
  finalize_input (STDIN_FILENO, &st, false);
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 7);
  seek_failed = false;
  /* outleft != 0 and EOF seen: nothing to do.  */
  outleft = 5;
  finalize_input (STDIN_FILENO, &st, true);
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 7);
  /* outleft != 0, stopped early: skip to the end.  */
  finalize_input (STDIN_FILENO, &st, false);
  CHECK_INT (lseek (STDIN_FILENO, 0, SEEK_CUR), 10);
  CHECK (!errseen);
}

TEST (finalize_input_drains_a_pipe)
{
  out_setup ("b");
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK (write (p[1], "leftover data", 13) == 13);
  close (p[1]);
  dup2 (p[0], STDIN_FILENO);
  struct stat st;
  fstat (STDIN_FILENO, &st);
  seek_failed = true;
  outleft = 1;
  finalize_input (STDIN_FILENO, &st, false);
  char c;
  CHECK_INT (read (STDIN_FILENO, &c, 1), 0);
  CHECK (!errseen);
}

TEST (finalize_input_reports_a_failed_seek_back)
{
  out_setup ("b");
  struct stat st = { .st_mode = S_IFREG };
  close (STDIN_FILENO);
  seek_failed = false;
  outleft = 0;
  bufoffset = 9;
  after_last_match = 2;
  filename = NULL;
  err_capture ("e");
  finalize_input (STDIN_FILENO, &st, false);
  CHECK (errseen);
  CHECK_FILE ("e", "grep: (standard input): Bad file descriptor\n");
}

TEST (finalize_input_reports_a_failed_drain)
{
  out_setup ("b");
  make_dir ("d", 0755);
  int fd = open_ro ("d");
  dup2 (fd, STDIN_FILENO);
  struct stat st;
  fstat (STDIN_FILENO, &st);
  seek_failed = true;     /* forces the drain */
  outleft = 1;
  filename = "dir";
  err_capture ("e");
  finalize_input (STDIN_FILENO, &st, false);
  CHECK (errseen);
  CHECK_FILE ("e", "grep: dir: Is a directory\n");
}

TEST (finalize_input_end_seek_failure_falls_back_to_draining)
{
  out_setup ("b");
  struct stat st = { .st_mode = S_IFREG };
  close (STDIN_FILENO);
  seek_failed = false;
  outleft = 1;
  filename = "in";
  err_capture ("e");
  finalize_input (STDIN_FILENO, &st, false);
  CHECK (errseen);
  CHECK_FILE ("e", "grep: in: Bad file descriptor\n");
}

TEST (drain_input_reads_a_regular_file_to_the_end)
{
  out_setup ("b");
  FILE *f = fopen ("f", "w");
  fill_stream (f, 'x', 5 * bufalloc + 3);
  fclose (f);
  int fd = open_ro ("f");
  struct stat st;
  fstat (fd, &st);
  CHECK (drain_input (fd, &st));
  CHECK_INT (lseek (fd, 0, SEEK_CUR), 5 * bufalloc + 3);
}

TEST (drain_input_read_error)
{
  out_setup ("b");
  make_dir ("d", 0755);
  int fd = open_ro ("d");
  struct stat st;
  fstat (fd, &st);
  errno = 0;
  CHECK (!drain_input (fd, &st));
  CHECK_ERRNO (EISDIR);
}

/* A pipe with LEN bytes queued and its write end closed.  */
static int
filled_pipe (size_t len, struct stat *st)
{
  int p[2];
  CHECK (pipe (p) == 0);
  char buf[4096];
  memset (buf, 'z', sizeof buf);
  while (len)
    {
      size_t n = len < sizeof buf ? len : sizeof buf;
      CHECK (write (p[1], buf, n) == (ssize_t) n);
      len -= n;
    }
  close (p[1]);
  fstat (p[0], st);
  return p[0];
}

TEST (drain_input_splices_a_pipe_to_dev_null)
{
  out_setup ("b");
  int nul = open ("/dev/null", O_WRONLY);
  if (nul < 0)
    SKIP ("no /dev/null");
  fflush (stdout);
  dup2 (nul, STDOUT_FILENO);
  dev_null_output = true;
  struct stat st;
  int fd = filled_pipe (50000, &st);
  CHECK (drain_input (fd, &st));
  char c;
  CHECK_INT (read (fd, &c, 1), 0);
}

TEST (drain_input_splice_unsupported_falls_back_to_reading)
{
  out_setup ("b");
  /* splice into a file opened for appending fails with EINVAL.  */
  stdout_is ("out");
  dev_null_output = true;
  struct stat st;
  int fd = filled_pipe (1000, &st);
  CHECK (drain_input (fd, &st));
  char c;
  CHECK_INT (read (fd, &c, 1), 0);
  CHECK_FILE ("out", "");
}

TEST (drain_input_splice_error)
{
  out_setup ("b");
  fflush (stdout);
  close (STDOUT_FILENO);
  dev_null_output = true;
  struct stat st;
  int fd = filled_pipe (10, &st);
  errno = 0;
  CHECK (!drain_input (fd, &st));
  CHECK_ERRNO (EBADF);
}

TEST (drain_input_pipe_without_dev_null_output_reads)
{
  out_setup ("b");
  dev_null_output = false;
  struct stat st;
  int fd = filled_pipe (60000, &st);   /* within the pipe's capacity */
  CHECK (drain_input (fd, &st));
  char c;
  CHECK_INT (read (fd, &c, 1), 0);
}

/* ---- grepfile ---- */

TEST (grepfile_opens_and_searches)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  filename = "f";
  out_capture ("o");
  CHECK (!grepfile (AT_FDCWD, "f", true, true));
  CHECK_FILE ("o", "b\n");
}

TEST (grepfile_relative_to_a_directory_descriptor)
{
  out_setup ("b");
  make_dir ("d", 0755);
  write_file ("d/f", "b\n", 0644);
  int dfd = open ("d", O_RDONLY | O_DIRECTORY);
  filename = "d/f";
  out_capture ("o");
  CHECK (!grepfile (dfd, "f", false, false));
  CHECK_FILE ("o", "b\n");
}

TEST (grepfile_missing_file)
{
  out_setup ("b");
  filename = "nope";
  err_capture ("e");
  CHECK (grepfile (AT_FDCWD, "nope", true, true));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: nope: No such file or directory\n");
}

TEST (grepfile_missing_file_with_s)
{
  out_setup ("b");
  suppress_errors = true;
  filename = "nope";
  err_capture ("e");
  CHECK (grepfile (AT_FDCWD, "nope", false, false));
  CHECK (errseen);
  CHECK_FILE ("e", "");
}

TEST (grepfile_symlink_not_followed_is_silently_skipped)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  CHECK (symlink ("f", "l") == 0);
  filename = "l";
  out_capture ("o");
  err_capture ("e");
  CHECK (grepfile (AT_FDCWD, "l", false, false));
  CHECK (!errseen);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "");
}

TEST (grepfile_symlink_followed)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  CHECK (symlink ("f", "l") == 0);
  filename = "l";
  out_capture ("o");
  CHECK (!grepfile (AT_FDCWD, "l", true, false));
  CHECK_FILE ("o", "b\n");
}

TEST (grepfile_dangling_symlink_followed_is_an_error)
{
  out_setup ("b");
  CHECK (symlink ("nowhere", "l") == 0);
  filename = "l";
  err_capture ("e");
  CHECK (grepfile (AT_FDCWD, "l", true, true));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: l: No such file or directory\n");
}

TEST (grepfile_dangling_symlink_not_followed_is_silent)
{
  out_setup ("b");
  CHECK (symlink ("nowhere", "l") == 0);
  filename = "l";
  err_capture ("e");
  CHECK (grepfile (AT_FDCWD, "l", false, false));
  CHECK (!errseen);
  CHECK_FILE ("e", "");
}

TEST (grepfile_unreadable_file_without_follow_is_reported)
{
  if (geteuid () == 0)
    SKIP ("root can read any file");
  out_setup ("b");
  write_file ("f", "b\n", 0000);
  filename = "f";
  err_capture ("e");
  CHECK (grepfile (AT_FDCWD, "f", false, false));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: f: Permission denied\n");
}

TEST (grepfile_skipped_fifo_is_opened_nonblocking)
{
  out_setup ("b");
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  devices = SKIP_DEVICES;
  filename = "p";
  alarm (5);         /* a blocking open would hang here */
  CHECK (grepfile (AT_FDCWD, "p", true, true));
  CHECK (!errseen);
}

/* ---- grep_command_line_arg ---- */

TEST (grep_command_line_arg_dash_reads_stdin_with_label)
{
  out_setup ("b");
  set_stdin ("b\n");
  label = (char *) "LBL";
  out_file = 1;
  out_capture ("o");
  CHECK (!grep_command_line_arg ("-"));
  CHECK_STR (filename, "LBL");
  CHECK_FILE ("o", "LBL:b\n");
}

TEST (grep_command_line_arg_dash_without_label)
{
  out_setup ("b");
  set_stdin ("b\n");
  out_file = 1;
  binary = true;            /* -U: a no-op on POSIX, but exercised */
  out_capture ("o");
  CHECK (!grep_command_line_arg ("-"));
  CHECK_FILE ("o", "(standard input):b\n");
}

TEST (grep_command_line_arg_file_operand)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  out_file = 1;
  out_capture ("o");
  err_capture ("e");
  CHECK (!grep_command_line_arg ("f"));
  CHECK_STR (filename, "f");
  CHECK (grep_command_line_arg ("./missing"));
  CHECK (errseen);
  CHECK_FILE ("o", "f:b\n");
  CHECK_FILE ("e", "grep: ./missing: No such file or directory\n");
}

TEST (grep_command_line_arg_follows_command_line_symlinks)
{
  out_setup ("b");
  write_file ("f", "b\n", 0644);
  CHECK (symlink ("f", "l") == 0);
  out_capture ("o");
  CHECK (!grep_command_line_arg ("l"));
  CHECK_FILE ("o", "b\n");
}

/* ---- added by the independent review of this area ---- */

/* A command-line FIFO is opened without O_NONBLOCK (devices default to
   READ_COMMAND_LINE_DEVICES), so grep waits for a writer and reads what
   it writes; a nonblocking open would see end of file at once.  */
TEST (grepfile_command_line_fifo_waits_for_its_writer)
{
  out_setup ("b");
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  fflush (NULL);
  pid_t w = fork ();
  if (w == 0)
    {
      usleep (200 * 1000);
      int fd = open ("p", O_WRONLY);
      if (fd < 0 || write (fd, "b\n", 2) != 2)
        _exit (1);
      _exit (0);
    }
  alarm (10);
  filename = "p";
  out_capture ("o");
  CHECK (!grepfile (AT_FDCWD, "p", true, true));
  int st;
  waitpid (w, &st, 0);
  CHECK_FILE ("o", "b\n");
}

/* Below the command line, devices are skipped by default, so even
   grepfile () opens a FIFO nonblocking (it must not hang without a
   writer) and grepdesc () then skips it.  */
TEST (grepfile_non_command_line_fifo_is_opened_nonblocking_by_default)
{
  out_setup ("b");
  if (mkfifo ("p", 0600) != 0)
    SKIP ("mkfifo: %s", strerror (errno));
  CHECK_INT (devices, READ_COMMAND_LINE_DEVICES);
  alarm (5);
  filename = "p";
  out_capture ("o");
  err_capture ("e");
  CHECK (grepfile (AT_FDCWD, "p", true, false));
  CHECK (!errseen);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "");
}

/* Followed links report every open failure, ELOOP included.  */
TEST (grepfile_followed_symlink_loop_is_an_error)
{
  out_setup ("b");
  CHECK (symlink ("l", "l") == 0);
  filename = "l";
  err_capture ("e");
  CHECK (grepfile (AT_FDCWD, "l", true, true));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: l: Too many levels of symbolic links\n");
}

/* Command-line operands are matched against the command-line --exclude
   set (excluded_patterns[1]), so grep_command_line_arg -> grepfile ->
   grepdesc must keep command_line true all the way.  */
TEST (grep_command_line_arg_applies_command_line_excludes)
{
  out_setup ("x");
  write_file ("f.txt", "x\n", 0644);
  write_file ("g", "x\n", 0644);
  excluded_patterns[1] = new_exclude ();
  add_exclude (excluded_patterns[1], "*.txt", exclude_options (true));
  out_file = 1;
  out_capture ("o");
  CHECK (grep_command_line_arg ("f.txt"));
  CHECK (!grep_command_line_arg ("g"));
  CHECK (!errseen);
  CHECK_FILE ("o", "g:x\n");
}

/* drain_input () only splices when stdout is /dev/null: a pipe drained
   while stdout is a regular file must not leak into the output.  */
TEST (drain_input_pipe_with_regular_stdout_writes_nothing)
{
  out_setup ("b");
  /* A plain (not O_APPEND) regular file, which splice could write to.  */
  fflush (stdout);
  int ofd = open ("out", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  dup2 (ofd, STDOUT_FILENO);
  close (ofd);
  dev_null_output = false;
  struct stat st;
  int fd = filled_pipe (3000, &st);
  CHECK (drain_input (fd, &st));
  char c;
  CHECK_INT (read (fd, &c, 1), 0);
  CHECK_FILE ("out", "");
}

static int
open_dev_null_stdout (void)
{
  int nul = open ("/dev/null", O_WRONLY);
  if (nul < 0)
    SKIP ("no /dev/null");
  fflush (stdout);
  dup2 (nul, STDOUT_FILENO);
  close (nul);
  return 0;
}

TEST (drain_input_splices_a_single_byte)
{
  out_setup ("b");
  open_dev_null_stdout ();
  dev_null_output = true;
  struct stat st;
  int fd = filled_pipe (1, &st);
  CHECK (drain_input (fd, &st));
  char c;
  CHECK_INT (read (fd, &c, 1), 0);
}

/* More than one splice: a writer keeps the pipe busy with more than one
   pipe-full; every splice goes to stdout (/dev/null), none to stderr.  */
TEST (drain_input_splices_repeatedly_to_stdout_only)
{
  out_setup ("b");
  open_dev_null_stdout ();
  err_capture ("e");
  dev_null_output = true;
  int p[2];
  CHECK (pipe (p) == 0);
  fflush (NULL);
  pid_t w = fork ();
  if (w == 0)
    {
      close (p[0]);
      char buf[4096];
      memset (buf, 'z', sizeof buf);
      for (int i = 0; i < 100; i++)
        if (write (p[1], buf, sizeof buf) != sizeof buf)
          _exit (1);
      _exit (0);
    }
  close (p[1]);
  struct stat st;
  fstat (p[0], &st);
  alarm (10);
  CHECK (drain_input (p[0], &st));
  int ws;
  waitpid (w, &ws, 0);
  CHECK (WIFEXITED (ws) && WEXITSTATUS (ws) == 0);
  CHECK_FILE ("e", "");
}

/* Standard input is never skipped as a device, even with -D skip.  */
TEST (grepdesc_stdin_pipe_is_read_even_when_skipping_devices)
{
  out_setup ("b");
  devices = SKIP_DEVICES;
  int p[2];
  CHECK (pipe (p) == 0);
  CHECK (write (p[1], "b\n", 2) == 2);
  close (p[1]);
  dup2 (p[0], STDIN_FILENO);
  close (p[0]);
  filename = NULL;
  out_capture ("o");
  CHECK (!grepdesc (STDIN_FILENO, true));
  CHECK_FILE ("o", "b\n");
}

/* Standard input that is a directory is read (and fails with EISDIR)
   whatever -d says: it is neither recursed into nor skipped.  */
TEST (grepdesc_stdin_directory_is_read_under_r_and_d_skip)
{
  out_setup ("b");
  make_dir ("d", 0755);
  write_file ("d/f", "b\n", 0644);
  int fd = open ("d", O_RDONLY | O_DIRECTORY);
  dup2 (fd, STDIN_FILENO);
  close (fd);
  out_capture ("o");
  err_capture ("e");
  directories = RECURSE_DIRECTORIES;
  out_file = -1;
  filename = NULL;
  CHECK (grepdesc (STDIN_FILENO, true));
  directories = SKIP_DIRECTORIES;
  CHECK (grepdesc (STDIN_FILENO, true));
  CHECK (errseen);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "grep: (standard input): Is a directory\n"
              "grep: (standard input): Is a directory\n");
}

/* input==output is refused for -m 2 (only -m 1 is safe).  */
TEST (grepdesc_input_is_also_the_output_with_max_count_two)
{
  out_setup ("b");
  write_file ("f", "b\nb\nb\n", 0644);
  stdout_is ("f");
  filename = "f";
  err_capture ("e");
  max_count = 2;
  CHECK (grepdesc (open_ro ("f"), true));
  CHECK (errseen);
  CHECK_FILE ("e", "grep: f: input file is also the output\n");
  max_count = 1;
  errseen = false;
  CHECK (!grepdesc (open_ro ("f"), true));
  CHECK (!errseen);
  CHECK_FILE ("f", "b\nb\nb\nb\n");
}

/* Without --line-buffered, -c and -l output stays buffered until exit,
   where close_stdout reports the write error (status 2).  */
TEST (count_and_list_to_dev_full_report_a_write_error_at_exit)
{
  if (access ("/dev/full", W_OK) != 0)
    SKIP ("/dev/full is not available");
  write_file ("f", "x\n", 0644);
  CHECK_INT (run_main_io (ARGV ("-c", "x", "f"), NULL, "/dev/full"), 2);
  CHECK_FILE ("e", "grep: write error: No space left on device\n");
  CHECK_INT (run_main_io (ARGV ("-l", "x", "f"), NULL, "/dev/full"), 2);
  CHECK_FILE ("e", "grep: write error: No space left on device\n");
  CHECK_INT (run_main_io (ARGV ("-L", "y", "f"), NULL, "/dev/full"), 2);
  CHECK_FILE ("e", "grep: write error: No space left on device\n");
}

/* -q with -m N (N > 1): done_on_match is not set, but -q still keeps
   out_quiet, so nothing is printed before the exit.  */
TEST (quiet_with_max_count_prints_nothing)
{
  write_file ("f", "x\nx\nx\n", 0644);
  CHECK_INT (RUN ("-q", "-m", "5", "x", "f"), 0);
  CHECK_FILE ("o", "");
  CHECK_FILE ("e", "");
}
