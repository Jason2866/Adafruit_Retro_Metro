# SPDX-FileCopyrightText: 2026 John Park for Adafruit Industries
#
# SPDX-License-Identifier: MIT
#
# Regenerates the table body of
# src/boards/metro_p4/pi_display2/pi_display2_init_tables.h from the
# Raspberry Pi Linux kernel driver:
#   curl -LO https://raw.githubusercontent.com/raspberrypi/linux/rpi-6.12.y/drivers/gpu/drm/panel/panel-ilitek-ili9881c.c
#   python3 gen_pi_display2_tables.py panel-ilitek-ili9881c.c > tables.inc
# Paste tables.inc between the header's macro block and its #endif.
import re, sys
src = open(sys.argv[1]).read()
out = []
for name in ("rpi_5inch_init", "rpi_7inch_init"):
    m = re.search(r"static const struct ili9881c_instr %s\[\] = \{(.*?)\n\};" % name, src, re.S)
    rows = []
    for line in m.group(1).splitlines():
        line = line.strip()
        p = re.match(r"ILI9881C_SWITCH_PAGE_INSTR\((\d+)\),", line)
        c = re.match(r"ILI9881C_COMMAND_INSTR\((0x[0-9A-Fa-f]+), (0x[0-9A-Fa-f]+)\),", line)
        if p: rows.append("    PD2_PAGE(%s)," % p.group(1))
        elif c: rows.append("    PD2_CMD(0x%02X, 0x%02X)," % (int(c.group(1),16), int(c.group(2),16)))
        elif line: raise SystemExit("unparsed: " + line)
    cname = name.replace("rpi_", "pd2_")
    out.append("static const pd2_instr_t %s[] = {\n%s\n};\n" % (cname, "\n".join(rows)))
print("\n".join(out))
