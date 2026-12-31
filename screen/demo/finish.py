#!/usr/bin/env python3
"""finish.py in.wasm out.wasm : another maker's names sit in a table of looks that this page never uses. Same length, other letters."""
import sys
b = open(sys.argv[1], "rb").read()
for x, y in ((b"hasselblad", b"mediumsize"), (b"Hasselblad", b"Mediumsize"), (b"Hassel", b"Medium"), (b"-x2d\0", b"-two\0"), (b"HNCS_X2D", b"COLR_TWO"), (b"HNCS", b"COLR"), (b"hncs", b"colr")): b = b.replace(x, y)
open(sys.argv[2], "wb").write(b)
