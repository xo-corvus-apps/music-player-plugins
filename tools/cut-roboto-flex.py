#!/usr/bin/env python3
# Cuts static instances out of the Roboto Flex variable font, for the Material
# skin's fonts/ folder. xo-app reads fonts with stb_truetype, which loads a
# variable TrueType at its default instance only, so the weights the skin uses
# are made here before they ship.
#
# Needs fontTools (4.69.1 when this was written) and Python 3, which are for
# WSL: there is no Python on Windows.
#
#   python3 tools/cut-roboto-flex.py "RobotoFlex[GRAD,opsz,slnt,wdth,wght].ttf" OUTDIR
#
# The source is google/fonts, ofl/robotoflex, under the SIL OFL 1.1 with no
# Reserved Font Name, so a cut keeps the name; its OFL.txt goes beside the
# files it makes. Every axis but weight stays at its default. The same source
# gives the same bytes: the head table's dates are fixed.
#
# The weights are stand-ins, for xo to set: regular 400 for the small words,
# medium 500 for Material's titles and labels, bold 700 for increased bold
# text, black 900 for the big ones. Every glyph
# the font has is kept; --latin1 keeps Latin-1 and general punctuation only,
# a third of the size, and whatever it drops is drawn from xo-app's fallback
# font.

import os
import sys

from fontTools import subset
from fontTools.ttLib import TTFont
from fontTools.varLib import instancer

# File, weight, the name's weight word and whether it is the bold style.
CUTS = [
    ("roboto-flex-regular.ttf", 400, "Regular", False),
    ("roboto-flex-medium.ttf", 500, "Medium", False),
    ("roboto-flex-bold.ttf", 700, "Bold", True),
    ("roboto-flex-black.ttf", 900, "Black", False),
]

# 1 Jan 2020, in seconds since the font epoch (1904).
FIXED_DATE = 3660249600


def name_it(font, word, bold):
    # The instance says what it is: the family, its weight and the full name.
    # A weight that isn't Regular or Bold is a family of its own to a program
    # that only knows four styles, with Regular as its style.
    family = "Roboto Flex" if word in ("Regular", "Bold") else "Roboto Flex " + word
    style = "Bold" if bold else "Regular"
    full = "Roboto Flex " + word
    names = font["name"]
    for rec in list(names.names):
        if rec.nameID in (1, 2, 3, 4, 6, 16, 17, 25):
            names.removeNames(nameID=rec.nameID)
    for pid, eid, lid in ((3, 1, 0x409), (1, 0, 0)):
        names.setName(family, 1, pid, eid, lid)
        names.setName(style, 2, pid, eid, lid)
        names.setName("RobotoFlex-" + word + ";static", 3, pid, eid, lid)
        names.setName(full, 4, pid, eid, lid)
        names.setName("RobotoFlex-" + word, 6, pid, eid, lid)
        names.setName("Roboto Flex", 16, pid, eid, lid)
        names.setName(word, 17, pid, eid, lid)
    os2 = font["OS/2"]
    # fsSelection: bit 0 italic, 5 bold, 6 regular.
    os2.fsSelection = (os2.fsSelection & ~0x61) | (0x20 if bold else 0x40)
    font["head"].macStyle = 1 if bold else 0


def cut(source, weight, word, bold, latin1):
    font = TTFont(source, recalcTimestamp=False)
    pins = {}
    for axis in font["fvar"].axes:
        pins[axis.axisTag] = weight if axis.axisTag == "wght" else axis.defaultValue
    font = instancer.instantiateVariableFont(font, pins, inplace=False)
    if latin1:
        options = subset.Options()
        options.layout_features = ["*"]
        options.name_IDs = ["*"]
        options.notdef_outline = True
        options.hinting = True
        sub = subset.Subsetter(options)
        sub.populate(unicodes=list(range(0x20, 0x100)) + list(range(0x2000, 0x2070)))
        sub.subset(font)
    name_it(font, word, bold)
    font["head"].created = FIXED_DATE
    font["head"].modified = FIXED_DATE
    font.recalcTimestamp = False
    return font


def main(argv):
    latin1 = "--latin1" in argv
    args = [a for a in argv[1:] if a != "--latin1"]
    if len(args) != 2:
        sys.stderr.write(__doc__)
        return 2
    source, out = args
    os.makedirs(out, exist_ok=True)
    for name, weight, word, bold in CUTS:
        font = cut(source, weight, word, bold, latin1)
        path = os.path.join(out, name)
        font.save(path)
        print("%s: wght %d, %d bytes" % (path, weight, os.path.getsize(path)))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
