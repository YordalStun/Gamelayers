#!/usr/bin/env python3
# Writes the lettering of the logo into client/src/ui/mark_name.h, out of docs/brand/lobby-tapes/app/svg/title.txt.
import os, re
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
t = open(R + "/docs/brand/lobby-tapes/app/svg/title.txt").read()
t = re.sub(r"-?\d*\.?\d+", lambda m: str(round(float(m[0]) * 100)), t)
t = re.sub(r"\s*([A-Z])\s*", r"\1", t).replace(" -", "-")
L = [t[i:i + 150] for i in range(0, len(t), 150)]
with open(R + "/client/src/ui/mark_name.h", "w") as f:
    f.write('// Made by tools/make-mark.py: "Lobby Tapes" in marker pen, as a shape (svg_path.h), 100 times as large as on the tape.\n#pragma once\n\nnamespace gl::ui {\n'
            'constexpr const char kMarkName[] =\n    "' + '"\n    "'.join(L) + '";\n}  // namespace gl::ui\n')
print(len(t))
