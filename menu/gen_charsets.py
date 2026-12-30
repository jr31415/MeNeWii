#!/usr/bin/env python3
# Writes src/charset_tables.h, the character sets of e-mail that need a table, from Python's own codecs.
# The Japanese one maps as Windows code page 932 does, which is how the table in the Wii Menu maps too.
import os


def pick(codec, data):
    try:
        text = data.decode(codec)
    except UnicodeDecodeError:
        return 0
    return ord(text) if len(text) == 1 and ord(text) <= 0xFFFF else 0


def array(name, values, size=""):
    rows = [", ".join("0x%04X" % v for v in values[i:i + 12]) for i in range(0, len(values), 12)]
    return "inline constexpr char16_t %s%s = {\n    %s};\n" % (name, size or "[%d]" % len(values), ",\n    ".join(rows))


# Shift JIS by lead byte (81-9F, E0-FC) and trail byte (40-FC).
japanese = [pick("cp932", bytes((lead, trail)))
            for lead in list(range(0x81, 0xA0)) + list(range(0xE0, 0xFD)) for trail in range(0x40, 0xFD)]
# EUC-KR by its two bytes, both A1-FE.
korean = [pick("cp949", bytes((a, b))) for a in range(0xA1, 0xFF) for b in range(0xA1, 0xFF)]
# The upper half of the one-byte sets.
single = ["iso8859-2", "iso8859-3", "iso8859-7", "iso8859-10", "iso8859-15", "cp1250", "cp1252", "cp1253"]

out = ["// Written by gen_charsets.py; do not edit.\n#pragma once\n\nnamespace mnw {\n\n"]
out.append(array("kShiftJis", japanese))
out.append("\n" + array("kEucKr", korean))
out.append("\n// " + ", ".join(single) + ": bytes 80-FF of each.\n")
out.append("inline constexpr char16_t kSingleByte[%d][128] = {\n" % len(single))
for codec in single:
    out.append("    {" + ", ".join("0x%04X" % pick(codec, bytes((b,))) for b in range(0x80, 0x100)) + "},\n")
out.append("};\n\n}  // namespace mnw\n")
with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "src", "charset_tables.h"), "w") as f:
    f.write("".join(out))
