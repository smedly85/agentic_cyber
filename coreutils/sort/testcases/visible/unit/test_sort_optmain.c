/* sort.c: main's option parsing.  Every option's effect on sort.c's globals
   (dumped by test_options_util.h's atexit handler after main returns), every
   diagnostic and exit status of the parser, key inheritance from the global
   options, ordering incompatibilities, --files0-from, -c/-C, POSIXLY_CORRECT
   operand handling, _POSIX2_VERSION and the obsolete +POS1 [-POS2] key
   syntax, -y, and the environment main reads (LC_ALL, TMPDIR).  The --debug
   annotations and warnings are in test_sort_optdebug.c, --help/--version in
   test_sort_optusage.c, the locale and fault paths main cannot reach in the
   C locales of this image in test_sort_optlimits.c.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include <dirent.h>
#include "test_options_util.h"

SIGNATURE (sort_main, int, int, char **);

/* The state main leaves behind with no options at all.  */
#define DEFAULT_TAIL                                                      \
  "tab=default\n"                                                         \
  "eol=10 unique=0 stable=0 reverse=0 debug=0\n"                          \
  "nmerge=16 sort_size=0\n"                                               \
  "temp_dirs=/tmp\n"                                                      \
  "compress=(none)\n"                                                     \
  "decimal=. thousands=128 ignored=0 hard_collate=0\n"

static void
write_bytes (char const *path, char const *data, size_t n)
{
  int fd = open (path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0 || write (fd, data, n) != (ssize_t) n)
    UNIT_FAIL ("write %s", path);
  close (fd);
}

#define CHECK_STATE(expected) CHECK_STR (run_state, expected)

/* ---------- no options ---------- */

TEST (main_no_args_sorts_stdin)
{
  run_dump = true;
  run_stdin = "b\nc\na\n";
  CHECK_INT (RUN0 (), 0);
  CHECK_STR (run_out, "a\nb\nc\n");
  CHECK_STR (run_err, "");
  CHECK_STATE (DEFAULT_TAIL);
}

TEST (main_empty_input)
{
  CHECK_INT (RUN0 (), 0);
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, "");
}

TEST (main_dash_operand_is_stdin)
{
  run_stdin = "2\n1\n";
  write_file ("f", "0\n3\n", 0644);
  CHECK_INT (RUN ("f", "-"), 0);
  CHECK_STR (run_out, "0\n1\n2\n3\n");
  /* "-" twice reads stdin once */
  CHECK_INT (RUN ("-", "-"), 0);
  CHECK_STR (run_out, "1\n2\n");
}

TEST (main_operands_in_order)
{
  write_file ("a", "z\nb\n", 0644);
  write_file ("b", "y\na", 0644);  /* no final newline: one is supplied */
  CHECK_INT (RUN ("a", "b"), 0);
  CHECK_STR (run_out, "a\nb\ny\nz\n");
  CHECK_STR (run_err, "");
}

TEST (main_missing_operand_fails_before_sorting)
{
  write_file ("a", "x\n", 0644);
  CHECK_INT (RUN ("a", "nosuch"), 2);
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, "sort: cannot read: nosuch: No such file or directory\n");
}

/* ---------- unknown options and missing arguments ---------- */

TEST (main_invalid_short_option)
{
  CHECK_INT (RUN ("-x"), 2);
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, "sort: invalid option -- 'x'\n" TRY);
  /* inside a bundle */
  CHECK_INT (RUN ("-nX"), 2);
  CHECK_STR (run_err, "sort: invalid option -- 'X'\n" TRY);
  /* the name in "Try" is argv[0], the prefix the short name */
  run_argv0 = "/bin/gsort";
  CHECK_INT (RUN ("-x"), 2);
  CHECK_STR (run_err, "/bin/gsort: invalid option -- 'x'\n"
             "Try '/bin/gsort --help' for more information.\n");
}

TEST (main_invalid_long_option)
{
  CHECK_INT (RUN ("--bogus"), 2);
  CHECK_STR (run_err, "sort: unrecognized option '--bogus'\n" TRY);
  CHECK_INT (RUN ("--debug=1"), 2);
  CHECK_STR (run_err, "sort: option '--debug' doesn't allow an argument\n" TRY);
}

TEST (main_missing_required_arguments)
{
  static char const *const shorts[] = { "-k", "-o", "-S", "-t", "-T", "-y" };
  for (size_t i = 0; i < countof (shorts); i++)
    {
      CHECK_INT (RUN (shorts[i]), 2);
      char want[128];
      snprintf (want, sizeof want, "sort: option requires an argument -- '%c'\n"
                TRY, shorts[i][1]);
      CHECK_STR (run_err, want);
    }
  static char const *const longs[] =
    { "--batch-size", "--buffer-size", "--compress-program",
      "--field-separator", "--files0-from", "--key", "--output", "--parallel",
      "--random-source", "--sort", "--temporary-directory" };
  for (size_t i = 0; i < countof (longs); i++)
    {
      CHECK_INT (RUN (longs[i]), 2);
      char want[128];
      snprintf (want, sizeof want, "sort: option '%s' requires an argument\n"
                TRY, longs[i]);
      CHECK_STR (run_err, want);
    }
}

TEST (main_long_option_abbreviations)
{
  run_dump = true;
  CHECK_INT (RUN ("--rev", "--uniq", "--stab", "--zero", "--ignore-l",
                  "--field=:", "--temp=t", "--buffer=2", "--batch=3"), 0);
  CHECK_STATE ("key s=max sc=0 e=max ec=0 [<>r]\n"
               "tab=58\n"
               "eol=0 unique=1 stable=1 reverse=1 debug=0\n"
               "nmerge=3 sort_size=2048\n"
               "temp_dirs=t\n"
               "compress=(none)\n"
               "decimal=. thousands=128 ignored=0 hard_collate=0\n");
}

/* ---------- global ordering options ---------- */

TEST (main_each_ordering_option_builds_the_global_key)
{
  static struct { char const *opt, *flags; } const t[] = {
    { "-b", "<>" }, { "-d", "d" }, { "-f", "f" }, { "-g", "g" },
    { "-h", "h" }, { "-i", "i" }, { "-M", "M" }, { "-n", "n" },
    { "-R", "R" }, { "-V", "V" },
    { "--ignore-leading-blanks", "<>" }, { "--dictionary-order", "d" },
    { "--ignore-case", "f" }, { "--general-numeric-sort", "g" },
    { "--human-numeric-sort", "h" }, { "--ignore-nonprinting", "i" },
    { "--month-sort", "M" }, { "--numeric-sort", "n" },
    { "--random-sort", "R" }, { "--version-sort", "V" },
    { "--sort=general-numeric", "g" }, { "--sort=human-numeric", "h" },
    { "--sort=month", "M" }, { "--sort=numeric", "n" },
    { "--sort=random", "R" }, { "--sort=version", "V" },
    { "--sort=gen", "g" }, { "--sort=h", "h" }, { "--sort=mo", "M" },
    { "--sort=n", "n" }, { "--sort=ran", "R" }, { "--sort=v", "V" },
  };
  run_dump = true;
  for (size_t i = 0; i < countof (t); i++)
    {
      CHECK_INT (RUN (t[i].opt), 0);
      char want[128];
      snprintf (want, sizeof want, "key s=max sc=0 e=max ec=0 [%s]\n", t[i].flags);
      if (strncmp (run_state, want, strlen (want)) != 0)
        UNIT_FAIL ("%s: state starts \"%.60s\", expected \"%s\"", t[i].opt,
                   run_state, want);
      CHECK_STR (run_state + strlen (want), DEFAULT_TAIL);
    }
}

TEST (main_reverse_alone_adds_no_key)
{
  run_dump = true;
  run_stdin = "a\nc\nb\n";
  CHECK_INT (RUN ("-r"), 0);
  CHECK_STR (run_out, "c\nb\na\n");
  CHECK_STATE ("tab=default\n"
               "eol=10 unique=0 stable=0 reverse=1 debug=0\n"
               "nmerge=16 sort_size=0\n"
               "temp_dirs=/tmp\n"
               "compress=(none)\n"
               "decimal=. thousands=128 ignored=0 hard_collate=0\n");
  CHECK_INT (RUN ("--reverse"), 0);
  CHECK_CONTAINS (run_state, "reverse=1");
}

TEST (main_global_options_combine)
{
  run_dump = true;
  CHECK_INT (RUN ("-bfnr"), 0);
  CHECK_PREFIX (run_state, "key s=max sc=0 e=max ec=0 [<>fnr]\n");
  CHECK_CONTAINS (run_state, "reverse=1");
  /* -d wins over -i in either order; -i alone is -i */
  CHECK_INT (RUN ("-d", "-i"), 0);
  CHECK_PREFIX (run_state, "key s=max sc=0 e=max ec=0 [d]\n");
  CHECK_INT (RUN ("-i", "-d"), 0);
  CHECK_PREFIX (run_state, "key s=max sc=0 e=max ec=0 [d]\n");
  /* -i with -R or -f is compatible */
  CHECK_INT (RUN ("-iRf"), 0);
  CHECK_PREFIX (run_state, "key s=max sc=0 e=max ec=0 [ifR]\n");
}

TEST (main_sort_word_invalid_or_ambiguous)
{
  CHECK_INT (RUN ("--sort=bad"), 1);
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, "sort: invalid argument 'bad' for '--sort'\n"
             "Valid arguments are:\n"
             "  - 'general-numeric'\n"
             "  - 'human-numeric'\n"
             "  - 'month'\n"
             "  - 'numeric'\n"
             "  - 'random'\n"
             "  - 'version'\n" TRY);
  CHECK_INT (RUN ("--sort="), 1);
  CHECK (strncmp (run_err, "sort: ambiguous argument '' for '--sort'\n", 41) == 0);
  CHECK_INT (RUN ("--sort=N"), 1);  /* case matters */
  CHECK (strncmp (run_err, "sort: invalid argument 'N' for '--sort'\n", 40) == 0);
}

TEST_XFAIL (main_sort_word_invalid_exits_2,
            "an invalid --sort argument exits 1, the status sort reserves for "
            "-c disorder (other irregular exits must be > 1, sort.c:110-119): "
            "XARGMATCH at sort.c:4604 calls ARGMATCH_DIE, which lib/config.h:21 "
            "defines as usage (EXIT_FAILURE)")
{
  CHECK_INT (RUN ("--sort=bad"), SORT_FAILURE);
}

TEST_XFAIL (main_check_word_invalid_exits_2,
            "an invalid --check argument exits 1, indistinguishable from "
            "'input is not sorted' (sort.c:110-119): XARGMATCH at sort.c:4627 "
            "calls ARGMATCH_DIE, which lib/config.h:21 defines as "
            "usage (EXIT_FAILURE)")
{
  run_stdin = "a\nb\n";
  CHECK_INT (RUN ("--check=bad"), SORT_FAILURE);
}

/* ---------- ordering incompatibilities (check_ordering_compatibility) ---------- */

TEST (main_incompatible_global_orderings)
{
  static struct { char const *a, *b, *msg; } const t[] = {
    { "-n", "-M", "-Mn" }, { "-n", "-g", "-gn" }, { "-n", "-h", "-hn" },
    { "-g", "-M", "-gM" }, { "-h", "-g", "-gh" }, { "-n", "-V", "-nV" },
    { "-n", "-R", "-nR" }, { "-n", "-d", "-dn" }, { "-n", "-i", "-in" },
    { "-M", "-R", "-MR" }, { "-g", "-d", "-dg" }, { "-h", "-i", "-hi" },
    { "--sort=random", "-n", "-nR" },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      CHECK_INT (RUN (t[i].a, t[i].b), 2);
      char want[96];
      snprintf (want, sizeof want, "sort: options '%s' are incompatible\n", t[i].msg);
      CHECK_STR (run_err, want);
      CHECK_STR (run_out, "");
    }
  /* -b, -f, -r are never part of the message */
  CHECK_INT (RUN ("-bfrnM"), 2);
  CHECK_STR (run_err, "sort: options '-fMn' are incompatible\n");
  /* -d and -i are "ignore" orderings: -d -V, -i -R, -d -R are fine */
  CHECK_INT (RUN ("-dV"), 0);
  CHECK_INT (RUN ("-iR"), 0);
  CHECK_INT (RUN ("-dR"), 0);
  CHECK_INT (RUN ("-RV"), 0);
}

TEST (main_incompatible_key_orderings)
{
  CHECK_INT (RUN ("-k1nM"), 2);
  CHECK_STR (run_err, "sort: options '-Mn' are incompatible\n");
  CHECK_INT (RUN ("-k1,1Rn"), 2);
  CHECK_STR (run_err, "sort: options '-nR' are incompatible\n");
  CHECK_INT (RUN ("-k1n,1M"), 2);
  CHECK_STR (run_err, "sort: options '-Mn' are incompatible\n");
  /* different keys may use different orderings */
  run_stdin = "x 2\nx 1\n";
  CHECK_INT (RUN ("-k1M", "-k2n"), 0);
  CHECK_STR (run_out, "x 1\nx 2\n");
  /* a key without ordering options inherits the global ones */
  CHECK_INT (RUN ("-n", "-M", "-k1"), 2);
  CHECK_STR (run_err, "sort: options '-Mn' are incompatible\n");
  /* the second key is checked too */
  CHECK_INT (RUN ("-k1", "-k2gh"), 2);
  CHECK_STR (run_err, "sort: options '-gh' are incompatible\n");
}

/* ---------- -k ---------- */

TEST (main_key_positions)
{
  static struct { char const *spec, *key; } const t[] = {
    { "1", "s=max sc=0 e=max ec=0 []" },
    { "2", "s=1 sc=0 e=max ec=0 []" },
    { "1.1", "s=max sc=0 e=max ec=0 []" },
    { "1.2", "s=0 sc=1 e=max ec=0 []" },
    { "2.1", "s=1 sc=0 e=max ec=0 []" },
    { "2,3", "s=1 sc=0 e=2 ec=0 []" },
    { "2.3,4.5", "s=1 sc=2 e=3 ec=5 []" },
    { "2,2.0", "s=1 sc=0 e=1 ec=0 []" },
    { "3,1", "s=2 sc=0 e=0 ec=0 []" },
    { "1,1", "s=max sc=0 e=0 ec=0 []" },
    { "+2", "s=1 sc=0 e=max ec=0 []" },
    { "02.03", "s=1 sc=2 e=max ec=0 []" },
    { "2.3b,4.5n", "s=1 sc=2 e=3 ec=5 [<n]" },
    { "2.3,4.5b", "s=1 sc=2 e=3 ec=5 [>]" },
    { "2b,4b", "s=1 sc=0 e=3 ec=0 [<>]" },
    { "1b", "s=max sc=0 e=max ec=0 [<]" },
    { "1,1b", "s=max sc=0 e=0 ec=0 [>]" },
    { "1bdfir,2", "s=max sc=0 e=1 ec=0 [<dfr]" },
    { "1V", "s=max sc=0 e=max ec=0 [V]" },
    { "1R,1f", "s=max sc=0 e=0 ec=0 [fR]" },
    { "1h", "s=max sc=0 e=max ec=0 [h]" },
    { "1id", "s=max sc=0 e=max ec=0 [d]" },
    { "99999999999999999999999", "s=max-1 sc=0 e=max ec=0 []" },
    { "1.99999999999999999999999", "s=0 sc=max-1 e=max ec=0 []" },
    { "1,99999999999999999999999.99999999999999999999999",
      "s=max sc=0 e=max-1 ec=max []" },
    { "18446744073709551615", "s=max-1 sc=0 e=max ec=0 []" },
    { "18446744073709551616", "s=max-1 sc=0 e=max ec=0 []" },
    { "1,18446744073709551615", "s=max sc=0 e=max-1 ec=0 []" },
  };
  run_dump = true;
  for (size_t i = 0; i < countof (t); i++)
    {
      int rc = RUN ("-k", t[i].spec);
      if (rc != 0)
        UNIT_FAIL ("-k %s: exit %d: %s", t[i].spec, rc, run_err);
      char want[128];
      snprintf (want, sizeof want, "key %s\ntab=default", t[i].key);
      if (strncmp (run_state, want, strlen (want)) != 0)
        UNIT_FAIL ("-k %s: state \"%.60s\", expected \"%s\"", t[i].spec,
                   run_state, want);
      CHECK_STR (run_err, "");
    }
}

TEST (main_key_attached_and_long_forms)
{
  run_dump = true;
  CHECK_INT (RUN ("-k2,3", "--key=4", "--key", "5.2n", "-nk6"), 0);
  CHECK_PREFIX (run_state,
                  "key s=1 sc=0 e=2 ec=0 [n]\n"
                  "key s=3 sc=0 e=max ec=0 [n]\n"
                  "key s=4 sc=1 e=max ec=0 [n]\n"
                  "key s=5 sc=0 e=max ec=0 [n]\n"
                  "tab=default\n");
}

TEST (main_key_errors)
{
  static struct { char const *spec, *err; } const t[] = {
    { "x", "invalid number at field start: invalid count at start of 'x'" },
    { "", "invalid number at field start: invalid count at start of ''" },
    { "-1", "invalid number at field start: invalid count at start of '-1'" },
    { "0", "field number is zero: invalid field specification '0'" },
    { "0.1", "field number is zero: invalid field specification '0.1'" },
    { "1.0", "character offset is zero: invalid field specification '1.0'" },
    { "1.x", "invalid number after '.': invalid count at start of 'x'" },
    { "1.", "invalid number after '.': invalid count at start of ''" },
    { "1,x", "invalid number after ',': invalid count at start of 'x'" },
    { "1,", "invalid number after ',': invalid count at start of ''" },
    { "1,0", "field number is zero: invalid field specification '1,0'" },
    { "1,1.x", "invalid number after '.': invalid count at start of 'x'" },
    { "1,2x", "stray character in field spec: invalid field specification '1,2x'" },
    { "1.2.3", "stray character in field spec: invalid field specification '1.2.3'" },
    { "1x", "stray character in field spec: invalid field specification '1x'" },
    { "1,2,3", "stray character in field spec: invalid field specification '1,2,3'" },
    { "1 ", "stray character in field spec: invalid field specification '1 '" },
    { "1n,2.3.", "stray character in field spec: invalid field specification '1n,2.3.'" },
    { "1,1k", "stray character in field spec: invalid field specification '1,1k'" },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      CHECK_INT (RUN ("-k", t[i].spec), 2);
      char want[160];
      snprintf (want, sizeof want, "sort: %s\n", t[i].err);
      CHECK_STR (run_err, want);
      CHECK_STR (run_out, "");
    }
}

TEST (main_key_inherits_global_options)
{
  run_dump = true;
  /* a key with no options of its own takes every global one */
  CHECK_INT (RUN ("-b", "-d", "-f", "-r", "-k2"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [<>dfr]\n");
  CHECK_INT (RUN ("-b", "-f", "-n", "-r", "-k2"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [<>fnr]\n");
  CHECK_CONTAINS (run_state, "reverse=1");
  /* options after the key are inherited as well (done after parsing) */
  CHECK_INT (RUN ("-k2", "-M"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [M]\n");
  /* any option of its own, -b included, stops inheritance ... */
  CHECK_INT (RUN ("-n", "-f", "-k2b"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [<]\n");
  CHECK_INT (RUN ("-n", "-k2,2b"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=1 ec=0 [>]\n");
  /* ... and so does -r alone */
  CHECK_INT (RUN ("-n", "-k2r"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [r]\n");
  /* each key separately */
  CHECK_INT (RUN ("-g", "-k1", "-k2f", "-k3"), 0);
  CHECK_PREFIX (run_state, "key s=max sc=0 e=max ec=0 [g]\n"
                  "key s=1 sc=0 e=max ec=0 [f]\n"
                  "key s=2 sc=0 e=max ec=0 [g]\n");
}

TEST (main_key_sorting_effect)
{
  run_stdin = "a 3\nb 10\nc 2\n";
  CHECK_INT (RUN ("-k2n"), 0);
  CHECK_STR (run_out, "c 2\na 3\nb 10\n");
  CHECK_INT (RUN ("-k2"), 0);
  CHECK_STR (run_out, "b 10\nc 2\na 3\n");
  CHECK_INT (RUN ("-n", "-k2"), 0);
  CHECK_STR (run_out, "c 2\na 3\nb 10\n");
  CHECK_INT (RUN ("-k2nr"), 0);
  CHECK_STR (run_out, "b 10\na 3\nc 2\n");
}

/* ---------- -t ---------- */

TEST (main_tab_values)
{
  run_dump = true;
  CHECK_INT (RUN ("-t", ":"), 0);
  CHECK_CONTAINS (run_state, "tab=58\n");
  CHECK_INT (RUN ("-t:", "--field-separator=:"), 0);
  CHECK_CONTAINS (run_state, "tab=58\n");
  CHECK_INT (RUN ("-t", "\\0"), 0);
  CHECK_CONTAINS (run_state, "tab=0\n");
  CHECK_INT (RUN ("-t", "\\0", "-t", "\\0"), 0);
  CHECK_CONTAINS (run_state, "tab=0\n");
  CHECK_INT (RUN ("-t", "\\"), 0);
  CHECK_CONTAINS (run_state, "tab=92\n");
  CHECK_INT (RUN ("-t", "\377"), 0);
  CHECK_CONTAINS (run_state, "tab=-1\n");
  CHECK_INT (RUN ("-t", " "), 0);
  CHECK_CONTAINS (run_state, "tab=32\n");
}

TEST (main_tab_errors)
{
  CHECK_INT (RUN ("-t", ""), 2);
  CHECK_STR (run_err, "sort: empty tab\n");
  CHECK_INT (RUN ("-t", "ab"), 2);
  CHECK_STR (run_err, "sort: multi-character tab 'ab'\n");
  CHECK_INT (RUN ("-t", "\\00"), 2);
  CHECK_STR (run_err, "sort: multi-character tab '\\\\00'\n");
  CHECK_INT (RUN ("-t", "\\t"), 2);
  CHECK_STR (run_err, "sort: multi-character tab '\\\\t'\n");
  CHECK_INT (RUN ("-t", "a", "-t", "b"), 2);
  CHECK_STR (run_err, "sort: incompatible tabs\n");
  CHECK_INT (RUN ("-t", "\\0", "-t", "a"), 2);
  CHECK_STR (run_err, "sort: incompatible tabs\n");
  /* the same tab twice is fine */
  run_stdin = "b:1\na:2\n";
  CHECK_INT (RUN ("-t:", "-t:", "-k2"), 0);
  CHECK_STR (run_out, "b:1\na:2\n");
  CHECK_STR (run_err, "");
}

/* ---------- other options ---------- */

TEST (main_flag_options)
{
  run_dump = true;
  CHECK_INT (RUN ("-u"), 0);
  CHECK_CONTAINS (run_state, "unique=1 stable=0");
  CHECK_INT (RUN ("-s"), 0);
  CHECK_CONTAINS (run_state, "unique=0 stable=1");
  CHECK_INT (RUN ("-z"), 0);
  CHECK_CONTAINS (run_state, "eol=0 ");
  CHECK_INT (RUN ("--unique", "--stable", "--zero-terminated"), 0);
  CHECK_CONTAINS (run_state, "eol=0 unique=1 stable=1");
}

TEST (main_zero_terminated_effect)
{
  write_bytes (".in", "b\nx\0a\0", 6);
  run_stdin_path = ".in";
  CHECK_INT (RUN ("-z"), 0);
  CHECK_STR (run_out, "a");  /* the NUL ends the string compare */
  CHECK_INT (RUN ("-z", "-o", "out"), 0);
  int fd = open ("out", O_RDONLY);
  char buf[16];
  CHECK_INT (read (fd, buf, sizeof buf), 6);
  close (fd);
  CHECK (memcmp (buf, "a\0b\nx\0", 6) == 0);
}

TEST (main_merge_option)
{
  write_file ("a", "b\nd\n", 0644);
  write_file ("c", "a\nc\n", 0644);
  CHECK_INT (RUN ("-m", "a", "c"), 0);
  CHECK_STR (run_out, "a\nb\nc\nd\n");
  /* -m does not sort its inputs */
  run_stdin = "b\na\n";
  CHECK_INT (RUN ("--merge"), 0);
  CHECK_STR (run_out, "b\na\n");
  CHECK_INT (RUN ("-m", "-o", "out", "a", "c"), 0);
  char *s = read_file ("out");
  CHECK_STR (s, "a\nb\nc\nd\n");
  free (s);
}

TEST (main_unique_effect)
{
  run_stdin = "b\na\nb\na\n";
  CHECK_INT (RUN ("-u"), 0);
  CHECK_STR (run_out, "a\nb\n");
}

TEST (main_output_option)
{
  run_stdin = "b\na\n";
  CHECK_INT (RUN ("-o", "out"), 0);
  CHECK_STR (run_out, "");
  char *s = read_file ("out");
  CHECK_STR (s, "a\nb\n");
  free (s);
  CHECK_INT (RUN ("--output=o2", "-oo2"), 0);
  s = read_file ("o2");
  CHECK_STR (s, "a\nb\n");
  free (s);
  CHECK_INT (RUN ("-o", "x", "-o", "y"), 2);
  CHECK_STR (run_err, "sort: multiple output files specified\n");
  CHECK (!exists ("x") && !exists ("y"));
}

TEST (main_compress_program_option)
{
  run_dump = true;
  CHECK_INT (RUN ("--compress-program=gzip"), 0);
  CHECK_CONTAINS (run_state, "compress=gzip\n");
  CHECK_INT (RUN ("--compress-program=gzip", "--compress-program", "gzip"), 0);
  CHECK_CONTAINS (run_state, "compress=gzip\n");
  CHECK_INT (RUN ("--compress-program=gzip", "--compress-program=xz"), 2);
  CHECK_STR (run_err, "sort: multiple compress programs specified\n");
  /* the program is only run for temporary files: a missing one is harmless */
  run_stdin = "b\na\n";
  CHECK_INT (RUN ("--compress-program=/nonexistent/prog"), 0);
  CHECK_STR (run_out, "a\nb\n");
}

TEST (main_random_source_option)
{
  write_file ("rs", "0123456789abcdef0123456789abcdef", 0644);
  write_file ("rt", "fedcba9876543210fedcba9876543210", 0644);
  run_stdin = "1\n2\n3\n4\n5\n6\n7\n8\n";
  CHECK_INT (RUN ("-R", "--random-source=rs"), 0);
  char *first = strdup (run_out);
  CHECK_INT (strlen (first), 16);
  CHECK_INT (RUN ("-R", "--random-source=rs", "--random-source", "rs"), 0);
  CHECK_STR (run_out, first);
  CHECK_INT (RUN ("--random-source=rs", "--random-source=rt"), 2);
  CHECK_STR (run_err, "sort: multiple random sources specified\n");
  /* only opened when a key is random */
  CHECK_INT (RUN ("--random-source=nosuch"), 0);
  CHECK_STR (run_out, "1\n2\n3\n4\n5\n6\n7\n8\n");
  CHECK_INT (RUN ("-R", "--random-source=nosuch"), 2);
  CHECK_STR (run_err, "sort: open failed: nosuch: No such file or directory\n");
  CHECK_INT (RUN ("-k1R", "--random-source=nosuch"), 2);
  CHECK_STR (run_err, "sort: open failed: nosuch: No such file or directory\n");
  CHECK_INT (RUN ("-k1,1", "-R", "--random-source=nosuch"), 2);
  CHECK_INT (RUN ("--sort=random", "--random-source=nosuch"), 2);
  free (first);
}

TEST (main_check_options)
{
  run_stdin = "b\na\n";
  CHECK_INT (RUN ("-c"), 1);
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, "sort: -:2: disorder: a\n");
  CHECK_INT (RUN ("--check"), 1);
  CHECK_STR (run_err, "sort: -:2: disorder: a\n");
  CHECK_INT (RUN ("--check=diagnose-first"), 1);
  CHECK_STR (run_err, "sort: -:2: disorder: a\n");
  CHECK_INT (RUN ("--check=diag"), 1);
  CHECK_STR (run_err, "sort: -:2: disorder: a\n");
  static char const *const quiet[] = { "-C", "--check=quiet", "--check=silent",
                                       "--check=q", "--check=s" };
  for (size_t i = 0; i < countof (quiet); i++)
    {
      CHECK_INT (RUN (quiet[i]), 1);
      CHECK_STR (run_err, "");
      CHECK_STR (run_out, "");
    }
  /* the same mode twice is fine */
  CHECK_INT (RUN ("-c", "--check"), 1);
  CHECK_INT (RUN ("-C", "--check=silent", "--check=quiet"), 1);
  CHECK_STR (run_err, "");
  run_stdin = "a\nb\n";
  CHECK_INT (RUN ("-c"), 0);
  CHECK_INT (RUN ("-C"), 0);
  CHECK_STR (run_out, "");
}

TEST (main_check_errors)
{
  static char const *const pairs[][2] = {
    { "-c", "-C" }, { "-C", "-c" }, { "--check=quiet", "-c" },
    { "--check", "--check=silent" }, { "-C", "--check=diagnose-first" },
  };
  for (size_t i = 0; i < countof (pairs); i++)
    {
      CHECK_INT (RUN (pairs[i][0], pairs[i][1]), 2);
      CHECK_STR (run_err, "sort: options '-cC' are incompatible\n");
    }
  CHECK_INT (RUN ("--check=bad"), 1);
  CHECK_STR (run_err, "sort: invalid argument 'bad' for '--check'\n"
             "Valid arguments are:\n"
             "  - 'quiet', 'silent'\n"
             "  - 'diagnose-first'\n" TRY);
  CHECK_INT (RUN ("--check="), 1);
  CHECK (strncmp (run_err, "sort: ambiguous argument '' for '--check'\n", 42) == 0);
  write_file ("a", "x\n", 0644);
  write_file ("b", "y\n", 0644);
  CHECK_INT (RUN ("-c", "a", "b"), 2);
  CHECK_STR (run_err, "sort: extra operand 'b' not allowed with -c\n");
  CHECK_INT (RUN ("-C", "a", "b c"), 2);
  CHECK_STR (run_err, "sort: extra operand 'b c' not allowed with -C\n");
  CHECK_INT (RUN ("-c", "-o", "out"), 2);
  CHECK_STR (run_err, "sort: options '-co' are incompatible\n");
  CHECK_INT (RUN ("-C", "-o", "out", "a"), 2);
  CHECK_STR (run_err, "sort: options '-Co' are incompatible\n");
  CHECK (!exists ("out"));
}

TEST (main_check_reads_named_file)
{
  write_file ("f", "1\n3\n2\n", 0644);
  CHECK_INT (RUN ("-c", "f"), 1);
  CHECK_STR (run_err, "sort: f:3: disorder: 2\n");
  CHECK_INT (RUN ("-cn", "f"), 1);
  CHECK_INT (RUN ("-c", "nosuch"), 2);
  CHECK_STR (run_err, "sort: open failed: nosuch: No such file or directory\n");
}

TEST (main_debug_option_sets_debug)
{
  run_dump = true;
  CHECK_INT (RUN ("--debug"), 0);
  CHECK_CONTAINS (run_state, "debug=1\n");
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n");
}

TEST (main_debug_incompatible_with_check_and_output)
{
  CHECK_INT (RUN ("-c", "--debug"), 2);
  CHECK_STR (run_err, "sort: options '-c --debug' are incompatible\n");
  CHECK_INT (RUN ("--debug", "-C"), 2);
  CHECK_STR (run_err, "sort: options '-C --debug' are incompatible\n");
  CHECK_INT (RUN ("--check=silent", "--debug"), 2);
  CHECK_STR (run_err, "sort: options '-C --debug' are incompatible\n");
  CHECK_INT (RUN ("--debug", "-o", "out"), 2);
  CHECK_STR (run_err, "sort: options '-o --debug' are incompatible\n");
  CHECK (!exists ("out"));
  /* checkonly is reported in preference to -o */
  CHECK_INT (RUN ("--debug", "-o", "out", "-c"), 2);
  CHECK_STR (run_err, "sort: options '-c --debug' are incompatible\n");
  /* the ordering check comes first */
  CHECK_INT (RUN ("--debug", "-c", "-nM"), 2);
  CHECK_STR (run_err, "sort: options '-Mn' are incompatible\n");
}

TEST (main_debug_locale_messages)
{
  CHECK_INT (RUN ("--debug"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n");
  run_locale = "C.UTF-8";
  CHECK_INT (RUN ("--debug"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using \xe2\x80\x98" "C.UTF-8\xe2\x80\x99 sorting rules\n");
  run_locale = "POSIX";
  CHECK_INT (RUN ("--debug"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n");
  /* a locale that does not exist: setlocale fails, sort stays in "C" */
  run_locale = "xx_XX.bogus";
  CHECK_INT (RUN ("--debug"), 0);
  CHECK_STR (run_err, "sort: failed to set locale\n"
             "sort: text ordering performed using simple byte comparison\n");
  /* only LC_COLLATE matters for the message when LC_ALL is unset */
  run_locale = NULL;
  run_env[0] = "LC_COLLATE=C.UTF-8";
  CHECK_INT (RUN ("--debug"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using 'C.UTF-8' sorting rules\n");
  run_env[0] = "LANG=C.UTF-8";
  run_env[1] = "LC_COLLATE=C";
  CHECK_INT (RUN ("--debug"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n");
  /* a bad LC_COLLATE alone makes the LC_ALL "" call fail */
  run_env[0] = "LC_COLLATE=bogus";
  run_env[1] = NULL;
  CHECK_INT (RUN ("--debug"), 0);
  CHECK_STR (run_err, "sort: failed to set locale\n"
             "sort: text ordering performed using simple byte comparison\n");
}

TEST (main_locale_state)
{
  run_dump = true;
  run_locale = "C.UTF-8";
  CHECK_INT (RUN0 (), 0);
  CHECK_CONTAINS (run_state, "decimal=. thousands=128 ignored=0 hard_collate=1\n");
  run_locale = "xx_XX.bogus";
  CHECK_INT (RUN0 (), 0);
  CHECK_CONTAINS (run_state, "decimal=. thousands=128 ignored=0 hard_collate=0\n");
  CHECK_STR (run_err, "");  /* silent without --debug */
}

TEST (main_utf8_collation_orders_bytes_like_code_points)
{
  run_locale = "C.UTF-8";
  run_stdin = "\xc3\xa9\nz\nA\na\n";
  CHECK_INT (RUN0 (), 0);
  CHECK_STR (run_out, "A\na\nz\n\xc3\xa9\n");
}

TEST (main_temp_dirs)
{
  run_dump = true;
  CHECK_INT (RUN ("-T", "a", "--temporary-directory=b", "-Tc"), 0);
  CHECK_CONTAINS (run_state, "temp_dirs=a,b,c\n");
  /* the same directory twice is listed twice */
  CHECK_INT (RUN ("-T", "a", "-T", "a"), 0);
  CHECK_CONTAINS (run_state, "temp_dirs=a,a\n");
  /* TMPDIR is used only without -T */
  run_env[0] = "TMPDIR=envdir";
  CHECK_INT (RUN0 (), 0);
  CHECK_CONTAINS (run_state, "temp_dirs=envdir\n");
  CHECK_INT (RUN ("-T", "x"), 0);
  CHECK_CONTAINS (run_state, "temp_dirs=x\n");
  /* an empty TMPDIR is taken as is */
  run_env[0] = "TMPDIR=";
  CHECK_INT (RUN0 (), 0);
  CHECK_CONTAINS (run_state, "temp_dirs=\n");
  run_env[0] = NULL;
  CHECK_INT (RUN0 (), 0);
  CHECK_CONTAINS (run_state, "temp_dirs=/tmp\n");
}

TEST (main_temp_dir_used_for_spills)
{
  /* a small -S forces a temporary file in the -T directory; it is removed */
  make_dir ("t", 0700);
  char big[64 * 1024];
  for (size_t i = 0; i + 1 < sizeof big; i += 2)
    big[i] = 'a' + (i / 2 * 7) % 26, big[i + 1] = '\n';
  big[sizeof big - 1] = '\0';
  run_stdin = big;
  CHECK_INT (RUN ("-S", "1b", "-T", "t", "-o", "out"), 0);
  CHECK_STR (run_err, "");
  CHECK (exists ("out"));
  /* a missing temp directory is reported when it is needed */
  CHECK_INT (RUN ("-S", "1b", "-T", "missing"), 2);
  CHECK_CONTAINS (run_err, "sort: cannot create temporary file in 'missing': "
                  "No such file or directory\n");
}

TEST (main_buffer_size_and_batch_size)
{
  run_dump = true;
  CHECK_INT (RUN ("-S", "1k"), 0);
  CHECK_CONTAINS (run_state, "nmerge=16 sort_size=1024\n");
  CHECK_INT (RUN ("-S", "2k", "--buffer-size=1k"), 0);
  CHECK_CONTAINS (run_state, "nmerge=16 sort_size=2048\n");
  CHECK_INT (RUN ("-S", "0"), 0);
  CHECK_CONTAINS (run_state, "nmerge=16 sort_size=544\n");
  CHECK_INT (RUN ("--batch-size=2"), 0);
  CHECK_CONTAINS (run_state, "nmerge=2 sort_size=0\n");
  /* main raises -S to the minimum for the final --batch-size */
  CHECK_INT (RUN ("-S", "10b", "--batch-size=100"), 0);
  CHECK_CONTAINS (run_state, "nmerge=100 sort_size=3400\n");
  CHECK_INT (RUN ("--batch-size=100", "-S", "10b"), 0);
  CHECK_CONTAINS (run_state, "nmerge=100 sort_size=3400\n");
  /* but never lowers it */
  CHECK_INT (RUN ("--batch-size=100", "-S", "10b", "--batch-size=2"), 0);
  CHECK_CONTAINS (run_state, "nmerge=2 sort_size=3400\n");
  CHECK_INT (RUN ("--batch-size=2", "-S", "10b"), 0);
  CHECK_CONTAINS (run_state, "nmerge=2 sort_size=68\n");
}

TEST (main_option_value_errors)
{
  static struct { char const *a, *b, *err; } const t[] = {
    { "-S", "x", "sort: invalid -S argument 'x'\n" },
    { "--buffer-size=x", NULL, "sort: invalid --buffer-size argument 'x'\n" },
    { "-S", "1x", "sort: invalid suffix in -S argument '1x'\n" },
    { "-S", "99999999999999999999999", "sort: -S argument '99999999999999999999999' too large\n" },
    { "--batch-size=1", NULL, "sort: invalid --batch-size argument '1'\n"
      "sort: minimum --batch-size argument is '2'\n" },
    { "--batch-size=x", NULL, "sort: invalid --batch-size argument 'x'\n" },
    { "--batch-size=1k", NULL, "sort: invalid suffix in --batch-size argument '1k'\n" },
    { "--parallel=0", NULL, "sort: number in parallel must be nonzero\n" },
    { "--parallel=x", NULL, "sort: invalid --parallel argument 'x'\n" },
    { "--parallel=2x", NULL, "sort: invalid suffix in --parallel argument '2x'\n" },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      if (t[i].b)
        CHECK_INT (RUN (t[i].a, t[i].b), 2);
      else
        CHECK_INT (RUN (t[i].a), 2);
      CHECK_STR (run_err, t[i].err);
      CHECK_STR (run_out, "");
    }
}

TEST (main_parallel_option)
{
  run_stdin = "c\nb\na\n";
  CHECK_INT (RUN ("--parallel=1"), 0);
  CHECK_STR (run_out, "a\nb\nc\n");
  CHECK_INT (RUN ("--parallel=4"), 0);
  CHECK_STR (run_out, "a\nb\nc\n");
  CHECK_INT (RUN ("--parallel", "3", "--parallel=2"), 0);
  CHECK_STR (run_out, "a\nb\nc\n");
  /* OMP_NUM_THREADS sets the default count (num_processors) */
  run_env[0] = "OMP_NUM_THREADS=3";
  CHECK_INT (RUN0 (), 0);
  CHECK_STR (run_out, "a\nb\nc\n");
}

TEST (main_parallel_huge_runs_out_of_memory)
{
  /* An overflowing --parallel becomes SIZE_MAX; main caps it at
     SIZE_MAX / (2 * sizeof (struct merge_node)), which merge_tree_init
     still cannot allocate.  */
  run_stdin = "b\na\n";
  CHECK_INT (RUN ("--parallel=99999999999999999999999"), 2);
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, "sort: memory exhausted\n");
}

/* ---------- --files0-from ---------- */


TEST (main_files0_from_file)
{
  write_file ("a", "c\na\n", 0644);
  write_file ("b c", "b\n", 0644);
  write_bytes ("list", "a\0b c\0", 6);
  CHECK_INT (RUN ("--files0-from=list"), 0);
  CHECK_STR (run_out, "a\nb\nc\n");
  CHECK_STR (run_err, "");
  /* no trailing NUL */
  write_bytes ("list2", "a\0b c", 5);
  CHECK_INT (RUN ("--files0-from", "list2"), 0);
  CHECK_STR (run_out, "a\nb\nc\n");
  /* with -c, one file is allowed */
  write_bytes ("one", "a", 1);
  CHECK_INT (RUN ("-c", "--files0-from=one"), 1);
  CHECK_STR (run_err, "sort: a:2: disorder: a\n");
  CHECK_INT (RUN ("-c", "--files0-from=list"), 2);
  CHECK_STR (run_err, "sort: extra operand 'b c' not allowed with -c\n");
}

TEST (main_files0_from_stdin)
{
  write_file ("a", "z\ny\n", 0644);
  run_stdin = "a";
  CHECK_INT (RUN ("--files0-from=-"), 0);
  CHECK_STR (run_out, "y\nz\n");
  /* the last --files0-from wins */
  write_bytes ("list", "nosuch", 6);
  CHECK_INT (RUN ("--files0-from=list", "--files0-from=-"), 0);
  CHECK_STR (run_out, "y\nz\n");
}

TEST (main_files0_from_errors)
{
  CHECK_INT (RUN ("--files0-from=nosuch"), 2);
  CHECK_STR (run_err, "sort: open failed: nosuch: No such file or directory\n");
  write_bytes ("empty", "", 0);
  CHECK_INT (RUN ("--files0-from=empty"), 2);
  CHECK_STR (run_err, "sort: no input from 'empty'\n");
  write_bytes ("a b", "", 0);
  CHECK_INT (RUN ("--files0-from=a b"), 2);
  CHECK_STR (run_err, "sort: no input from 'a b'\n");
  run_stdin = "";
  CHECK_INT (RUN ("--files0-from=-"), 2);
  CHECK_STR (run_err, "sort: no input from '-'\n");
  make_dir ("d", 0755);
  CHECK_INT (RUN ("--files0-from=d"), 2);
  CHECK_STR (run_err, "sort: cannot read file names from 'd'\n");
  /* with operands: the first operand is named */
  CHECK_INT (RUN ("--files0-from=empty", "x", "y"), 2);
  CHECK_STR (run_err, "sort: extra operand 'x'\n"
             "file operands cannot be combined with --files0-from\n" TRY);
  CHECK_INT (RUN ("a b", "--files0-from=empty"), 2);
  CHECK_STR (run_err, "sort: extra operand 'a b'\n"
             "file operands cannot be combined with --files0-from\n" TRY);
  CHECK_STR (run_out, "");
}

TEST (main_files0_from_bad_names)
{
  write_file ("a", "x\n", 0644);
  write_bytes ("l1", "a\0-\0", 4);
  CHECK_INT (RUN ("--files0-from=l1"), 2);
  /* The message says "standard input" whatever the list file is.  */
  CHECK_STR (run_err, "sort: when reading file names from standard input, "
             "no file name of '-' allowed\n");
  run_stdin = "-";
  CHECK_INT (RUN ("--files0-from=-"), 2);
  CHECK_STR (run_err, "sort: when reading file names from standard input, "
             "no file name of '-' allowed\n");
  write_bytes ("l2", "a\0\0a\0", 5);
  CHECK_INT (RUN ("--files0-from=l2"), 2);
  CHECK_STR (run_err, "sort: l2:2: invalid zero-length file name\n");
  write_bytes ("l 3", "\0", 1);
  CHECK_INT (RUN ("--files0-from=l 3"), 2);
  CHECK_STR (run_err, "sort: 'l 3':1: invalid zero-length file name\n");
  /* names are checked in order: "-" before the empty name */
  write_bytes ("l4", "-\0\0", 3);
  CHECK_INT (RUN ("--files0-from=l4"), 2);
  CHECK_CONTAINS (run_err, "no file name of '-' allowed");
  /* a missing listed file is found by check_inputs */
  write_bytes ("l5", "a\0nosuch\0", 9);
  CHECK_INT (RUN ("--files0-from=l5"), 2);
  CHECK_STR (run_err, "sort: cannot read: nosuch: No such file or directory\n");
  CHECK_STR (run_out, "");
}

/* ---------- operands, "--" and POSIXLY_CORRECT ---------- */

TEST (main_options_after_operands)
{
  write_file ("f", "a\nb\n", 0644);
  CHECK_INT (RUN ("f", "-r"), 0);
  CHECK_STR (run_out, "b\na\n");
  CHECK_INT (RUN ("--", "-r"), 2);
  CHECK_STR (run_err, "sort: cannot read: -r: No such file or directory\n");
  write_file ("-r", "z\ny\n", 0644);
  CHECK_INT (RUN ("-r", "--", "-r", "f"), 0);
  CHECK_STR (run_out, "z\ny\nb\na\n");
}

TEST (main_posixly_correct_stops_at_first_operand)
{
  write_file ("f", "a\nb\n", 0644);
  run_env[0] = "POSIXLY_CORRECT=1";
  CHECK_INT (RUN ("f", "-r"), 2);
  CHECK_STR (run_err, "sort: cannot read: -r: No such file or directory\n");
  CHECK_INT (RUN ("-r", "f"), 0);
  CHECK_STR (run_out, "b\na\n");
  /* an empty value counts */
  run_env[0] = "POSIXLY_CORRECT=";
  CHECK_INT (RUN ("f", "-r"), 2);
}

TEST (main_posixly_correct_output_after_operand)
{
  write_file ("f", "b\na\n", 0644);
  run_env[0] = "POSIXLY_CORRECT=1";
  /* "-o FILE" and "-oFILE" after an operand are still options ... */
  CHECK_INT (RUN ("f", "-o", "out"), 0);
  char *s = read_file ("out");
  CHECK_STR (s, "a\nb\n");
  free (s);
  CHECK_INT (RUN ("f", "-oout2"), 0);
  s = read_file ("out2");
  CHECK_STR (s, "a\nb\n");
  free (s);
  /* ... but a final bare "-o" is an operand */
  CHECK_INT (RUN ("f", "-o"), 2);
  CHECK_STR (run_err, "sort: cannot read: -o: No such file or directory\n");
  /* and so is anything after the -o FILE */
  CHECK_INT (RUN ("f", "-o", "out3", "-r"), 2);
  CHECK_STR (run_err, "sort: cannot read: -r: No such file or directory\n");
  /* with -c, -o after an operand is an operand */
  CHECK_INT (RUN ("-c", "f", "-o", "x"), 2);
  CHECK_STR (run_err, "sort: extra operand '-o' not allowed with -c\n");
  /* in POSIX 1003.1-2001 mode it is an operand as well */
  run_env[1] = "_POSIX2_VERSION=200112";
  CHECK_INT (RUN ("f", "-o", "out4"), 2);
  CHECK_STR (run_err, "sort: cannot read: -o: No such file or directory\n");
  CHECK (!exists ("out4"));
}

/* ---------- obsolete +POS1 [-POS2] keys ---------- */

TEST (main_obsolete_keys)
{
  static struct { char const *a, *b, *key; } const t[] = {
    { "+1", NULL, "s=1 sc=0 e=max ec=0 [] trad" },
    { "+0", NULL, "s=max sc=0 e=max ec=0 [] trad" },
    { "+0.0", NULL, "s=max sc=0 e=max ec=0 [] trad" },
    { "+0.2", NULL, "s=0 sc=2 e=max ec=0 [] trad" },
    { "+1.2", NULL, "s=1 sc=2 e=max ec=0 [] trad" },
    { "+1bn", NULL, "s=1 sc=0 e=max ec=0 [<n] trad" },
    { "+1", "-2", "s=1 sc=0 e=1 ec=0 [] trad" },
    { "+1", "-2.0", "s=1 sc=0 e=1 ec=0 [] trad" },
    { "+1", "-2.3", "s=1 sc=0 e=2 ec=3 [] trad" },
    { "+1", "-0", "s=1 sc=0 e=0 ec=0 [] trad" },
    { "+1", "-0.4", "s=1 sc=0 e=0 ec=4 [] trad" },
    { "+1", "-2b", "s=1 sc=0 e=1 ec=0 [>] trad" },
    { "+1", "-2nr", "s=1 sc=0 e=1 ec=0 [nr] trad" },
    { "+1", "-99999999999999999999999", "s=1 sc=0 e=max-1 ec=0 [] trad" },
    { "+99999999999999999999999", NULL, "s=max sc=0 e=max ec=0 [] trad" },
  };
  run_dump = true;
  for (size_t i = 0; i < countof (t); i++)
    {
      int rc = t[i].b ? RUN (t[i].a, t[i].b) : RUN (t[i].a);
      if (rc != 0)
        UNIT_FAIL ("%s %s: exit %d: %s", t[i].a, t[i].b ? t[i].b : "", rc, run_err);
      char want[128];
      snprintf (want, sizeof want, "key %s\ntab=default", t[i].key);
      if (strncmp (run_state, want, strlen (want)) != 0)
        UNIT_FAIL ("%s %s: state \"%.60s\", expected \"%s\"", t[i].a,
                   t[i].b ? t[i].b : "", run_state, want);
      CHECK_STR (run_err, "");
    }
}

TEST (main_obsolete_key_sorting_effect)
{
  run_stdin = "x 2\ny 1\n";
  CHECK_INT (RUN ("+1"), 0);
  CHECK_STR (run_out, "y 1\nx 2\n");
  CHECK_INT (RUN ("+1n", "-2"), 0);
  CHECK_STR (run_out, "y 1\nx 2\n");
  CHECK_INT (RUN ("+0", "-1", "-r"), 0);
  CHECK_STR (run_out, "y 1\nx 2\n");
}

TEST (main_obsolete_non_keys_are_operands)
{
  /* Strings that are not a valid +POS1 are file names.  */
  static char const *const names[] = { "+x", "+", "+1.", "+1x", "+1.2.3",
                                       "+-1", "+1,2" };
  for (size_t i = 0; i < countof (names); i++)
    {
      write_file (names[i], "q\n", 0644);
      run_dump = true;
      CHECK_INT (RUN (names[i]), 0);
      CHECK_STR (run_out, "q\n");
      CHECK_PREFIX (run_state, "tab=default");  /* no key */
      unlink (names[i]);
      CHECK_INT (RUN (names[i]), 2);
      char want[96];
      snprintf (want, sizeof want,
                "sort: cannot read: %s: No such file or directory\n", names[i]);
      CHECK_STR (run_err, want);
    }
}

TEST (main_obsolete_minus_pos_errors)
{
  CHECK_INT (RUN ("+1", "-2x"), 2);
  CHECK_STR (run_err, "sort: stray character in field spec: "
             "invalid field specification '-2x'\n");
  CHECK_INT (RUN ("+1", "-2.x"), 2);
  CHECK_STR (run_err, "sort: invalid number after '.': invalid count at start of 'x'\n");
  CHECK_INT (RUN ("+1", "-2.3.4"), 2);
  CHECK_STR (run_err, "sort: stray character in field spec: "
             "invalid field specification '-2.3.4'\n");
  /* "-x" after +POS1 is an ordinary option */
  CHECK_INT (RUN ("+1", "-x"), 2);
  CHECK_STR (run_err, "sort: invalid option -- 'x'\n" TRY);
  /* "-2" is only a -POS2 right after a +POS1 */
  CHECK_INT (RUN ("-2"), 2);
  CHECK_STR (run_err, "sort: invalid option -- '2'\n" TRY);
}

TEST (main_obsolete_minus_pos_after_non_key)
{
  /* "+x -2": +x is not a key, so -2 is parsed as an option bundle.  */
  write_file ("+x", "a\n", 0644);
  CHECK_INT (RUN ("+x", "-2"), 2);
  CHECK_STR (run_err, "sort: invalid option -- '2'\n" TRY);
}

TEST (main_obsolete_keys_and_posix2_version)
{
  write_file ("+1", "plus one\n", 0644);
  run_stdin = "b 1\na 2\n";
  run_dump = true;
  /* POSIX 1003.1-2001: "+1" is a file ... */
  run_env[0] = "_POSIX2_VERSION=200112";
  CHECK_INT (RUN ("+1"), 0);
  CHECK_STR (run_out, "plus one\n");
  /* ... unless a -POS2 follows */
  CHECK_INT (RUN ("+1", "-2"), 0);
  CHECK_STR (run_out, "b 1\na 2\n");
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=1 ec=0 [] trad\n");
  /* 200112 <= version < 200809 is the only non-traditional range */
  run_env[0] = "_POSIX2_VERSION=200808";
  CHECK_INT (RUN ("+1"), 0);
  CHECK_STR (run_out, "plus one\n");
  static char const *const traditional[] = {
    "_POSIX2_VERSION=200809", "_POSIX2_VERSION=200111",
    "_POSIX2_VERSION=199209", "_POSIX2_VERSION=202405", "_POSIX2_VERSION=",
    "_POSIX2_VERSION=junk" };
  for (size_t i = 0; i < countof (traditional); i++)
    {
      run_env[0] = traditional[i];
      CHECK_INT (RUN ("+1"), 0);
      if (strcmp (run_out, "b 1\na 2\n") != 0)
        UNIT_FAIL ("%s: +1 sorted as \"%s\"", traditional[i], run_out);
    }
}

TEST (main_obsolete_keys_and_posixly_correct)
{
  write_file ("+1", "plus one\n", 0644);
  write_file ("-2", "minus two\n", 0644);
  run_stdin = "b 1\na 2\n";
  run_env[0] = "POSIXLY_CORRECT=1";
  /* the default version is traditional: +1 is still a key */
  CHECK_INT (RUN ("+1"), 0);
  CHECK_STR (run_out, "b 1\na 2\n");
  CHECK_INT (RUN ("+1", "-2"), 0);
  CHECK_STR (run_out, "b 1\na 2\n");
  /* in 1003.1-2001 mode with POSIXLY_CORRECT, -POS2 does not make it a key:
     +1 is a file, then -2 is an operand as well */
  run_env[1] = "_POSIX2_VERSION=200112";
  CHECK_INT (RUN ("+1", "-2"), 0);
  CHECK_STR (run_out, "minus two\nplus one\n");
}

TEST (main_obsolete_key_inherits_and_warns)
{
  run_dump = true;
  CHECK_INT (RUN ("-n", "+1", "-2"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=1 ec=0 [n] trad\n");
  /* mixing with -k keeps both, in command-line order */
  CHECK_INT (RUN ("-k3", "+1"), 0);
  CHECK_PREFIX (run_state, "key s=2 sc=0 e=max ec=0 []\n"
                  "key s=1 sc=0 e=max ec=0 [] trad\n");
}

/* ---------- -y ---------- */

TEST (main_y_option)
{
  write_file ("in", "b\na\n", 0644);
  write_file ("100", "one hundred\n", 0644);
  /* a separate all-digit (or empty) argument is swallowed */
  CHECK_INT (RUN ("-y", "100", "in"), 0);
  CHECK_STR (run_out, "a\nb\n");
  CHECK_INT (RUN ("-y", "", "in"), 0);
  CHECK_STR (run_out, "a\nb\n");
  /* any other one is an operand */
  CHECK_INT (RUN ("-y", "in"), 0);
  CHECK_STR (run_out, "a\nb\n");
  CHECK_INT (RUN ("-y", "in", "100"), 0);
  CHECK_STR (run_out, "a\nb\none hundred\n");
  CHECK_INT (RUN ("-y", "1x"), 2);
  CHECK_STR (run_err, "sort: cannot read: 1x: No such file or directory\n");
  /* an attached value is always ignored */
  CHECK_INT (RUN ("-y0", "in"), 0);
  CHECK_STR (run_out, "a\nb\n");
  CHECK_INT (RUN ("-yabc", "in"), 0);
  CHECK_STR (run_out, "a\nb\n");
  CHECK_INT (RUN ("-ny", "100", "in"), 0);
  CHECK_STR (run_out, "a\nb\n");
  /* the operand that follows can be an option again */
  CHECK_INT (RUN ("-y", "-r", "in"), 0);
  CHECK_STR (run_out, "b\na\n");
  CHECK_STR (run_err, "");
}

/* ---------- global state that main sets up ---------- */

TEST (main_ignores_sigpipe_and_resets_sigchld)
{
  /* With SIGPIPE ignored at startup, a closed pipe gives a write error
     instead of a signal.  */
  int p[2];
  CHECK (pipe (p) == 0);
  close (p[0]);
  char path[64];
  snprintf (path, sizeof path, "/proc/self/fd/%d", p[1]);
  run_stdin = "b\na\n";
  signal (SIGPIPE, SIG_IGN);
  run_stdout = path;
  int rc = RUN0 ();
  CHECK_INT (rc, 2);
  /* sort_die reports the fflush; close_stdout (atexit) then reports the
     stream's error flag again, without errno (EPIPE is not ignored).  */
  CHECK_STR (run_err, "sort: fflush failed: 'standard output': Broken pipe\n"
             "sort: write error\n");
  /* With the default disposition, sort dies of SIGPIPE.  */
  signal (SIGPIPE, SIG_DFL);
  rc = RUN0 ();
  CHECK_INT (rc, 128 + SIGPIPE);
  close (p[1]);
}

TEST (main_resets_inherited_ignored_sigchld)
{
  /* With SIGCHLD ignored, children are reaped automatically and sort
     could not wait for its --compress-program; main restores the default
     disposition first.  The input spills to compressed temporary files.  */
  if (access ("/usr/bin/gzip", X_OK) != 0 && access ("/bin/gzip", X_OK) != 0)
    SKIP ("no gzip");
  make_dir ("t", 0700);
  static char big[32 * 1024];
  for (size_t i = 0; i + 1 < sizeof big; i += 2)
    big[i] = 'a' + (i / 2 * 7) % 26, big[i + 1] = '\n';
  big[sizeof big - 1] = '\0';
  run_stdin = big;
  signal (SIGCHLD, SIG_IGN);   /* inherited by the child that runs main */
  RUN ("-S", "8k", "-T", "t", "--compress-program=gzip", "-o", "out");
  signal (SIGCHLD, SIG_DFL);
  CHECK_STR (run_err, "");
  char *s = read_file ("out");
  CHECK (s != NULL);
  CHECK_INT (strlen (s), sizeof big);   /* a final newline is supplied */
  CHECK (s && strncmp (s, "a\na\na\n", 6) == 0 && s[strlen (s) - 2] == 'z');
  free (s);
  /* no temporary files are left behind */
  DIR *d = opendir ("t");
  int entries = 0;
  for (struct dirent *e; d && (e = readdir (d)); )
    entries += e->d_name[0] != '.';
  closedir (d);
  CHECK_INT (entries, 0);
}

/* Run "sort -S 1k -T t" in a child fed by a pipe that stays open, wait
   until it has written a temporary file into t, send SIG, and return the
   child's wait status; *LEFT is the number of entries left in t.  */
static int
signal_while_spilling (int sig, int *left)
{
  if (mkdir ("t", 0700) != 0 && errno != EEXIST)
    UNIT_FAIL ("mkdir t: %s", strerror (errno));
  int p[2];
  CHECK (pipe (p) == 0);
  signal (SIGPIPE, SIG_IGN);
  fflush (NULL);
  pid_t pid = fork ();
  if (pid == 0)
    {
      close (p[1]);
      dup2 (p[0], STDIN_FILENO);
      close (p[0]);
      int fd = open ("/dev/null", O_WRONLY);
      dup2 (fd, STDOUT_FILENO);
      close (fd);
      signal (SIGPIPE, SIG_DFL);
      clearenv ();
      setenv ("LC_ALL", "C", 1);
      char *argv[] = { (char *) "sort", (char *) "-S", (char *) "1k",
                       (char *) "-T", (char *) "t", NULL };
      exit (sort_main (5, argv));
    }
  close (p[0]);
  char chunk[4096];
  for (size_t i = 0; i < sizeof chunk; i += 8)
    memcpy (chunk + i, (i / 8) % 2 ? "zyxwvu\n\n" : "abcdef\n\n", 8);
  int entries = 0;
  for (int tries = 0; tries < 2000 && !entries; tries++)
    {
      if (write (p[1], chunk, sizeof chunk) < 0)
        break;
      DIR *d = opendir ("t");
      for (struct dirent *e; d && (e = readdir (d)); )
        entries += e->d_name[0] != '.';
      closedir (d);
      if (!entries)
        usleep (1000);
    }
  CHECK (entries > 0);
  usleep (20000);
  kill (pid, sig);
  int w;
  waitpid (pid, &w, 0);
  close (p[1]);
  *left = 0;
  DIR *d = opendir ("t");
  for (struct dirent *e; d && (e = readdir (d)); )
    *left += e->d_name[0] != '.';
  closedir (d);
  return w;
}

TEST (main_caught_signal_removes_temporary_files)
{
  /* SIGALRM is the first of the terminating signals sort catches,
     SIGTERM and SIGINT later ones: each cleans up, then kills sort with
     the same signal.  */
  static int const sigs[] = { SIGTERM, SIGALRM, SIGINT, SIGHUP, SIGUSR1 };
  for (size_t i = 0; i < countof (sigs); i++)
    {
      signal (sigs[i], SIG_DFL);
      int left;
      int w = signal_while_spilling (sigs[i], &left);
      if (!WIFSIGNALED (w) || WTERMSIG (w) != sigs[i])
        UNIT_FAIL ("signal %d: wait status %#x", sigs[i], w);
      if (left != 0)
        UNIT_FAIL ("signal %d: %d temporary files left", sigs[i], left);
    }
}

TEST (main_option_cases_do_not_fall_through)
{
  run_dump = true;
  /* --debug after --files0-from keeps the list */
  write_file ("a", "y\nx\n", 0644);
  write_bytes ("list", "a\0", 2);
  run_stdin = "stdin\n";
  CHECK_INT (RUN ("--files0-from=list", "--debug"), 0);
  CHECK_STR (run_out, "x\n_\ny\n_\n");
  /* -o does not set the random source, nor --random-source -s */
  write_file ("rs", "0123456789abcdef0123456789abcdef", 0644);
  CHECK_INT (RUN ("--random-source=rs", "-o", "out"), 0);
  CHECK_STR (run_err, "");
  CHECK_INT (RUN ("-R", "-o", "out2"), 0);
  CHECK_STR (run_err, "");
  CHECK_INT (RUN ("--random-source=rs"), 0);
  CHECK_CONTAINS (run_state, "unique=0 stable=0");
  /* --parallel does not set -u */
  run_stdin = "b\na\nb\n";
  CHECK_INT (RUN ("--parallel=2"), 0);
  CHECK_STR (run_out, "a\nb\nb\n");
  CHECK_CONTAINS (run_state, "unique=0 stable=0");
  /* -c after --compress-program */
  run_stdin = "a\nb\n";
  CHECK_INT (RUN ("--compress-program=gzip", "-c"), 0);
  CHECK_STR (run_err, "");
  CHECK_INT (RUN ("--compress-program=gzip", "--check=quiet"), 0);
}

TEST (main_key_inherits_h_and_V)
{
  run_dump = true;
  CHECK_INT (RUN ("-h", "-k2"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [h]\n");
  CHECK_INT (RUN ("-V", "-k2"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [V]\n");
  CHECK_INT (RUN ("-R", "-i", "-k2"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [iR]\n");
}

TEST (main_posixly_correct_attached_o_as_last_argument)
{
  /* "-oX" with a one-character name, as the last argument, is still -o */
  write_file ("f", "b\na\n", 0644);
  run_env[0] = "POSIXLY_CORRECT=1";
  CHECK_INT (RUN ("f", "-ox"), 0);
  CHECK_STR (run_err, "");
  char *s = read_file ("x");
  CHECK_STR (s, "a\nb\n");
  free (s);
}

TEST (main_obsolete_key_after_plus_is_parsed_as_a_count)
{
  /* the text after '+' goes to strtoumax, which takes its own sign and
     leading blanks: "++1" and "+ 1" are the key +1 */
  run_dump = true;
  run_stdin = "b 1\na 2\n";
  CHECK_INT (RUN ("++1"), 0);
  CHECK_STR (run_out, "b 1\na 2\n");
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [] trad\n");
  CHECK_INT (RUN ("+ 1"), 0);
  CHECK_PREFIX (run_state, "key s=1 sc=0 e=max ec=0 [] trad\n");
}

TEST (main_debug_global_key_only_warnings)
{
  /* without -k the global key is not "a key spanning fields" */
  CHECK_INT (RUN ("--debug", "-n", "/dev/null"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n"
             "sort: numbers use '.' as a decimal point in this locale\n");
  CHECK_INT (RUN ("--debug", "-f", "/dev/null"), 0);
  CHECK_STR (run_err, "sort: text ordering performed using simple byte comparison\n");
}

TEST (main_debug_failed_locale_category)
{
  /* LC_ALL "" fails for a bad LC_CTYPE even though LC_COLLATE is fine */
  run_locale = NULL;
  run_env[0] = "LC_CTYPE=bogus";
  run_env[1] = "LC_COLLATE=C";
  CHECK_INT (RUN ("--debug", "/dev/null"), 0);
  CHECK_STR (run_err, "sort: failed to set locale\n"
             "sort: text ordering performed using simple byte comparison\n");
}

TEST (main_files0_from_list_is_closed)
{
  /* with only one descriptor beyond 0-2, the list must be closed before
     the listed file is opened */
  write_file ("a", "b\na\n", 0644);
  write_bytes ("list", "a\0", 2);
  struct rlimit rl = { 4, 4 };
  CHECK (setrlimit (RLIMIT_NOFILE, &rl) == 0);
  CHECK_INT (RUN ("--files0-from=list"), 0);
  CHECK_STR (run_err, "");
  CHECK_STR (run_out, "a\nb\n");
}

/* An atexit handler registered before sort_main runs after main's own
   handlers, with main's signal dispositions still in place.  */
static int raise_sig;
static void
raise_at_exit (void)
{
  raise (raise_sig);
}

static void
run_and_raise (int sig)
{
  char *argv[] = { (char *) "sort", NULL };
  clearenv ();
  setenv ("LC_ALL", "C", 1);
  int in = open (".stdin", O_RDONLY);
  dup2 (in, 0);
  raise_sig = sig;
  atexit (raise_at_exit);
  exit (sort_main (1, argv));
}

TEST (main_ignored_term_signals_stay_ignored)
{
  /* sort catches a terminating signal only if it was not ignored at
     startup; an ignored SIGHUP stays ignored.  */
  write_file (".stdin", "b\na\n", 0600);
  signal (SIGHUP, SIG_IGN);
  int rc;
  RUN_FN (rc, run_and_raise (SIGHUP));
  CHECK_INT (rc, 0);
  CHECK_STR (run_out, "a\nb\n");
}

TEST (main_caught_signal_kills_with_that_signal)
{
  /* Not ignored: sort installs sighandler, which cleans up, restores the
     default action and re-raises.  */
  write_file (".stdin", "b\na\n", 0600);
  signal (SIGHUP, SIG_DFL);
  int rc;
  RUN_FN (rc, run_and_raise (SIGTERM));
  CHECK_INT (rc, 128 + SIGTERM);
  CHECK_STR (run_out, "a\nb\n");
  RUN_FN (rc, run_and_raise (SIGHUP));
  CHECK_INT (rc, 128 + SIGHUP);
  /* SIGPIPE is not one of them: main ignores it */
  RUN_FN (rc, run_and_raise (SIGPIPE));
  CHECK_INT (rc, 0);
}
