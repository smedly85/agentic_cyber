/* sort.c smoke test: signatures of every function compiled in this build, and one
   trivial run. link_failure and symbol_address exist only when sort dlopens
   libcrypto (DLOPEN_LIBCRYPTO && HAVE_OPENSSL_MD5); this build has no OpenSSL, so
   they are not compiled and link_libcrypto is empty. The system.h helpers sort.c
   uses are asserted here too.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"

SIGNATURE (cleanup, void, void);
SIGNATURE (sighandler, void, int);
SIGNATURE (sort_die, void, char const *, char const *);
SIGNATURE (usage, void, int);
SIGNATURE (cs_enter, void, struct cs_status *);
SIGNATURE (cs_leave, void, struct cs_status const *);
SIGNATURE (proctab_hasher, size_t, void const *, size_t);
SIGNATURE (proctab_comparator, bool, void const *, void const *);
SIGNATURE (reap, pid_t, pid_t);
SIGNATURE (register_proc, void, struct tempnode *);
SIGNATURE (delete_proc, bool, pid_t);
SIGNATURE (wait_proc, void, pid_t);
SIGNATURE (reap_exited, void, void);
SIGNATURE (reap_some, void, void);
SIGNATURE (reap_all, void, void);
SIGNATURE (exit_cleanup, void, void);
SIGNATURE (create_temp_file, struct tempnode *, int *, bool);
SIGNATURE (get_outstatus, struct stat *, void);
SIGNATURE (stream_open, FILE *, char const *, char const *);
SIGNATURE (xfopen, FILE *, char const *, char const *);
SIGNATURE (xfclose, void, FILE *, char const *);
SIGNATURE (move_fd, void, int, int);
SIGNATURE (posix_spawn_file_actions_move_fd, int, posix_spawn_file_actions_t *, int, int);
SIGNATURE (get_resolved_compress_program, char const *, void);
SIGNATURE (pipe_child, int, pid_t *, int *, int, bool, size_t);
SIGNATURE (maybe_create_temp, struct tempnode *, FILE **, bool);
SIGNATURE (create_temp, struct tempnode *, FILE **);
SIGNATURE (open_temp, FILE *, struct tempnode *);
SIGNATURE (add_temp_dir, void, char const *);
SIGNATURE (zaptemp, void, char const *);
SIGNATURE (struct_month_cmp, int, void const *, void const *);
SIGNATURE (inittables, void, void);
SIGNATURE (specify_nmerge, void, int, char, char const *);
SIGNATURE (specify_sort_size, void, int, char, char const *);
SIGNATURE (specify_nthreads, size_t, int, char, char const *);
SIGNATURE (default_sort_size, size_t, void);
SIGNATURE (sort_buffer_size, size_t, FILE *const *, size_t, char *const *, size_t, size_t);
SIGNATURE (initbuf, void, struct buffer *, size_t, size_t);
SIGNATURE (buffer_linelim, struct line *, struct buffer const *);
SIGNATURE (begfield, char *, struct line const *, struct keyfield const *);
SIGNATURE (limfield, char *, struct line const *, struct keyfield const *);
SIGNATURE (fillbuf, bool, struct buffer *, FILE *, char const *);
SIGNATURE (traverse_raw_number, char, char const **);
SIGNATURE (find_unit_order, int, char const *);
SIGNATURE (human_numcompare, int, char const *, char const *);
SIGNATURE (numcompare, int, char const *, char const *);
SIGNATURE (nan_compare, int, long double, long double);
SIGNATURE (general_numcompare, int, char const *, char const *);
SIGNATURE (getmonth, int, char const *, char **);
SIGNATURE (link_libcrypto, void, void);
SIGNATURE (random_md5_state_init, void, char const *);
SIGNATURE (xstrxfrm, size_t, char *restrict, char const *restrict, size_t);
SIGNATURE (compare_random, int, char *restrict, size_t, char *restrict, size_t);
SIGNATURE (debug_width, size_t, char const *, char const *);
SIGNATURE (mark_key, void, size_t, size_t);
SIGNATURE (key_numeric, bool, struct keyfield const *);
SIGNATURE (debug_key, void, struct line const *, struct keyfield const *);
SIGNATURE (debug_line, void, struct line const *);
SIGNATURE (default_key_compare, bool, struct keyfield const *);
SIGNATURE (key_to_opts, void, struct keyfield const *, char *);
SIGNATURE (key_warnings, void, struct keyfield const *, bool);
SIGNATURE (diff_reversed, int, int, bool);
SIGNATURE (keycompare, int, struct line const *, struct line const *);
SIGNATURE (compare, int, struct line const *, struct line const *);
SIGNATURE (write_line, void, struct line const *, FILE *, char const *);
SIGNATURE (check, bool, char const *, char);
SIGNATURE (open_input_files, size_t, struct sortfile *, size_t, FILE ***);
SIGNATURE (mergefps, void, struct sortfile *, size_t, size_t, FILE *, char const *, FILE **);
SIGNATURE (mergefiles, size_t, struct sortfile *, size_t, size_t, FILE *, char const *);
SIGNATURE (mergelines, void, struct line *restrict, size_t, struct line const *restrict);
SIGNATURE (sequential_sort, void, struct line *restrict, size_t, struct line *restrict, bool);
SIGNATURE (merge_tree_init, struct merge_node *, size_t, size_t, struct line *);
SIGNATURE (merge_tree_destroy, void, size_t, struct merge_node *);
SIGNATURE (init_node, struct merge_node *, struct merge_node *restrict, struct merge_node *restrict,
           struct line *, size_t, size_t, bool);
SIGNATURE (compare_nodes, int, void const *, void const *);
SIGNATURE (lock_node, void, struct merge_node *);
SIGNATURE (unlock_node, void, struct merge_node *);
SIGNATURE (queue_destroy, void, struct merge_node_queue *);
SIGNATURE (queue_init, void, struct merge_node_queue *, size_t);
SIGNATURE (queue_insert, void, struct merge_node_queue *, struct merge_node *);
SIGNATURE (queue_pop, struct merge_node *, struct merge_node_queue *);
SIGNATURE (write_unique, void, struct line const *, FILE *, char const *);
SIGNATURE (mergelines_node, void, struct merge_node *restrict, size_t, FILE *, char const *);
SIGNATURE (queue_check_insert, void, struct merge_node_queue *, struct merge_node *);
SIGNATURE (queue_check_insert_parent, void, struct merge_node_queue *, struct merge_node *);
SIGNATURE (merge_loop, void, struct merge_node_queue *, size_t, FILE *, char const *);
SIGNATURE (sortlines_thread, void *, void *);
SIGNATURE (sortlines, void, struct line *restrict, size_t, size_t, struct merge_node *,
           struct merge_node_queue *, FILE *, char const *);
SIGNATURE (avoid_trashing_input, void, struct sortfile *, size_t, size_t, char const *);
SIGNATURE (check_inputs, void, char *const *, size_t);
SIGNATURE (check_output, void, char const *);
SIGNATURE (merge, void, struct sortfile *, size_t, size_t, char const *);
SIGNATURE (sort, void, char *const *, size_t, char const *, size_t);
SIGNATURE (insertkey, void, struct keyfield *);
SIGNATURE (badfieldspec, void, char const *, char const *);
SIGNATURE (incompatible_options, void, char const *);
SIGNATURE (check_ordering_compatibility, void, void);
SIGNATURE (parse_field_count, char const *, char const *, size_t *, char const *);
SIGNATURE (set_ordering, char *, char const *, struct keyfield *, enum blanktype);
SIGNATURE (key_init, struct keyfield *, struct keyfield *);
SIGNATURE (sort_main, int, int, char **);
/* system.h helpers used by sort.c.  */
SIGNATURE (initialize_exit_failure, void, int);
SIGNATURE (select_plural, unsigned long int, uintmax_t);
SIGNATURE (to_uchar, unsigned char, char);
SIGNATURE (usable_st_size, bool, struct stat const *);
SIGNATURE (oputs_, void, char const *, char const *);
SIGNATURE (oprintf_, void, char const *, char const *, ...);
SIGNATURE (emit_stdin_note, void, void);
SIGNATURE (emit_mandatory_arg_note, void, void);
SIGNATURE (emit_ancillary_info, void, char const *);

TEST (smoke_main_sorts_file)
{
  write_file ("in", "b\n10\na\n9\n", 0644);
  char *argv[] = { (char *) "sort", (char *) "-n", (char *) "-o", (char *) "out",
                   (char *) "in", NULL };
  CHECK_EXITS (EXIT_SUCCESS, exit (sort_main (5, argv)));
  char *out = read_file ("out");
  CHECK_STR (out, "a\nb\n9\n10\n");
  free (out);
}
