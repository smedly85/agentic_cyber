/* sort.c: the key layer called directly: key_init, set_ordering,
   parse_field_count, insertkey, badfieldspec, incompatible_options,
   check_ordering_compatibility, key_to_opts, default_key_compare,
   key_numeric, inittables, begfield and limfield.  */
#define main sort_main
#include "sort.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (key_init, struct keyfield *, struct keyfield *);
SIGNATURE (set_ordering, char *, char const *, struct keyfield *, enum blanktype);
SIGNATURE (parse_field_count, char const *, char const *, size_t *, char const *);
SIGNATURE (insertkey, void, struct keyfield *);
SIGNATURE (badfieldspec, void, char const *, char const *);
SIGNATURE (incompatible_options, void, char const *);
SIGNATURE (check_ordering_compatibility, void, void);
SIGNATURE (key_to_opts, void, struct keyfield const *, char *);
SIGNATURE (default_key_compare, bool, struct keyfield const *);
SIGNATURE (key_numeric, bool, struct keyfield const *);
SIGNATURE (inittables, void, void);
SIGNATURE (begfield, char *, struct line const *, struct keyfield const *);
SIGNATURE (limfield, char *, struct line const *, struct keyfield const *);

/* ---------- key_init ---------- */

TEST (key_init_clears_and_sets_open_end)
{
  struct keyfield k;
  memset (&k, 0xa5, sizeof k);
  CHECK (key_init (&k) == &k);
  CHECK_INT (k.sword, 0);
  CHECK_INT (k.schar, 0);
  CHECK (k.eword == SIZE_MAX);
  CHECK_INT (k.echar, 0);
  CHECK (k.ignore == NULL && k.translate == NULL && k.next == NULL);
  CHECK (!k.skipsblanks && !k.skipeblanks && !k.numeric && !k.random
         && !k.general_numeric && !k.human_numeric && !k.month && !k.reverse
         && !k.version && !k.traditional_used);
  /* every other byte is zero */
  struct keyfield z;
  memset (&z, 0, sizeof z);
  z.eword = SIZE_MAX;
  CHECK (memcmp (&k, &z, sizeof k) == 0);
}

/* ---------- set_ordering ---------- */

TEST (set_ordering_each_letter)
{
  struct keyfield k;
  static struct { char c; size_t off; } const flags[] = {
    { 'g', offsetof (struct keyfield, general_numeric) },
    { 'h', offsetof (struct keyfield, human_numeric) },
    { 'M', offsetof (struct keyfield, month) },
    { 'n', offsetof (struct keyfield, numeric) },
    { 'R', offsetof (struct keyfield, random) },
    { 'r', offsetof (struct keyfield, reverse) },
    { 'V', offsetof (struct keyfield, version) },
  };
  for (size_t i = 0; i < countof (flags); i++)
    {
      key_init (&k);
      char s[2] = { flags[i].c, 0 };
      CHECK (set_ordering (s, &k, bl_both) == s + 1);
      CHECK (*((bool *) ((char *) &k + flags[i].off)));
      /* exactly one byte changed */
      struct keyfield z;
      key_init (&z);
      *((bool *) ((char *) &z + flags[i].off)) = true;
      CHECK (memcmp (&k, &z, sizeof k) == 0);
    }
  key_init (&k);
  CHECK (*set_ordering ("d", &k, bl_start) == '\0');
  CHECK (k.ignore == nondictionary);
  key_init (&k);
  set_ordering ("i", &k, bl_start);
  CHECK (k.ignore == nonprinting);
  key_init (&k);
  set_ordering ("f", &k, bl_start);
  CHECK (k.translate == fold_toupper);
}

TEST (set_ordering_blank_types)
{
  struct keyfield k;
  key_init (&k);
  set_ordering ("b", &k, bl_start);
  CHECK (k.skipsblanks && !k.skipeblanks);
  key_init (&k);
  set_ordering ("b", &k, bl_end);
  CHECK (!k.skipsblanks && k.skipeblanks);
  key_init (&k);
  set_ordering ("b", &k, bl_both);
  CHECK (k.skipsblanks && k.skipeblanks);
  /* blanktype values beyond the enum set nothing */
  key_init (&k);
  CHECK (*set_ordering ("b", &k, (enum blanktype) 7) == '\0');
  CHECK (!k.skipsblanks && !k.skipeblanks);
  /* already-set flags stay set */
  set_ordering ("b", &k, bl_start);
  set_ordering ("b", &k, bl_end);
  CHECK (k.skipsblanks && k.skipeblanks);
}

TEST (set_ordering_d_and_i)
{
  struct keyfield k;
  key_init (&k);
  set_ordering ("di", &k, bl_both);
  CHECK (k.ignore == nondictionary);
  key_init (&k);
  set_ordering ("id", &k, bl_both);
  CHECK (k.ignore == nondictionary);
  key_init (&k);
  set_ordering ("ii", &k, bl_both);
  CHECK (k.ignore == nonprinting);
}

TEST (set_ordering_stops_at_first_other_char)
{
  struct keyfield k;
  key_init (&k);
  char const *s = "nr,2";
  CHECK (set_ordering (s, &k, bl_start) == s + 2);
  CHECK (k.numeric && k.reverse);
  key_init (&k);
  s = "";
  CHECK (set_ordering (s, &k, bl_start) == s);
  s = "xn";
  CHECK (set_ordering (s, &k, bl_start) == s);
  CHECK (!k.numeric);
  /* case matters: 'N', 'm', 'B' are not options */
  CHECK (*set_ordering ("N", &k, bl_start) == 'N');
  CHECK (*set_ordering ("m", &k, bl_start) == 'm');
  CHECK (*set_ordering ("B", &k, bl_start) == 'B');
  CHECK (*set_ordering ("bdfghiMnRrV.", &k, bl_both) == '.');
  CHECK (k.skipsblanks && k.skipeblanks && k.ignore == nondictionary
         && k.translate == fold_toupper && k.general_numeric && k.human_numeric
         && k.month && k.numeric && k.random && k.reverse && k.version);
}

/* ---------- parse_field_count ---------- */

TEST (parse_field_count_values)
{
  size_t v = 7;
  char const *s = "12";
  CHECK (parse_field_count (s, &v, NULL) == s + 2);
  CHECK_INT (v, 12);
  s = "3.4";
  CHECK (parse_field_count (s, &v, "m") == s + 1);
  CHECK_INT (v, 3);
  s = "0";
  CHECK (parse_field_count (s, &v, NULL) == s + 1);
  CHECK_INT (v, 0);
  s = "007nr";
  CHECK (parse_field_count (s, &v, NULL) == s + 3);
  CHECK_INT (v, 7);
  /* strtoumax accepts leading blanks and a plus sign */
  s = " \t5,";
  CHECK (parse_field_count (s, &v, NULL) == s + 3);
  CHECK_INT (v, 5);
  s = "+6";
  CHECK (parse_field_count (s, &v, NULL) == s + 2);
  CHECK_INT (v, 6);
  /* base 10 only */
  s = "0x10";
  CHECK (parse_field_count (s, &v, NULL) == s + 1);
  CHECK_INT (v, 0);
  s = "18446744073709551615";
  CHECK (parse_field_count (s, &v, NULL) == s + 20);
  CHECK (v == SIZE_MAX);
}

TEST (parse_field_count_overflow_is_size_max)
{
  size_t v = 0;
  char const *s = "18446744073709551616";
  CHECK (parse_field_count (s, &v, "m") == s + 20);
  CHECK (v == SIZE_MAX);
  v = 0;
  s = "99999999999999999999999.5";
  CHECK (parse_field_count (s, &v, NULL) == s + 23);
  CHECK (v == SIZE_MAX);
  v = 0;
  s = "99999999999999999999999";
  CHECK (parse_field_count (s, &v, NULL) == s + 23);
  CHECK (v == SIZE_MAX);
}

TEST (parse_field_count_invalid)
{
  size_t v = 42;
  CHECK (parse_field_count ("", &v, NULL) == NULL);
  CHECK (parse_field_count ("x", &v, NULL) == NULL);
  CHECK (parse_field_count ("-1", &v, NULL) == NULL);
  CHECK (parse_field_count (" -1", &v, NULL) == NULL);
  CHECK (parse_field_count (".5", &v, NULL) == NULL);
  CHECK (parse_field_count ("+", &v, NULL) == NULL);
  CHECK_INT (v, 42);  /* untouched */
  int rc;
  RUN_FN (rc, parse_field_count ("x1", &v, N_("invalid number at field start")));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: invalid number at field start: "
             "invalid count at start of 'x1'\n");
  CHECK_STR (run_out, "");
  RUN_FN (rc, parse_field_count ("", &v, "msg"));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: msg: invalid count at start of ''\n");
  RUN_FN (rc, parse_field_count ("it's", &v, "msg"));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: msg: invalid count at start of 'it\\'s'\n");
}

/* ---------- insertkey ---------- */

TEST (insertkey_appends_copies)
{
  CHECK (keylist == NULL);
  struct keyfield a = mkkey (1, 2, 3, 4), b = mkkey (5, 0, SIZE_MAX, 0);
  a.numeric = true;
  a.next = &b;               /* ignored: the copy's next is NULL */
  insertkey (&a);
  CHECK (keylist != NULL && keylist != &a);
  CHECK (keylist->next == NULL);
  CHECK_INT (keylist->sword, 1);
  CHECK_INT (keylist->schar, 2);
  CHECK_INT (keylist->eword, 3);
  CHECK_INT (keylist->echar, 4);
  CHECK (keylist->numeric);
  CHECK (a.next == &b);       /* the argument is not modified */
  insertkey (&b);
  insertkey (&a);
  CHECK (keylist->next != NULL && keylist->next->sword == 5);
  CHECK (keylist->next->next->sword == 1);
  CHECK (keylist->next->next->next == NULL);
  CHECK (keylist->next->next != keylist);   /* a fresh copy each time */
  /* changing the argument later does not affect the list */
  a.sword = 99;
  CHECK_INT (keylist->sword, 1);
}

/* ---------- diagnostics that exit ---------- */

TEST (badfieldspec_exits_2)
{
  int rc;
  RUN_FN (rc, badfieldspec ("1,0", N_("field number is zero")));
  CHECK_INT (rc, 2);
  CHECK_STR (run_out, "");
  CHECK_STR (run_err, "sort: field number is zero: invalid field specification '1,0'\n");
  RUN_FN (rc, badfieldspec ("a b", "x"));
  CHECK_STR (run_err, "sort: x: invalid field specification 'a b'\n");
  RUN_FN (rc, badfieldspec ("", "y"));
  CHECK_STR (run_err, "sort: y: invalid field specification ''\n");
  RUN_FN (rc, badfieldspec ("q'\n", "z"));
  CHECK_STR (run_err, "sort: z: invalid field specification 'q\\'\\n'\n");
}

TEST (badfieldspec_flushes_stdout_first)
{
  int rc;
  RUN_FN (rc, (fputs ("pending", stdout), badfieldspec ("0", "m")));
  CHECK_INT (rc, 2);
  CHECK_STR (run_out, "pending");
}

TEST (incompatible_options_exits_2)
{
  int rc;
  RUN_FN (rc, incompatible_options ("cC"));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: options '-cC' are incompatible\n");
  RUN_FN (rc, incompatible_options ("o --debug"));
  CHECK_STR (run_err, "sort: options '-o --debug' are incompatible\n");
  RUN_FN (rc, incompatible_options (""));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: options '-' are incompatible\n");
  CHECK_STR (run_out, "");
}

/* ---------- check_ordering_compatibility ---------- */

static void
add_key (char const *opts)
{
  struct keyfield k = mkkey (SIZE_MAX, 0, SIZE_MAX, 0);
  set_ordering (opts, &k, bl_both);
  insertkey (&k);
}

TEST (check_ordering_compatibility_empty_and_single)
{
  check_ordering_compatibility ();   /* no keys */
  static char const *const ok[] = { "", "n", "g", "h", "M", "V", "R", "d", "i",
                                    "bfr", "bdfrR", "RV", "dV", "iR", "nbfr",
                                    "Mbfr", "Vi", "VRd" };
  for (size_t i = 0; i < countof (ok); i++)
    add_key (ok[i]);
  check_ordering_compatibility ();
  /* nothing was changed */
  struct keyfield const *k = keylist;
  for (size_t i = 0; i < countof (ok); i++, k = k->next)
    {
      struct keyfield z = mkkey (SIZE_MAX, 0, SIZE_MAX, 0);
      set_ordering (ok[i], &z, bl_both);
      z.next = k->next;
      CHECK (memcmp (k, &z, sizeof z) == 0);
    }
}

TEST (check_ordering_compatibility_conflicts)
{
  static struct { char const *opts, *msg; } const t[] = {
    { "nM", "Mn" }, { "ng", "gn" }, { "nh", "hn" }, { "gh", "gh" },
    { "gM", "gM" }, { "hM", "hM" }, { "nV", "nV" }, { "nR", "nR" },
    { "nd", "dn" }, { "ni", "in" }, { "MR", "MR" }, { "gi", "gi" },
    { "hd", "dh" }, { "ngh", "ghn" }, { "bfrnMr", "fMn" },
    { "bdfghiMnRrV", "dfghMnRV" },
  };
  for (size_t i = 0; i < countof (t); i++)
    {
      int rc;
      RUN_FN (rc, (add_key ("n"), add_key (t[i].opts), check_ordering_compatibility ()));
      CHECK_INT (rc, 2);
      char want[96];
      snprintf (want, sizeof want, "sort: options '-%s' are incompatible\n", t[i].msg);
      CHECK_STR (run_err, want);
    }
}

static int clear_status;
static void
report_cleared (void)
{
  /* runs at exit: the offending key had -b and -r cleared before the report */
  struct keyfield const *k = keylist->next;
  int fd = open ("cleared", O_WRONLY | O_CREAT | O_TRUNC, 0644);
  dprintf (fd, "%d%d%d %d%d", k->skipsblanks, k->skipeblanks, k->reverse,
           keylist->skipsblanks, keylist->reverse);
  close (fd);
  (void) clear_status;
}

TEST (check_ordering_compatibility_clears_b_and_r_of_offender)
{
  int rc;
  RUN_FN (rc, (add_key ("br"), add_key ("brnM"), atexit (report_cleared),
               check_ordering_compatibility ()));
  CHECK_INT (rc, 2);
  CHECK_STR (run_err, "sort: options '-Mn' are incompatible\n");
  char *s = read_file ("cleared");
  CHECK_STR (s, "000 11");   /* the first key, compatible, is untouched */
  free (s);
}

/* ---------- key_to_opts ---------- */

static char const *
opts_of (char const *flags, enum blanktype bt)
{
  static char buf[32];
  struct keyfield k = mkkey (0, 0, 0, 0);
  set_ordering (flags, &k, bt);
  memset (buf, 'Z', sizeof buf);
  key_to_opts (&k, buf);
  return buf;
}

TEST (key_to_opts_each_flag)
{
  CHECK_STR (opts_of ("", bl_both), "");
  CHECK_STR (opts_of ("b", bl_start), "b");
  CHECK_STR (opts_of ("b", bl_end), "b");
  CHECK_STR (opts_of ("b", bl_both), "b");
  CHECK_STR (opts_of ("d", bl_both), "d");
  CHECK_STR (opts_of ("f", bl_both), "f");
  CHECK_STR (opts_of ("g", bl_both), "g");
  CHECK_STR (opts_of ("h", bl_both), "h");
  CHECK_STR (opts_of ("i", bl_both), "i");
  CHECK_STR (opts_of ("M", bl_both), "M");
  CHECK_STR (opts_of ("n", bl_both), "n");
  CHECK_STR (opts_of ("R", bl_both), "R");
  CHECK_STR (opts_of ("r", bl_both), "r");
  CHECK_STR (opts_of ("V", bl_both), "V");
  /* fixed order, whatever order they were given in */
  CHECK_STR (opts_of ("VrRnMihgfdb", bl_both), "bdfghMnRrV");
  CHECK_STR (opts_of ("ibfghMnRrV", bl_both), "bfghiMnRrV");
}

TEST (key_to_opts_other_ignore_table)
{
  /* an ignore table that is neither -d's nor -i's gives no letter */
  static bool other[UCHAR_LIM];
  struct keyfield k = mkkey (0, 0, 0, 0);
  k.ignore = other;
  char buf[8];
  key_to_opts (&k, buf);
  CHECK_STR (buf, "");
  k.translate = (char const *) other;  /* any translation table is -f */
  key_to_opts (&k, buf);
  CHECK_STR (buf, "f");
}

/* ---------- default_key_compare, key_numeric ---------- */

TEST (default_key_compare_each_flag)
{
  struct keyfield k = mkkey (SIZE_MAX, 0, SIZE_MAX, 0);
  CHECK (default_key_compare (&k));
  k.reverse = true;              /* -r does not count */
  CHECK (default_key_compare (&k));
  k.traditional_used = true;
  k.sword = 3;
  k.echar = 9;
  CHECK (default_key_compare (&k));
  static char const letters[] = "bdfghiMnRV";
  for (char const *c = letters; *c; c++)
    for (int bt = bl_start; bt <= bl_both; bt++)
      {
        struct keyfield j = mkkey (SIZE_MAX, 0, SIZE_MAX, 0);
        char s[2] = { *c, 0 };
        set_ordering (s, &j, bt);
        if (default_key_compare (&j))
          UNIT_FAIL ("-%c (blanktype %d) is a default key", *c, bt);
      }
}

TEST (key_numeric_flags)
{
  struct keyfield k = mkkey (0, 0, 0, 0);
  CHECK (!key_numeric (&k));
  k.numeric = true;
  CHECK (key_numeric (&k));
  k = mkkey (0, 0, 0, 0);
  k.general_numeric = true;
  CHECK (key_numeric (&k));
  k = mkkey (0, 0, 0, 0);
  k.human_numeric = true;
  CHECK (key_numeric (&k));
  static char const others[] = "bdfiMRrV";
  for (char const *c = others; *c; c++)
    {
      k = mkkey (0, 0, 0, 0);
      char s[2] = { *c, 0 };
      set_ordering (s, &k, bl_both);
      CHECK (!key_numeric (&k));
    }
}

/* ---------- inittables ---------- */

TEST (inittables_c_locale)
{
  setlocale (LC_ALL, "C");
  inittables ();
  for (int c = 0; c < UCHAR_LIM; c++)
    {
      bool blank = c == ' ' || c == '\t' || c == '\n';
      bool alnum = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z')
                   || (c >= 'A' && c <= 'Z');
      if (blanks[c] != blank)
        UNIT_FAIL ("blanks[%d] == %d", c, blanks[c]);
      if (nondictionary[c] != (!blank && !alnum))
        UNIT_FAIL ("nondictionary[%d] == %d", c, nondictionary[c]);
      if (nonprinting[c] != !(c >= 0x20 && c < 0x7f))
        UNIT_FAIL ("nonprinting[%d] == %d", c, nonprinting[c]);
      int up = c >= 'a' && c <= 'z' ? c - 'a' + 'A' : c;
      if (to_uchar (fold_toupper[c]) != up)
        UNIT_FAIL ("fold_toupper[%d] == %d", c, fold_toupper[c]);
    }
  /* \v, \f, \r are not blanks (isblank), and not printable */
  CHECK (!blanks['\v'] && !blanks['\f'] && !blanks['\r']);
  CHECK (nondictionary['\v'] && nonprinting['\r']);
  /* the month table is the built-in one */
  CHECK_STR (monthtab[0].name, "APR");
  CHECK_INT (monthtab[0].val, 4);
  CHECK_STR (monthtab[11].name, "SEP");
}

TEST (inittables_utf8_locale_same_byte_tables)
{
  setlocale (LC_ALL, "C");
  inittables ();
  bool b0[UCHAR_LIM], n0[UCHAR_LIM], p0[UCHAR_LIM];
  char f0[UCHAR_LIM];
  memcpy (b0, blanks, sizeof b0);
  memcpy (n0, nondictionary, sizeof n0);
  memcpy (p0, nonprinting, sizeof p0);
  memcpy (f0, fold_toupper, sizeof f0);
  if (!setlocale (LC_ALL, "C.UTF-8"))
    SKIP ("no C.UTF-8 locale");
  inittables ();
  CHECK (memcmp (b0, blanks, sizeof b0) == 0);
  CHECK (memcmp (n0, nondictionary, sizeof n0) == 0);
  CHECK (memcmp (p0, nonprinting, sizeof p0) == 0);
  CHECK (memcmp (f0, fold_toupper, sizeof f0) == 0);
}

TEST (inittables_hard_lc_time_reads_locale_month_names)
{
  if (!setlocale (LC_ALL, "C.UTF-8"))
    SKIP ("no C.UTF-8 locale");
  hard_LC_TIME = hard_locale (LC_TIME);
  CHECK (hard_LC_TIME);
  char const *before = monthtab[0].name;
  inittables ();
  /* names are rebuilt (malloc'd, upper-cased) and sorted by name */
  CHECK (monthtab[0].name != before);
  static struct month const want[] = {
    {"APR", 4}, {"AUG", 8}, {"DEC", 12}, {"FEB", 2}, {"JAN", 1}, {"JUL", 7},
    {"JUN", 6}, {"MAR", 3}, {"MAY", 5}, {"NOV", 11}, {"OCT", 10}, {"SEP", 9} };
  for (int i = 0; i < MONTHS_PER_YEAR; i++)
    {
      CHECK_STR (monthtab[i].name, want[i].name);
      CHECK_INT (monthtab[i].val, want[i].val);
    }
  /* getmonth uses the rebuilt table */
  CHECK_INT (getmonth (" may", NULL), 5);
}

TEST (inittables_easy_lc_time_keeps_builtin_table)
{
  setlocale (LC_ALL, "C");
  hard_LC_TIME = false;
  struct month saved[MONTHS_PER_YEAR];
  memcpy (saved, monthtab, sizeof saved);
  inittables ();
  CHECK (memcmp (saved, monthtab, sizeof saved) == 0);
}

/* ---------- begfield ---------- */

static size_t
beg (char const *text, size_t sword, size_t schar, bool skipsblanks)
{
  struct line l = mkline (text);
  struct keyfield k = mkkey (sword, schar, SIZE_MAX, 0);
  k.skipsblanks = skipsblanks;
  return begfield (&l, &k) - l.text;
}

static size_t
lim (char const *text, size_t eword, size_t echar, bool skipeblanks)
{
  struct line l = mkline (text);
  struct keyfield k = mkkey (0, 0, eword, echar);
  k.skipeblanks = skipeblanks;
  return limfield (&l, &k) - l.text;
}

TEST (begfield_blank_separated)
{
  inittables ();
  tab = TAB_DEFAULT;
  /*            0123456789 */
  char const *t = "  ab  c\td";
  CHECK_INT (beg (t, 0, 0, false), 0);
  CHECK_INT (beg (t, 1, 0, false), 4);   /* the field keeps its leading blanks */
  CHECK_INT (beg (t, 2, 0, false), 7);
  CHECK_INT (beg (t, 3, 0, false), 9);   /* past the last field: the end */
  CHECK_INT (beg (t, 99, 0, false), 9);
  CHECK_INT (beg (t, 0, 0, true), 2);
  CHECK_INT (beg (t, 1, 0, true), 6);
  CHECK_INT (beg (t, 2, 0, true), 8);
  CHECK_INT (beg (t, 1, 1, false), 5);
  CHECK_INT (beg (t, 1, 1, true), 7);
  CHECK_INT (beg (t, 1, 4, false), 8);
  CHECK_INT (beg (t, 1, 5, false), 9);   /* clipped to the end of line */
  CHECK_INT (beg (t, 1, SIZE_MAX, false), 9);
  CHECK_INT (beg (t, SIZE_MAX, 0, false), 9);
  /* a newline in the text counts as a blank (used with -z) */
  CHECK_INT (beg ("a\nb", 1, 0, false), 1);
  /* empty line */
  CHECK_INT (beg ("", 0, 0, true), 0);
  CHECK_INT (beg ("", 2, 3, false), 0);
  CHECK_INT (beg ("   ", 0, 0, true), 3);
}

TEST (begfield_with_tab)
{
  inittables ();
  tab = ':';
  /*            012345678 */
  char const *t = "a::b c:d";
  CHECK_INT (beg (t, 0, 0, false), 0);
  CHECK_INT (beg (t, 1, 0, false), 2);   /* empty field */
  CHECK_INT (beg (t, 2, 0, false), 3);
  CHECK_INT (beg (t, 3, 0, false), 7);
  CHECK_INT (beg (t, 4, 0, false), 8);   /* no such field */
  CHECK_INT (beg (t, 2, 1, false), 4);
  CHECK_INT (beg (t, 2, 2, true), 5);
  CHECK_INT (beg (t, 2, 9, false), 8);
  /* -b skips blanks after the separator, -t' ' does not merge blanks */
  CHECK_INT (beg ("x:  y", 1, 0, true), 4);
  tab = ' ';
  CHECK_INT (beg ("a  b", 1, 0, false), 2);
  CHECK_INT (beg ("a  b", 2, 0, false), 3);
  tab = '\0';
  CHECK_INT (beg ("ab", 1, 0, false), 2);
  /* a trailing separator starts an empty last field at the end */
  tab = ':';
  CHECK_INT (beg ("a:", 1, 0, false), 2);
}

TEST (begfield_never_passes_line_end)
{
  inittables ();
  tab = TAB_DEFAULT;
  /* the NUL that ends the line is not part of the field */
  struct line l = mkline ("abc");
  struct keyfield k = mkkey (0, 3, SIZE_MAX, 0);
  CHECK (begfield (&l, &k) == l.text + 3);
  k.schar = 2;
  CHECK (begfield (&l, &k) == l.text + 2);
}

/* ---------- limfield ---------- */

TEST (limfield_blank_separated)
{
  inittables ();
  tab = TAB_DEFAULT;
  /*            0123456789 */
  char const *t = "  ab  c\td";
  CHECK_INT (lim (t, 0, 0, false), 4);   /* end of field 1 */
  CHECK_INT (lim (t, 1, 0, false), 7);
  CHECK_INT (lim (t, 2, 0, false), 9);
  CHECK_INT (lim (t, 3, 0, false), 9);
  CHECK_INT (lim (t, SIZE_MAX - 1, 0, false), 9);
  /* with a character count, eword is the field before the one counted in */
  CHECK_INT (lim (t, 0, 1, false), 1);
  CHECK_INT (lim (t, 0, 3, false), 3);
  CHECK_INT (lim (t, 0, 3, true), 5);    /* blanks skipped first */
  CHECK_INT (lim (t, 1, 1, false), 5);
  CHECK_INT (lim (t, 1, 1, true), 7);
  /* the count is not clipped to the field, only to the line */
  CHECK_INT (lim (t, 1, 4, false), 8);
  CHECK_INT (lim (t, 1, 5, false), 9);
  CHECK_INT (lim (t, 1, SIZE_MAX, false), 9);
  CHECK_INT (lim ("", 0, 0, false), 0);
  CHECK_INT (lim ("", 0, 5, true), 0);
}

TEST (limfield_with_tab)
{
  inittables ();
  tab = ':';
  /*            012345678 */
  char const *t = "a::b c:d";
  CHECK_INT (lim (t, 0, 0, false), 1);   /* stops at the separator */
  CHECK_INT (lim (t, 1, 0, false), 2);
  CHECK_INT (lim (t, 2, 0, false), 6);
  CHECK_INT (lim (t, 3, 0, false), 8);
  CHECK_INT (lim (t, 4, 0, false), 8);
  /* with a character count the separator is stepped over first */
  CHECK_INT (lim (t, 0, 1, false), 1);
  CHECK_INT (lim (t, 2, 1, false), 4);
  CHECK_INT (lim (t, 2, 2, false), 5);
  CHECK_INT (lim (t, 2, 2, true), 5);    /* no blank after ':' here */
  CHECK_INT (lim (t, 1, 3, false), 5);   /* past the (empty) field, into the next */
  CHECK_INT (lim (t, 3, 9, false), 8);
  CHECK_INT (lim ("x:  yz", 1, 1, true), 5);
  CHECK_INT (lim ("x:  yz", 1, 1, false), 3);
  /* no separator at all: the whole line */
  CHECK_INT (lim ("abc", 0, 0, false), 3);
  CHECK_INT (lim ("abc", 1, 0, false), 3);
}

TEST (limfield_and_begfield_bracket_a_field)
{
  inittables ();
  tab = TAB_DEFAULT;
  struct line l = mkline ("alpha beta  gamma");
  struct keyfield k = mkkey (1, 0, 1, 0);
  char *b = begfield (&l, &k), *e = limfield (&l, &k);
  CHECK_INT (e - b, 5);
  CHECK (strncmp (b, " beta", 5) == 0);
  k.skipsblanks = true;
  b = begfield (&l, &k);
  CHECK (strncmp (b, "beta", 4) == 0 && e - b == 4);
  /* end before start is possible (zero-width key) */
  k = mkkey (2, 0, 0, 0);
  CHECK (limfield (&l, &k) < begfield (&l, &k));
}

/* A line whose last byte (at LIM) is a blank or the separator rather than
   fillbuf's NUL: begfield and limfield still never move past LIM.  The
   byte after LIM is readable and not a blank, so any step past it shows.  */
static struct line
rawline (char const *text, size_t length)
{
  struct line l = mkline (text);
  l.length = length;          /* LIM = text + length - 1 */
  return l;
}

TEST (begfield_limfield_stop_at_lim_even_on_a_blank)
{
  inittables ();
  tab = TAB_DEFAULT;
  /*                          0123 , LIM at 2 */
  struct line l = rawline ("a  x", 3);
  struct keyfield k = mkkey (1, 0, SIZE_MAX, 0);
  k.skipsblanks = true;
  CHECK_INT (begfield (&l, &k) - l.text, 2);
  k = mkkey (2, 0, SIZE_MAX, 0);
  CHECK_INT (begfield (&l, &k) - l.text, 2);
  k = mkkey (0, 0, 0, 0);
  CHECK_INT (limfield (&l, &k) - l.text, 1);
  k = mkkey (0, 0, 1, 0);
  CHECK_INT (limfield (&l, &k) - l.text, 2);
  k = mkkey (0, 0, 1, 1);
  k.skipeblanks = true;
  CHECK_INT (limfield (&l, &k) - l.text, 2);
  /* all blanks up to LIM */
  l = rawline ("   x", 3);
  k = mkkey (0, 0, SIZE_MAX, 0);
  k.skipsblanks = true;
  CHECK_INT (begfield (&l, &k) - l.text, 2);
  k = mkkey (0, 0, 0, 2);
  k.skipeblanks = true;
  CHECK_INT (limfield (&l, &k) - l.text, 2);
  /* with -t, a separator at LIM */
  tab = ':';
  l = rawline ("a::x", 3);
  k = mkkey (2, 0, SIZE_MAX, 0);
  CHECK_INT (begfield (&l, &k) - l.text, 2);
  k = mkkey (0, 0, 1, 0);
  CHECK_INT (limfield (&l, &k) - l.text, 2);
  k = mkkey (0, 0, 2, 1);
  CHECK_INT (limfield (&l, &k) - l.text, 2);
}
