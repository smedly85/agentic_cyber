/* cp.c: cp_option_init and decode_preserve_arg.  */
#define main cp_main
#include "cp.c"
#undef main
#include "unit.h"
#include "test_cp_util.h"

SIGNATURE (cp_option_init, void, struct cp_options *);
SIGNATURE (decode_preserve_arg, void, char const *, struct cp_options *, bool);

static void
init_garbage (struct cp_options *x)
{
  memset (x, 0xA5, sizeof *x);
  unsetenv ("POSIXLY_CORRECT");
  cp_option_init (x);
}

TEST (option_init_sets_every_field)
{
  struct cp_options x;
  init_garbage (&x);
  CHECK_INT (x.backup_type, no_backups);
  CHECK_INT (x.dereference, DEREF_UNDEFINED);
  CHECK_INT (x.interactive, I_UNSPECIFIED);
  CHECK_INT (x.sparse_mode, SPARSE_AUTO);
  CHECK_INT (x.mode, 0);
  CHECK_INT (x.copy_as_regular, true);
  CHECK_INT (x.unlink_dest_before_opening, false);
  CHECK_INT (x.unlink_dest_after_failed_open, false);
  CHECK_INT (x.hard_link, false);
  CHECK_INT (x.move_mode, false);
  CHECK_INT (x.no_copy, false);
  CHECK_INT (x.exchange, false);
  CHECK_INT (x.install_mode, false);
  CHECK_INT (x.chown_privileges, geteuid () == 0);
  CHECK_INT (x.owner_privileges, geteuid () == 0);
  CHECK_INT (x.one_file_system, false);
  CHECK_INT (x.preserve_ownership, false);
  CHECK_INT (x.preserve_mode, false);
  CHECK_INT (x.preserve_timestamps, false);
  CHECK_INT (x.explicit_no_preserve_mode, false);
  CHECK (x.set_security_context == NULL);
  CHECK_INT (x.preserve_links, false);
  CHECK_INT (x.data_copy_required, true);
  CHECK_INT (x.require_preserve, false);
  CHECK_INT (x.preserve_security_context, false);
  CHECK_INT (x.require_preserve_context, false);
  CHECK_INT (x.preserve_xattr, false);
  CHECK_INT (x.require_preserve_xattr, false);
  CHECK_INT (x.reduce_diagnostics, false);
  CHECK_INT (x.recursive, false);
  CHECK_INT (x.set_mode, false);
  CHECK_INT (x.symbolic_link, false);
  CHECK_INT (x.update, UPDATE_ALL);
  CHECK_INT (x.verbose, false);
  CHECK_INT (x.keep_directory_symlink, false);
  CHECK_INT (x.debug, false);
  CHECK_INT (x.stdin_tty, false);
  CHECK_INT (x.open_dangling_dest_symlink, false);
  CHECK_INT (x.last_file, false);
  CHECK_INT (x.rename_errno, -1);
  CHECK_INT (x.reflink_mode, REFLINK_AUTO);
  CHECK (x.dest_info == NULL);
  CHECK (x.src_info == NULL);
}

TEST (option_init_does_not_touch_globals)
{
  struct cp_options x;
  parents_option = false;
  remove_trailing_slashes = false;
  selinux_enabled = false;
  init_garbage (&x);
  CHECK_INT (parents_option, false);
  CHECK_INT (remove_trailing_slashes, false);
  CHECK_INT (selinux_enabled, false);
}

TEST (option_init_posixly_correct_opens_dangling)
{
  struct cp_options x;
  memset (&x, 0, sizeof x);
  setenv ("POSIXLY_CORRECT", "1", 1);
  cp_option_init (&x);
  CHECK_INT (x.open_dangling_dest_symlink, true);
  /* Even an empty value counts: only presence matters.  */
  setenv ("POSIXLY_CORRECT", "", 1);
  x.open_dangling_dest_symlink = false;
  cp_option_init (&x);
  CHECK_INT (x.open_dangling_dest_symlink, true);
  unsetenv ("POSIXLY_CORRECT");
  cp_option_init (&x);
  CHECK_INT (x.open_dangling_dest_symlink, false);
}

TEST (option_init_is_idempotent)
{
  struct cp_options a, b;
  unsetenv ("POSIXLY_CORRECT");
  memset (&a, 0, sizeof a);
  memset (&b, 0xff, sizeof b);
  cp_option_init (&a);
  cp_option_init (&b);
  CHECK (memcmp (&a, &b, sizeof a) == 0);
}

/* ---- decode_preserve_arg ---- */

static struct cp_options
fresh (void)
{
  struct cp_options x;
  unsetenv ("POSIXLY_CORRECT");
  cp_option_init (&x);
  return x;
}

/* Byte-compare two option structs except for the fields we expect to change. */
#define SAME_EXCEPT(a, b, ...)                                              \
  do { struct cp_options a2_ = (a), b2_ = (b);                              \
       __VA_ARGS__;                                                         \
       CHECK (memcmp (&a2_, &b2_, sizeof a2_) == 0); } while (0)

TEST (preserve_mode_on)
{
  struct cp_options x = fresh (), orig = x;
  x.explicit_no_preserve_mode = true;
  decode_preserve_arg ("mode", &x, true);
  CHECK_INT (x.preserve_mode, true);
  CHECK_INT (x.explicit_no_preserve_mode, false);
  SAME_EXCEPT (x, orig, a2_.preserve_mode = b2_.preserve_mode);
}

TEST (preserve_mode_off)
{
  struct cp_options x = fresh (), orig = x;
  x.preserve_mode = true;
  decode_preserve_arg ("mode", &x, false);
  CHECK_INT (x.preserve_mode, false);
  CHECK_INT (x.explicit_no_preserve_mode, true);
  SAME_EXCEPT (x, orig, a2_.explicit_no_preserve_mode = false);
}

TEST (preserve_timestamps_on_off)
{
  struct cp_options x = fresh (), orig = x;
  decode_preserve_arg ("timestamps", &x, true);
  CHECK_INT (x.preserve_timestamps, true);
  SAME_EXCEPT (x, orig, a2_.preserve_timestamps = false);
  decode_preserve_arg ("timestamps", &x, false);
  CHECK_INT (x.preserve_timestamps, false);
  SAME_EXCEPT (x, orig, (void) 0);
}

TEST (preserve_ownership_on_off)
{
  struct cp_options x = fresh (), orig = x;
  decode_preserve_arg ("ownership", &x, true);
  CHECK_INT (x.preserve_ownership, true);
  SAME_EXCEPT (x, orig, a2_.preserve_ownership = false);
  decode_preserve_arg ("ownership", &x, false);
  SAME_EXCEPT (x, orig, (void) 0);
}

TEST (preserve_links_on_off)
{
  struct cp_options x = fresh (), orig = x;
  decode_preserve_arg ("links", &x, true);
  CHECK_INT (x.preserve_links, true);
  SAME_EXCEPT (x, orig, a2_.preserve_links = false);
  decode_preserve_arg ("links", &x, false);
  SAME_EXCEPT (x, orig, (void) 0);
}

TEST (preserve_context_on_off)
{
  struct cp_options x = fresh (), orig = x;
  decode_preserve_arg ("context", &x, true);
  CHECK_INT (x.preserve_security_context, true);
  CHECK_INT (x.require_preserve_context, true);
  SAME_EXCEPT (x, orig, a2_.preserve_security_context = false;
               a2_.require_preserve_context = false);
  decode_preserve_arg ("context", &x, false);
  SAME_EXCEPT (x, orig, (void) 0);
}

TEST (preserve_xattr_on_off)
{
  struct cp_options x = fresh (), orig = x;
  decode_preserve_arg ("xattr", &x, true);
  CHECK_INT (x.preserve_xattr, true);
  CHECK_INT (x.require_preserve_xattr, true);
  SAME_EXCEPT (x, orig, a2_.preserve_xattr = false;
               a2_.require_preserve_xattr = false);
  decode_preserve_arg ("xattr", &x, false);
  SAME_EXCEPT (x, orig, (void) 0);
}

TEST (preserve_all_without_selinux)
{
  selinux_enabled = false;
  struct cp_options x = fresh (), orig = x;
  decode_preserve_arg ("all", &x, true);
  CHECK_INT (x.preserve_mode, true);
  CHECK_INT (x.preserve_timestamps, true);
  CHECK_INT (x.preserve_ownership, true);
  CHECK_INT (x.preserve_links, true);
  CHECK_INT (x.explicit_no_preserve_mode, false);
  CHECK_INT (x.preserve_security_context, false);
  CHECK_INT (x.preserve_xattr, true);
  /* 'all' does not make context/xattr failures fatal.  */
  CHECK_INT (x.require_preserve_context, false);
  CHECK_INT (x.require_preserve_xattr, false);
  SAME_EXCEPT (x, orig, a2_.preserve_mode = a2_.preserve_timestamps
               = a2_.preserve_ownership = a2_.preserve_links
               = a2_.preserve_xattr = false);
}

TEST (preserve_all_with_selinux)
{
  selinux_enabled = true;
  struct cp_options x = fresh ();
  decode_preserve_arg ("all", &x, true);
  CHECK_INT (x.preserve_security_context, true);
  CHECK_INT (x.require_preserve_context, false);
  decode_preserve_arg ("all", &x, false);
  CHECK_INT (x.preserve_security_context, false);
  CHECK_INT (x.preserve_mode, false);
  CHECK_INT (x.preserve_timestamps, false);
  CHECK_INT (x.preserve_ownership, false);
  CHECK_INT (x.preserve_links, false);
  CHECK_INT (x.preserve_xattr, false);
  CHECK_INT (x.explicit_no_preserve_mode, true);
}

TEST (no_preserve_all_without_selinux_keeps_context)
{
  selinux_enabled = false;
  struct cp_options x = fresh ();
  x.preserve_security_context = true;
  x.require_preserve_context = true;
  x.require_preserve_xattr = true;
  x.preserve_mode = x.preserve_timestamps = x.preserve_ownership = true;
  x.preserve_links = x.preserve_xattr = true;
  decode_preserve_arg ("all", &x, false);
  CHECK_INT (x.preserve_mode, false);
  CHECK_INT (x.preserve_timestamps, false);
  CHECK_INT (x.preserve_ownership, false);
  CHECK_INT (x.preserve_links, false);
  CHECK_INT (x.preserve_xattr, false);
  CHECK_INT (x.explicit_no_preserve_mode, true);
  /* Untouched by 'all' when SELinux is off, and require_* never touched. */
  CHECK_INT (x.preserve_security_context, true);
  CHECK_INT (x.require_preserve_context, true);
  CHECK_INT (x.require_preserve_xattr, true);
}

TEST (preserve_list_processed_in_order)
{
  struct cp_options x = fresh ();
  decode_preserve_arg ("mode,timestamps,links", &x, true);
  CHECK_INT (x.preserve_mode, true);
  CHECK_INT (x.preserve_timestamps, true);
  CHECK_INT (x.preserve_links, true);
  CHECK_INT (x.preserve_ownership, false);
  /* Later entries override earlier ones: all,then mode off.  */
  struct cp_options y = fresh ();
  decode_preserve_arg ("all,mode", &y, false);
  CHECK_INT (y.preserve_mode, false);
  CHECK_INT (y.explicit_no_preserve_mode, true);
}

TEST (preserve_duplicates_and_abbreviations)
{
  struct cp_options x = fresh ();
  decode_preserve_arg ("m,ti,o,l,x,mode,mode", &x, true);
  CHECK_INT (x.preserve_mode, true);
  CHECK_INT (x.preserve_timestamps, true);
  CHECK_INT (x.preserve_ownership, true);
  CHECK_INT (x.preserve_links, true);
  CHECK_INT (x.preserve_xattr, true);
  CHECK_INT (x.require_preserve_xattr, true);
  CHECK_INT (x.preserve_security_context, false);
  struct cp_options y = fresh ();
  decode_preserve_arg ("con,a", &y, true);   /* context, all */
  CHECK_INT (y.require_preserve_context, true);
  CHECK_INT (y.preserve_mode, true);
}

TEST (preserve_arg_not_modified)
{
  char arg[] = "mode,links";
  struct cp_options x = fresh ();
  decode_preserve_arg (arg, &x, true);
  CHECK_STR (arg, "mode,links");   /* works on a private copy */
}

TEST (preserve_invalid_exits)
{
  int rc;
  struct cp_options x = fresh ();
  RUN_CAPTURED (rc, (decode_preserve_arg ("bogus", &x, true), 0));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_CONTAINS (cp_err, "invalid argument");
  CHECK_CONTAINS (cp_err, "bogus");
  CHECK_CONTAINS (cp_err, "'--preserve'");
  CHECK_CONTAINS (cp_err, "Valid arguments are:");
  CHECK_CONTAINS (cp_err, "'timestamps'");
  CHECK_CONTAINS (cp_err, "Try 'cp --help'");
  CHECK_STR (cp_out, "");
}

TEST (no_preserve_invalid_names_option)
{
  int rc;
  struct cp_options x = fresh ();
  RUN_CAPTURED (rc, (decode_preserve_arg ("mode,nope", &x, false), 0));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_CONTAINS (cp_err, "'--no-preserve'");
  CHECK_CONTAINS (cp_err, "nope");
}

TEST (preserve_empty_and_trailing_comma_are_ambiguous)
{
  int rc;
  struct cp_options x = fresh ();
  RUN_CAPTURED (rc, (decode_preserve_arg ("", &x, true), 0));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_CONTAINS (cp_err, "ambiguous argument ''");
  RUN_CAPTURED (rc, (decode_preserve_arg ("mode,", &x, true), 0));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_CONTAINS (cp_err, "ambiguous argument ''");
  RUN_CAPTURED (rc, (decode_preserve_arg ("mode,,links", &x, true), 0));
  CHECK_INT (rc, EXIT_FAILURE);
  /* "c" is a prefix of only "context"; "t" only of "timestamps" */
  RUN_CAPTURED (rc, (decode_preserve_arg ("c,t", &x, true), x.preserve_timestamps * 10 + x.require_preserve_context));
  CHECK_INT (rc, 11);
}

TEST (preserve_is_case_sensitive)
{
  int rc;
  struct cp_options x = fresh ();
  RUN_CAPTURED (rc, (decode_preserve_arg ("MODE", &x, true), 0));
  CHECK_INT (rc, EXIT_FAILURE);
  CHECK_CONTAINS (cp_err, "invalid argument");
}
