#!/usr/bin/env python3
"""The regulatory rules of one country for the Galaxy A50's Wi-Fi firmware, from the phone's own database.

Samsung's driver sends MLME_SET_COUNTRY_REQ after the WLAN service starts (mlme.c slsi_mlme_set_country()): the
country's code, its DFS region and its rules, 7 octets each (start and end in half-MHz, 16 bits little-endian; the
widest channel in MHz; the power in dBm; the flags), read from /vendor/etc/wifi/slsi_reg_database.bin
(reg_info.c slsi_read_regulatory()). Until it has them the firmware only listens: it scans passively and cannot join.
This writes fw-scsc/scsc_country.bin for drivers/wifi/hakios.scsc.c: alpha2 (2), the DFS region (1), the number of
rules (1), then the rules.

    tools/a50-scsc-country.py slsi_reg_database.bin RU fw-scsc/scsc_country.bin
    tools/a50-scsc-country.py --2g4 BR fw-scsc/scsc_country.bin
    tools/a50-scsc-country.py --br BR fw-scsc/scsc_country.bin
"""
import struct, sys

if sys.argv[1] in ('--2g4', '--br'):
    # A phone whose vendor has no database (the Motorola One Action). --2g4 keeps the old one-rule file; --br
    # adds the Brazilian 5 GHz rules of WIFI-MELHORIAS.md (branch investigacao/wifi), from Ato Anatel 14.448/2017
    # and wireless-regdb: 5150-5250 indoor only (flags 0x10), 5250-5350 indoor + DFS (0x12), 5470-5725 DFS (0x02),
    # 5725-5850 (0x00), all 80 MHz wide and 20 dBm EIRP; DFS region 1 (FCC). Channel 144 stays out.
    alpha2, out = sys.argv[2].encode(), sys.argv[3]
    assert len(alpha2) == 2
    if sys.argv[1] == '--2g4':
        rules = [(2402, 2472, 40, 20, 0x00)]
        dfs_region = 0
    else:
        rules = [(2402, 2472, 40, 20, 0x00), (5150, 5250, 80, 20, 0x10), (5250, 5350, 80, 20, 0x12),
                 (5470, 5725, 80, 20, 0x02), (5725, 5850, 80, 20, 0x00)]
        dfs_region = 1
    body = b''
    for start, end, bw, power, flags in rules:
        body += struct.pack('<HHBBB', start * 2, end * 2, bw, power, flags)
        print('  %u-%u MHz, %u MHz wide, %u dBm, flags %#x' % (start, end, bw, power, flags))
    open(out, 'wb').write(alpha2 + bytes([dfs_region, len(rules)]) + body)
    sys.exit()
db, alpha2, out = open(sys.argv[1], 'rb').read(), sys.argv[2].encode(), sys.argv[3]
off = 0
def u32():
    global off
    v = struct.unpack_from('<I', db, off)[0]; off += 4
    return v
script, major, minor = u32(), u32(), u32()
ranges = [(u32(), u32(), u32()) for _ in range(u32())]
rules = [(u32(), u32(), u32()) for _ in range(u32())]              # range index, eirp, flags
collections = []
for _ in range(u32()):
    collections.append([u32() for _ in range(u32())])
countries = {}
for _ in range(u32()):
    a, dfs = db[off:off + 2], db[off + 3]; off += 4
    countries[a] = (dfs, u32())
if alpha2 not in countries:
    sys.exit('%s is not in the database (%d countries, version %d.%d)' % (alpha2.decode(), len(countries), major, minor))
dfs, c = countries[alpha2]
body = b''
n = 0
for r in collections[c]:
    start, end, bw = ranges[rules[r][0]]
    if start >= 57000:
        continue
    body += struct.pack('<HHBBB', (start * 2) & 0xFFFF, (end * 2) & 0xFFFF, bw & 0xFF, rules[r][1] & 0xFF, rules[r][2] & 0xFF)
    n += 1
    print('  %u-%u MHz, %u MHz wide, %u dBm, flags %#x' % (start, end, bw, rules[r][1], rules[r][2]))
open(out, 'wb').write(alpha2 + bytes([dfs, n]) + body)
print('%s: %s, DFS region %u, %u rules (database %d.%d)' % (out, alpha2.decode(), dfs, n, major, minor))
