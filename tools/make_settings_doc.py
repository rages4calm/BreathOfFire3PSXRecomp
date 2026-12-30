#!/usr/bin/env python3
"""Write docs/SETTINGS.md from options/options.json.  python tools/make_settings_doc.py [--check]"""
import json
from pathlib import Path
import sys

ROOT = Path(__file__).resolve().parents[1]


def text():
    data = json.loads((ROOT / "options/options.json").read_text(encoding="utf-8"))
    out = ["# Every setting", "",
           "All of them are in the Companion and in the menu of the game (**Esc**). The choice in **bold** is the one it starts with, and it is",
           "nearly always the original. **¹** only with the American disc: it needs that disc's English texts or numbers. **²** only with the European discs (French, German, British). This page is written by `tools/make_settings_doc.py`.", ""]
    for page in data["pages"]:
        rows = [o for o in data["options"] if o["page"] == page["id"]]
        if not rows:
            continue
        out += [f"## {page['label']}", "", "| Setting | Choices | What it does |", "|---|---|---|"]
        for o in rows:
            if o["kind"] == "text":
                choices = "text"
            elif o.get("list") or o.get("folder"):
                choices = "what is there on your computer"
            else:
                choices = " · ".join(f"**{label}**" if value == o["default"] else label
                                     for value, label in o.get("choices") or [["false", "Off"], ["true", "On"]])
            where = " In the Companion it is on the page Controller." if o.get("controllers") else ""
            mark = "" if "not_in" not in o else " ²" if "usa" in o["not_in"] else " ¹"
            out.append(f"| {o['label']}{mark} | {choices} | {o['help']}{where} |")
        out.append("")
    return "\n".join(out)


if __name__ == "__main__":
    path = ROOT / "docs/SETTINGS.md"
    if "--check" in sys.argv:
        sys.exit(0 if path.read_text(encoding="utf-8") == text() else "docs/SETTINGS.md is old: run python tools/make_settings_doc.py")
    path.write_text(text(), encoding="utf-8", newline="\n")
