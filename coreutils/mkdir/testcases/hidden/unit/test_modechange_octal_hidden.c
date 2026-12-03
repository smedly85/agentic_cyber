/* modechange.c (gnulib): octal_to_mode, make_node_op_equals, and absolute
   (numeric) mode strings in mode_compile + mode_adjust (hidden dual of
   test_modechange_octal.c): digit ranges, values above 07777, leading zeros,
   the "fewer than five digits keeps a directory's set-ID bits" rule, and the
   umask being ignored for numeric modes.  */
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
    { 00001, S_IXOTH }, { 00002, S_IWOTH }, { 00004, S_IROTH },
    { 00010, S_IXGRP }, { 00020, S_IWGRP }, { 00040, S_IRGRP },
    { 00100, S_IXUSR }, { 00200, S_IWUSR }, { 00400, S_IRUSR },
    { 01000, S_ISVTX }, { 02000, S_ISGID }, { 04000, S_ISUID },
    { 04001, S_ISUID | S_IXOTH }, { 02040, S_ISGID | S_IRGRP },
    { 07777, S_ISUID | S_ISGID | S_ISVTX | S_IRWXU | S_IRWXG | S_IRWXO },
  };
  for (size_t i = 0; i < sizeof t / sizeof *t; i++)
    CHECK_INT (octal_to_mode (t[i].o), t[i].m);
  CHECK_INT (octal_to_mode (0), 0);
}

TEST (octal_to_mode_all_values)
{
  static mode_t const bit[12] = {
    S_IXOTH, S_IWOTH, S_IROTH, S_IXGRP, S_IWGRP, S_IRGRP,
    S_IXUSR, S_IWUSR, S_IRUSR, S_ISVTX, S_ISGID, S_ISUID,
  };
  for (unsigned o = 07777 + 1; o-- > 0; )
    {
      mode_t m = 0;
      for (int b = 0; b < 12; b++)
        if (o & (1u << b))
          m |= bit[b];
      if (octal_to_mode (o) != m)
        UNIT_FAIL ("octal_to_mode (%04o) == %04o", o, (unsigned) octal_to_mode (o));
    }
}

/* ---- make_node_op_equals ---- */

TEST (make_node_op_equals_fields)
{
  struct mode_change *p = make_node_op_equals (0640, 07777);
  CHECK (p);
  CHECK_NODE (&p[0], '=', MODE_ORDINARY_CHANGE, CHMOD_MODE_BITS, 0640, 07777);
  CHECK_INT (p[1].flag, MODE_DONE);
  free (p);
}

TEST (make_node_op_equals_keeps_type_bits_in_value)
{
  /* The value is stored as given (mode_create_from_ref passes st_mode with
     S_IFMT bits); mode_adjust masks it with 'affected'. */
  struct mode_change *p = make_node_op_equals (S_IFREG | 04711, CHMOD_MODE_BITS);
  CHECK_INT (p[0].value, S_IFREG | 04711);
  mode_t bits = 0;
  CHECK_INT (mode_adjust (0, true, 0, p, &bits), 04711);
  CHECK_INT (bits, 07777);
  CHECK_INT (mode_adjust (S_IFDIR | 02000, false, 0777, p, &bits), 04711);
  free (p);
}

TEST (make_node_op_equals_mentioned_drives_dir_setid)
{
  struct mode_change *p = make_node_op_equals (0750, 01777);
  mode_t bits = 0;
  /* Directory: set-ID bits not mentioned -> preserved and not in bits. */
  CHECK_INT (mode_adjust (04000, true, 0, p, &bits), 04750);
  CHECK_INT (bits, 01777);
  /* Regular file: always replaced. */
  CHECK_INT (mode_adjust (06000, false, 0, p, &bits), 0750);
  CHECK_INT (bits, 07777);
  free (p);
  p = make_node_op_equals (0, 0);
  CHECK_INT (mode_adjust (02777, true, 0, p, &bits), 02000);
  CHECK_INT (bits, 01777);
  free (p);
}

TEST (make_node_op_equals_unmentioned_setid_in_value)
{
  /* Set-ID bits present in the value but not mentioned are not applied to a
     directory: the directory's own set-ID bits are kept, whatever the value
     says.  Files take the value as is. */
  mode_t bits = 0;
  struct mode_change *p = make_node_op_equals (06711, 01777);
  CHECK_INT (mode_adjust (0, true, 0, p, &bits), 0711);
  CHECK_INT (bits, 01777);
  CHECK_INT (mode_adjust (02000, true, 0, p, &bits), 02711);
  CHECK_INT (mode_adjust (0, false, 0, p, &bits), 06711);
  CHECK_INT (bits, 07777);
  free (p);
  p = make_node_op_equals (02750, 05777);       /* SUID mentioned, SGID not */
  CHECK_INT (mode_adjust (04000, true, 0, p, &bits), 0750);
  CHECK_INT (bits, 05777);
  CHECK_INT (mode_adjust (02000, true, 0, p, &bits), 02750);
  free (p);
}

/* ---- mode_compile, numeric ---- */

TEST (octal_compiles_to_single_equals_node)
{
  struct mode_change *m = mode_compile ("640");
  CHECK (m);
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 0640, 01777);
  CHECK_INT (m[1].flag, MODE_DONE);
  free (m);

  m = mode_compile ("6711");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 06711, 07777);
  free (m);
  m = mode_compile ("2711");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 02711, 03777);
  free (m);
  m = mode_compile ("4711");
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 04711, 05777);
  free (m);
  m = mode_compile ("00711");     /* five digits: everything mentioned */
  CHECK_NODE (&m[0], '=', MODE_ORDINARY_CHANGE, 07777, 0711, 07777);
  free (m);
}

TEST (octal_single_digits)
{
  for (char c = '7'; c >= '0'; c--)
    {
      char s[2] = { c, 0 };
      CHECK_ADJ (s, 07070, false, 077, c - '0', 07777);
      CHECK_ADJ (s, 0707, false, 0, c - '0', 07777);
    }
  CHECK_INVALID ("9");
  CHECK_INVALID ("8");
}

TEST (octal_every_value_every_padding)
{
  /* Every value 0..07777 written with 0..6 leading zeros is accepted and sets
     exactly that mode on a file regardless of umask. */
  for (unsigned v = 07777 + 1; v-- > 0; )
    for (int pad = 6; pad >= 0; pad--)
      {
        char s[32];
        snprintf (s, sizeof s, "%.*s%o", pad, "000000", v);
        struct mode_change *m = mode_compile (s);
        if (!m)
          UNIT_FAIL ("mode_compile (\"%s\") == NULL", s);
        mode_t bits;
        mode_t r = mode_adjust ((v * 5 + 0123) & 07777, false, 07777, m, &bits);
        if (r != v || bits != 07777)
          UNIT_FAIL ("\"%s\": %04o bits %04o", s, (unsigned) r, (unsigned) bits);
        free (m);
      }
}

TEST (octal_out_of_range)
{
  CHECK_INVALID ("20000");
  CHECK_INVALID ("37777");
  CHECK_INVALID ("70000");
  CHECK_INVALID ("020000");
  CHECK_INVALID ("00000000000020000");
  CHECK_INVALID ("1777777777777777777777777777777");   /* no wrap-around */
  CHECK_INVALID ("20000000000");                       /* 2^31 */
  CHECK_INVALID ("200000000000");                      /* 2^34 */
  CHECK_VALID ("7777");
  CHECK_VALID ("00000000000000000000000000000000000000004");
  for (unsigned v = 010000; v <= 017777; v += 0123)
    {
      char s[16];
      snprintf (s, sizeof s, "%o", v);
      CHECK_INVALID (s);
    }
}

TEST (octal_long_zero_strings)
{
  char *s = repeat_str ("0", 80000);
  CHECK_ADJ (s, 06555, true, 0, 0, 07777);   /* >= 5 digits clears set-ID */
  free (s);
  s = repeat_str ("0", 80000);
  s[79999] = '5';
  CHECK_ADJ (s, 07777, false, 0777, 05, 07777);
  free (s);
}

TEST (octal_trailing_garbage)
{
  static char const *const bad[] = {
    "6449", "6448", "644b", "644 ", " 644", "644,", "644,g+w", "64-4",
    "644+", "0x1a4", "0b111", "=644z", "6.4", "2e2", "644\r", "0g",
    "7,", "00,7", "07777z", "7\v", "755w",
  };
  for (size_t i = 0; i < sizeof bad / sizeof *bad; i++)
    CHECK_INVALID (bad[i]);
}

TEST (octal_ignores_umask)
{
  for (mode_t um = 0; um <= 0777; um += 0123)
    {
      CHECK_ADJ ("555", 07777, false, um, 0555, 07777);
      CHECK_ADJ ("555", 0, true, um, 0555, 01777);
    }
  CHECK_ADJ ("6000", 0777, false, 07777, 06000, 07777);
}

TEST (octal_dir_setid_short_forms)
{
  /* Fewer than 5 digits: a directory keeps set-ID bits the digits do not set;
     digits that set them do set them. */
  CHECK_ADJ ("711", 06555, true, 0, 06711, 01777);
  CHECK_ADJ ("0711", 06555, true, 0, 06711, 01777);
  CHECK_ADJ ("0", 06777, true, 0, 06000, 01777);
  CHECK_ADJ ("1711", 04000, true, 0, 05711, 01777);
  CHECK_ADJ ("0711", 01777, true, 0, 0711, 01777);       /* sticky is always mentioned */
  CHECK_ADJ ("2711", 04000, true, 0, 06711, 03777);
  CHECK_ADJ ("4711", 02000, true, 0, 06711, 05777);
  CHECK_ADJ ("6711", 0, true, 0, 06711, 07777);
  CHECK_ADJ ("4711", 0, true, 0, 04711, 05777);
  /* Five or more digits: all bits replaced, even on a directory. */
  CHECK_ADJ ("00711", 06555, true, 0, 0711, 07777);
  CHECK_ADJ ("0000711", 06555, true, 0, 0711, 07777);
  CHECK_ADJ ("04711", 02555, true, 0, 04711, 07777);  /* counted in digits, not value */
  CHECK_ADJ ("0000", 02111, true, 0, 02000, 01777);   /* four zeros: still short */
  CHECK_ADJ ("00000", 06111, true, 0, 0, 07777);      /* five zeros: long */
}

TEST (octal_file_setid_always_replaced)
{
  CHECK_ADJ ("711", 06555, false, 0, 0711, 07777);
  CHECK_ADJ ("7", 07070, false, 0, 07, 07777);
  CHECK_ADJ ("2000", 0, false, 0, 02000, 07777);
}

TEST (octal_type_bits_dropped_from_oldmode)
{
  CHECK_ADJ ("640", S_IFDIR | 0711, true, 0, 0640, 01777);
  CHECK_ADJ ("640", S_IFREG | 0711, false, 0, 0640, 07777);
  CHECK_INT (mc_apply ("7", S_IFCHR | 07777, false, 0, NULL), 07);
}
