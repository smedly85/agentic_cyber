/* Held-out dual of visible/unit/test_common-security_nas.c: the same tests with other keys,
   COUNTs, bearers and messages (the TS 33.401 test set is a fixed spec value and is kept).
   common/security.c: ogs_nas_mac_calculate and ogs_nas_encrypt with 128-NIA2/EIA2 (AES-CMAC)
   and 128-NEA2/EEA2 (AES-CTR). Expected values are not from Open5GS: one is TS 33.401
   §C.2.2 128-EIA2 Test Set 2, the others were computed with OpenSSL 3 (`openssl mac CMAC`,
   `openssl enc -aes-128-ctr`) over the input layout of TS 33.401 Annex B (COUNT, BEARER,
   DIRECTION, zero padding).  */
#include "common/security.c"
#include "unit.h"

SIGNATURE (ogs_nas_mac_calculate, void, uint8_t, uint8_t *, uint32_t, uint8_t, uint8_t, ogs_pkbuf_t *, uint8_t *);
SIGNATURE (ogs_nas_encrypt, void, uint8_t, uint8_t *, uint32_t, uint8_t, uint8_t, ogs_pkbuf_t *);

static void
mac_of (char const *key, uint32_t count, uint8_t bearer, uint8_t dir, char const *msg, uint8_t mac[4])
{
  size_t n;
  uint8_t k[16];
  memcpy (k, unhex (key, &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex (msg);
  ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_128_NIA2, k, count, bearer, dir, pk, mac);
  ogs_pkbuf_free (pk);
}

static char const *
cipher_of (char const *key, uint32_t count, uint8_t bearer, uint8_t dir, char const *msg)
{
  size_t n;
  uint8_t k[16];
  memcpy (k, unhex (key, &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex (msg);
  ogs_nas_encrypt (OGS_NAS_SECURITY_ALGORITHMS_128_NEA2, k, count, bearer, dir, pk);
  char const *out = tohex (pk->data, pk->len);
  ogs_pkbuf_free (pk);
  return out;
}

/* ---- ogs_nas_mac_calculate ---- */

TEST (mac_nia2_spec_test_set)
{
  uint8_t mac[4];
  /* TS 33.401 §C.2.2, 128-EIA2 Test Set 2: COUNT 398a59b4, BEARER 1a, DIRECTION 1. */
  mac_of ("d3c5d592327fb11c4035c6680af8c6d1", 0x398a59b4, 0x1a, 1, "484583d5afe082ae", mac);
  CHECK_HEX (mac, 4, "b93787e6");
}

TEST (mac_nia2_full_count_uplink)
{
  uint8_t mac[4];
  mac_of ("7e24067817fae0d743d6ce1f32539163", 0x1c2b3a49, 0x05, 0, "7e005b03", mac);
  CHECK_HEX (mac, 4, "3fcfa41d");
}

TEST (mac_nia2_bearer_one_downlink)
{
  uint8_t mac[4];
  /* As a 5GS AMF protects a downlink message: BEARER 1 (3GPP access), sequence number first. */
  mac_of ("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", 9, 1, 1, "097e004407", mac);
  CHECK_HEX (mac, 4, "f6c4d0a5");
}

TEST (mac_direction_and_bearer_change_the_result)
{
  uint8_t a[4], b[4], c[4];
  mac_of ("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", 9, 1, 1, "097e004407", a);
  mac_of ("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", 9, 1, 0, "097e004407", b);
  mac_of ("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", 9, 0, 1, "097e004407", c);
  CHECK (memcmp (a, b, 4) != 0);
  CHECK (memcmp (a, c, 4) != 0);
}

TEST (mac_leaves_the_buffer_as_it_was)
{
  size_t n;
  uint8_t k[16], mac[4];
  memcpy (k, unhex ("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("097e004407");
  uint8_t *data = pk->data;
  ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_128_NIA2, k, 9, 1, 1, pk, mac);
  CHECK (pk->data == data);
  CHECK_INT (pk->len, 5);
  CHECK_HEX (pk->data, pk->len, "097e004407");
  ogs_pkbuf_free (pk);
}

TEST (mac_eia0_returns_and_leaves_the_message)
{
  /* EIA0 computes nothing here: its all-zero MAC (TS 33.501, NIA0) is the caller's to
     write, and the AMF and MME do not call this function for algorithm 0. What lands in
     the MAC buffer is not specified, so only the return and the message are checked. */
  size_t n;
  uint8_t k[16], mac[4];
  memcpy (k, unhex ("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("7e005b03");
  CHECK_RETURNS (ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_EIA0, k, 0, 1, 0, pk, mac));
  ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_EIA0, k, 0, 1, 0, pk, mac);
  CHECK_INT (pk->len, 4);
  CHECK_HEX (pk->data, pk->len, "7e005b03");
  ogs_pkbuf_free (pk);
}

TEST (mac_rejects_a_bearer_above_five_bits)
{
  size_t n;
  uint8_t k[16], mac[4];
  memcpy (k, unhex ("f0f1f2f3f4f5f6f7f8f9fafbfcfdfeff", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("7e005b03");
  CHECK_ABORTS (ogs_nas_mac_calculate (OGS_NAS_SECURITY_ALGORITHMS_128_NIA2, k, 0, 0x3f, 0, pk, mac));
  ogs_pkbuf_free (pk);
}

/* ---- ogs_nas_encrypt ---- */

TEST (encrypt_nea2_full_count)
{
  CHECK_STR (cipher_of ("9c0bd2a7f3e1450b6c8d9e1f20314253", 0x0a1b2c3d, 0x07, 0,
                        "7e004171000d0102f839f0ff00002143658709"),
             "20399c5fca1802868cedc8fcce65a2f270d7af");
}

TEST (encrypt_nea2_eps_bearer_zero_uplink)
{
  /* As an EPS UE ciphers an ESM message: BEARER 0, COUNT 0x0493e0. */
  CHECK_STR (cipher_of ("0f1e2d3c4b5a69788796a5b4c3d2e1f0", 0x0493e0, 0, 0, "0202d031"), "f69730b5");
}

TEST (encrypt_nea2_twice_restores_the_message)
{
  char const *once = cipher_of ("9c0bd2a7f3e1450b6c8d9e1f20314253", 0x0a1b2c3d, 0x07, 0,
                                "7e004171000d0102f839f0ff00002143658709");
  CHECK_STR (cipher_of ("9c0bd2a7f3e1450b6c8d9e1f20314253", 0x0a1b2c3d, 0x07, 0, once),
             "7e004171000d0102f839f0ff00002143658709");
}

TEST (encrypt_eea0_leaves_the_message)
{
  size_t n;
  uint8_t k[16];
  memcpy (k, unhex ("9c0bd2a7f3e1450b6c8d9e1f20314253", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("7e005b03");
  ogs_nas_encrypt (OGS_NAS_SECURITY_ALGORITHMS_EEA0, k, 1, 1, 0, pk);
  CHECK_HEX (pk->data, pk->len, "7e005b03");
  ogs_pkbuf_free (pk);
}

TEST (encrypt_rejects_an_unknown_algorithm)
{
  size_t n;
  uint8_t k[16];
  memcpy (k, unhex ("9c0bd2a7f3e1450b6c8d9e1f20314253", &n), 16);
  ogs_pkbuf_t *pk = pkbuf_hex ("7e005b03");
  CHECK_ABORTS (ogs_nas_encrypt (6, k, 1, 1, 0, pk));
  ogs_pkbuf_free (pk);
}
