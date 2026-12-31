#!/usr/bin/env python3
"""Exporte l’étude OGRE en PDF. Dépendance facultative : reportlab."""
import argparse
import re
from html import escape
from html.parser import HTMLParser
from pathlib import Path
from xml.sax.saxutils import quoteattr

from reportlab.lib import colors
from reportlab.lib.pagesizes import A4
from reportlab.lib.styles import ParagraphStyle
from reportlab.lib.units import mm
from reportlab.pdfbase import pdfmetrics
from reportlab.pdfbase.ttfonts import TTFont
from reportlab.platypus import SimpleDocTemplate, Paragraph, Spacer, Table, TableStyle, PageBreak

from build import SOURCE, CAT, PAGES, REFS, BY_ID, ref_url

CHAPTERS = ("ogre-overview", "ogre-code", "ogre-optics", "decisions")
INK = colors.HexColor("#183047")
MUTED = colors.HexColor("#4f6576")
ACCENT = colors.HexColor("#007980")
PALE = colors.HexColor("#edf5f5")
LINE = colors.HexColor("#cddadb")


class Blocks(HTMLParser):
    """Lit les paragraphes et tableaux des quatre chapitres de l’étude."""

    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.blocks = []
        self.block = self.table = self.row = self.cell = None
        self.kind = None
        self.links = []
        self.used = set()

    def handle_starttag(self, tag, attrs):
        attrs = dict(attrs)
        if tag == "table":
            self.table = []
        elif tag == "tr":
            self.row = []
        elif tag in ("td", "th"):
            self.cell = []
        elif tag in ("p", "h2", "h3") and self.table is None:
            self.kind = "lead" if attrs.get("class") == "lead" else tag
            self.block = []
        elif tag == "a":
            href = attrs.get("href", "")
            active = href.startswith(("https://", "http://"))
            self.links.append(active)
            if active:
                self.append("<link color='#007980' href=" + quoteattr(href) + ">")
        elif tag == "br":
            self.append("<br/>")

    def handle_endtag(self, tag):
        if tag == "a" and self.links:
            if self.links.pop():
                self.append("</link>")
        elif tag in ("td", "th") and self.cell is not None:
            self.row.append(("".join(self.cell), tag == "th"))
            self.cell = None
        elif tag == "tr" and self.row is not None:
            self.table.append(self.row)
            self.row = None
        elif tag == "table" and self.table is not None:
            self.blocks.append(("table", self.table))
            self.table = None
        elif tag in ("p", "h2", "h3") and self.block is not None:
            self.blocks.append((self.kind, "".join(self.block)))
            self.block = self.kind = None

    def append(self, text):
        if self.cell is not None:
            self.cell.append(text)
        elif self.block is not None:
            self.block.append(text)

    def handle_data(self, data):
        def link(match):
            key = match.group(1)
            self.used.add(key)
            return "<link color='#007980' href=" + quoteattr(ref_url(BY_ID[key])) + ">[" + key + "]</link>"

        self.append(re.sub(r"\[\[([A-Z][0-9]+)\]\]", link, escape(data)))


def register_fonts():
    import reportlab
    directory = Path(reportlab.__file__).parent / "fonts"
    for name, file in (("Warp", "Vera.ttf"), ("WarpBold", "VeraBd.ttf")):
        pdfmetrics.registerFont(TTFont(name, str(directory / file)))
    pdfmetrics.registerFontFamily("Warp", normal="Warp", bold="WarpBold",
                                 italic="Warp", boldItalic="WarpBold")


def styles():
    base = dict(fontName="Warp", fontSize=9.6, leading=13.8, textColor=INK, spaceAfter=5)
    return {
        "p": ParagraphStyle("Body", **base),
        "lead": ParagraphStyle("Lead", **dict(base, fontSize=10.5, leading=15, textColor=MUTED)),
        "h2": ParagraphStyle("Heading", **dict(base, fontName="WarpBold", fontSize=14,
                                                leading=17, spaceBefore=9, keepWithNext=True)),
        "h3": ParagraphStyle("Subheading", **dict(base, fontName="WarpBold", fontSize=11,
                                                   leading=16, spaceBefore=9, keepWithNext=True)),
        "title": ParagraphStyle("Title", **dict(base, fontName="WarpBold", fontSize=25,
                                                leading=31, textColor=ACCENT, spaceAfter=15,
                                                keepWithNext=True)),
        "cell": ParagraphStyle("Cell", **dict(base, fontSize=8.2, leading=12, spaceAfter=0)),
        "headcell": ParagraphStyle("HeadCell", **dict(base, fontName="WarpBold", fontSize=8.2,
                                                       leading=12, spaceAfter=0)),
        "ref": ParagraphStyle("Ref", **dict(base, fontSize=8.4, leading=12, spaceAfter=7)),
    }


def decorate(canvas, doc):
    width, height = A4
    canvas.saveState()
    canvas.setStrokeColor(LINE)
    canvas.line(18*mm, height-15*mm, width-18*mm, height-15*mm)
    canvas.setFont("Warp", 8)
    canvas.setFillColor(MUTED)
    canvas.drawString(18*mm, height-12*mm, "WARP   /   Étude technique")
    canvas.drawRightString(width-18*mm, height-12*mm, CAT["version"])
    canvas.line(18*mm, 15*mm, width-18*mm, 15*mm)
    canvas.drawString(18*mm, 10*mm, "Manuel WARP")
    canvas.drawRightString(width-18*mm, 10*mm, str(doc.page))
    canvas.restoreState()


def make_pdf(destination):
    register_fonts()
    st = styles()
    titles = {name: title for name, title, _ in PAGES}
    doc = SimpleDocTemplate(str(destination), pagesize=A4, leftMargin=18*mm,
                            rightMargin=18*mm, topMargin=22*mm, bottomMargin=22*mm,
                            title="OGRE et les pistes pour WARP", author="Manuel WARP")
    story = [Paragraph("OGRE et les pistes pour WARP", st["title"]),
             Paragraph("Étude technique · " + CAT["version"] + " · " + CAT["date"], st["lead"]),
             Spacer(1, 4*mm)]
    used = set()
    for index, name in enumerate(CHAPTERS):
        if index:
            story.append(PageBreak())
        story.append(Paragraph(titles[name], st["h2"]))
        parser = Blocks()
        parser.feed((SOURCE / "pages" / (name + ".html")).read_text(encoding="utf-8"))
        used.update(parser.used)
        for kind, body in parser.blocks:
            if kind != "table":
                if body:
                    story.append(Paragraph(body, st[kind]))
                continue
            rows = [[Paragraph(value, st["headcell" if head else "cell"])
                     for value, head in row] for row in body]
            count = len(rows[0])
            widths = [doc.width / count] * count
            if count == 3:
                widths = [doc.width*.12, doc.width*.26, doc.width*.62]
            table = Table(rows, colWidths=widths, repeatRows=1, hAlign="LEFT")
            table.setStyle(TableStyle([
                ("BACKGROUND", (0, 0), (-1, 0), PALE),
                ("GRID", (0, 0), (-1, -1), .4, LINE),
                ("VALIGN", (0, 0), (-1, -1), "TOP"),
                ("LEFTPADDING", (0, 0), (-1, -1), 6),
                ("RIGHTPADDING", (0, 0), (-1, -1), 6),
                ("TOPPADDING", (0, 0), (-1, -1), 5),
                ("BOTTOMPADDING", (0, 0), (-1, -1), 5),
            ]))
            story.extend([table, Spacer(1, 3*mm)])
    story.extend([PageBreak(), Paragraph("Références", st["title"])])
    for ref in REFS:
        if ref["id"] not in used:
            continue
        title = escape("[" + ref["id"] + "] " + ref["title"])
        link = "<link color='#007980' href=" + quoteattr(ref_url(ref)) + ">" + title + "</link>"
        story.append(Paragraph(link + "<br/>" + escape(ref["note"]), st["ref"]))
    doc.build(story, onFirstPage=decorate, onLaterPages=decorate)


if __name__ == "__main__":
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    make_pdf(args.output)
