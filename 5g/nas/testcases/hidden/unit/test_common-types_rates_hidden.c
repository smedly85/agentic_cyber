/* Held-out dual of visible/unit/test_common-types_rates.c (same tests, other rates in the same ranges).
   common/types.c: the bit-rate unit helpers (ogs_nas_bitrate_*, TS 24.501 9.11.4.14
   Session-AMBR units), apn_ambr_build (TS 24.301 9.9.4.2 APN-AMBR) and eps_qos_build
   (TS 24.301 9.9.4.3 EPS QoS), through the static nas_ambr_from_kbps/nas_qos_from_kbps.
   Expected octets are worked out from the spec tables by hand.  */
#include "common/types.c"
#include "unit.h"

SIGNATURE (ogs_nas_bitrate_from_uint64, void, ogs_nas_bitrate_t *, uint64_t);
SIGNATURE (ogs_nas_bitrate_unit_is_valid, bool, ogs_nas_bitrate_t *);
SIGNATURE (ogs_nas_bitrate_to_uint64, uint64_t, ogs_nas_bitrate_t *);
SIGNATURE (apn_ambr_build, void, ogs_nas_apn_aggregate_maximum_bit_rate_t *, uint32_t, uint32_t);
SIGNATURE (eps_qos_build, void, ogs_nas_eps_quality_of_service_t *, uint8_t, uint64_t, uint64_t, uint64_t, uint64_t);

/* Session-AMBR units 1..25: 1 Kbps, 4 Kbps, 16 Kbps, 64 Kbps, 256 Kbps, 1 Mbps, ... 256 Pbps. */
static uint64_t
unit_bps (int unit)
{
  static uint64_t const mult[] = { 1, 4, 16, 64, 256 };
  uint64_t base = 1000;
  for (int u = 1; u < unit; u++)
    if (u % 5 == 0)
      base *= 1000;
  return base * mult[(unit - 1) % 5];
}

/* ---- ogs_nas_bitrate_* ---- */

TEST (bitrate_to_uint64_up_to_256_mbps_units)
{
  for (int unit = OGS_NAS_BR_UNIT_1K; unit <= OGS_NAS_BR_UNIT_256M; unit++)
    {
      ogs_nas_bitrate_t br = { .unit = unit, .value = 7 };
      CHECK_U64 (ogs_nas_bitrate_to_uint64 (&br), 7 * unit_bps (unit));
    }
}

TEST_XFAIL (bitrate_to_uint64_above_2_gbps,
            "ogs_nas_bitrate_to_uint64 multiplies the 16-bit value by int constants, so any "
            "rate above 2147483647 bps overflows int (undefined behaviour; it comes back wrong)")
{
  for (int unit = OGS_NAS_BR_UNIT_1G; unit <= OGS_NAS_BR_UNIT_256P; unit++)
    {
      ogs_nas_bitrate_t br = { .unit = unit, .value = 5 };
      CHECK_U64 (ogs_nas_bitrate_to_uint64 (&br), 5 * unit_bps (unit));
    }
  ogs_nas_bitrate_t br = { .unit = OGS_NAS_BR_UNIT_16M, .value = 6250 };
  CHECK_U64 (ogs_nas_bitrate_to_uint64 (&br), 100000000000ULL);
}

TEST (bitrate_unit_validity)
{
  ogs_nas_bitrate_t br = { .unit = 0, .value = 9 };
  CHECK (!ogs_nas_bitrate_unit_is_valid (&br));
  CHECK_U64 (ogs_nas_bitrate_to_uint64 (&br), 0);
  br.unit = OGS_NAS_BR_UNIT_256P + 1;
  CHECK (!ogs_nas_bitrate_unit_is_valid (&br));
  CHECK_U64 (ogs_nas_bitrate_to_uint64 (&br), 0);
  br.unit = OGS_NAS_BR_UNIT_1K;
  CHECK (ogs_nas_bitrate_unit_is_valid (&br));
  br.unit = OGS_NAS_BR_UNIT_256P;
  CHECK (ogs_nas_bitrate_unit_is_valid (&br));
}

TEST (bitrate_from_uint64_kilobit_units)
{
  ogs_nas_bitrate_t br;
  ogs_nas_bitrate_from_uint64 (&br, 32000);           /* 32 Kbps */
  CHECK_INT (br.unit, OGS_NAS_BR_UNIT_1K);
  CHECK_INT (br.value, 32);
  ogs_nas_bitrate_from_uint64 (&br, 65535000);        /* the largest 1-Kbps value */
  CHECK_INT (br.unit, OGS_NAS_BR_UNIT_1K);
  CHECK_INT (br.value, 65535);
  ogs_nas_bitrate_from_uint64 (&br, 200000000);       /* 200 Mbps = 50000 x 4 Kbps */
  CHECK_INT (br.unit, OGS_NAS_BR_UNIT_4K);
  CHECK_INT (br.value, 50000);
  CHECK_U64 (ogs_nas_bitrate_to_uint64 (&br), 200000000);
}

TEST (bitrate_from_uint64_rejects_zero)
{
  ogs_nas_bitrate_t br;
  CHECK_ABORTS (ogs_nas_bitrate_from_uint64 (&br, 0));
}

TEST_XFAIL (bitrate_from_uint64_megabit_units,
            "ogs_nas_bitrate_from_uint64 steps 256 Kbps -> 1 Mbps by x4 (1024 Kbps) while the "
            "unit means 1000 Kbps (TS 24.501 9.11.4.14), so rates in Mbps units are encoded 2.3% low")
{
  /* 50 Gbps needs a Mbps unit; value x unit must be within one step of it (computed here
     in 64 bits, not with ogs_nas_bitrate_to_uint64, which overflows). */
  ogs_nas_bitrate_t br;
  uint64_t in = 50000000000ULL;
  ogs_nas_bitrate_from_uint64 (&br, in);
  uint64_t out = (uint64_t) br.value * unit_bps (br.unit);
  CHECK (out <= in && in - out < unit_bps (br.unit));
}

TEST_REF_PIN (bitrate_from_uint64_100_gbps_as_reference, "bitrate_from_uint64_megabit_units")
{
  /* 48828 x 1 Mbps = 48.828 Gbps. */
  ogs_nas_bitrate_t br;
  ogs_nas_bitrate_from_uint64 (&br, 50000000000ULL);
  CHECK_INT (br.unit, OGS_NAS_BR_UNIT_1M);
  CHECK_INT (br.value, 48828);
}

/* ---- apn_ambr_build (arguments in bps; the octets encode Kbps) ---- */

TEST (apn_ambr_octet_three_ranges)
{
  ogs_nas_apn_aggregate_maximum_bit_rate_t a;
  apn_ambr_build (&a, 1000, 72000);                    /* 1 Kbps: 1-Kbps steps; 72 Kbps: 8-Kbps steps */
  CHECK_INT (a.length, 2);
  CHECK_INT (a.dl_apn_ambr, 1);
  CHECK_INT (a.ul_apn_ambr, 0x41);
  apn_ambr_build (&a, 570000, 640000);                 /* 570 Kbps: set to 568 = 0x7f; 640 Kbps = 0x81 */
  CHECK_INT (a.dl_apn_ambr, 0x7f);
  CHECK_INT (a.ul_apn_ambr, 0x81);
  apn_ambr_build (&a, 8600000, 0);                     /* 8600 Kbps = 0xfd; 0 Kbps = 0xff */
  CHECK_INT (a.dl_apn_ambr, 0xfd);
  CHECK_INT (a.ul_apn_ambr, 0xff);
  CHECK_INT (a.length, 2);
}

TEST (apn_ambr_extended_octets)
{
  ogs_nas_apn_aggregate_maximum_bit_rate_t a;
  apn_ambr_build (&a, 9000000, 16500000);              /* 9000 Kbps: ext 0x04; 16.5 Mbps: set to 16 = 0x4a */
  CHECK_INT (a.length, 4);
  CHECK_INT (a.dl_apn_ambr, 0xfe);
  CHECK_INT (a.dl_apn_ambr_extended, 0x04);
  CHECK_INT (a.ul_apn_ambr, 0xfe);
  CHECK_INT (a.ul_apn_ambr_extended, 0x4a);
  apn_ambr_build (&a, 20000000, 100000000);            /* 20 Mbps: 0x4e; 100 Mbps: 0x9e */
  CHECK_INT (a.dl_apn_ambr_extended, 0x4e);
  CHECK_INT (a.ul_apn_ambr_extended, 0x9e);
  apn_ambr_build (&a, 200000000, 129000000);           /* 200 Mbps: 0xde; 129 Mbps: set to 128 = 0xba */
  CHECK_INT (a.dl_apn_ambr_extended, 0xde);
  CHECK_INT (a.ul_apn_ambr_extended, 0xba);
  CHECK_INT (a.length, 4);
}

TEST (apn_ambr_second_extended_octet)
{
  ogs_nas_apn_aggregate_maximum_bit_rate_t a;
  apn_ambr_build (&a, 1280000000, 2000);               /* 1280 Mbps = 4 x 256 Mbps + 256 Mbps */
  CHECK_INT (a.length, 6);
  CHECK_INT (a.dl_apn_ambr, 0xfe);
  CHECK_INT (a.dl_apn_ambr_extended, 0xfa);
  CHECK_INT (a.dl_apn_ambr_extended2, 4);
  CHECK_INT (a.ul_apn_ambr, 2);
  CHECK_INT (a.ul_apn_ambr_extended2, 0);
}

/* ---- eps_qos_build ---- */

TEST (eps_qos_qci_only)
{
  ogs_nas_eps_quality_of_service_t q;
  eps_qos_build (&q, 7, 0, 0, 0, 0);
  CHECK_INT (q.length, 1);
  CHECK_INT (q.qci, 7);
}

TEST (eps_qos_bit_rates_in_octet_order)
{
  ogs_nas_eps_quality_of_service_t q;
  /* DL MBR 72 Kbps, UL MBR 640 Kbps, DL GBR 2 Kbps, UL GBR 8600 Kbps. */
  eps_qos_build (&q, 3, 72000, 640000, 2000, 8600000);
  CHECK_INT (q.length, 5);
  CHECK_INT (q.qci, 3);
  CHECK_INT (q.dl_mbr, 0x41);
  CHECK_INT (q.ul_mbr, 0x81);
  CHECK_INT (q.dl_gbr, 0x02);
  CHECK_INT (q.ul_gbr, 0xfd);
}

TEST (eps_qos_extended_ranges)
{
  ogs_nas_eps_quality_of_service_t q;
  /* 400 Mbps: ext2 (400-256)/4 = 36; 800 Mbps: ext2 (800-500)/10 + 0x3d = 0x5b;
     5 Gbps: (5000-1500)/100 + 0xa1 = 0xc4; 30 Mbps: ext (30-16) + 0x4a = 0x58. */
  eps_qos_build (&q, 4, 400000000, 800000000ULL, 5000000000ULL, 30000000);
  CHECK_INT (q.length, 13);
  CHECK_INT (q.dl_mbr_extended, 0xfa);
  CHECK_INT (q.dl_mbr_extended2, 36);
  CHECK_INT (q.ul_mbr_extended2, 0x5b);
  CHECK_INT (q.dl_gbr_extended2, 0xc4);
  CHECK_INT (q.ul_gbr, 0xfe);
  CHECK_INT (q.ul_gbr_extended, 0x58);
  CHECK_INT (q.ul_gbr_extended2, 0);
}
