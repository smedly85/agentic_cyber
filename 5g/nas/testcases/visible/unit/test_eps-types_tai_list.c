/* eps/types.c: ogs_nas_tai_list_build, the EPS tracking area identity list (TS 24.301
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
  tai0 (&s0, 0, plmn (1, 1, 2), 3, 0x0001, 0x0010);
  CHECK_INT (ogs_nas_tai_list_build (&t, &s0, NULL, NULL), OGS_OK);
  /* type 00, 3 elements (coded 2); PLMN 001/01; TACs 0001 0011 0021 */
  CHECK_HEX (t.buffer, t.length, "0200f110000100110021");
}

TEST (type1_one_plmn_consecutive_tacs)
{
  ogs_eps_tai1_list_t s1;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s1, 0, sizeof s1);
  tai1 (&s1, 0, plmn (310, 260, 3), 5, 0x1234);
  CHECK_INT (ogs_nas_tai_list_build (&t, NULL, &s1, NULL), OGS_OK);
  CHECK_HEX (t.buffer, t.length, "241300621234");
}

TEST (type2_plmn_and_tac_pairs)
{
  ogs_eps_tai2_list_t s2;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s2, 0, sizeof s2);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 2;
  s2.tai[0].plmn_id = plmn (1, 1, 2);
  s2.tai[0].tac = 0x0001;
  s2.tai[1].plmn_id = plmn (310, 260, 3);
  s2.tai[1].tac = 0xabcd;
  CHECK_INT (ogs_nas_tai_list_build (&t, NULL, NULL, &s2), OGS_OK);
  CHECK_HEX (t.buffer, t.length, "4100f1100001130062abcd");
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
  tai0 (&s0, 0, plmn (1, 1, 2), 1, 0x0007, 0);
  tai0 (&s0, 1, plmn (310, 260, 3), 1, 0x0008, 0);
  tai1 (&s1, 0, plmn (1, 1, 2), 2, 0x0010);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 1;
  s2.tai[0].plmn_id = plmn (1, 1, 2);
  s2.tai[0].tac = 0x0020;
  CHECK_INT (ogs_nas_tai_list_build (&t, &s0, &s1, &s2), OGS_OK);
  CHECK_HEX (t.buffer, t.length, "0000f1100007" "001300620008" "2100f1100010" "4000f1100020");
}

TEST (no_sources_build_an_empty_list)
{
  ogs_nas_tracking_area_identity_list_t t;
  memset (&t, 0xa5, sizeof t);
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
      s2.tai[i].plmn_id = plmn (1, 1, 2);
      s2.tai[i].tac = 0x0100 + i;
    }
  CHECK_INT (ogs_nas_tai_list_build (&t, NULL, NULL, &s2), OGS_OK);
  CHECK_INT (t.length, 81);
  CHECK_HEX (t.buffer, 6, "4f00f1100100");
  CHECK_HEX (t.buffer + 76, 5, "00f110010f");
}

TEST (ninety_six_octets_fit)
{
  /* Two type 00 lists of 16 TACs (36 octets each) and four type 01 lists (6 each): 96. */
  ogs_eps_tai0_list_t s0;
  ogs_eps_tai1_list_t s1;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s0, 0, sizeof s0);
  memset (&s1, 0, sizeof s1);
  tai0 (&s0, 0, plmn (1, 1, 2), 16, 0x0100, 1);
  tai0 (&s0, 1, plmn (1, 1, 2), 16, 0x0200, 1);
  for (int i = 0; i < 4; i++)
    tai1 (&s1, i, plmn (1, 1, 2), 1, 0x0300 + i);
  CHECK_INT (ogs_nas_tai_list_build (&t, &s0, &s1, NULL), OGS_OK);
  CHECK_INT (t.length, 96);
  CHECK_HEX (t.buffer + 90, 6, "2000f1100303");
}

TEST (overflow_is_an_error_and_keeps_the_lists_that_fit)
{
  /* 72 octets of type 00 lists, then a type 10 list of 5 TAIs (26) would make 98. */
  ogs_eps_tai0_list_t s0;
  ogs_eps_tai2_list_t s2;
  ogs_nas_tracking_area_identity_list_t t;
  memset (&s0, 0, sizeof s0);
  memset (&s2, 0, sizeof s2);
  tai0 (&s0, 0, plmn (1, 1, 2), 16, 0x0100, 1);
  tai0 (&s0, 1, plmn (1, 1, 2), 16, 0x0200, 1);
  s2.type = OGS_TAI2_TYPE;
  s2.num = 5;
  for (int i = 0; i < 5; i++)
    {
      s2.tai[i].plmn_id = plmn (1, 1, 2);
      s2.tai[i].tac = 0x0400 + i;
    }
  CHECK_INT (ogs_nas_tai_list_build (&t, &s0, NULL, &s2), OGS_ERROR);
  CHECK_INT (t.length, 72);
  CHECK_HEX (t.buffer + 36, 6, "0f00f1100200");
}
