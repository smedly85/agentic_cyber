/* Held-out dual of visible/unit/test_5gs-types_qos.c (same tests, other QFIs, rates and filters).
   5gs/types.c: QoS flow descriptions (TS 24.501 9.11.4.12: QFI; operation code in bits 8-6;
   E bit and number of parameters; then parameters of identifier, length, contents) and QoS
   rules (9.11.4.13: rule identifier, 2-octet length, rule operation code in bits 8-6, DQR bit,
   number of packet filters; the packet filter list; precedence; segregation and QFI).
   Packet filter components are those of TS 24.008 Table 10.5.162. Expected octets are worked
   out from the spec. */
#include "5gs/types.c"
#include "unit.h"

SIGNATURE (ogs_nas_build_qos_flow_descriptions, int, ogs_nas_qos_flow_descriptions_t *,
           ogs_nas_qos_flow_description_t *, int);
SIGNATURE (ogs_nas_parse_qos_flow_descriptions, int, ogs_nas_qos_flow_description_t *,
           ogs_nas_qos_flow_descriptions_t *);
SIGNATURE (ogs_nas_build_qos_rules, int, ogs_nas_qos_rules_t *, ogs_nas_qos_rule_t *, int);
SIGNATURE (ogs_nas_parse_qos_rules, int, ogs_nas_qos_rule_t *, ogs_nas_qos_rules_t *);

/* A descriptions or rules IE over a copy of HEX: `length` is the whole copy. */
static ogs_nas_qos_flow_descriptions_t
descriptions (char const *hex)
{
  size_t n;
  uint8_t *b = unhex (hex, &n);
  return (ogs_nas_qos_flow_descriptions_t) { .length = (uint16_t) n, .buffer = b };
}

static ogs_nas_qos_rules_t
rules (char const *hex)
{
  size_t n;
  uint8_t *b = unhex (hex, &n);
  return (ogs_nas_qos_rules_t) { .length = (uint16_t) n, .buffer = b };
}

static void
param_5qi (ogs_nas_qos_flow_parameter_t *p, uint8_t qi)
{
  p->identifier = OGS_NAX_QOS_FLOW_PARAMETER_ID_5QI;
  p->len = 1;
  p->qos_index = qi;
}

static void
param_br (ogs_nas_qos_flow_parameter_t *p, uint8_t id, uint8_t unit, uint16_t value)
{
  p->identifier = id;
  p->len = 3;
  p->br.unit = unit;
  p->br.value = value;
}

/* ---- QoS flow descriptions ---- */

TEST (build_flow_description_create_with_parameters)
{
  ogs_nas_qos_flow_description_t d[1];
  ogs_nas_qos_flow_descriptions_t out;
  memset (d, 0, sizeof d);
  d[0].identifier = 5;
  d[0].code = OGS_NAS_CREATE_NEW_QOS_FLOW_DESCRIPTION;
  d[0].E_bit = 1;
  d[0].num_of_parameter = 3;
  param_5qi (&d[0].param[0], 7);
  param_br (&d[0].param[1], OGS_NAX_QOS_FLOW_PARAMETER_ID_GFBR_DOWNLINK, OGS_NAS_BR_UNIT_1K, 1024);
  param_br (&d[0].param[2], OGS_NAX_QOS_FLOW_PARAMETER_ID_MFBR_UPLINK, OGS_NAS_BR_UNIT_16M, 3);
  CHECK_INT (ogs_nas_build_qos_flow_descriptions (&out, d, 1), OGS_OK);
  /* QFI 5; create (001); E=1, 3 parameters; 5QI 7; GFBR DL 1024 Kbps; MFBR UL 3 x 16 Mbps */
  CHECK_HEX (out.buffer, out.length, "052043" "010107" "0303010400" "0403080003");
  ogs_free (out.buffer);
}

TEST (build_flow_description_delete_has_no_parameters)
{
  ogs_nas_qos_flow_description_t d[2];
  ogs_nas_qos_flow_descriptions_t out;
  memset (d, 0, sizeof d);
  d[0].identifier = 6;
  d[0].code = OGS_NAS_CREATE_NEW_QOS_FLOW_DESCRIPTION;
  d[0].E_bit = 1;
  d[0].num_of_parameter = 1;
  param_5qi (&d[0].param[0], 69);
  d[1].identifier = 7;
  d[1].code = OGS_NAS_DELETE_NEW_QOS_FLOW_DESCRIPTION;
  CHECK_INT (ogs_nas_build_qos_flow_descriptions (&out, d, 2), OGS_OK);
  CHECK_HEX (out.buffer, out.length, "062041010145" "074000");
  ogs_free (out.buffer);
}

TEST (parse_flow_descriptions)
{
  ogs_nas_qos_flow_description_t d[OGS_NAS_MAX_NUM_OF_QOS_FLOW_DESCRIPTION];
  ogs_nas_qos_flow_descriptions_t in = descriptions ("052043" "010107" "0303010400" "0403080003"
                                                     "074000");
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 2);
  CHECK_INT (d[0].identifier, 5);
  CHECK_INT (d[0].code, OGS_NAS_CREATE_NEW_QOS_FLOW_DESCRIPTION);
  CHECK_INT (d[0].E_bit, 1);
  CHECK_INT (d[0].num_of_parameter, 3);
  CHECK_INT (d[0].param[0].qos_index, 7);
  CHECK_INT (d[0].param[1].identifier, OGS_NAX_QOS_FLOW_PARAMETER_ID_GFBR_DOWNLINK);
  CHECK_INT (d[0].param[1].br.unit, OGS_NAS_BR_UNIT_1K);
  CHECK_INT (d[0].param[1].br.value, 1024);
  CHECK_INT (d[0].param[2].br.value, 3);
  CHECK_INT (d[1].identifier, 7);
  CHECK_INT (d[1].code, OGS_NAS_DELETE_NEW_QOS_FLOW_DESCRIPTION);
  CHECK_INT (d[1].num_of_parameter, 0);
}

TEST (parse_flow_descriptions_rejects_malformed)
{
  ogs_nas_qos_flow_description_t d[OGS_NAS_MAX_NUM_OF_QOS_FLOW_DESCRIPTION];
  ogs_nas_qos_flow_descriptions_t in;
  in = descriptions ("0520");                 /* shorter than the 3-octet header */
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 0);
  in = descriptions ("0520410101");           /* 5QI without its contents */
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 0);
  in = descriptions ("052041010207");         /* 5QI of length 2 */
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 0);
  in = descriptions ("0520410303000400");     /* GFBR unit 0 (not a unit) */
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 0);
  in = descriptions ("052041080100");         /* parameter identifier 08 */
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 0);
  in = descriptions ("05204f");               /* 15 parameters (at most 8 are kept) */
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 0);
  in = (ogs_nas_qos_flow_descriptions_t) { .length = 0, .buffer = NULL };
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 0);
}

TEST (parse_flow_descriptions_at_most_eight)
{
  ogs_nas_qos_flow_description_t d[OGS_NAS_MAX_NUM_OF_QOS_FLOW_DESCRIPTION];
  ogs_nas_qos_flow_descriptions_t in = descriptions ("114000124000134000144000"
                                                     "154000164000174000184000");
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 8);
  CHECK_INT (d[7].identifier, 0x18);
  in = descriptions ("114000124000134000144000154000164000174000184000194000");
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 0);
}

TEST_XFAIL (parse_flow_description_with_averaging_window_and_ebi,
            "ogs_nas_parse_qos_flow_descriptions rejects the whole IE when a description holds "
            "an averaging window (06H) or EPS bearer identity (07H) parameter, both defined by "
            "TS 24.501 9.11.4.12 and named in 5gs/types.h")
{
  /* QFI 5, create, E=1, 3 parameters: 5QI 7; averaging window 3000 ms; EBI 6 (bits 8-5). */
  ogs_nas_qos_flow_description_t d[OGS_NAS_MAX_NUM_OF_QOS_FLOW_DESCRIPTION];
  ogs_nas_qos_flow_descriptions_t in = descriptions ("052043" "010107" "06020bb8" "070160");
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 1);
  CHECK_INT (d[0].identifier, 5);
  CHECK_INT (d[0].param[0].identifier, OGS_NAX_QOS_FLOW_PARAMETER_ID_5QI);
  CHECK_INT (d[0].param[0].qos_index, 7);
}

TEST_REF_PIN (parse_flow_description_with_averaging_window_and_ebi_as_reference,
              "parse_flow_description_with_averaging_window_and_ebi")
{
  ogs_nas_qos_flow_description_t d[OGS_NAS_MAX_NUM_OF_QOS_FLOW_DESCRIPTION];
  ogs_nas_qos_flow_descriptions_t in = descriptions ("052043" "010107" "06020bb8" "070160");
  CHECK_INT (ogs_nas_parse_qos_flow_descriptions (d, &in), 0);
}

/* ---- QoS rules ---- */

/* The default rule: create, DQR, one bidirectional match-all filter, precedence 255, QFI. */
static void
default_rule (ogs_nas_qos_rule_t *r, uint8_t id, uint8_t qfi)
{
  memset (r, 0, sizeof *r);
  r->identifier = id;
  r->code = OGS_NAS_QOS_CODE_CREATE_NEW_QOS_RULE;
  r->DQR_bit = 1;
  r->num_of_packet_filter = 1;
  r->pf[0].direction = OGS_NAS_QOS_DIRECTION_BIDIRECTIONAL;
  r->pf[0].identifier = 1;
  r->pf[0].content.length = 1;
  r->pf[0].content.num_of_component = 1;
  r->pf[0].content.component[0].type = OGS_PACKET_FILTER_MATCH_ALL;
  r->precedence = 0xff;
  r->flow.identifier = qfi;
}

static char const *
built_rules (ogs_nas_qos_rule_t *r, int n)
{
  ogs_nas_qos_rules_t out;
  CHECK_INT (ogs_nas_build_qos_rules (&out, r, n), OGS_OK);
  char const *hex = tohex (out.buffer, out.length);
  ogs_free (out.buffer);
  return hex;
}

TEST (build_default_rule)
{
  ogs_nas_qos_rule_t r[1];
  default_rule (&r[0], 2, 9);
  /* id 2, length 6; create, DQR, 1 filter; bidirectional filter 1, content 01: match-all;
     precedence ff; QFI 9 */
  CHECK_STR (built_rules (r, 1), "020006313101" "01ff09");
}

TEST (build_rule_ipv4_port_and_protocol_components)
{
  ogs_nas_qos_rule_t r[1];
  memset (r, 0, sizeof r);
  r[0].identifier = 4;
  r[0].code = OGS_NAS_QOS_CODE_CREATE_NEW_QOS_RULE;
  r[0].num_of_packet_filter = 1;
  r[0].pf[0].direction = OGS_NAS_QOS_DIRECTION_DOWNLINK;
  r[0].pf[0].identifier = 4;
  ogs_pf_content_t *c = &r[0].pf[0].content;
  c->length = 14;
  c->num_of_component = 3;
  c->component[0].type = OGS_PACKET_FILTER_IPV4_LOCAL_ADDRESS_TYPE;
  memcpy (&c->component[0].ipv4.addr, unhex ("c0a80100", &(size_t) { 0 }), 4);
  memcpy (&c->component[0].ipv4.mask, unhex ("ffffff00", &(size_t) { 0 }), 4);
  c->component[1].type = OGS_PACKET_FILTER_SINGLE_LOCAL_PORT_TYPE;
  c->component[1].port.low = 5060;
  c->component[2].type = OGS_PACKET_FILTER_PROTOCOL_IDENTIFIER_NEXT_HEADER_TYPE;
  c->component[2].proto = 6;
  r[0].precedence = 0x30;
  r[0].flow.identifier = 4;
  /* length 0x13: flags, filter flags, content length, 14 octets of content, precedence, QFI */
  CHECK_STR (built_rules (r, 1), "040013" "21" "14" "0e" "11c0a80100ffffff00" "4013c4" "3006" "30" "04");
}

TEST (build_rule_ipv6_prefix_and_port_range_components)
{
  ogs_nas_qos_rule_t r[1];
  memset (r, 0, sizeof r);
  r[0].identifier = 6;
  r[0].code = OGS_NAS_QOS_CODE_MODIFY_EXISTING_QOS_RULE_AND_REPLACE_ALL_PACKET_FILTERS;
  r[0].num_of_packet_filter = 1;
  r[0].pf[0].direction = OGS_NAS_QOS_DIRECTION_UPLINK;
  r[0].pf[0].identifier = 5;
  ogs_pf_content_t *c = &r[0].pf[0].content;
  c->length = 23;
  c->num_of_component = 2;
  c->component[0].type = OGS_PACKET_FILTER_IPV6_LOCAL_ADDRESS_PREFIX_LENGTH_TYPE;
  memcpy (c->component[0].ipv6.addr, unhex ("fd00000000000000000000000000abcd", &(size_t) { 0 }), 16);
  c->component[0].ipv6.prefixlen = 48;
  c->component[1].type = OGS_PACKET_FILTER_REMOTE_PORT_RANGE_TYPE;
  c->component[1].port.low = 8000;
  c->component[1].port.high = 8080;
  r[0].precedence = 0x40;
  r[0].flow.segregation = 1;
  r[0].flow.identifier = 6;
  /* modify and replace all filters (100), 1 filter; uplink filter 5; segregation and QFI 6 */
  CHECK_STR (built_rules (r, 1),
             "06001c" "81" "25" "17" "23fd00000000000000000000000000abcd" "30" "511f401f90" "40" "46");
}

TEST (build_delete_rule_has_no_precedence)
{
  ogs_nas_qos_rule_t r[1];
  memset (r, 0, sizeof r);
  r[0].identifier = 7;
  r[0].code = OGS_NAS_QOS_CODE_DELETE_EXISTING_QOS_RULE;
  CHECK_STR (built_rules (r, 1), "07000140");
}

/* A create rule, then a delete rule. */
static char const *
built_create_then_delete (void)
{
  ogs_nas_qos_rule_t r[2];
  default_rule (&r[0], 2, 9);
  memset (&r[1], 0, sizeof r[1]);
  r[1].identifier = 7;
  r[1].code = OGS_NAS_QOS_CODE_DELETE_EXISTING_QOS_RULE;
  return built_rules (r, 2);
}

TEST_XFAIL (build_rules_codes_each_rule_by_its_own_operation,
            "ogs_nas_build_qos_rules decides which fields to write from the first rule's "
            "operation code (rule->code, not rule[i].code), so a delete rule after a create rule "
            "gets precedence and QFI octets, which TS 24.501 9.11.4.13 forbids and "
            "ogs_nas_parse_qos_rules rejects")
{
  CHECK_STR (built_create_then_delete (), "02000631310101ff09" "07000140");
}

TEST_REF_PIN (build_rules_create_then_delete_as_reference, "build_rules_codes_each_rule_by_its_own_operation")
{
  CHECK_STR (built_create_then_delete (), "02000631310101ff09" "070003400000");
  /* lib/nas's own parser refuses what its builder wrote. */
  ogs_nas_qos_rule_t r[OGS_NAS_MAX_NUM_OF_QOS_RULE];
  ogs_nas_qos_rules_t in = rules ("02000631310101ff09" "070003400000");
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
}

TEST (build_delete_packet_filters_lists_identifiers_only)
{
  ogs_nas_qos_rule_t r[1];
  memset (r, 0, sizeof r);
  r[0].identifier = 4;
  r[0].code = OGS_NAS_QOS_CODE_MODIFY_EXISTING_QOS_RULE_AND_DELETE_PACKET_FILTERS;
  r[0].num_of_packet_filter = 3;
  r[0].pf[0].identifier = 4;
  r[0].pf[1].identifier = 5;
  r[0].pf[2].identifier = 6;
  CHECK_STR (built_rules (r, 1), "040004a3040506");
}

TEST (parse_rules)
{
  ogs_nas_qos_rule_t r[OGS_NAS_MAX_NUM_OF_QOS_RULE];
  ogs_nas_qos_rules_t in = rules ("02000631310101ff09"
                                  "040013" "21" "14" "0e" "11c0a80100ffffff00" "4013c4" "3006" "30" "04"
                                  "07000140");
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 3);
  CHECK_INT (r[0].identifier, 2);
  CHECK_INT (r[0].length, 6);
  CHECK_INT (r[0].code, OGS_NAS_QOS_CODE_CREATE_NEW_QOS_RULE);
  CHECK_INT (r[0].DQR_bit, 1);
  CHECK_INT (r[0].pf[0].direction, OGS_NAS_QOS_DIRECTION_BIDIRECTIONAL);
  CHECK_INT (r[0].pf[0].content.num_of_component, 1);
  CHECK_INT (r[0].pf[0].content.component[0].type, OGS_PACKET_FILTER_MATCH_ALL);
  CHECK_INT (r[0].precedence, 0xff);
  CHECK_INT (r[0].flow.identifier, 9);
  ogs_pf_content_t *c = &r[1].pf[0].content;
  CHECK_INT (r[1].pf[0].direction, OGS_NAS_QOS_DIRECTION_DOWNLINK);
  CHECK_INT (c->length, 14);
  CHECK_INT (c->num_of_component, 3);
  CHECK_HEX (&c->component[0].ipv4.addr, 4, "c0a80100");
  CHECK_HEX (&c->component[0].ipv4.mask, 4, "ffffff00");
  CHECK_INT (c->component[1].port.low, 5060);
  CHECK_INT (c->component[2].proto, 6);
  CHECK_INT (r[1].precedence, 0x30);
  CHECK_INT (r[1].flow.identifier, 4);
  CHECK_INT (r[2].identifier, 7);
  CHECK_INT (r[2].code, OGS_NAS_QOS_CODE_DELETE_EXISTING_QOS_RULE);
}

TEST (parse_rule_ipv6_and_port_range)
{
  ogs_nas_qos_rule_t r[OGS_NAS_MAX_NUM_OF_QOS_RULE];
  ogs_nas_qos_rules_t in = rules ("06001c" "81" "25" "17" "23fd00000000000000000000000000abcd" "30"
                                  "511f401f90" "40" "46");
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 1);
  ogs_pf_content_t *c = &r[0].pf[0].content;
  CHECK_HEX (c->component[0].ipv6.addr, 16, "fd00000000000000000000000000abcd");
  CHECK_INT (c->component[0].ipv6.prefixlen, 48);
  CHECK_INT (c->component[1].port.low, 8000);
  CHECK_INT (c->component[1].port.high, 8080);
  CHECK_INT (r[0].flow.segregation, 1);
  CHECK_INT (r[0].flow.identifier, 6);
}

TEST (parse_rules_rejects_malformed)
{
  ogs_nas_qos_rule_t r[OGS_NAS_MAX_NUM_OF_QOS_RULE];
  ogs_nas_qos_rules_t in;
  in = rules ("02000100");                        /* rule operation code 0 (reserved) */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("020001e0");                        /* code 7 (reserved) */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("0200053131" "0101ff");             /* create without the QFI octet */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("0200043131" "0101");               /* create without precedence */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("07000240ff");                      /* delete with a precedence */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("07000241" "01");                   /* delete with a packet filter */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("020000");                          /* rule length 0 */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("020008313101" "11c0a80100ff01");   /* IPv4 component overruns content length 1 */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("020005313100" "ff01");             /* empty filter content */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("020006313101" "03ff01");           /* component type 03 (not defined) */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = rules ("020007313101" "01ff01");           /* length 7, one octet more than the rule */
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
  in = (ogs_nas_qos_rules_t) { .length = 0, .buffer = NULL };
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
}

TEST (parse_rules_at_most_eight)
{
  ogs_nas_qos_rule_t r[OGS_NAS_MAX_NUM_OF_QOS_RULE];
  ogs_nas_qos_rules_t in = rules ("11000140120001401300014014000140"
                                  "15000140160001401700014018000140");
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 8);
  CHECK_INT (r[7].identifier, 0x18);
  in = rules ("1100014012000140130001401400014015000140160001401700014018000140"
              "19000140");
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
}

TEST_XFAIL (parse_rules_rejects_a_rule_running_past_the_ie,
            "ogs_nas_parse_qos_rules bounds a rule's packet filter list by the rule's own length, "
            "not by what is left of the QoS rules IE, so a rule whose length runs past the IE is "
            "read from the octets after it (an out-of-bounds read) and accepted")
{
  /* A 6-octet IE: id 2, length 4, modify and replace all filters with 1 filter, filter flags
     31, content length 01; the content octet (01, match-all) is the first octet after the IE. */
  ogs_nas_qos_rule_t r[OGS_NAS_MAX_NUM_OF_QOS_RULE];
  ogs_nas_qos_rules_t in = rules ("02000481310101");
  in.length = 6;
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 0);
}

TEST_REF_PIN (parse_rules_past_the_ie_as_reference, "parse_rules_rejects_a_rule_running_past_the_ie")
{
  ogs_nas_qos_rule_t r[OGS_NAS_MAX_NUM_OF_QOS_RULE];
  ogs_nas_qos_rules_t in = rules ("02000481310101");
  in.length = 6;
  CHECK_INT (ogs_nas_parse_qos_rules (r, &in), 1);
  CHECK_INT (r[0].pf[0].content.component[0].type, OGS_PACKET_FILTER_MATCH_ALL);
}
