#!/usr/bin/env python3
"""Draws the SVG images of the Dark, Light and Aero interface styles into data/styles/<Style>/.

--check only compares with the files on disk and exits with 1 when they differ.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
STYLES = ROOT / "data" / "styles"

PALETTES = {
    "Dark": {
        "title_top": "#2a2a2a", "title_mid": "#161616", "title_low_top": "#060606", "title_low_bot": "#000000",
        "title_frame": "#5a5a5a", "title_inner": "#0c0c0c",
        "box_top": "#4c4c4c", "box_bot": "#383838", "box_line": "#151515", "box_hover_line": "#9a9a9a",
        "box_disabled": "#5a5a5a", "mark": "#e6e6e6", "mark_disabled": "#8a8a8a",
        "btn_fill": "#2a2a2a", "btn_line": "#161616", "btn_hover_fill": "#404040", "glyph": "#e0e0e0",
        "glyph_hover": "#ffffff", "glyph_disabled": "#6a6a6a",
        "close_fill": "#b4b4b4", "close_line": "#2a2a2a", "close_x": "#1a1a1a",
        "close_hover_fill": "#e8e8e8", "close_hover_x": "#c81e1e",
        "branch": "#9a9a9a", "branch_hover": "#dddddd", "grip": "#7a7a7a",
    },
    "Light": {
        "title_top": "#a8a8a8", "title_mid": "#9c9c9c", "title_low_top": "#929292", "title_low_bot": "#868686",
        "title_frame": "#7a7a7a", "title_inner": "#b4b4b4",
        "box_top": "#ffffff", "box_bot": "#e4e4e4", "box_line": "#8a8a8a", "box_hover_line": "#3a3a3a",
        "box_disabled": "#c4c4c4", "mark": "#222222", "mark_disabled": "#8a8a8a",
        "btn_fill": "#e2e2e2", "btn_line": "#a6a6a6", "btn_hover_fill": "#f6f6f6", "glyph": "#404040",
        "glyph_hover": "#000000", "glyph_disabled": "#a0a0a0",
        "close_fill": "#8c8c8c", "close_line": "#5c5c5c", "close_x": "#ffffff",
        "close_hover_fill": "#c81e1e", "close_hover_x": "#ffffff",
        "branch": "#555555", "branch_hover": "#000000", "grip": "#8a8a8a",
    },
}


def svg(width: int, height: int, body: str, defs: str = "") -> str:
    head = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
            f'viewBox="0 0 {width} {height}">\n')
    if defs:
        head += f"<defs>\n{defs}</defs>\n"
    return head + body + "</svg>\n"


def vgrad(gid: str, stops: list[tuple[float, str]]) -> str:
    s = "".join(f'<stop offset="{o:g}" stop-color="{c}"/>' for o, c in stops)
    return f'<linearGradient id="{gid}" x1="0" y1="0" x2="0" y2="1">{s}</linearGradient>\n'


# Twice the size of the 300x40 strip. The style sheet stretches it with a 4 px border slice.
def panel_title(p: dict) -> str:
    defs = vgrad("top", [(0, p["title_top"]), (1, p["title_mid"])])
    defs += vgrad("low", [(0, p["title_low_top"]), (1, p["title_low_bot"])])
    body = (
        f'<rect x="0" y="0" width="600" height="80" fill="{p["title_frame"]}"/>\n'
        f'<rect x="2" y="2" width="596" height="76" fill="{p["title_inner"]}"/>\n'
        '<rect x="4" y="4" width="592" height="72" fill="url(#top)"/>\n'
        '<path d="M4 46 C150 24 450 24 596 46 L596 76 L4 76 Z" fill="url(#low)"/>\n'
    )
    return svg(600, 80, body, defs)


def check_box(p: dict, checked: bool, hover: bool, disabled: bool = False, partial: bool = False) -> str:
    defs = vgrad("f", [(0, p["box_top"]), (1, p["box_bot"])])
    line = p["box_hover_line"] if hover else p["box_line"]
    fill = p["box_disabled"] if disabled else "url(#f)"
    mark = p["mark_disabled"] if disabled else p["mark"]
    body = f'<rect x="1.5" y="1.5" width="13" height="13" rx="2.5" fill="{fill}" stroke="{line}"/>\n'
    if checked:
        body += (f'<path d="M4.2 8.3 L6.9 11 L11.8 5.2" fill="none" stroke="{mark}" stroke-width="2" '
                 'stroke-linecap="round" stroke-linejoin="round"/>\n')
    elif partial:
        body += f'<rect x="4.5" y="7" width="7" height="2" rx="1" fill="{mark}"/>\n'
    return svg(16, 16, body, defs)


def radio(p: dict, checked: bool, hover: bool, disabled: bool = False) -> str:
    defs = vgrad("f", [(0, p["box_top"]), (1, p["box_bot"])])
    line = p["box_hover_line"] if hover else p["box_line"]
    fill = p["box_disabled"] if disabled else "url(#f)"
    mark = p["mark_disabled"] if disabled else p["mark"]
    body = f'<circle cx="8" cy="8" r="6.5" fill="{fill}" stroke="{line}"/>\n'
    if checked:
        body += f'<circle cx="8" cy="8" r="3" fill="{mark}"/>\n'
    return svg(16, 16, body, defs)


# Arrow buttons for scroll bars and combo boxes.
CHEVRONS = {
    "up": "M5 9.5 L8 6.5 L11 9.5",
    "down": "M5 6.5 L8 9.5 L11 6.5",
    "left": "M9.5 5 L6.5 8 L9.5 11",
    "right": "M6.5 5 L9.5 8 L6.5 11",
}


def arrow_button(p: dict, direction: str, state: str) -> str:
    fill = p["btn_hover_fill"] if state == "hover" else p["btn_fill"]
    glyph = {"normal": p["glyph"], "hover": p["glyph_hover"], "disabled": p["glyph_disabled"]}[state]
    body = (f'<circle cx="8" cy="8" r="6.5" fill="{fill}" stroke="{p["btn_line"]}"/>\n'
            f'<path d="{CHEVRONS[direction]}" fill="none" stroke="{glyph}" stroke-width="1.8" '
            'stroke-linecap="round" stroke-linejoin="round"/>\n')
    return svg(16, 16, body)


# Spin box triangles.
TRIANGLES = {"up": "M1 6 L4 2 L7 6 Z", "down": "M1 2 L4 6 L7 2 Z"}


def triangle(p: dict, direction: str, state: str) -> str:
    glyph = {"normal": p["glyph"], "hover": p["glyph_hover"], "disabled": p["glyph_disabled"]}[state]
    return svg(8, 8, f'<path d="{TRIANGLES[direction]}" fill="{glyph}"/>\n')


def tab_close(p: dict, hover: bool) -> str:
    fill = p["close_hover_fill"] if hover else p["close_fill"]
    x = p["close_hover_x"] if hover else p["close_x"]
    body = (f'<rect x="1.5" y="1.5" width="13" height="13" rx="3" fill="{fill}" stroke="{p["close_line"]}"/>\n'
            f'<path d="M5.2 5.2 L10.8 10.8 M10.8 5.2 L5.2 10.8" stroke="{x}" stroke-width="2" '
            'stroke-linecap="round"/>\n')
    return svg(16, 16, body)


def branch(p: dict, is_open: bool, hover: bool = False) -> str:
    c = p["branch_hover"] if hover else p["branch"]
    d = "M3.5 5.5 L12.5 5.5 L8 11.5 Z" if is_open else "M5.5 3.5 L11.5 8 L5.5 12.5 Z"
    return svg(16, 16, f'<path d="{d}" fill="{c}"/>\n')


def grip(p: dict, vertical: bool) -> str:
    dots = []
    for i in range(6):
        if vertical:
            dots.append(f'<rect x="{3 + i * 4}" y="2" width="2" height="2" fill="{p["grip"]}"/>')
        else:
            dots.append(f'<rect x="2" y="{3 + i * 4}" width="2" height="2" fill="{p["grip"]}"/>')
    w, h = (28, 6) if vertical else (6, 28)
    return svg(w, h, "\n".join(dots) + "\n")


def images_for(p: dict) -> dict[str, str]:
    out = {"panel/title.svg": panel_title(p)}
    for checked in (False, True):
        base = "checked" if checked else "unchecked"
        out[f"checkbox/{base}.svg"] = check_box(p, checked, False)
        out[f"checkbox/{base}_hover.svg"] = check_box(p, checked, True)
        out[f"checkbox/{base}_disabled.svg"] = check_box(p, checked, False, disabled=True)
        out[f"radiobutton/{base}.svg"] = radio(p, checked, False)
        out[f"radiobutton/{base}_hover.svg"] = radio(p, checked, True)
        out[f"radiobutton/{base}_disabled.svg"] = radio(p, checked, False, disabled=True)
    out["checkbox/indeterminate.svg"] = check_box(p, False, False, partial=True)
    out["checkbox/indeterminate_hover.svg"] = check_box(p, False, True, partial=True)
    for d in CHEVRONS:
        out[f"arrows/{d}.svg"] = arrow_button(p, d, "normal")
        out[f"arrows/{d}_hover.svg"] = arrow_button(p, d, "hover")
        out[f"arrows/{d}_disabled.svg"] = arrow_button(p, d, "disabled")
    for d in TRIANGLES:
        out[f"spinbox/{d}.svg"] = triangle(p, d, "normal")
        out[f"spinbox/{d}_hover.svg"] = triangle(p, d, "hover")
        out[f"spinbox/{d}_disabled.svg"] = triangle(p, d, "disabled")
    out["tabs/close.svg"] = tab_close(p, False)
    out["tabs/close_hover.svg"] = tab_close(p, True)
    out["treeview/branch-closed.svg"] = branch(p, False)
    out["treeview/branch-open.svg"] = branch(p, True)
    out["treeview/branch-closed_hover.svg"] = branch(p, False, True)
    out["treeview/branch-open_hover.svg"] = branch(p, True, True)
    out["toolbar/handle.svg"] = grip(p, False)
    out["toolbar/handle_vertical.svg"] = grip(p, True)
    return out


AERO = {
    "ink": "#1c3f66", "ink_hover": "#0a5fb4", "ink_disabled": "#a5b4c4",
    "box_line": "#8a9bb0", "box_hover_line": "#3c7fb1", "box_disabled_line": "#bcc6d0",
    "branch_line": "#8394a8", "branch_open": "#3f5a75", "branch_hover": "#1ba1e2",
}


def rgrad(gid: str, stops: list[tuple[float, str]], cx: float = 0.5, cy: float = 0.5, r: float = 0.5,
          fx: float | None = None, fy: float | None = None) -> str:
    s = "".join(f'<stop offset="{o:g}" stop-color="{c}"/>' for o, c in stops)
    focus = f' fx="{fx:g}" fy="{fy:g}"' if fx is not None else ""
    return f'<radialGradient id="{gid}" cx="{cx:g}" cy="{cy:g}" r="{r:g}"{focus}>{s}</radialGradient>\n'


def aero_panel_title() -> str:
    defs = vgrad("glass", [(0, "#8fd0f8"), (0.48, "#47a3ea"), (0.5, "#1f7fd6"), (1, "#3197e3")])
    defs += vgrad("shine", [(0, "#ffffff"), (1, "#ffffff")])
    body = (
        '<rect x="0" y="0" width="600" height="80" fill="#1d5c9c"/>\n'
        '<rect x="2" y="2" width="596" height="76" fill="#bfe6ff"/>\n'
        '<rect x="4" y="4" width="592" height="72" fill="url(#glass)"/>\n'
        '<path d="M4 4 H596 V36 C430 30 170 30 4 36 Z" fill="url(#shine)" fill-opacity="0.28"/>\n'
        '<path d="M4 76 C160 58 440 58 596 76 Z" fill="#8fe3ff" fill-opacity="0.35"/>\n'
    )
    return svg(600, 80, body, defs)


def aero_check_box(checked: bool, hover: bool, disabled: bool = False, partial: bool = False) -> str:
    if disabled:
        defs = vgrad("f", [(0, "#f6f7f8"), (1, "#eceff2")])
        line, inner = AERO["box_disabled_line"], None
    elif hover:
        defs = vgrad("f", [(0, "#f2faff"), (1, "#c6e6fb")]) + vgrad("in", [(0, "#b5dcf7"), (1, "#eaf7ff")])
        line, inner = AERO["box_hover_line"], "url(#in)"
    else:
        defs = vgrad("f", [(0, "#ffffff"), (1, "#e3edf6")]) + vgrad("in", [(0, "#d6e2ee"), (1, "#fbfdff")])
        line, inner = AERO["box_line"], "url(#in)"
    body = f'<rect x="1.5" y="1.5" width="13" height="13" rx="2" fill="url(#f)" stroke="{line}"/>\n'
    if inner:
        body += f'<rect x="4" y="4" width="8" height="8" rx="1" fill="{inner}"/>\n'
    if checked:
        mark = AERO["ink_disabled"] if disabled else ("#0a4f9a" if hover else "#1d4f86")
        body += ('<path d="M4.2 8.4 L6.9 11.1 L11.9 4.9" fill="none" stroke="#ffffff" stroke-width="3.4" '
                 'stroke-linecap="round" stroke-linejoin="round" stroke-opacity="0.8"/>\n'
                 f'<path d="M4.2 8.4 L6.9 11.1 L11.9 4.9" fill="none" stroke="{mark}" stroke-width="2" '
                 'stroke-linecap="round" stroke-linejoin="round"/>\n')
    elif partial:
        defs += vgrad("g", [(0, "#c8f5ae"), (0.5, "#7fd85a"), (0.51, "#45b52d"), (1, "#6fd14b")])
        body += '<rect x="4" y="4" width="8" height="8" rx="1" fill="url(#g)" stroke="#3a8f24" stroke-width="0.8"/>\n'
    return svg(16, 16, body, defs)


def aero_radio(checked: bool, hover: bool, disabled: bool = False) -> str:
    if disabled:
        defs = rgrad("f", [(0, "#fbfbfb"), (1, "#eceff2")])
        line = AERO["box_disabled_line"]
    elif hover:
        defs = rgrad("f", [(0, "#f6fcff"), (0.7, "#dcf0fc"), (1, "#b9e0f8")], fx=0.45, fy=0.35)
        line = AERO["box_hover_line"]
    else:
        defs = rgrad("f", [(0, "#ffffff"), (0.7, "#eef4f9"), (1, "#d3e0ec")], fx=0.45, fy=0.35)
        line = AERO["box_line"]
    body = f'<circle cx="8" cy="8" r="6.5" fill="url(#f)" stroke="{line}"/>\n'
    if checked:
        if disabled:
            defs += rgrad("orb", [(0, "#e8edf2"), (1, "#a9b6c3")], fx=0.35, fy=0.3)
        elif hover:
            defs += rgrad("orb", [(0, "#eafcff"), (0.45, "#5fd0ff"), (1, "#0f78d6")], fx=0.35, fy=0.3)
        else:
            defs += rgrad("orb", [(0, "#d9f6ff"), (0.45, "#3fb4f0"), (1, "#0b5fb4")], fx=0.35, fy=0.3)
        body += ('<circle cx="8" cy="8" r="3.8" fill="url(#orb)" stroke="#0a4a8c" stroke-width="0.6" '
                 f'stroke-opacity="{0.25 if disabled else 0.7}"/>\n'
                 '<ellipse cx="7.3" cy="6.4" rx="1.9" ry="1.1" fill="#ffffff" fill-opacity="0.85"/>\n')
    return svg(16, 16, body, defs)


def aero_arrow_button(direction: str, state: str) -> str:
    defs = ""
    body = ""
    if state == "hover":
        defs = vgrad("b", [(0, "#eaf6fd"), (0.5, "#d9f0fc"), (0.51, "#bee6fd"), (1, "#a7d9f5")])
        body = '<rect x="1.5" y="1.5" width="13" height="13" rx="3" fill="url(#b)" stroke="#3c7fb1"/>\n'
    glyph = {"normal": "#3b5f87", "hover": "#0d4785", "disabled": AERO["ink_disabled"]}[state]
    body += (f'<path d="{CHEVRONS[direction]}" fill="none" stroke="{glyph}" stroke-width="1.8" '
             'stroke-linecap="round" stroke-linejoin="round"/>\n')
    return svg(16, 16, body, defs)


def aero_triangle(direction: str, state: str) -> str:
    glyph = {"normal": "#2c5582", "hover": "#0a6fd0", "disabled": AERO["ink_disabled"]}[state]
    return svg(8, 8, f'<path d="{TRIANGLES[direction]}" fill="{glyph}"/>\n')


def aero_tab_close(hover: bool) -> str:
    if hover:
        defs = vgrad("r", [(0, "#f2b7a9"), (0.5, "#e07a68"), (0.51, "#c7432f"), (1, "#da6a4c")])
        body = ('<rect x="1.5" y="1.5" width="13" height="13" rx="3" fill="url(#r)" stroke="#8a2a1c"/>\n'
                '<path d="M5.2 5.2 L10.8 10.8 M10.8 5.2 L5.2 10.8" stroke="#6a1a10" stroke-width="2.6" '
                'stroke-linecap="round" stroke-opacity="0.45"/>\n'
                '<path d="M5.2 5.2 L10.8 10.8 M10.8 5.2 L5.2 10.8" stroke="#ffffff" stroke-width="1.8" '
                'stroke-linecap="round"/>\n')
        return svg(16, 16, body, defs)
    body = ('<path d="M5.2 5.2 L10.8 10.8 M10.8 5.2 L5.2 10.8" stroke="#4a6a8c" stroke-width="1.8" '
            'stroke-linecap="round"/>\n')
    return svg(16, 16, body)


def aero_branch(is_open: bool, hover: bool = False) -> str:
    if is_open:
        fill = AERO["branch_hover"] if hover else AERO["branch_open"]
        return svg(16, 16, f'<path d="M11.5 5 L11.5 11.5 L5 11.5 Z" fill="{fill}" stroke="{fill}" '
                           'stroke-linejoin="round"/>\n')
    line = AERO["branch_hover"] if hover else AERO["branch_line"]
    fill = "#e2f5ff" if hover else "#ffffff"
    return svg(16, 16, f'<path d="M6 4 L10.5 8 L6 12 Z" fill="{fill}" stroke="{line}" stroke-linejoin="round"/>\n')


def aero_grip(vertical: bool) -> str:
    dots = []
    for i in range(6):
        x, y = (3 + i * 4, 2) if vertical else (2, 3 + i * 4)
        dots.append(f'<rect x="{x + 1}" y="{y + 1}" width="2" height="2" fill="#ffffff"/>')
        dots.append(f'<rect x="{x}" y="{y}" width="2" height="2" fill="#7f9bbb"/>')
    w, h = (28, 6) if vertical else (6, 28)
    return svg(w, h, "\n".join(dots) + "\n")


def aero_welcome() -> str:
    # The style sheet shows it unscaled in the bottom right corner and fills above it with its top color.
    defs = vgrad("sky", [(0, "#6cc0f4"), (0.5, "#8fd2f8"), (0.7, "#c9ecfd"), (0.86, "#f2fbff"), (1, "#f7fdff")])
    defs += vgrad("hill", [(0, "#c3f07d"), (0.4, "#7fcf3c"), (1, "#3f9a24")])
    defs += vgrad("hill2", [(0, "#a8e66a"), (1, "#5fb330")])
    defs += rgrad("bubble", [(0, "#ffffff"), (0.55, "#e6f7ff"), (0.85, "#a9dcfb"), (1, "#ffffff")],
                  fx=0.38, fy=0.32)
    defs += ('<radialGradient id="sun" cx="0.5" cy="0.5" r="0.5"><stop offset="0" stop-color="#ffffff" '
             'stop-opacity="0.9"/><stop offset="0.3" stop-color="#ffffff" stop-opacity="0.45"/>'
             '<stop offset="1" stop-color="#ffffff" stop-opacity="0"/></radialGradient>\n')
    body = [
        '<rect x="0" y="0" width="2400" height="1350" fill="url(#sky)"/>',
        '<circle cx="2220" cy="560" r="520" fill="url(#sun)"/>',
        '<path d="M-50 820 C500 690 1100 900 1700 730 C2050 630 2250 660 2450 610 L2450 660 '
        'C2250 710 2050 690 1700 790 C1100 960 500 750 -50 880 Z" fill="#ffffff" fill-opacity="0.35"/>',
        '<path d="M-50 920 C600 810 1200 1030 1800 840 C2100 760 2300 790 2450 750 L2450 780 '
        'C2300 820 2100 795 1800 875 C1200 1060 600 845 -50 960 Z" fill="#ffffff" fill-opacity="0.25"/>',
        '<path d="M-50 1350 L-50 1180 C500 1120 1000 1130 1500 1190 C1900 1235 2150 1200 2450 1140 L2450 1350 Z" '
        'fill="url(#hill2)"/>',
        '<path d="M-50 1350 L-50 1240 C600 1190 1100 1220 1650 1265 C2000 1295 2250 1280 2450 1240 L2450 1350 Z" '
        'fill="url(#hill)"/>',
        '<path d="M-50 1240 C600 1190 1100 1220 1650 1265 C2000 1295 2250 1280 2450 1240 L2450 1255 '
        'C2250 1295 2000 1310 1650 1279 C1100 1234 600 1204 -50 1253 Z" fill="#ffffff" fill-opacity="0.45"/>',
    ]
    for cx, cy, r in [(2180, 990, 70), (2070, 910, 34), (2290, 850, 46), (1980, 1050, 22), (2330, 1040, 26),
                      (2130, 770, 18), (2250, 680, 12), (2020, 1150, 40), (2360, 1170, 18), (1890, 960, 14)]:
        body.append(f'<circle cx="{cx}" cy="{cy}" r="{r}" fill="url(#bubble)" fill-opacity="0.55" '
                    'stroke="#ffffff" stroke-opacity="0.9" stroke-width="1.5"/>')
        body.append(f'<ellipse cx="{cx - r * 0.32:g}" cy="{cy - r * 0.42:g}" rx="{r * 0.34:g}" ry="{r * 0.18:g}" '
                    'fill="#ffffff" fill-opacity="0.9"/>')
    return svg(2400, 1350, "\n".join(body) + "\n", defs)


def aero_images() -> dict[str, str]:
    out = {"panel/title.svg": aero_panel_title(), "background/welcome.svg": aero_welcome()}
    for checked in (False, True):
        base = "checked" if checked else "unchecked"
        out[f"checkbox/{base}.svg"] = aero_check_box(checked, False)
        out[f"checkbox/{base}_hover.svg"] = aero_check_box(checked, True)
        out[f"checkbox/{base}_disabled.svg"] = aero_check_box(checked, False, disabled=True)
        out[f"radiobutton/{base}.svg"] = aero_radio(checked, False)
        out[f"radiobutton/{base}_hover.svg"] = aero_radio(checked, True)
        out[f"radiobutton/{base}_disabled.svg"] = aero_radio(checked, False, disabled=True)
    out["checkbox/indeterminate.svg"] = aero_check_box(False, False, partial=True)
    out["checkbox/indeterminate_hover.svg"] = aero_check_box(False, True, partial=True)
    for d in CHEVRONS:
        out[f"arrows/{d}.svg"] = aero_arrow_button(d, "normal")
        out[f"arrows/{d}_hover.svg"] = aero_arrow_button(d, "hover")
        out[f"arrows/{d}_disabled.svg"] = aero_arrow_button(d, "disabled")
    for d in TRIANGLES:
        out[f"spinbox/{d}.svg"] = aero_triangle(d, "normal")
        out[f"spinbox/{d}_hover.svg"] = aero_triangle(d, "hover")
        out[f"spinbox/{d}_disabled.svg"] = aero_triangle(d, "disabled")
    out["tabs/close.svg"] = aero_tab_close(False)
    out["tabs/close_hover.svg"] = aero_tab_close(True)
    out["treeview/branch-closed.svg"] = aero_branch(False)
    out["treeview/branch-open.svg"] = aero_branch(True)
    out["treeview/branch-closed_hover.svg"] = aero_branch(False, True)
    out["treeview/branch-open_hover.svg"] = aero_branch(True, True)
    out["toolbar/handle.svg"] = aero_grip(False)
    out["toolbar/handle_vertical.svg"] = aero_grip(True)
    return out


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--check", action="store_true", help="only compare with the files on disk")
    args = parser.parse_args()
    stale = []
    styles = {style: images_for(palette) for style, palette in PALETTES.items()}
    styles["Aero"] = aero_images()
    for style, images in styles.items():
        for rel, text in images.items():
            path = STYLES / style / rel
            data = text.encode("utf-8")
            if path.is_file() and path.read_bytes() == data:
                continue
            stale.append(path)
            if not args.check:
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_bytes(data)
    if args.check:
        for path in stale:
            print(f"out of date: {path.relative_to(ROOT)}")
        return 1 if stale else 0
    print(f"{len(stale)} file(s) written")
    return 0


if __name__ == "__main__":
    sys.exit(main())
