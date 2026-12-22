#!/usr/bin/env python3
"""Generate the nas driver's message tables from Open5GS's own spec tables.

Reads the cached spec tables that Open5GS's generators use
(lib/nas/<family>/support/cache/nas-msg-<type>.py, with the message list in
lib/nas/<family>/support/nas-message.py; family 5gs = TS 24.501, eps =
TS 24.301) and writes one C table entry per message and IE. Struct members,
types, functions and presence masks are named with that family generator's own
rules, so a name that does not match the vendored headers fails to compile.

Whether the library decodes and encodes a message is read from its dispatch
code (decoder.c, encoder.c), not assumed: in EPS, message type 69 decodes as
DETACH REQUEST FROM UE but encodes as DETACH REQUEST TO UE (the MME's view), so
each of the two is offered in one direction only. EPS SERVICE REQUEST is left
out: the library reaches it only through security header type 12, not by its
message type.

Text names: a message is its table key in lower case with spaces as '-'
(`registration-request`); an IE is its table "value" column in lower case,
every run of other characters as '-' (`5gs-registration-type`).

Usage: gen_tables.py OPEN5GS_ROOT FAMILY OUTPUT
"""
import re
import sys
from pathlib import Path

FORMATS = {'V': 'F_V', 'LV': 'F_LV', 'LV-E': 'F_LVE', 'TV': 'F_TV', 'TLV': 'F_TLV', 'TLV-E': 'F_TLVE'}


def c_identifier(v):
    return re.sub(r'_+', '_', re.sub(r'[^0-9a-zA-Z_]', '_', v)).strip('_')


class Names5gs:
    """lib/nas/5gs/support/nas-message.py"""
    prefix, macro, struct, mm, sm, sm_from = '5gs', 'OGS_NAS_5GS', 'ogs_nas_5gs_message_t', 'gmm', 'gsm', 193

    @staticmethod
    def upper(v):
        return c_identifier(v).upper()

    @staticmethod
    def lower(v):
        return c_identifier(v).lower()

    @staticmethod
    def member(v):
        v = c_identifier(v).lower()
        v = re.sub('5gsm', 'gsm', v)
        v = re.sub('5gmm', 'gmm', v)
        v = re.sub('5gs_', '', v)
        v = re.sub('5g_', '', v)
        return v


class NamesEps:
    """lib/nas/eps/support/nas-message.py"""
    prefix, macro, struct, mm, sm, sm_from = 'eps', 'OGS_NAS_EPS', 'ogs_nas_eps_message_t', 'emm', 'esm', 192

    @staticmethod
    def upper(v):
        return re.sub(r'_TO_UE$', '', re.sub(r'_FROM_UE$', '', re.sub('3GPP', '', c_identifier(v).upper())))

    @staticmethod
    def lower(v):
        return re.sub(r'_+', '_', re.sub('3gpp', '', c_identifier(v).lower())).strip('_')

    member = lower


FAMILIES = {'5gs': Names5gs, 'eps': NamesEps}
LEFT_OUT = {'eps': {'SERVICE REQUEST'}}


def text_name(v):
    return re.sub(r'[^0-9a-z]+', '-', v.lower()).strip('-')


def messages(root, family):
    support = root / 'lib/nas' / family / 'support'
    listing = (support / 'nas-message.py').read_text()
    for key, mtype in re.findall(r'^msg_list\["([A-Z0-9 ]+)"\] = \{ "type" : "([\d.]+)" \}', listing, re.M):
        cache = support / 'cache' / f'nas-msg-{mtype}.py'
        if key in LEFT_OUT.get(family, ()) or not cache.is_file():
            continue
        scope = {'msg_list': {key: {}}, 'key': key}
        exec(cache.read_text(), scope)  # the vendored, pinned cache: `ies = [...]`
        yield key, int(float(mtype)), scope['ies']


def capabilities(root, family, names, key, ies):
    lib = root / 'lib/nas' / family
    decoder, encoder = (lib / 'decoder.c').read_text(), (lib / 'encoder.c').read_text()
    ident = names.lower(key)
    if ies:
        return (f'ogs_nas_{names.prefix}_decode_{ident}(message, pkbuf)' in decoder,
                f'ogs_nas_{names.prefix}_encode_{ident}(pkbuf, message)' in encoder)
    label = f'case {names.macro}_{names.upper(key)}:'
    return label in decoder, label in encoder


def entry(names, key, mtype, ies):
    sm = mtype >= names.sm_from
    member = (names.sm if sm else names.mm) + '.' + names.member(key)
    lines = []
    optional = 0
    for ie in ies:
        fmt = ie['format'].strip()
        length = ie['length'].strip()
        iei = ie['iei'].strip()
        half = 1 if (fmt == 'TV' and length == '1') else 0
        fixed = int(length) if re.fullmatch(r'\d+', length) else 0
        if ie['presence'] == 'M':
            iei_value, presence = '-1', '0'
        else:
            iei_value = f'{names.macro}_{names.upper(key)}_{names.upper(ie["value"])}_TYPE'
            presence = f'{names.macro}_{names.upper(key)}_{names.upper(ie["value"])}_PRESENT'
            optional += 1
        ty = names.lower(ie['type'])
        lines.append(
            f'    {{"{text_name(ie["value"])}", {iei_value}, {half}, {FORMATS[fmt]}, {fixed}, {presence}, '
            f'offsetof({names.struct}, {member}.{names.member(ie["value"])}), '
            f'(ie_encode_f)ogs_nas_{names.prefix}_encode_{ty}, (ie_decode_f)ogs_nas_{names.prefix}_decode_{ty}}},')
    presence_offset = f'offsetof({names.struct}, {member}.presencemask)' if optional else '0'
    return sm, lines, presence_offset


def main(argv):
    root, family, out = Path(argv[1]), argv[2], Path(argv[3])
    names = FAMILIES[family]
    body = [f'/* Generated by gen_tables.py from lib/nas/{family}/support; do not edit. */', '']
    table = []
    for key, mtype, ies in messages(root, family):
        can_decode, can_encode = capabilities(root, family, names, key, ies)
        if not (can_decode or can_encode):
            continue
        sm, lines, presence_offset = entry(names, key, mtype, ies)
        ident = c_identifier(key).lower()
        if lines:
            body.append(f'static const ie_t ies_{ident}[] = {{')
            body += lines
            body.append('};')
            ies_ref, count = f'ies_{ident}', f'sizeof(ies_{ident}) / sizeof(ies_{ident}[0])'
        else:
            ies_ref, count = 'NULL', '0'
        table.append(f'    {{"{text_name(key)}", {int(sm)}, {mtype}, {ies_ref}, {count}, {presence_offset}, '
                     f'{int(can_decode)}, {int(can_encode)}}},')
    body.append('')
    body.append(f'static const msg_t messages_{family}[] = {{')
    body += table
    body.append('};')
    out.write_text('\n'.join(body) + '\n')


if __name__ == '__main__':
    main(sys.argv)
