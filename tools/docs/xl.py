"""Common look of all workbooks."""
from openpyxl import Workbook
from openpyxl.formatting.rule import CellIsRule, FormulaRule
from openpyxl.styles import Alignment, Border, Font, PatternFill, Side
from openpyxl.utils import get_column_letter as L

INK, HEAD, GRID = "1F2937", "1F3A5F", "D5D9E0"
FILL = {k: PatternFill("solid", bgColor=c, fgColor=c) for k, c in dict(good="D7F0DB", warn="FDEFC8", bad="F9D6D5", grey="ECEEF1", input="FFF9DB", sec="E3EAF3").items()}
THIN = Side(style="thin", color=GRID)
BOX = Border(left=THIN, right=THIN, top=THIN, bottom=THIN)
REV, DATE = "A1", "2026-12-29"


def book():
    wb = Workbook()
    wb.remove(wb.active)
    return wb


def sheet(wb, name, title, note="", widths=(), landscape=True):
    ws = wb.create_sheet(name)
    ws["A1"], ws["A2"] = title, note
    ws["A1"].font = Font(name="Calibri", size=15, bold=True, color=HEAD)
    ws["A2"].font = Font(name="Calibri", size=10, color="5B6472")
    ws["A3"] = f"Automotive TCU   Revision {REV}   {DATE}"
    ws["A3"].font = Font(name="Calibri", size=9, color="5B6472")
    for i, w in enumerate(widths, 1):
        ws.column_dimensions[L(i)].width = w
    ws.sheet_view.showGridLines = False
    ws.page_setup.orientation = "landscape" if landscape else "portrait"
    ws.page_setup.paperSize = 8 if len(widths) > 12 else 9
    ws.page_setup.fitToWidth, ws.page_setup.fitToHeight = 1, 0
    ws.sheet_properties.pageSetUpPr.fitToPage = True
    ws.oddFooter.left.text, ws.oddFooter.right.text = title, "Page &P of &N"
    return ws


def header(ws, row, names):
    for i, n in enumerate(names, 1):
        c = ws.cell(row, i, n)
        c.font = Font(name="Calibri", size=10, bold=True, color="FFFFFF")
        c.fill = PatternFill("solid", fgColor=HEAD)
        c.alignment = Alignment(wrap_text=True, vertical="center")
        c.border = BOX
    ws.freeze_panes = ws.cell(row + 1, 3)
    ws.print_title_rows = f"{row}:{row}"


def row(ws, r, vals, bold=False, fill=None, center=()):
    lines = 1
    for i, v in enumerate(vals, 1):
        c = ws.cell(r, i, v)
        c.font = Font(name="Calibri", size=10, bold=bold, color=INK)
        c.alignment = Alignment(wrap_text=True, vertical="top", horizontal="center" if i in center else None)
        c.border = BOX
        if fill:
            c.fill = FILL[fill]
        if isinstance(v, str) and not v.startswith("="):
            w = max(4, (ws.column_dimensions[L(i)].width or 10) * 1.08)
            lines = max(lines, sum(-(-max(1, len(p)) // int(w)) for p in v.split("\n")))
    ws.row_dimensions[r].height = 13.6 * lines + 3


def section(ws, r, text, cols):
    row(ws, r, [text] + [""] * (cols - 1), True, "sec")
    ws.merge_cells(start_row=r, start_column=1, end_row=r, end_column=cols)
    ws.row_dimensions[r].height = 18


def status_colours(ws, rng, good=(), warn=(), bad=(), grey=()):
    for k, words in dict(good=good, warn=warn, bad=bad, grey=grey).items():
        for w in words:
            ws.conditional_formatting.add(rng, CellIsRule(operator="equal", formula=[f'"{w}"'], fill=FILL[k]))


__all__ = ["book", "sheet", "header", "row", "section", "status_colours", "FILL", "FormulaRule", "L", "Font", "Alignment", "BOX"]
