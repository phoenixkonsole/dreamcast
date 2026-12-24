#!/usr/bin/env python3
"""Leaves out what 8 bit H.264 and AAC do not need: browser/ffmpeg_slim.py FFMPEG-FOLDER

(c) 2026 Pascal Papara, GPL v2. Called by ffmpeg.sh, saves about 19 MB of the
16 MB the console has. Films with more than 8 bits per colour are refused.
"""
import re
import sys


def change(name, *rules):
    path = f"{sys.argv[1]}/{name}"
    with open(path) as f:
        text = f.read()
    for pattern, new, times in rules:
        text, n = re.subn(pattern, new, text, flags=re.M)
        assert n == times, (name, pattern, n)
    with open(path, "w") as f:
        f.write(text)


# transforms: only float, and up to 4096 instead of two million values
change("libavutil/tx.c", (r"^    ff_tx_codelet_list_(double|int32)_c,\n", "", 2))
change("libavutil/tx_template.c", (r"^ *SR_TABLE\((8192|\d{5,})\).*\n", "", 9), (r"^DECL_SR_CODELET\((8192|\d{5,}),.*\n", "", 9),
       (r"^ *&TX_NAME\(ff_tx_fft(8192|\d{5,})_ns_def\).*\n", "", 9))
# H.264: only 8 bit
for part in ("qpel", "pred", "dsp", "idct"):
    change(f"libavcodec/h264{part}.c",
           (rf'^#define BIT_DEPTH (9|1\d)\n#include "h264{part}_template.c"\n#undef BIT_DEPTH\n', "", 4))
    if part != "idct":
        change(f"libavcodec/h264{part}.c", (r"^ *case (9|10|12|14):\n.*\n *break;\n", "", 4))
change("libavcodec/h264_ps.c", (r"sps->bit_depth_luma   > 14", "sps->bit_depth_luma   > 8", 1))
