#!/usr/bin/env python3
"""Turn options/options.json into the table the game is built with. CMake runs this.

    python tools/gen_options.py options/options.json OUTPUT.inc
"""
import json
import sys
from pathlib import Path


GAMES = {"usa": 1, "japan": 2, "france": 4, "germany": 8, "britain": 16}                    # src/bof3_where.h


def text(value):
    return json.dumps(value, ensure_ascii=True)


def main(source, output):
    data = json.loads(Path(source).read_text(encoding="utf-8"))
    pages = [p["id"] for p in data["pages"]]
    seen, out, rows = set(), ["/* Made from options/options.json by tools/gen_options.py. Do not edit. */"], []
    for n, o in enumerate(data["options"]):
        assert o["id"] not in seen and o["id"].count(".") == 1, o["id"]
        seen.add(o["id"])
        choices = [["false", "Off"], ["true", "On"]] if o["kind"] == "bool" else o.get("choices", [])
        assert o["kind"] == "text" and not choices or o["default"] in [c[0] for c in choices], o["id"]
        out.append("static const char *const values_%d[] = {%s};" % (n, ", ".join(text(c[0]) for c in choices) or "0"))
        out.append("static const char *const labels_%d[] = {%s};" % (n, ", ".join(text(c[1]) for c in choices) or "0"))
        when, needs = next(iter(o["when"].items())) if o.get("when") else (None, [])
        clash = ("", "hack", "any", "translation").index(o.get("clash", ""))
        rows.append("    {%s, %s, %s, %d, %d, %d, %s, values_%d, labels_%d, %d, %s, %s, %d, %s, %s, %d, %d, %d}," % (
            text(o["id"]), text(o["label"]), text(o["help"]), pages.index(o["page"]), o["store"] == "game",
            o["kind"] == "bool" or o.get("number", False), text(o["default"]), n, n, len(choices),
            text(when) if when else "0", text("|".join(needs)) if when else "0", clash,
            text(o["folder"]) if "folder" in o else "0", text(o["list"]) if "list" in o else "0", not o.get("phone", True), o.get("controllers", False), sum(GAMES[g] for g in o.get("not_in", ()))))
    for o in data["options"]:
        for name, values in o.get("when", {}).items():
            assert name in seen, (o["id"], name)
    out.append("static Bof3Option kOptions[] = {")
    out += rows + ["};", "static const char *const kPages[][2] = {"]
    out += ["    {%s, %s}," % (text(p["label"]), text(p["about"])) for p in data["pages"]] + ["};", ""]
    made = "\n".join(out)
    output = Path(output)
    if not output.exists() or output.read_text(encoding="utf-8") != made:
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(made, encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main(*sys.argv[1:])
