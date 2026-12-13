#!/usr/bin/env python3
"""Writes the Foundry build's PLAYING.txt from packaging/PLAYING.txt (the Godot build's): the graphics notes, the
update-check option and the Linux section differ.   python3 packaging/playing_foundry.py <in> <out>"""
import re
import sys

src, dst = sys.argv[1], sys.argv[2]
t = open(src, encoding="utf-8").read()


def sub(pattern, repl):
    global t
    t, n = re.subn(pattern, repl, t, flags=re.S)
    if n != 1:
        sys.exit(f"playing_foundry.py: PLAYING.txt changed, cannot find: {pattern}")


sub(r"GRAPHICS\n.*?\n\n", "GRAPHICS\n"
    "  This is the Foundry engine build (a preview of the game's next engine). It needs a GPU with Vulkan 1.3.\n"
    "  Window size:  --size 1920x1080      F11 toggles fullscreen.\n\n")
sub(r"add  -- --no-update-check  to", "add  --no-update-check  to")
sub(r"LINUX / STEAM DECK \(PROTON\)\n.*\Z", "LINUX / STEAM DECK (PROTON)\n"
    "  The game is a Windows build that runs under Proton or Wine (with Vulkan through the GPU's own driver).\n"
    "  Unzip the portable build anywhere, then in Steam: Games > Add a Non-Steam Game > FlightDeck-Foundry.exe,\n"
    "  open its Properties > Compatibility, tick \"Force the use of a specific Steam Play compatibility tool\" and\n"
    "  pick Proton (Proton 9 or newer, or GE-Proton). The game then updates itself like on Windows.\n")
open(dst, "w", encoding="utf-8", newline="\n").write(t)
