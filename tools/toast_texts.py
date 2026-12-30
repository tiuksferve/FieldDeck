#!/usr/bin/env python3
"""Os textos dos avisos (toast, svToast, confirmed) das cinco apps, um por linha, para o make layout-check."""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FILES = ["src/ui/ui.cpp", "src/mc/ui_mc.cpp", "src/ham/ui_ham.cpp", "src/mapper/ui_map.cpp", "src/voice/ui_voice.cpp",
         "src/ui/specview.h"]


def calls(src: str):
    for m in re.finditer(r"\b(?:toast|svToast|confirmed)\s*\(", src):
        i = j = m.end()
        depth = 1
        while depth and j < len(src):
            c = src[j]
            if c == '"':
                j += 1
                while src[j] != '"':
                    j += 2 if src[j] == "\\" else 1
            elif c == "(":
                depth += 1
            elif c == ")":
                depth -= 1
            j += 1
        yield src[i:j - 1]


def texts():
    seen = []
    for f in FILES:
        for call in calls((ROOT / f).read_text()):
            for lit in re.findall(r'((?:"(?:[^"\\]|\\.)*"\s*)+)', call):  # literais seguidos juntam-se
                s = "".join(re.findall(r'"((?:[^"\\]|\\.)*)"', lit)).encode()
                s = re.sub(rb"\\x([0-9A-Fa-f]{2})", lambda m: bytes([int(m.group(1), 16)]), s)
                s = s.replace(b"\\n", b" ").replace(b'\\"', b'"').replace(b"\\\\", b"\\")
                if len(s) >= 4 and s not in seen:
                    seen.append(s)
    return seen


if __name__ == "__main__":
    sys.stdout.buffer.write(b"\n".join(texts()) + b"\n")
