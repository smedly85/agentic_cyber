/* grep.c colour configuration: parse_grep_colors () (GREP_COLORS), the
   capability callbacks color_cap_mt_fct (), color_cap_rv_fct () and
   color_cap_ne_fct (), and main ()'s handling of the deprecated GREP_COLOR
   (its validation, priority and warning).  */
#define main grep_main
#include "grep.c"
#undef main
#include "unit.h"
#include "test_options_util.h"

SIGNATURE (parse_grep_colors, void, void);
SIGNATURE (color_cap_mt_fct, void, void);
SIGNATURE (color_cap_rv_fct, void, void);
SIGNATURE (color_cap_ne_fct, void, void);

/* ---- the capability callbacks ---- */

TEST (cap_mt_copies_selected_to_context)
{
  selected_match_color = "1;2";
  context_match_color = "3";
  color_cap_mt_fct ();
  CHECK_STR (context_match_color, "1;2");
  CHECK (context_match_color == selected_match_color);
}

TEST (cap_rv_sets_color_option_negative)
{
  color_option = 1;
  color_cap_rv_fct ();
  CHECK_INT (color_option, -1);
  color_cap_rv_fct ();
  CHECK_INT (color_option, -1);
  /* It does so even when colour is off (main only parses when it is on).  */
  color_option = 0;
  color_cap_rv_fct ();
  CHECK_INT (color_option, -1);
}

TEST (cap_ne_drops_erase_in_line)
{
  CHECK_STR (sgr_start, "\33[%sm\33[K");
  CHECK_STR (sgr_end, "\33[m\33[K");
  color_cap_ne_fct ();
  CHECK_STR (sgr_start, "\33[%sm");
  CHECK_STR (sgr_end, "\33[m");
  color_cap_ne_fct ();
  CHECK_STR (sgr_start, "\33[%sm");
}

TEST (color_dict_table)
{
  static char const *const names[] = { "mt", "ms", "mc", "fn", "ln", "bn", "se", "sl",
                                       "cx", "rv", "ne" };
  for (int i = 0; i < 11; i++)
    CHECK_STR (color_dict[i].name, names[i]);
  CHECK (color_dict[11].name == nullptr && color_dict[11].var == nullptr
         && color_dict[11].fct == nullptr);
  CHECK (color_dict[0].fct == color_cap_mt_fct);
  CHECK (color_dict[9].fct == color_cap_rv_fct && color_dict[9].var == nullptr);
  CHECK (color_dict[10].fct == color_cap_ne_fct && color_dict[10].var == nullptr);
}

/* ---- parse_grep_colors ---- */

static void
check_defaults (void)
{
  CHECK_STR (selected_match_color, "01;31");
  CHECK_STR (context_match_color, "01;31");
  CHECK_STR (filename_color, "35");
  CHECK_STR (line_num_color, "32");
  CHECK_STR (byte_num_color, "32");
  CHECK_STR (sep_color, "36");
  CHECK_STR (selected_line_color, "");
  CHECK_STR (context_line_color, "");
  CHECK_STR (sgr_start, "\33[%sm\33[K");
  CHECK_STR (sgr_end, "\33[m\33[K");
  CHECK_INT (color_option, 1);
}

static void
parse (char const *value)
{
  color_option = 1;
  if (value)
    setenv ("GREP_COLORS", value, 1);
  else
    unsetenv ("GREP_COLORS");
  parse_grep_colors ();
}

TEST (parse_unset_or_empty_changes_nothing)
{
  parse (nullptr);
  check_defaults ();
  parse ("");
  check_defaults ();
}

TEST (parse_every_variable_capability)
{
  parse ("ms=1:mc=2:fn=3:ln=4:bn=5:se=6:sl=7:cx=8");
  CHECK_STR (selected_match_color, "1");
  CHECK_STR (context_match_color, "2");
  CHECK_STR (filename_color, "3");
  CHECK_STR (line_num_color, "4");
  CHECK_STR (byte_num_color, "5");
  CHECK_STR (sep_color, "6");
  CHECK_STR (selected_line_color, "7");
  CHECK_STR (context_line_color, "8");
  CHECK_INT (color_option, 1);
  CHECK_STR (sgr_start, "\33[%sm\33[K");
}

TEST (parse_mt_sets_both_match_colors)
{
  parse ("mt=01;32");
  CHECK_STR (selected_match_color, "01;32");
  CHECK_STR (context_match_color, "01;32");
  /* Later ms/mc override part of it; an earlier one is overridden.  */
  parse ("mc=4:mt=5:ms=6");
  CHECK_STR (selected_match_color, "6");
  CHECK_STR (context_match_color, "5");
}

TEST (parse_mt_without_value_copies_current_selected)
{
  parse ("ms=7:mt");
  CHECK_STR (selected_match_color, "7");
  CHECK_STR (context_match_color, "7");
}

TEST (parse_boolean_capabilities)
{
  parse ("rv");
  CHECK_INT (color_option, -1);
  parse ("ne");
  CHECK_STR (sgr_start, "\33[%sm");
  CHECK_STR (sgr_end, "\33[m");
}

TEST (parse_boolean_with_value_still_applies)
{
  parse ("rv=1:ne=");
  CHECK_INT (color_option, -1);
  CHECK_STR (sgr_start, "\33[%sm");
}

TEST (parse_name_without_value_keeps_variable)
{
  parse ("fn:ln");
  CHECK_STR (filename_color, "35");
  CHECK_STR (line_num_color, "32");
}

TEST (parse_empty_value)
{
  parse ("fn=:sl=");
  CHECK_STR (filename_color, "");
  CHECK_STR (selected_line_color, "");
}

TEST (parse_unknown_and_empty_capabilities_ignored)
{
  parse ("xx=1:::f;n=2:FN=3:fn=4:");
  CHECK_STR (filename_color, "4");
  CHECK_STR (line_num_color, "32");
}

TEST (parse_semicolons_and_digits_only)
{
  parse ("ms=;;1;;0123456789;");
  CHECK_STR (selected_match_color, ";;1;;0123456789;");
}

/* Malformed input stops parsing where it is; what was complete before stays.  */
TEST (parse_stops_at_bad_value_character)
{
  parse ("fn=1:ln=2x:bn=3");
  CHECK_STR (filename_color, "1");
  CHECK_STR (line_num_color, "32");
  CHECK_STR (byte_num_color, "32");
}

TEST (parse_stops_at_value_with_space_or_letter)
{
  parse ("fn=1 ");
  CHECK_STR (filename_color, "35");
  parse ("ms=01;3a");
  CHECK_STR (selected_match_color, "01;31");
  parse ("mt=\33[");
  CHECK_STR (selected_match_color, "01;31");
}

TEST (parse_stops_at_empty_name_with_value)
{
  parse ("=1:fn=2");
  CHECK_STR (filename_color, "35");
  parse ("ln=4:=1:fn=2");
  CHECK_STR (line_num_color, "4");
  CHECK_STR (filename_color, "35");
}

TEST (parse_stops_at_second_equals)
{
  parse ("fn=1=2:ln=3");
  CHECK_STR (filename_color, "35");
  CHECK_STR (line_num_color, "32");
  parse ("fn==2");
  CHECK_STR (filename_color, "35");
}

TEST (parse_works_on_a_copy)
{
  parse ("fn=1:ln=2");
  char const *fn = filename_color;
  setenv ("GREP_COLORS", "fn=9", 1);
  CHECK_STR (fn, "1");
  CHECK_STR (filename_color, "1");
  CHECK_STR (getenv ("GREP_COLORS"), "fn=9");
  /* The values point into the copy, not into the environment.  */
  CHECK (filename_color != getenv ("GREP_COLORS") + 3);
}

/* ---- through main: GREP_COLORS ---- */

TEST (main_default_colors)
{
  write_file ("f", "abc\nxyz\nabd\n", 0644);
  CHECK_RUN (RUN ("--color=always", "-H", "-n", "-b", "b", "f"), 0,
             "\33[35m\33[Kf\33[m\33[K\33[36m\33[K:\33[m\33[K\33[32m\33[K1\33[m\33[K"
             "\33[36m\33[K:\33[m\33[K\33[32m\33[K0\33[m\33[K\33[36m\33[K:\33[m\33[K"
             "a\33[01;31m\33[Kb\33[m\33[Kc\n"
             "\33[35m\33[Kf\33[m\33[K\33[36m\33[K:\33[m\33[K\33[32m\33[K3\33[m\33[K"
             "\33[36m\33[K:\33[m\33[K\33[32m\33[K8\33[m\33[K\33[36m\33[K:\33[m\33[K"
             "a\33[01;31m\33[Kb\33[m\33[Kd\n", "");
}

TEST (main_grep_colors_line_colors)
{
  write_file ("f", "abc\nxyz\nabd\n", 0644);
  setenv ("GREP_COLORS", "sl=1:cx=2", 1);
  CHECK_RUN (RUN ("--color=always", "-A1", "x", "f"), 0,
             "\33[1m\33[K\33[01;31m\33[Kx\33[m\33[K\33[1m\33[Kyz\33[m\33[K\n"
             "\33[2m\33[Kabd\33[m\33[K\n", "");
  /* rv swaps sl and cx under -v; ne drops the EL.  */
  setenv ("GREP_COLORS", "sl=1:cx=2:rv:ne", 1);
  CHECK_RUN (RUN ("--color=always", "-v", "-A1", "x", "f"), 0,
             "\33[2mabc\33[m\n\33[1m\33[01;31mx\33[m\33[1myz\33[m\n\33[2mabd\33[m\n", "");
}

TEST (main_grep_colors_ignored_without_color)
{
  write_file ("f", "abc\n", 0644);
  setenv ("GREP_COLORS", "mt=1:ne", 1);
  CHECK_RUN (RUN ("b", "f"), 0, "abc\n", "");
  CHECK_RUN (RUN ("--color=never", "b", "f"), 0, "abc\n", "");
  setenv ("GREP_COLOR", "1;32", 1);
  CHECK_RUN (RUN ("b", "f"), 0, "abc\n", "");
}

/* ---- through main: the deprecated GREP_COLOR ---- */

#define MATCH(c) "a\33[" c "m\33[Kb\33[m\33[Kc\n"

TEST (main_grep_color_used_with_warning)
{
  write_file ("f", "abc\n", 0644);
  setenv ("GREP_COLOR", "1;32", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, MATCH ("1;32"),
             "grep: warning: GREP_COLOR='1;32' is deprecated; use GREP_COLORS='mt=1;32'\n");
  setenv ("GREP_COLOR", ";", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, MATCH (";"),
             "grep: warning: GREP_COLOR=';' is deprecated; use GREP_COLORS='mt=;'\n");
  setenv ("GREP_COLOR", "7", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, MATCH ("7"),
             "grep: warning: GREP_COLOR='7' is deprecated; use GREP_COLORS='mt=7'\n");
}

TEST (main_grep_color_invalid_or_empty_ignored)
{
  write_file ("f", "abc\n", 0644);
  static char const *const bad[] = { "", "1;x", "x", "1 ", " 1", "\33[1", nullptr };
  for (char const *const *b = bad; *b; b++)
    {
      setenv ("GREP_COLOR", *b, 1);
      CHECK_RUN (RUN ("--color=always", "b", "f"), 0, MATCH ("01;31"), "");
    }
}

TEST (main_grep_colors_override_grep_color)
{
  write_file ("f", "abc\n", 0644);
  setenv ("GREP_COLOR", "1;32", 1);
  /* mt overrides both match colours: GREP_COLOR has no effect, no warning.  */
  setenv ("GREP_COLORS", "mt=01;34", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, MATCH ("01;34"), "");
  setenv ("GREP_COLORS", "ms=4:mc=5", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, MATCH ("4"), "");
  /* ms alone leaves the context-match colour from GREP_COLOR: warning.  */
  setenv ("GREP_COLORS", "ms=01;34", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, MATCH ("01;34"),
             "grep: warning: GREP_COLOR='1;32' is deprecated; use GREP_COLORS='mt=1;32'\n");
  /* mc alone leaves the selected-match colour: warning, and it is used.  */
  setenv ("GREP_COLORS", "mc=01;34", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, MATCH ("1;32"),
             "grep: warning: GREP_COLOR='1;32' is deprecated; use GREP_COLORS='mt=1;32'\n");
  /* Other capabilities leave it in effect too.  */
  setenv ("GREP_COLORS", "fn=1:ne", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, "a\33[1;32mb\33[mc\n",
             "grep: warning: GREP_COLOR='1;32' is deprecated; use GREP_COLORS='mt=1;32'\n");
  /* A GREP_COLORS that is malformed before mt does not override it.  */
  setenv ("GREP_COLORS", "x=y:mt=4", 1);
  CHECK_RUN (RUN ("--color=always", "b", "f"), 0, MATCH ("1;32"),
             "grep: warning: GREP_COLOR='1;32' is deprecated; use GREP_COLORS='mt=1;32'\n");
}

static void
after_grep_color_pointers (int rc)
{
  CHECK_INT (rc, 0);
  /* Both point at the environment string itself.  */
  CHECK (selected_match_color == getenv ("GREP_COLOR"));
  CHECK (context_match_color == getenv ("GREP_COLOR"));
}

TEST (main_grep_color_globals)
{
  write_file ("f", "abc\n", 0644);
  setenv ("GREP_COLOR", "33", 1);
  struct run r = RUN_AFTER (after_grep_color_pointers, "--color=always", "b", "f");
  CHECK_STR (r.out, MATCH ("33"));
}
