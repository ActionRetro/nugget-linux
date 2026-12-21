# NugWrite

A word processor for Nugget Linux, on the desktop's SDK (`userland/nugapp`):
one source for the Plus, the Lisa and the 68030/68040 Macs (the SE/30, the
Color Classic). Its window is laid out as LibreOffice Writer's: a toolbar
(the paragraph's style, the font, its size; bold, italic, underline; the
four alignments; bullets, numbers, the indent), a ruler with the
paragraph's indent markers to drag, the pages as they print, a scroll bar
and a status line (the page, the words).

## Formats

| Format | Read | Written |
|---|---|---|
| Word (.docx) | yes | yes |
| Word 97-2003 (.doc) | yes (Word 6/95: the text) | yes |
| OpenDocument (.odt) | yes | yes |
| Rich Text (.rtf) | yes | yes |
| Web page (.html) | yes | yes |
| Plain text (.txt, UTF-8 or Windows-1252) | yes | yes |
| Windows Write (.wri) | the text | no |

What's kept: fonts (by name; shown in the nearest of Times, Helvetica,
Courier and New Century Schoolbook), sizes, bold, italic, underline,
strikethrough, superscript and subscript, colors; the paragraph's style
(Normal, Title, Subtitle, Heading 1-3, Quote, Code: other styles are
read as Normal with their looks kept), alignment, indents, spacing, line
spacing, tab stops, page breaks, bullets and numbers by level; the page's
size and margins; the default header and footer (one paragraph each,
with page numbers).

What isn't yet: pictures, tables as tables (a table's rows are read as
paragraphs, its cells apart at tabs stopped at the columns), footnotes,
comments, tracked changes (the document as it stands is read), text
boxes, several sections. Characters outside Windows-1252 become `?`.
The .doc writer leaves out headers and footers.

All six writers' output was checked with LibreOffice 25 (each opened and
drawn); the readers with files LibreOffice and pandoc wrote.

## The parts

- `nw.h`: what they share. Text is a byte a character, Windows-1252.
- `heap.c`: memory -- arenas from mmap, boundary tags (no malloc: uClibc's
  brings stdio, and gives each block an mmap of its own); the growing
  buffer; text's encodings.
- `zip.c`: inflate (puff's way: small), zips read, zips written stored.
- `xml.c`: XML pulled a piece at a time.
- `doc.c`: the document -- paragraphs of runs; the edits; copies.
- `fonts.c`: the faces, inflated the first time they're used.
- `layout.c`: lines and pages.
- `render.c`: the pages drawn into a 1-bit picture.
- `fmt.c` (text, HTML, Write), `rtf.c`, `docx.c`, `odt.c`, `doc97.c`
  (.doc read: OLE2, the piece table, CHPX and PAPX pages, the stylesheet,
  the lists), `doc97w.c` (.doc written).
- `app.c` (events, edits, undo, the clipboard, menus), `view.c` (the
  window), `dlg.c` (dialogs), `files.c` (Unix folders, and Mac disks
  through the desktop's disk helper).
- `host/nwtest.c`: the document parts on a Mac or PC: a file read,
  listed (`-d`), a page drawn to a PBM (`-p N out.pbm`), written again
  (`-o out.odt`), random edits checked (`-f N`).

## Building

`./make-writer.sh` (the macplus-build container; Python with Pillow on the
host for the fonts): `build/NugWrite` (68000), `build/NugWrite-030` and
`build/nwtest`. `make-floppy.sh`, `lisa/make-lisa.sh` and
`mac030/make-mac030.sh` take it from `build/` (build it first).

The fonts are X11's Adobe 75-dpi bitmap fonts (freely redistributable
under Adobe's notice), from MacPorts' copies if they're installed, else
font-adobe-75dpi's sources, fetched. `mkfonts.py` makes each face a
deflated blob in `build/*/nwfonts.h`: never committed. The 68000's set is
Times, Helvetica and Courier, roman, bold, italic and both, at 10, 12, 14
and 18 (106 KB; bigger sizes drawn doubled).

The 68030's set adds New Century Schoolbook, 8 and 24, and eight outline
families from github.com/Scosh/fonts (`fonts.txt`), drawn as bitmaps by
FreeType's monochrome hinting at 8-24 pixels: Lora, EB Garamond, PT Serif,
Open Sans, Roboto, PT Sans, DejaVu Sans and Hack (699 KB in all). Only
fonts without Reserved Font Names were taken (under the OFL a bitmap made
from a font is a Modified Version, which mustn't keep a reserved name):
not Lato, Merriweather, Karla, Montserrat, Courier Prime or Source Code
Pro. Their licenses go in the image, `/usr/share/nugwrite/licenses`. A
document's font is shown in the family of its name, or the nearest
of Times, Helvetica and Courier. `SMALL_FONTS=`, `BIG_FONTS=` and
`OUTLINE_SIZES=` change the sets.

## Keys

The Plus's keyboard has no arrows: Option with I, J, K and L moves up,
left, down and right, Option-U and Option-O to the line's start and end
(with Shift, selecting). Command-B, I, U; Command-L, E, R, J align;
Command-0 Normal, 1-3 the headings; Command-K a page break; Shift-Return
a line break; Tab at a list item's start indents it, Shift-Tab back.
