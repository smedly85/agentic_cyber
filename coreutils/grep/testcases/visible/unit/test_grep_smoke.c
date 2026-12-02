/* grep.c smoke test: the signature of every function in grep.c and the
   system.h/search.h inline helpers it uses, and one end-to-end call.  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"

/* src/grep.c */
SIGNATURE (add_count, intmax_t, intmax_t, idx_t);
SIGNATURE (all_zeros, bool, const char *, idx_t);
SIGNATURE (asan_poison, void, const volatile void *, idx_t);
SIGNATURE (buf_has_encoding_errors, bool, char *, idx_t);
SIGNATURE (buf_has_nulls, bool, char *, idx_t);
SIGNATURE (clean_up_stdout, void, void);
SIGNATURE (clear_asan_poison, void, void);
SIGNATURE (color_cap_mt_fct, void, void);
SIGNATURE (color_cap_ne_fct, void, void);
SIGNATURE (color_cap_rv_fct, void, void);
SIGNATURE (compare_patterns, bool, const void *, const void *);
SIGNATURE (contains_encoding_error, bool, const char *, idx_t);
SIGNATURE (context_length_arg, void, const char *, intmax_t *);
SIGNATURE (drain_input, bool, int, const struct stat *);
SIGNATURE (exclude_options, int, bool);
SIGNATURE (fflush_errno, void, void);
SIGNATURE (fgrep_icase_available, bool, const char *, idx_t);
SIGNATURE (fgrep_icase_charlen, ptrdiff_t, const char *, idx_t, mbstate_t *);
SIGNATURE (fgrep_to_grep_pattern, void, char **, idx_t *);
SIGNATURE (file_must_have_nulls, bool, idx_t, int, const struct stat *);
SIGNATURE (fillbuf, bool, idx_t, const struct stat *);
SIGNATURE (finalize_input, void, int, const struct stat *, bool);
SIGNATURE (fputs_errno, void, const char *);
SIGNATURE (fwrite_errno, void, const void *, idx_t, idx_t);
SIGNATURE (get_nondigit_option, int, int, char *const *, intmax_t *);
SIGNATURE (grep, intmax_t, int, const struct stat *, bool *);
SIGNATURE (grepbuf, intmax_t, char *, const char *);
SIGNATURE (grep_command_line_arg, bool, const char *);
SIGNATURE (grepdesc, bool, int, bool);
SIGNATURE (grepdirent, bool, FTS *, FTSENT *, bool);
SIGNATURE (grepfile, bool, int, const char *, bool, bool);
SIGNATURE (hash_pattern, size_t, const void *, size_t);
SIGNATURE (initialize_unibyte_mask, void, void);
SIGNATURE (input_filename, const char *, void);
SIGNATURE (is_device_mode, bool, mode_t);
SIGNATURE (grep_main, int, int, char **);
SIGNATURE (nlscan, void, const char *);
SIGNATURE (open_symlink_nofollow_error, bool, int);
SIGNATURE (parse_grep_colors, void, void);
SIGNATURE (pattern_file_name, const char *, idx_t, idx_t *);
SIGNATURE (printf_errno, void, const char *, ...);
SIGNATURE (print_filename, void, void);
SIGNATURE (print_line_head, bool, char *, idx_t, const char *, char);
SIGNATURE (print_line_middle, char *, char *, char *, const char *, const char *);
SIGNATURE (print_line_tail, char *, char *, const char *, const char *);
SIGNATURE (print_offset, void, intmax_t, const char *);
SIGNATURE (print_sep, void, char);
SIGNATURE (prline, void, char *, char *, char);
SIGNATURE (prpending, void, const char *);
SIGNATURE (pr_sgr_end, void, const char *);
SIGNATURE (pr_sgr_end_if, void, const char *);
SIGNATURE (pr_sgr_start, void, const char *);
SIGNATURE (pr_sgr_start_if, void, const char *);
SIGNATURE (prtext, void, char *, char *);
SIGNATURE (putchar_errno, void, int);
SIGNATURE (reset, bool, int, const struct stat *);
SIGNATURE (setmatcher, int, const char *, int);
SIGNATURE (setup_ok_fold, void, void);
SIGNATURE (skip_devices, bool, bool);
SIGNATURE (skip_easy_bytes, const char *, const char *);
SIGNATURE (skipped_file, bool, const char *, bool, bool);
SIGNATURE (suppressible_error, void, int);
SIGNATURE (try_fgrep_pattern, int, int, char *, idx_t *);
SIGNATURE (update_patterns, idx_t, char *, idx_t, idx_t, const char *);
SIGNATURE (usable_st_size, bool, const struct stat *);
SIGNATURE (usage, void, int);
SIGNATURE (zap_nuls, void, char *, char *, char);

/* src/search.h */
SIGNATURE (imbrlen, ptrdiff_t, const char *, idx_t, mbstate_t *);
SIGNATURE (mb_clen, ptrdiff_t, const char *, idx_t, mbstate_t *);

/* src/system.h */
SIGNATURE (__asan_poison_memory_region, void, const volatile void *, size_t);
SIGNATURE (__asan_unpoison_memory_region, void, const volatile void *, size_t);
SIGNATURE (to_uchar, unsigned char, char);

TEST (smoke_grep_main_counts_matching_lines)
{
  write_file ("in", "abc\nxbz\nqqq\n", 0644);
  capture (stdout, "out");
  char *argv[] = { (char *) "grep", (char *) "-c", (char *) "b", (char *) "in", NULL };
  int status = grep_main (4, argv);
  fflush (stdout);
  CHECK_INT (status, 0);
  CHECK_STR (read_file ("out"), "2\n");
}
