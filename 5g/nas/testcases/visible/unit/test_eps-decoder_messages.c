/* eps/decoder.c: ogs_nas_emm_decode and ogs_nas_esm_decode on the EPS messages of the nas
   case corpus (TS 24.301 clause 8), the DETACH REQUEST direction, the SERVICE REQUEST header
   (security header type 12) and malformed input. Messages are worked out from the spec.  */
#include "eps/decoder.c"
#include "unit.h"

SIGNATURE (ogs_nas_emm_decode, int, ogs_nas_eps_message_t *, ogs_pkbuf_t *);
SIGNATURE (ogs_nas_esm_decode, int, ogs_nas_eps_message_t *, ogs_pkbuf_t *);

static int
mm (ogs_nas_eps_message_t *m, char const *hex)
{
  return ogs_nas_emm_decode (m, pkbuf_hex (hex));
}

static int
sm (ogs_nas_eps_message_t *m, char const *hex)
{
  return ogs_nas_esm_decode (m, pkbuf_hex (hex));
}

TEST (attach_request)
{
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "0741710bf600f110800101c0de123402e0e000040201d011") >= 0);
  CHECK_INT (m.emm.h.protocol_discriminator, OGS_NAS_PROTOCOL_DISCRIMINATOR_EMM);
  CHECK_INT (m.emm.h.message_type, OGS_NAS_EPS_ATTACH_REQUEST);
  ogs_nas_eps_attach_request_t *a = &m.emm.attach_request;
  CHECK_INT (a->eps_attach_type.value, 1);
  CHECK_INT (a->eps_mobile_identity.guti.m_tmsi, 0xc0de1234);
  CHECK_INT (a->ue_network_capability.length, 2);
  CHECK_HEX (a->esm_message_container.buffer, a->esm_message_container.length, "0201d011");
  CHECK_INT (a->presencemask, 0);
}

TEST (attach_request_optional_ies)
{
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "07417108091010103254769802e0e000040201d0115c000a91") >= 0);
  ogs_nas_eps_attach_request_t *a = &m.emm.attach_request;
  CHECK (a->presencemask & OGS_NAS_EPS_ATTACH_REQUEST_DRX_PARAMETER_PRESENT);
  CHECK (a->presencemask & OGS_NAS_EPS_ATTACH_REQUEST_TMSI_STATUS_PRESENT);
  CHECK_INT (a->drx_parameter.non_DRX_timer, 2);
  CHECK_INT (a->tmsi_status.tmsi_flag, 1);
}

TEST (reject_identity_and_status)
{
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "07440b16012c") >= 0);
  CHECK_INT (m.emm.attach_reject.emm_cause, 0x0b);
  CHECK_INT (m.emm.attach_reject.presencemask, OGS_NAS_EPS_ATTACH_REJECT_T3402_VALUE_PRESENT);
  CHECK (mm (&m, "075501") >= 0);
  CHECK_INT (m.emm.identity_request.identity_type.type, OGS_NAS_IDENTITY_TYPE_2_IMSI);
  CHECK (mm (&m, "0756080910101032547698") >= 0);
  CHECK_INT (m.emm.identity_response.mobile_identity.length, 8);
  CHECK (mm (&m, "076060") >= 0);
  CHECK_INT (m.emm.emm_status.emm_cause, 0x60);
}

TEST (detach_request_decodes_as_from_ue)
{
  /* Message type 69 is DETACH REQUEST in both directions; lib/nas decodes it as the UE's. */
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "0745080bf600f110800101c0de1234") >= 0);
  CHECK_INT (m.emm.detach_request_from_ue.detach_type.switch_off, 1);
  CHECK_INT (m.emm.detach_request_from_ue.eps_mobile_identity.guti.mme_gid, 0x8001);
}

TEST (pdn_connectivity_request_and_reject)
{
  ogs_nas_eps_message_t m;
  CHECK (sm (&m, "0201d011d1280908696e7465726e6574") >= 0);
  CHECK_INT (m.esm.h.eps_bearer_identity, 0);
  CHECK_INT (m.esm.h.procedure_transaction_identity, 1);
  CHECK_INT (m.esm.h.message_type, OGS_NAS_EPS_PDN_CONNECTIVITY_REQUEST);
  ogs_nas_eps_pdn_connectivity_request_t *p = &m.esm.pdn_connectivity_request;
  CHECK_INT (p->request_type.value, 1);
  CHECK (p->presencemask & OGS_NAS_EPS_PDN_CONNECTIVITY_REQUEST_ACCESS_POINT_NAME_PRESENT);
  CHECK_STR (p->access_point_name.apn, "internet");
  CHECK (sm (&m, "0201d11b") >= 0);
  CHECK_INT (m.esm.pdn_connectivity_reject.esm_cause, 0x1b);
}

TEST (service_request_header)
{
  /* Security header type 12: KSI 0 and sequence number 5, short MAC 1234. */
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "c7051234") >= 0);
  CHECK_INT (m.emm.service_request.ksi_and_sequence_number.sequence_number, 5);
  CHECK_INT (m.emm.service_request.message_authentication_code, 0x1234);
}

TEST (truncated_input_is_an_error)
{
  ogs_nas_eps_message_t m;
  CHECK (mm (&m, "0741710bf600f110") < 0);
  CHECK (mm (&m, "07") < 0);
  CHECK (sm (&m, "0201") < 0);
}

TEST_XFAIL (truncated_service_request_is_an_error,
            "ogs_nas_emm_decode checks the SERVICE REQUEST decoder's result with ogs_assert, so a "
            "truncated message with security header type 12 aborts the process")
{
  ogs_nas_eps_message_t m;
  CHECK_RETURNS (mm (&m, "c705"));
}

TEST_REF_PIN (truncated_service_request_as_reference, "truncated_service_request_is_an_error")
{
  ogs_nas_eps_message_t m;
  CHECK_ABORTS (mm (&m, "c705"));
}
