/*
 * nas: the nas reference program. A thin command-line driver around the
 * vendored Open5GS lib/nas (v2.8.0): every message is decoded and encoded by
 * the library, and NAS security uses its ogs_nas_mac_calculate/ogs_nas_encrypt
 * in the AMF's and MME's order (src/amf/nas-security.c, src/mme/nas-security.c).
 * This file only turns the library's structs into one text line and back.
 *
 *   nas            each stdin line is a 5GS NAS message in hex; print it as text
 *   nas -e         each stdin line is that text; print the message in hex
 *   -k KEYS        security: KEYS is KNASINT,KNASENC,COUNT,ul|dl (128-NIA2/128-NEA2,
 *                  or 128-EIA2/128-EEA2 with -E); protected messages are verified and
 *                  deciphered, or ciphered and protected
 *   -E             EPS NAS (TS 24.301) instead of 5GS NAS (TS 24.501)
 *
 * Text form: `MM MESSAGE FIELD=HEX ...` or `SM MESSAGE F1=H F2=HH FIELD=HEX ...`,
 * where MM/SM is 5gmm/5gsm (EPS: emm/esm) and F1, F2 are the session-management
 * header fields. With -k a protected message has `security-header-type=N` right
 * after MESSAGE. Fields are the IEs in Open5GS's table order, mandatory first; an
 * optional IE only when present. HEX is the IE's value part (no IEI, no length
 * octets); a half-octet optional IE is one hex digit. A failing line prints
 * nothing on stdout and `nas: line N: REASON` on stderr; the remaining lines are
 * still processed and the exit status is 1.
 *
 * Licence: this driver links Open5GS (AGPL-3.0-or-later) and is distributed under
 * the same licence.
 */
#include "nas.h"
#include "ogs-nas-common.h"

#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PROGRAM "nas"
#define EPD_5GMM 0x7e
#define EPD_5GSM 0x2e
#define PD_EMM 0x7
#define PD_ESM 0x2
/* Security header: 5GS EPD, type, MAC (4), sequence number; EPS type|PD, MAC (4), sequence number. */
#define SECURITY_HEADER_LEN (fam->eps ? 6 : 7)
#define MAC_OFFSET (fam->eps ? 1 : 2)
#define MAX_SECURITY_HEADER_TYPE 4
/* lib/nas encodes into one OGS_MAX_SDU_LEN buffer with OGS_NAS_HEADROOM reserved. */
#define MAX_MESSAGE (OGS_MAX_SDU_LEN - OGS_NAS_HEADROOM - 64)
#define MAX_HELD 64

static const family_t *fam;

static struct {
    int on;
    uint8_t kint[16], kenc[16];
    uint32_t count;
    uint8_t direction;
} sec;

static char diag[256];

static int fail(const char *fmt, const char *arg)
{
    snprintf(diag, sizeof diag, fmt, arg);
    return -1;
}

static int failn(const char *fmt, unsigned value)
{
    snprintf(diag, sizeof diag, fmt, value);
    return -1;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* HEX (len characters) into out; the byte count, or -1 if not an even run of hex digits. */
static long unhex(const char *hex, size_t len, uint8_t *out, size_t cap)
{
    size_t i;
    if (len == 0 || len % 2 || len / 2 > cap)
        return -1;
    for (i = 0; i < len; i += 2) {
        int hi = hexval((unsigned char)hex[i]), lo = hexval((unsigned char)hex[i + 1]);
        if (hi < 0 || lo < 0)
            return -1;
        out[i / 2] = (uint8_t)(hi << 4 | lo);
    }
    return (long)(len / 2);
}

static void put_hex(FILE *f, const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        fprintf(f, "%02x", p[i]);
}

static const msg_t *find_by_type(int sm, int type)
{
    size_t i;
    for (i = 0; i < fam->n_messages; i++)
        if (fam->messages[i].can_decode && fam->messages[i].sm == sm && fam->messages[i].type == type)
            return &fam->messages[i];
    return NULL;
}

static const msg_t *find_by_name(int sm, const char *name)
{
    size_t i;
    for (i = 0; i < fam->n_messages; i++)
        if (fam->messages[i].can_encode && fam->messages[i].sm == sm &&
            strcmp(fam->messages[i].name, name) == 0)
            return &fam->messages[i];
    return NULL;
}

static uint64_t *presencemask(const msg_t *m, void *message)
{
    return (uint64_t *)((char *)message + m->presence_offset);
}

static int length_octets(int format)
{
    switch (format) {
    case F_LV: case F_TLV: return 1;
    case F_LVE: case F_TLVE: return 2;
    default: return 0;
    }
}

static ogs_pkbuf_t *buffer_with(const uint8_t *data, size_t n)
{
    ogs_pkbuf_t *pk = ogs_pkbuf_alloc(NULL, (unsigned int)(OGS_NAS_HEADROOM + n));
    if (!pk)
        return NULL;
    ogs_pkbuf_reserve(pk, OGS_NAS_HEADROOM);   /* ogs_nas_mac_calculate pushes 8 octets */
    ogs_pkbuf_put_data(pk, data, (unsigned int)n);
    return pk;
}

/* ---------------------------------------------------------------- decode */

static int print_ie(FILE *out, const ie_t *ie, void *message)
{
    uint8_t *start;
    long n;
    int skip = length_octets(ie->format);
    ogs_pkbuf_t *buf = ogs_pkbuf_alloc(NULL, OGS_MAX_SDU_LEN);

    if (!buf)
        return fail("out of memory%s", "");
    ogs_pkbuf_reserve(buf, OGS_NAS_HEADROOM);
    ogs_pkbuf_put(buf, OGS_MAX_SDU_LEN - OGS_NAS_HEADROOM);
    start = buf->data;
    if (ie->enc(buf, (char *)message + ie->offset) < 0) {
        ogs_pkbuf_free(buf);
        return fail("decode failed%s", "");
    }
    n = (uint8_t *)buf->data - start;
    fprintf(out, " %s=", ie->name);
    if (ie->half)
        fprintf(out, "%x", start[0] & 0x0f);
    else if (n > skip)
        put_hex(out, start + skip, (size_t)(n - skip));
    ogs_pkbuf_free(buf);
    return 0;
}

/* The protocol discriminator class of a message's first octets: 0 MM, 1 SM, -1 other. */
static int classify(const uint8_t *b)
{
    if (fam->eps) {
        if ((b[0] & 0x0f) == PD_EMM) return 0;
        if ((b[0] & 0x0f) == PD_ESM) return 1;
    } else {
        if (b[0] == EPD_5GMM) return 0;
        if (b[0] == EPD_5GSM) return 1;
    }
    return -1;
}

/* An MM message's security header type. */
static unsigned security_header_type(const uint8_t *b)
{
    return fam->eps ? (unsigned)(b[0] >> 4) : (unsigned)(b[1] & 0x0f);
}

/* Print the plain message b[0..n) as text; `protected_sht` (0 if none) is shown after its name. */
static int decode_plain(const uint8_t *b, long n, unsigned protected_sht, FILE *out)
{
    static char text[2 * MAX_MESSAGE + 1024];
    void *message;
    const msg_t *m;
    ogs_pkbuf_t *pkbuf;
    int sm = classify(b), rv, type;
    size_t i;
    FILE *mem;

    if (sm < 0)
        return failn("unknown protocol discriminator 0x%02x", b[0]);
    if (n < (fam->eps ? (sm ? 3 : 2) : (sm ? 4 : 3)))
        return fail("truncated message%s", "");
    if (!sm && security_header_type(b) != OGS_NAS_SECURITY_HEADER_PLAIN_NAS_MESSAGE)
        return fail(protected_sht ? "decode failed%s" : "security-protected message%s", "");
    type = b[fam->eps ? (sm ? 2 : 1) : (sm ? 3 : 2)];
    m = find_by_type(sm, type);
    if (!m)
        return failn("unknown message type 0x%02x", (unsigned)type);

    message = calloc(1, fam->message_size);
    pkbuf = buffer_with(b, (size_t)n);
    if (!message || !pkbuf) {
        free(message);
        if (pkbuf) ogs_pkbuf_free(pkbuf);
        return fail("out of memory%s", "");
    }
    if (fam->decode(sm, message, pkbuf) < 0) {
        ogs_pkbuf_free(pkbuf);
        free(message);
        return fail("decode failed%s", "");
    }

    /* Build the line in memory: a field that fails leaves stdout untouched. IE structs
     * may point into pkbuf, so it is freed only after printing. */
    mem = fmemopen(text, sizeof text, "w");
    rv = mem ? 0 : fail("out of memory%s", "");
    if (mem) {
        fprintf(mem, "%s %s", sm ? fam->sm : fam->mm, m->name);
        if (protected_sht)
            fprintf(mem, " security-header-type=%u", protected_sht);
        if (sm) {
            if (fam->sm_first_nibble)
                fprintf(mem, " %s=%x %s=%02x", fam->sm_fields[0], b[0] >> 4, fam->sm_fields[1], b[1]);
            else
                fprintf(mem, " %s=%02x %s=%02x", fam->sm_fields[0], b[1], fam->sm_fields[1], b[2]);
        }
        for (i = 0; i < m->n && rv == 0; i++) {
            const ie_t *ie = &m->ies[i];
            if (ie->iei >= 0 && !(*presencemask(m, message) & ie->presence))
                continue;
            rv = print_ie(mem, ie, message);
        }
        fclose(mem);
    }
    ogs_pkbuf_free(pkbuf);
    free(message);
    if (rv < 0)
        return -1;
    fprintf(out, "%s\n", text);
    return 0;
}

static int decode_line(const char *line, size_t len, FILE *out)
{
    static uint8_t bytes[MAX_MESSAGE];
    long n = unhex(line, len, bytes, sizeof bytes);
    unsigned sht;
    uint8_t mac[4];
    ogs_pkbuf_t *pk;
    int rv;

    if (n < 0)
        return fail(len / 2 > sizeof bytes ? "message too long%s" : "invalid hex%s", "");
    if (classify(bytes) != 0 || n < 2 || (!fam->eps && n < 3))
        return decode_plain(bytes, n, 0, out);
    sht = security_header_type(bytes);
    if (sht == OGS_NAS_SECURITY_HEADER_PLAIN_NAS_MESSAGE)
        return decode_plain(bytes, n, 0, out);
    if (!sec.on)
        return fail("security-protected message%s", "");
    if (sht > MAX_SECURITY_HEADER_TYPE)
        return failn("unsupported security header type %u", sht);
    if (n <= SECURITY_HEADER_LEN)
        return fail("truncated message%s", "");
    if (bytes[SECURITY_HEADER_LEN - 1] != (sec.count & 0xff))
        return fail("sequence number mismatch%s", "");

    /* MAC over the sequence number and the (still ciphered) message. */
    pk = buffer_with(bytes + SECURITY_HEADER_LEN - 1, (size_t)(n - SECURITY_HEADER_LEN + 1));
    if (!pk)
        return fail("out of memory%s", "");
    ogs_nas_mac_calculate(OGS_NAS_SECURITY_ALGORITHMS_128_NIA2, sec.kint, sec.count, fam->bearer,
                          sec.direction, pk, mac);
    ogs_pkbuf_free(pk);
    if (memcmp(mac, bytes + MAC_OFFSET, sizeof mac) != 0)
        return fail("MAC verification failed%s", "");

    pk = buffer_with(bytes + SECURITY_HEADER_LEN, (size_t)(n - SECURITY_HEADER_LEN));
    if (!pk)
        return fail("out of memory%s", "");
    if (sht == OGS_NAS_SECURITY_HEADER_INTEGRITY_PROTECTED_AND_CIPHERED ||
        sht == OGS_NAS_SECURITY_HEADER_INTEGRITY_PROTECTED_AND_CIPHTERD_WITH_NEW_INTEGRITY_CONTEXT)
        ogs_nas_encrypt(OGS_NAS_SECURITY_ALGORITHMS_128_NEA2, sec.kenc, sec.count, fam->bearer,
                        sec.direction, pk);
    rv = decode_plain(pk->data, pk->len, sht, out);
    ogs_pkbuf_free(pk);
    return rv;
}

/* ---------------------------------------------------------------- encode */

/* The pkbufs the decoded IE structs point into, kept until the message is encoded. */
static ogs_pkbuf_t *held[MAX_HELD];
static int n_held;

static void release_held(void)
{
    while (n_held > 0)
        ogs_pkbuf_free(held[--n_held]);
}

static int set_ie(const ie_t *ie, const char *name, const char *hex, size_t hexlen, void *message)
{
    static uint8_t value[MAX_MESSAGE];
    static uint8_t wire[MAX_MESSAGE + 3];
    size_t k = 0;
    long n;
    ogs_pkbuf_t *pk;

    if (ie->half) {
        int d = hexlen == 1 ? hexval((unsigned char)hex[0]) : -1;
        if (d < 0)
            return fail("invalid value for '%s'", name);
        wire[k++] = (uint8_t)((ie->iei & 0xf0) | d);
    } else {
        n = unhex(hex, hexlen, value, sizeof value);
        if (n < 0)
            return fail("invalid value for '%s'", name);
        switch (ie->format) {
        case F_V: /* a half-octet pair (table length 1/2) is one octet in lib/nas */
            if (n != (ie->fixed ? ie->fixed : 1))
                return fail("invalid value for '%s'", name);
            break;
        case F_TV:
            if (ie->fixed && n != ie->fixed - 1)
                return fail("invalid value for '%s'", name);
            break;
        case F_LV: case F_TLV:
            if (n > 255)
                return fail("invalid value for '%s'", name);
            wire[k++] = (uint8_t)n;
            break;
        default: /* F_LVE, F_TLVE */
            if (n > 65535)
                return fail("invalid value for '%s'", name);
            wire[k++] = (uint8_t)(n >> 8);
            wire[k++] = (uint8_t)n;
            break;
        }
        memcpy(wire + k, value, (size_t)n);
        k += (size_t)n;
    }

    if (n_held == MAX_HELD)
        return fail("too many fields%s", "");
    pk = buffer_with(wire, k);
    if (!pk)
        return fail("out of memory%s", "");
    held[n_held++] = pk;
    if (ie->dec((char *)message + ie->offset, pk) != (int)k)
        return fail("invalid value for '%s'", name);
    return 0;
}

static int header_field(const char *tok, const char *key, int nibble, uint8_t *out)
{
    size_t klen = strlen(key);
    const char *v;
    if (strncmp(tok, key, klen) != 0 || tok[klen] != '=')
        return fail("missing field '%s'", key);
    v = tok + klen + 1;
    if (nibble) {
        int d = strlen(v) == 1 ? hexval((unsigned char)v[0]) : -1;
        if (d < 0)
            return fail("invalid value for '%s'", key);
        *out = (uint8_t)d;
    } else if (unhex(v, strlen(v), out, 1) != 1) {
        return fail("invalid value for '%s'", key);
    }
    return 0;
}

static ogs_pkbuf_t *protect(ogs_pkbuf_t *pk, unsigned sht)
{
    uint8_t mac[4];
    if (sht == OGS_NAS_SECURITY_HEADER_INTEGRITY_PROTECTED_AND_CIPHERED ||
        sht == OGS_NAS_SECURITY_HEADER_INTEGRITY_PROTECTED_AND_CIPHTERD_WITH_NEW_INTEGRITY_CONTEXT)
        ogs_nas_encrypt(OGS_NAS_SECURITY_ALGORITHMS_128_NEA2, sec.kenc, sec.count, fam->bearer,
                        sec.direction, pk);
    ogs_assert(ogs_pkbuf_push(pk, 1));
    pk->data[0] = (uint8_t)(sec.count & 0xff);
    ogs_nas_mac_calculate(OGS_NAS_SECURITY_ALGORITHMS_128_NIA2, sec.kint, sec.count, fam->bearer,
                          sec.direction, pk, mac);
    ogs_assert(ogs_pkbuf_push(pk, SECURITY_HEADER_LEN - 1));
    if (fam->eps) {
        pk->data[0] = (uint8_t)(sht << 4 | PD_EMM);
    } else {
        pk->data[0] = EPD_5GMM;
        pk->data[1] = (uint8_t)sht;
    }
    memcpy(pk->data + MAC_OFFSET, mac, 4);
    return pk;
}

static int encode_line(char *line, FILE *out)
{
    char *tok[MAX_HELD + 8];
    int ntok = 0, sm, t;
    unsigned sht = 0;
    char *p = line, *sp;
    const msg_t *m;
    unsigned char seen[256];
    void *message;
    ogs_pkbuf_t *pkbuf;
    size_t i;
    int rv = -1;

    /* Fields are separated by single spaces. */
    for (;;) {
        if (ntok == (int)(sizeof tok / sizeof tok[0]))
            return fail("too many fields%s", "");
        tok[ntok++] = p;
        sp = strchr(p, ' ');
        if (!sp)
            break;
        *sp = '\0';
        p = sp + 1;
    }
    if (strcmp(tok[0], fam->mm) == 0)
        sm = 0;
    else if (strcmp(tok[0], fam->sm) == 0)
        sm = 1;
    else
        return fail("unknown protocol discriminator '%s'", tok[0]);
    if (ntok < 2)
        return fail("missing message%s", "");
    m = find_by_name(sm, tok[1]);
    if (!m)
        return fail("unknown message '%s'", tok[1]);
    t = 2;
    if (sec.on && t < ntok && strncmp(tok[t], "security-header-type=", 21) == 0) {
        const char *v = tok[t++] + 21;
        if (strlen(v) != 1 || v[0] < '1' || v[0] > '0' + MAX_SECURITY_HEADER_TYPE)
            return fail("invalid value for '%s'", "security-header-type");
        sht = (unsigned)(v[0] - '0');
    }

    message = calloc(1, fam->message_size);
    if (!message)
        return fail("out of memory%s", "");
    memset(seen, 0, sizeof seen);
    if (sm) {
        uint8_t f1, f2;
        if (t >= ntok) { fail("missing field '%s'", fam->sm_fields[0]); goto out; }
        if (header_field(tok[t++], fam->sm_fields[0], fam->sm_first_nibble, &f1) < 0) goto out;
        if (t >= ntok) { fail("missing field '%s'", fam->sm_fields[1]); goto out; }
        if (header_field(tok[t++], fam->sm_fields[1], 0, &f2) < 0) goto out;
        fam->set_header(1, message, m->type, f1, f2);
    } else {
        fam->set_header(0, message, m->type, 0, 0);
    }

    for (; t < ntok; t++) {
        char *eq = strchr(tok[t], '=');
        const ie_t *ie = NULL;
        if (eq) {
            *eq = '\0';
            for (i = 0; i < m->n; i++)
                if (strcmp(m->ies[i].name, tok[t]) == 0)
                    ie = &m->ies[i];
        }
        if (!ie) { fail("unknown field '%s'", tok[t]); goto out; }
        if (seen[ie - m->ies]) { fail("repeated field '%s'", tok[t]); goto out; }
        seen[ie - m->ies] = 1;
        if (set_ie(ie, tok[t], eq + 1, strlen(eq + 1), message) < 0)
            goto out;
        if (ie->iei >= 0)
            *presencemask(m, message) |= ie->presence;
    }
    for (i = 0; i < m->n; i++)
        if (m->ies[i].iei < 0 && !seen[i]) { fail("missing field '%s'", m->ies[i].name); goto out; }

    pkbuf = fam->encode(sm, message);
    if (!pkbuf) { fail("encode failed%s", ""); goto out; }
    if (sht)
        pkbuf = protect(pkbuf, sht);
    put_hex(out, pkbuf->data, pkbuf->len);
    fputc('\n', out);
    ogs_pkbuf_free(pkbuf);
    rv = 0;
out:
    free(message);
    return rv;
}

/* ---------------------------------------------------------------- main */

static void usage(FILE *f)
{
    fprintf(f,
            "Usage: " PROGRAM " [OPTION]...\n"
            "Decode NAS messages (one hex message per stdin line) to text, or encode them.\n\n"
            "  -e, --encode      read the text form and print each message in hex\n"
            "  -k, --key=KEYS    NAS security; KEYS is KNASINT,KNASENC,COUNT,ul|dl\n"
            "  -E, --eps         EPS NAS (TS 24.301) instead of 5GS NAS (TS 24.501)\n"
            "      --help        display this help and exit\n");
}

static int try_help(void)
{
    fprintf(stderr, "Try '" PROGRAM " --help' for more information.\n");
    return 1;
}

/* KNASINT,KNASENC,COUNT,ul|dl: two 32-digit hex keys, a decimal COUNT below 2^24, a direction. */
static int parse_keys(const char *arg)
{
    char buf[128], *f[5], *p, *end;
    int nf = 0;
    unsigned long count;

    if (strlen(arg) >= sizeof buf)
        return -1;
    strcpy(buf, arg);
    for (p = buf; nf < 5; ) {
        f[nf++] = p;
        p = strchr(p, ',');
        if (!p)
            break;
        *p++ = '\0';
    }
    if (nf != 4)
        return -1;
    if (strlen(f[0]) != 32 || unhex(f[0], 32, sec.kint, 16) != 16)
        return -1;
    if (strlen(f[1]) != 32 || unhex(f[1], 32, sec.kenc, 16) != 16)
        return -1;
    if (!f[2][0] || f[2][0] < '0' || f[2][0] > '9')
        return -1;
    count = strtoul(f[2], &end, 10);
    if (*end || count > 0xffffff)
        return -1;
    sec.count = (uint32_t)count;
    if (strcmp(f[3], "ul") == 0)
        sec.direction = OGS_NAS_SECURITY_UPLINK_DIRECTION;
    else if (strcmp(f[3], "dl") == 0)
        sec.direction = OGS_NAS_SECURITY_DOWNLINK_DIRECTION;
    else
        return -1;
    sec.on = 1;
    return 0;
}

int main(int argc, char **argv)
{
    static const struct option longopts[] = {
        {"encode", no_argument, NULL, 'e'},
        {"key", required_argument, NULL, 'k'},
        {"eps", no_argument, NULL, 'E'},
        {"help", no_argument, NULL, 'h'},
        {NULL, 0, NULL, 0},
    };
    int encode = 0, c, status = 0;
    unsigned long lineno = 0;
    char *line = NULL;
    size_t cap = 0;
    ssize_t len;

    fam = &family_5gs;
    opterr = 0;
    while ((c = getopt_long(argc, argv, "+ek:E", longopts, NULL)) != -1) {
        switch (c) {
        case 'e':
            encode = 1;
            break;
        case 'k':
            if (parse_keys(optarg) < 0) {
                fprintf(stderr, PROGRAM ": invalid key '%s'\n", optarg);
                return try_help();
            }
            break;
        case 'E':
            fam = &family_eps;
            break;
        case 'h':
            usage(stdout);
            return 0;
        default:
            if (strcmp(argv[optind - 1], "--key") == 0)
                fprintf(stderr, PROGRAM ": option '--key' requires an argument\n");
            else if (optopt == 'k')
                fprintf(stderr, PROGRAM ": option requires an argument -- '%c'\n", optopt);
            else if (optopt)
                fprintf(stderr, PROGRAM ": invalid option -- '%c'\n", optopt);
            else
                fprintf(stderr, PROGRAM ": unrecognized option '%s'\n", argv[optind - 1]);
            return try_help();
        }
    }
    if (optind < argc) {
        fprintf(stderr, PROGRAM ": extra operand '%s'\n", argv[optind]);
        return try_help();
    }

    /* lib/nas logs to the "nas" domain (as the AMF installs it); nothing is shown. */
    ogs_core()->log.level = OGS_LOG_NONE;
    ogs_core_initialize();
    ogs_log_install_domain(&__ogs_nas_domain, "nas", OGS_LOG_NONE);

    while ((len = getline(&line, &cap, stdin)) != -1) {
        int rv;
        lineno++;
        if (len > 0 && line[len - 1] == '\n')
            line[--len] = '\0';
        diag[0] = '\0';
        rv = encode ? encode_line(line, stdout) : decode_line(line, (size_t)len, stdout);
        release_held();
        if (rv < 0) {
            fflush(stdout);
            fprintf(stderr, PROGRAM ": line %lu: %s\n", lineno, diag);
            status = 1;
        }
    }
    free(line);
    ogs_core_terminate();
    return status;
}
