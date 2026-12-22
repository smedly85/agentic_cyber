/* Held-out dual of visible/unit/test_eps-types_tai_list.c (same tests, other PLMNs and TACs).
   eps/types.c: ogs_nas_tai_list_build, the EPS tracking area identity list (TS 24.301
   9.9.3.33). The same partial lists as 5GS (type of list in bits 7-6, number of elements minus
   one in bits 5-1; type 00 listed TACs, 01 consecutive TACs, 10 (PLMN, TAC) pairs), with
   2-octet TACs and a value of at most 96 octets. Expected octets are worked out from the
   spec. */
#include "eps/types.c"
#include "unit.h"

SIGNATURE (ogs_nas_tai_list_build, int, ogs_nas_tracking_area_identity_list_t *,
           ogs_eps_tai0_list_t *, ogs_eps_tai1_list_t *, ogs_eps_tai2_list_t *);

static ogs_plmn_id_t
plmn (uint16_t mcc, uint16_t mnc, uint16_t mnc_len)
{
  ogs_plmn_id_t p;
  ogs_plmn_id_build (&p, mcc, mnc, mnc_len);
  return p;
}

static void
tai0 (ogs_eps_tai0_list_t *s, int i, ogs_plmn_id_t p, int n, uint16_t first, uint16_t step)
{
  s->tai[i].type = OGS_TAI0_TYPE;
  s->tai[i].num = n;
  s->tai[i].plmn_id = p;
  for (int j = 0; j < n; j++)
    s->tai[i].tac[j] = first + j * step;
}

static void
tai1 (ogs_eps_tai1_list_t *s, int i, ogs_plmn_id_t p, int n, uint16_t first)
{
  s->tai[i].type = OGS_TAI1_TYPE;
  s->tai[i].num = n;
  s->tai[i].plmn_id = p;
  s->tai[i].tac = first;
}

TEST (type0_one_plmn_listed_tacs)
{
  ogs_eps_tai0_list_t s0;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s0, 0, sizeof s0);
  tai0 (&s0, 0, plmn (999, 70, 2), 2, 0xbeef, 0x0100);
  CHECK_INT (ogs_nas_tai_list_build (&t, &s0, NULL, NULL), OGS_OK);
  /* type 00, 2 elements (coded 1); PLMN 999/70; TACs beef bfef */
  CHECK_HEX (t.buffer, t.length, "0199f907beefbfef");
}

TEST (type1_one_plmn_consecutive_tacs)
{
  ogs_eps_tai1_list_t s1;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s1, 0, sizeof s1);
  tai1 (&s1, 0, plmn (208, 93, 3), 16, 0x0001);
  CHECK_INT (ogs_nas_tai_list_build (&t, NULL, &s1, NULL), OGS_OK);
  CHECK_HEX (t.buffer, t.length, "2f0238900001");
}

TEST (type2_plmn_and_tac_pairs)
{
  ogs_eps_tai2_list_t s2;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s2, 0, sizeof s2);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 3;
  s2.tai[0].plmn_id = plmn (999, 70, 2);
  s2.tai[0].tac = 0x0002;
  s2.tai[1].plmn_id = plmn (208, 93, 3);
  s2.tai[1].tac = 0xfffe;
  s2.tai[2].plmn_id = plmn (999, 70, 2);
  s2.tai[2].tac = 0x0003;
  CHECK_INT (ogs_nas_tai_list_build (&t, NULL, NULL, &s2), OGS_OK);
  CHECK_HEX (t.buffer, t.length, "4299f9070002023890fffe99f9070003");
}

TEST (partial_lists_in_source_order)
{
  ogs_eps_tai0_list_t s0;
  ogs_eps_tai1_list_t s1;
  ogs_eps_tai2_list_t s2;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s0, 0, sizeof s0);
  memset (&s1, 0, sizeof s1);
  memset (&s2, 0, sizeof s2);
  tai0 (&s0, 0, plmn (208, 93, 3), 2, 0x0010, 1);
  tai0 (&s0, 1, plmn (999, 70, 2), 1, 0x0020, 0);
  tai1 (&s1, 0, plmn (999, 70, 2), 3, 0x0030);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 2;
  s2.tai[0].plmn_id = plmn (208, 93, 3);
  s2.tai[0].tac = 0x0040;
  s2.tai[1].plmn_id = plmn (999, 70, 2);
  s2.tai[1].tac = 0x0041;
  CHECK_INT (ogs_nas_tai_list_build (&t, &s0, &s1, &s2), OGS_OK);
  CHECK_HEX (t.buffer, t.length, "0102389000100011" "0099f9070020" "2299f9070030" "410238900040" "99f9070041");
}

TEST (no_sources_build_an_empty_list)
{
  ogs_nas_tracking_area_identity_list_t t;
  memset (&t, 0x5a, sizeof t);
  CHECK_INT (ogs_nas_tai_list_build (&t, NULL, NULL, NULL), OGS_OK);
  CHECK_INT (t.length, 0);
}

TEST (sixteen_tais_fit)
{
  /* 1 + 5 x 16 = 81 octets as one type 10 list. */
  ogs_eps_tai2_list_t s2;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s2, 0, sizeof s2);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 16;
  for (int i = 0; i < 16; i++)
    {
      s2.tai[i].plmn_id = plmn (208, 93, 3);
      s2.tai[i].tac = 0x0200 + i;
    }
  CHECK_INT (ogs_nas_tai_list_build (&t, NULL, NULL, &s2), OGS_OK);
  CHECK_INT (t.length, 81);
  CHECK_HEX (t.buffer, 6, "4f0238900200");
  CHECK_HEX (t.buffer + 76, 5, "023890020f");
}

TEST (ninety_six_octets_fit)
{
  /* Two type 00 lists of 16 TACs (36 octets each) and four type 01 lists (6 each): 96. */
  ogs_eps_tai0_list_t s0;
  ogs_eps_tai1_list_t s1;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s0, 0, sizeof s0);
  memset (&s1, 0, sizeof s1);
  tai0 (&s0, 0, plmn (999, 70, 2), 16, 0x1000, 1);
  tai0 (&s0, 1, plmn (999, 70, 2), 16, 0x2000, 1);
  for (int i = 0; i < 4; i++)
    tai1 (&s1, i, plmn (999, 70, 2), 1, 0x3000 + i);
  CHECK_INT (ogs_nas_tai_list_build (&t, &s0, &s1, NULL), OGS_OK);
  CHECK_INT (t.length, 96);
  CHECK_HEX (t.buffer + 90, 6, "2099f9073003");
}

TEST (overflow_is_an_error_and_keeps_the_lists_that_fit)
{
  /* 72 octets of type 00 lists, then a type 10 list of 5 TAIs (26) would make 98. */
  ogs_eps_tai0_list_t s0;
  ogs_eps_tai2_list_t s2;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s0, 0, sizeof s0);
  memset (&s2, 0, sizeof s2);
  tai0 (&s0, 0, plmn (999, 70, 2), 16, 0x1000, 1);
  tai0 (&s0, 1, plmn (999, 70, 2), 16, 0x2000, 1);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 5;
  for (int i = 0; i < 5; i++)
    {
      s2.tai[i].plmn_id = plmn (208, 93, 3);
      s2.tai[i].tac = 0x4000 + i;
    }
  CHECK_INT (ogs_nas_tai_list_build (&t, &s0, NULL, &s2), OGS_ERROR);
  CHECK_INT (t.length, 72);
  CHECK_HEX (t.buffer + 36, 6, "0f99f9072000");
}
