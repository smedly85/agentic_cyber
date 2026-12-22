/* Held-out dual of visible/unit/test_common-conv_timers_imeisv.c (same tests, other values).
   common/conv.c: ogs_nas_gprs_timer_from_sec (TS 24.008 10.5.7.3 GPRS timer),
   ogs_nas_gprs_timer_3_from_sec (10.5.7.4a GPRS timer 3), ogs_nas_imeisv_to_bcd
   (10.5.1.4 mobile identity, IMEISV) and ogs_nas_imeisv_bcd_to_buffer (TS 38.413
   9.3.1.54 masked IMEISV order: first digit in the high nibble).  */
#include "common/conv.c"
#include "unit.h"

SIGNATURE (ogs_nas_gprs_timer_from_sec, int, ogs_nas_gprs_timer_t *, ogs_time_t);
SIGNATURE (ogs_nas_gprs_timer_3_from_sec, int, ogs_nas_gprs_timer_t *, ogs_time_t);
SIGNATURE (ogs_nas_imeisv_to_bcd, void, ogs_nas_mobile_identity_imeisv_t *, uint8_t, char *);
SIGNATURE (ogs_nas_imeisv_bcd_to_buffer, void *, const char *, uint8_t *, int *);

#define CHECK_TIMER(fn, sec, unit_, value_)                                 \
  do { ogs_nas_gprs_timer_t t_; CHECK_INT (fn (&t_, (sec)), OGS_OK);        \
       CHECK_INT (t_.unit, (unit_)); CHECK_INT (t_.value, (value_)); } while (0)
#define CHECK_TIMER_ERROR(fn, sec)                                          \
  do { ogs_nas_gprs_timer_t t_; CHECK_INT (fn (&t_, (sec)), OGS_ERROR); } while (0)

/* ---- GPRS timer: 2 s, 1 min, decihour units ---- */

TEST (gprs_timer_two_second_unit)
{
  CHECK_TIMER (ogs_nas_gprs_timer_from_sec, 0, OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_2_SS, 0);
  CHECK_TIMER (ogs_nas_gprs_timer_from_sec, 20, OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_2_SS, 10);
  CHECK_TIMER (ogs_nas_gprs_timer_from_sec, 62, OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_2_SS, 31);
}

TEST (gprs_timer_minute_and_decihour_units)
{
  CHECK_TIMER (ogs_nas_gprs_timer_from_sec, 300, OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_1_MM, 5);
  CHECK_TIMER (ogs_nas_gprs_timer_from_sec, 1860, OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_1_MM, 31);
  CHECK_TIMER (ogs_nas_gprs_timer_from_sec, 3600, OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_DECI_HH, 10);
  CHECK_TIMER (ogs_nas_gprs_timer_from_sec, 11160, OGS_NAS_GPRS_TIMER_UNIT_MULTIPLES_OF_DECI_HH, 31);
}

TEST (gprs_timer_unrepresentable_values)
{
  CHECK_TIMER_ERROR (ogs_nas_gprs_timer_from_sec, 61);     /* odd seconds */
  CHECK_TIMER_ERROR (ogs_nas_gprs_timer_from_sec, 150);    /* not whole minutes */
  CHECK_TIMER_ERROR (ogs_nas_gprs_timer_from_sec, 1980);   /* 33 min: not whole decihours */
  CHECK_TIMER_ERROR (ogs_nas_gprs_timer_from_sec, 13680);  /* 38 decihours */
}

/* ---- GPRS timer 3: 2 s, 30 s, 1 min, 10 min, 1 h, 10 h, 320 h units ---- */

TEST (gprs_timer_3_each_unit)
{
  CHECK_TIMER (ogs_nas_gprs_timer_3_from_sec, 40, OGS_NAS_GPRS_TIMER_3_UNIT_MULTIPLES_OF_2_SS, 20);
  CHECK_TIMER (ogs_nas_gprs_timer_3_from_sec, 150, OGS_NAS_GPRS_TIMER_3_UNIT_MULTIPLES_OF_30_SS, 5);
  CHECK_TIMER (ogs_nas_gprs_timer_3_from_sec, 1200, OGS_NAS_GPRS_TIMER_3_UNIT_MULTIPLES_OF_1_MM, 20);
  CHECK_TIMER (ogs_nas_gprs_timer_3_from_sec, 12000, OGS_NAS_GPRS_TIMER_3_UNIT_MULTIPLES_OF_10_MM, 20);
  CHECK_TIMER (ogs_nas_gprs_timer_3_from_sec, 36000, OGS_NAS_GPRS_TIMER_3_UNIT_MULTIPLES_OF_1_HH, 10);
  CHECK_TIMER (ogs_nas_gprs_timer_3_from_sec, 720000, OGS_NAS_GPRS_TIMER_3_UNIT_MULTIPLES_OF_10_HH, 20);
  CHECK_TIMER (ogs_nas_gprs_timer_3_from_sec, 2304000, OGS_NAS_GPRS_TIMER_3_UNIT_MULTIPLES_OF_320_HH, 2);
}

TEST (gprs_timer_3_unrepresentable_values)
{
  CHECK_TIMER_ERROR (ogs_nas_gprs_timer_3_from_sec, 63);       /* odd seconds */
  CHECK_TIMER_ERROR (ogs_nas_gprs_timer_3_from_sec, 130);      /* not whole 30 s */
  CHECK_TIMER_ERROR (ogs_nas_gprs_timer_3_from_sec, 3660);     /* 61 min: not whole 10 min */
}

/* ---- IMEISV ---- */

TEST (imeisv_to_bcd_sixteen_digits)
{
  /* IMEISV 8675309012345601: odd/even 0, type 3, digit 17 the 0xf filler. */
  uint8_t raw[] = { 0x83, 0x76, 0x35, 0x90, 0x10, 0x32, 0x54, 0x06, 0xf1 };
  char bcd[32];
  ogs_nas_imeisv_to_bcd ((ogs_nas_mobile_identity_imeisv_t *) raw, sizeof raw, bcd);
  CHECK_STR (bcd, "8675309012345601");
}

TEST (imeisv_bcd_to_buffer_first_digit_high)
{
  uint8_t out[16];
  int len = 0;
  CHECK (ogs_nas_imeisv_bcd_to_buffer ("8675309012345601", out, &len) == out);
  CHECK_INT (len, 8);
  CHECK_HEX (out, len, "8675309012345601");
}

TEST_XFAIL (imeisv_bcd_to_buffer_odd_digits_get_a_filler,
            "ogs_bcd_to_buffer_reverse_order (lib/core, used by ogs_nas_imeisv_bcd_to_buffer) ORs "
            "the 0xf filler into the high nibble, which holds the last digit; an IMEISV has 16 "
            "digits, so the AMF never passes an odd count")
{
  uint8_t out[16];
  int len = 0;
  ogs_nas_imeisv_bcd_to_buffer ("98765", out, &len);
  CHECK_INT (len, 3);
  CHECK_HEX (out, len, "98765f");
}

TEST_REF_PIN (imeisv_bcd_to_buffer_odd_digits_as_reference, "imeisv_bcd_to_buffer_odd_digits_get_a_filler")
{
  uint8_t out[16];
  int len = 0;
  ogs_nas_imeisv_bcd_to_buffer ("98765", out, &len);
  CHECK_INT (len, 3);
  CHECK_HEX (out, len, "9876f0");
}
