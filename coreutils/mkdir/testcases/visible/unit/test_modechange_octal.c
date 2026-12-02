/* modechange.c (gnulib): octal_to_mode, make_node_op_equals, and absolute
   (numeric) mode strings in mode_compile + mode_adjust: digit ranges, values
   above 07777, leading zeros, the "fewer than five digits keeps a directory's
   set-ID bits" rule, and the umask being ignored for numeric modes.  */
#include "modechange.c"
#include "unit.h"
#include "test_modechange_util.h"

SIGNATURE (octal_to_mode, mode_t, unsigned int);
SIGNATURE (make_node_op_equals, struct mode_change *, mode_t, mode_t);
SIGNATURE (mode_compile, struct mode_change *, char const *);
SIGNATURE (mode_adjust, mode_t, mode_t, bool, mode_t, struct mode_change const *, mode_t *);

/* ---- octal_to_mode ---- */

TEST (octal_to_mode_each_bit)
{
  static struct { unsigned o; mode_t m; } const t[] = {
    { 04000, S_ISUID }, { 02000, S_ISGID }, { 01000, S_ISVTX },
    { 00400, S_IRUSR }, { 00200, S_IWUSR }, { 00100, S_IXUSR },
    { 00040, S_IRGRP }, { 00020, S_IWGRP }, { 00010, S_IXGRP },
    { 00004, S_IROTH }, { 00002, S_IWOTH }, { 00001, S_IXOTH },
  };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    CHECK_INT (octal_to_mode (t[i].o), t[i].m);
  CHECK_INT (octal_to_mode (0), 0);
}

TEST (octal_to_mode_all_values)
{
  for (unsigned o = 0; o <= 07777; o++)
    {
      mode_t m = (o & 04000 ? S_ISUID : 0) | (o & 02000 ? S_ISGID : 0)
                 | (o & 01000 ? S_ISVTX : 0) | (o & 0400 ? S_IRUSR : 0)
                 | (o & 0200 ? S_IWUSR : 0) | (o & 0100 ? S_IXUSR : 0)
                 | (o & 040 ? S_IRGRP : 0) | (o & 020 ? S_IWGRP : 0)
                 | (o & 010 ? S_IXGRP : 0) | (o & 04 ? S_IROTH : 0)
                 | (o & 02 ? S_IWOTH : 0) | (o & 01 ? S_IXOTH : 0);
      if (octal_to_mode (o) != m)
        UNIT_FAIL ("octal_to_mode (%04o) == %04o", o, (unsigned) octal_to_mode (o));
    }
}

/* ---- make_node_op_equals ---- */

TEST (make_node_op_equals_fields)
{
  struct mode_change *p = make_node_op_equals (0755, 01777);
  CHECK (p);
  CHECK_NODE (&p[0], '=', MODE_ORDINARY_CHANGE, CHMOD_MODE_BITS, 0755, 01777);
  CHECK_INT (p[1].flag, MODE_DONE);
  free (p);
}

TEST (make_node_op_equals_keeps_type_bits_in_value)
{
  /* The value is stored as given (mode_create_from_ref passes st_mode with
     S_IFMT bits); mode_adjust masks it with 'affected'. */
  struct mode_change *p = make_node_op_equals (S_IFDIR | 02750, CHMOD_MODE_BITS);
  CHECK_INT (p[0].value, S_IFDIR | 02750);
  mode_t bits = 0;
  CHECK_INT (mode_adjust (0777, true, 0, p, &bits), 02750);
  CHECK_INT (bits, 07777);
  CHECK_INT (mode_adjust (S_IFREG | 04777, false, 0777, p, &bits), 02750);
  free (p);
}

TEST (make_node_op_equals_mentioned_drives_dir_setid)
{
  struct mode_change *p = make_node_op_equals (0700, 01777);
  mode_t bits = 0;
  /* Directory: set-ID bits not mentioned -> preserved and not in bits. */
  CHECK_INT (mode_adjust (06777, true, 0, p, &bits), 06700);
  CHECK_INT (bits, 01777);
  /* Regular file: always replaced. */
  CHECK_INT (mode_adjust (06777, false, 0, p, &bits), 0700);
  CHECK_INT (bits, 07777);
  free (p);
  p = make_node_op_equals (0, 0);
  CHECK_INT (mode_adjust (07777, true, 0, p, &bits), 06000);
  CHECK_INT (bits, 01777);
  free (p);
}

TEST (make_node_op_equals_unmentioned_setid_in_value)
{
  /* Set-ID bits present in the value but not mentioned are not applied to a
     directory: the directory's own set-ID bits are kept, whatever the value
     says (mode_adjust drops omitted bits from the value as well as preserving
     them).  Files take the value as is. */
  mode_t bits = 0;
  struct mode_change *p = make_node_op_equals (06755, 01777);
  CHECK_INT (mode_adjust (0, true, 0, p, &bits), 0755);
  CHECK_INT (bits, 01777);
  CHECK_INT (mode_adjust (04000, true, 0, p, &bits), 04755);
  CHECK_INT (mode_adjust (0, false, 0, p, &bits), 06755);
  CHECK_INT (bits, 07777);
  free (p);
  p = make_node_op_equals (04700, 03777);       /* SGID mentioned, SUID not */
  CHECK_INT (mode_adjust (02000, true, 0, p, &bits), 0700);
  CHECK_INT (bits, 03777);
  CHECK_INT (mode_adjust (04000, true, 0, p, &bits), 04700);
  free (p);
}

/* ---- mode_compile, numeric ---- */

TEST (octal_compiles_to_single_equals_node)
{
  struct mode_change *m = mode_compile ("644");
  CHECK (m);
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 0644, 01777);
  CHECK_INT (m[1].flag, MODE_DONE);
  free (m);

  m = mode_compile ("6755");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 06755, 07777);
  free (m);
  m = mode_compile ("2755");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 02755, 03777);
  free (m);
  m = mode_compile ("4755");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 04755, 05777);
  free (m);
  m = mode_compile ("00755");     /* five digits: everything mentioned */
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 0755, 07777);
  free (m);
}

TEST (octal_single_digits)
{
  for (char c = '0'; c <= '7'; c++)
    {
      char s[2] = { c, 0 };
      CHECK_ADJ (s, 07777, false, 0, c - '0', 07777);
      CHECK_ADJ (s, 0, false, 0777, c - '0', 07777);
    }
  CHECK_INVALID ("8");
  CHECK_INVALID ("9");
}

TEST (octal_every_value_every_padding)
{
  /* Every value 0..07777 written with 0..6 leading zeros is accepted and sets
     exactly that mode on a file regardless of umask. */
  for (unsigned v = 0; v <= 07777; v++)
    for (int pad = 0; pad <= 6; pad++)
      {
        char s[32];
        snprintf (s, sizeof s, "%.*s%o", pad, "000000", v);
        struct mode_change *m = mode_compile (s);
        if (!m)
          UNIT_FAIL ("mode_compile (\"%s\") == NULL", s);
        mode_t bits;
        mode_t r = mode_adjust (07777 & ~v, false, 0777, m, &bits);
        if (r != v || bits != 07777)
          UNIT_FAIL ("\"%s\": %04o bits %04o", s, (unsigned) r, (unsigned) bits);
        free (m);
      }
}

TEST (octal_out_of_range)
{
  CHECK_INVALID ("10000");
  CHECK_INVALID ("17777");
  CHECK_INVALID ("77777");
  CHECK_INVALID ("010000");
  CHECK_INVALID ("0000000010000");
  CHECK_INVALID ("7777777777777777777777777777");   /* no wrap-around */
  CHECK_INVALID ("40000000000");                    /* 2^32 */
  CHECK_INVALID ("100000000000");
  CHECK_VALID ("07777");
  CHECK_VALID ("0000000000000000000000000007777");
  for (unsigned v = 010000; v <= 017777; v += 0111)
    {
      char s[16];
      snprintf (s, sizeof s, "%o", v);
      CHECK_INVALID (s);
    }
}

TEST (octal_long_zero_strings)
{
  char *s = repeat_str ("0", 100000);
  CHECK_ADJ (s, 07777, true, 0, 0, 07777);   /* >= 5 digits clears set-ID */
  free (s);
  s = repeat_str ("0", 100000);
  s[99999] = '7';
  CHECK_ADJ (s, 0, false, 0, 07, 07777);
  free (s);
}

TEST (octal_trailing_garbage)
{
  static char const *const bad[] = {
    "7558", "7559", "755a", "755 ", " 755", "755,", "755,u+x", "75-5",
    "755=", "0x1ff", "0o755", "+755x", "7.5", "1e3", "755\n", "0u",
    "0,", "00,0", "07777a", "0\t", "644r",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    CHECK_INVALID (bad[i]);
}

TEST (octal_ignores_umask)
{
  for (mode_t um = 0; um <= 0777; um += 0111)
    {
      CHECK_ADJ ("777", 0, false, um, 0777, 07777);
      CHECK_ADJ ("777", 0, true, um, 0777, 01777);
    }
  CHECK_ADJ ("7777", 0, false, 07777, 07777, 07777);
}

TEST (octal_dir_setid_short_forms)
{
  /* Fewer than 5 digits: a directory keeps set-ID bits the digits do not set;
     digits that set them do set them. */
  CHECK_ADJ ("755", 06777, true, 0, 06755, 01777);
  CHECK_ADJ ("0755", 06777, true, 0, 06755, 01777);
  CHECK_ADJ ("000", 06777, true, 0, 06000, 01777);
  CHECK_ADJ ("1755", 06000, true, 0, 07755, 01777);
  CHECK_ADJ ("0755", 01000, true, 0, 0755, 01777);       /* sticky is always mentioned */
  CHECK_ADJ ("2755", 04000, true, 0, 06755, 03777);
  CHECK_ADJ ("4755", 02000, true, 0, 06755, 05777);
  CHECK_ADJ ("6755", 0, true, 0, 06755, 07777);
  CHECK_ADJ ("2755", 0, true, 0, 02755, 03777);
  /* Five or more digits: all bits replaced, even on a directory. */
  CHECK_ADJ ("00755", 06777, true, 0, 0755, 07777);
  CHECK_ADJ ("000755", 06777, true, 0, 0755, 07777);
  CHECK_ADJ ("02755", 04777, true, 0, 02755, 07777);  /* counted in digits, not value */
  CHECK_ADJ ("0000", 06777, true, 0, 06000, 01777);   /* four zeros: still short */
}

TEST (octal_file_setid_always_replaced)
{
  CHECK_ADJ ("755", 06777, false, 0, 0755, 07777);
  CHECK_ADJ ("0", 07777, false, 0, 0, 07777);
  CHECK_ADJ ("4000", 0, false, 0, 04000, 07777);
}

TEST (octal_type_bits_dropped_from_oldmode)
{
  CHECK_ADJ ("700", S_IFDIR | 0755, true, 0, 0700, 01777);
  CHECK_ADJ ("700", S_IFREG | 0644, false, 0, 0700, 07777);
  CHECK_INT (mc_apply ("1", S_IFIFO | 07777, false, 0, NULL), 01);
}
