#!/usr/bin/env python3
"""Generate web/hacks/hacks.json from upstream hacks/config/*.xml.

The manifest tells the loader which hacks exist and gives any settings UI
the same option definitions xscreensaver-settings uses: label, type,
range, default, and the command-line option each one maps to.  Option
names are written with a single dash ("-speed"), which is what the hacks'
option tables and the loader's "settings" config accept.
"""

import argparse
import json
import re
import xml.etree.ElementTree as ET
from pathlib import Path

SKIP_ARGS = {"--fps", "-fps"}


def one_dash(arg):
    """'--growth-delay %' -> '-growth-delay'"""
    if not arg:
        return None
    arg = arg.split()[0]
    return "-" + arg.lstrip("-")


def num(v):
    try:
        f = float(v)
        return int(f) if f.is_integer() and "." not in v else f
    except (TypeError, ValueError):
        return v


def parse_options(root):
    opts = []
    for el in root.iter():
        tag = el.tag
        a = el.attrib
        if tag == "number":
            arg = one_dash(a.get("arg"))
            if arg in SKIP_ARGS:
                continue
            opts.append({
                "id": a.get("id"), "type": "number",
                "widget": a.get("type", "slider"),
                "label": a.get("_label", "").strip(),
                "lowLabel": a.get("_low-label"),
                "highLabel": a.get("_high-label"),
                "option": arg,
                "low": num(a.get("low")), "high": num(a.get("high")),
                "default": num(a.get("default")),
                "convert": a.get("convert"),
            })
        elif tag == "boolean":
            s, u = one_dash(a.get("arg-set")), one_dash(a.get("arg-unset"))
            if s in SKIP_ARGS or u in SKIP_ARGS:
                continue
            opts.append({
                "id": a.get("id"), "type": "boolean",
                "label": a.get("_label", "").strip(),
                # Checked unless only arg-set is given.
                "default": bool(u) and not s,
                "optionSet": s, "optionUnset": u,
            })
        elif tag == "select":
            choices = []
            for o in el.findall("option"):
                choices.append({
                    "id": o.get("id"),
                    "label": o.get("_label", "").strip(),
                    "option": (o.get("arg-set") or "").replace("--", "-", 1)
                              or None,
                })
            opts.append({"id": a.get("id"), "type": "select",
                         "choices": choices})
        elif tag in ("string", "file"):
            opts.append({
                "id": a.get("id"), "type": tag,
                "label": a.get("_label", "").strip(),
                "option": one_dash(a.get("arg")),
            })
    # Drop None values to keep the JSON small.
    return [{k: v for k, v in o.items() if v is not None} for o in opts]


def describe(root):
    d = root.find("_description")
    if d is None or not d.text:
        return "", ""
    text = d.text.strip()
    author = ""
    m = re.search(r"\n\s*Written by (.*?)\.?\s*$", text, re.S)
    if m:
        author = re.sub(r"\s+", " ", m.group(1))
        text = text[:m.start()].strip()
    # Unwrap paragraphs.
    paras = [re.sub(r"\s*\n\s*", " ", p).strip()
             for p in re.split(r"\n\s*\n", text)]
    return "\n\n".join(p for p in paras if p), author


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--config", required=True)
    ap.add_argument("--x11", default="")
    ap.add_argument("--gl", default="")
    ap.add_argument("-o", "--output", required=True)
    args = ap.parse_args()

    hacks = []
    for kind, names in (("x11", args.x11.split()), ("gl", args.gl.split())):
        for name in names:
            xml = Path(args.config) / (name + ".xml")
            entry = {"name": name, "kind": kind}
            if xml.exists():
                root = ET.parse(xml).getroot()
                desc, author = describe(root)
                entry.update({
                    "title": root.get("_label", name),
                    # Uses screenshots or photos via grabclient.
                    "images": root.find(".//xscreensaver-image") is not None,
                    "description": desc,
                    "author": author,
                    "options": parse_options(root),
                })
            hacks.append(entry)
    hacks.sort(key=lambda h: h.get("title", h["name"]).lower())
    Path(args.output).write_text(json.dumps(hacks, indent=1) + "\n")


if __name__ == "__main__":
    main()
