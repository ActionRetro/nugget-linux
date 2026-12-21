#!/usr/bin/env python3
"""NugWrite's example documents, for the disks: mkexamples.py OUTDIR

Each is written as a flat OpenDocument (.fodt, XML) and made an .odt by
LibreOffice (soffice --convert-to odt), so the examples are as LibreOffice
writes them, not as NugWrite does. Without LibreOffice: none are made.

  A Letter.odt        a business letter: right-aligned address, the date,
                      paragraphs, a signature
  Nugget Report.odt   a report: title, headings, bullets and numbers by
                      level, a table, a quotation, a page break
  Formatting.odt      the looks: each font, sizes, bold, italic, underline,
                      strikethrough, super- and subscripts, colors, the
                      alignments, indents, spacing
  Long Story.odt      many pages: the header and footer, page numbers
"""
import os
import shutil
import subprocess
import sys
import tempfile

NS = ('xmlns:office="urn:oasis:names:tc:opendocument:xmlns:office:1.0" '
      'xmlns:style="urn:oasis:names:tc:opendocument:xmlns:style:1.0" '
      'xmlns:text="urn:oasis:names:tc:opendocument:xmlns:text:1.0" '
      'xmlns:table="urn:oasis:names:tc:opendocument:xmlns:table:1.0" '
      'xmlns:fo="urn:oasis:names:tc:opendocument:xmlns:xsl-fo-compatible:1.0" '
      'xmlns:svg="urn:oasis:names:tc:opendocument:xmlns:svg-compatible:1.0" '
      'office:version="1.3" office:mimetype="application/vnd.oasis.opendocument.text"')

FONTS = ['Liberation Serif', 'Liberation Sans', 'Liberation Mono', 'Lora', 'EB Garamond',
         'PT Serif', 'Open Sans', 'Roboto', 'PT Sans', 'DejaVu Sans', 'Hack']


def esc(s):
    return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')


def doc(body, auto='', header='', footer='', margins='2.54cm'):
    ff = ''.join('<style:font-face style:name="%s" svg:font-family="&apos;%s&apos;"/>' % (f, f)
                 for f in FONTS)
    hf = ''
    if header:
        hf += '<style:header><text:p text:style-name="Header">%s</text:p></style:header>' % header
    if footer:
        hf += '<style:footer><text:p text:style-name="Footer">%s</text:p></style:footer>' % footer
    return f'''<?xml version="1.0" encoding="UTF-8"?>
<office:document {NS}>
<office:font-face-decls>{ff}</office:font-face-decls>
<office:styles>
<style:default-style style:family="paragraph"><style:text-properties style:font-name="Liberation Serif" fo:font-size="12pt"/></style:default-style>
<style:style style:name="Standard" style:family="paragraph"><style:paragraph-properties fo:margin-bottom="0.2cm"/></style:style>
<style:style style:name="Title" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:text-align="center" fo:margin-bottom="0.3cm"/><style:text-properties style:font-name="Liberation Sans" fo:font-size="26pt" fo:font-weight="bold"/></style:style>
<style:style style:name="Subtitle" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:text-align="center" fo:margin-bottom="0.4cm"/><style:text-properties style:font-name="Liberation Sans" fo:font-size="16pt"/></style:style>
<style:style style:name="Heading_20_1" style:display-name="Heading 1" style:family="paragraph" style:parent-style-name="Standard" style:default-outline-level="1"><style:paragraph-properties fo:margin-top="0.6cm" fo:margin-bottom="0.2cm" fo:keep-with-next="always"/><style:text-properties style:font-name="Liberation Sans" fo:font-size="18pt" fo:font-weight="bold"/></style:style>
<style:style style:name="Heading_20_2" style:display-name="Heading 2" style:family="paragraph" style:parent-style-name="Standard" style:default-outline-level="2"><style:paragraph-properties fo:margin-top="0.4cm" fo:margin-bottom="0.2cm" fo:keep-with-next="always"/><style:text-properties style:font-name="Liberation Sans" fo:font-size="14pt" fo:font-weight="bold"/></style:style>
<style:style style:name="Quotations" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:margin-left="1cm" fo:margin-right="1cm"/><style:text-properties fo:font-style="italic"/></style:style>
<style:style style:name="Header" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:text-align="center"/><style:text-properties fo:font-size="10pt"/></style:style>
<style:style style:name="Footer" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:text-align="center"/><style:text-properties fo:font-size="10pt"/></style:style>
</office:styles>
<office:automatic-styles>
<style:page-layout style:name="pm1"><style:page-layout-properties fo:page-width="21.59cm" fo:page-height="27.94cm" fo:margin-top="{margins}" fo:margin-bottom="{margins}" fo:margin-left="{margins}" fo:margin-right="{margins}"/></style:page-layout>
<style:style style:name="Right" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:text-align="end"/></style:style>
<style:style style:name="Center" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:text-align="center"/></style:style>
<style:style style:name="Justify" style:family="paragraph" style:parent-style-name="Standard"><style:paragraph-properties fo:text-align="justify"/></style:style>
<style:style style:name="Break" style:family="paragraph" style:parent-style-name="Heading_20_1"><style:paragraph-properties fo:break-before="page"/></style:style>
<style:style style:name="B" style:family="text"><style:text-properties fo:font-weight="bold"/></style:style>
<style:style style:name="I" style:family="text"><style:text-properties fo:font-style="italic"/></style:style>
<style:style style:name="U" style:family="text"><style:text-properties style:text-underline-style="solid" style:text-underline-width="auto" style:text-underline-color="font-color"/></style:style>
<style:style style:name="S" style:family="text"><style:text-properties style:text-line-through-style="solid"/></style:style>
<style:style style:name="Sup" style:family="text"><style:text-properties style:text-position="super 58%"/></style:style>
<style:style style:name="Sub" style:family="text"><style:text-properties style:text-position="sub 58%"/></style:style>
<style:style style:name="Red" style:family="text"><style:text-properties fo:color="#c9211e"/></style:style>
<style:style style:name="Blue" style:family="text"><style:text-properties fo:color="#2a6099"/></style:style>
<style:style style:name="Green" style:family="text"><style:text-properties fo:color="#3faf46"/></style:style>
<style:style style:name="Mono" style:family="text"><style:text-properties style:font-name="Liberation Mono"/></style:style>
<text:list-style style:name="LB"><text:list-level-style-bullet text:level="1" text:bullet-char="•"><style:list-level-properties text:list-level-position-and-space-mode="label-alignment"><style:list-level-label-alignment text:label-followed-by="listtab" text:list-tab-stop-position="1.27cm" fo:text-indent="-0.635cm" fo:margin-left="1.27cm"/></style:list-level-properties></text:list-level-style-bullet><text:list-level-style-bullet text:level="2" text:bullet-char="◦"><style:list-level-properties text:list-level-position-and-space-mode="label-alignment"><style:list-level-label-alignment text:label-followed-by="listtab" text:list-tab-stop-position="1.905cm" fo:text-indent="-0.635cm" fo:margin-left="1.905cm"/></style:list-level-properties></text:list-level-style-bullet></text:list-style>
<text:list-style style:name="LN"><text:list-level-style-number text:level="1" style:num-suffix="." style:num-format="1"><style:list-level-properties text:list-level-position-and-space-mode="label-alignment"><style:list-level-label-alignment text:label-followed-by="listtab" text:list-tab-stop-position="1.27cm" fo:text-indent="-0.635cm" fo:margin-left="1.27cm"/></style:list-level-properties></text:list-level-style-number><text:list-level-style-number text:level="2" style:num-suffix="." style:num-format="a"><style:list-level-properties text:list-level-position-and-space-mode="label-alignment"><style:list-level-label-alignment text:label-followed-by="listtab" text:list-tab-stop-position="1.905cm" fo:text-indent="-0.635cm" fo:margin-left="1.905cm"/></style:list-level-properties></text:list-level-style-number></text:list-style>
{auto}
</office:automatic-styles>
<office:master-styles><style:master-page style:name="Standard" style:page-layout-name="pm1">{hf}</style:master-page></office:master-styles>
<office:body><office:text>
{body}
</office:text></office:body></office:document>
'''


def p(text, style='Standard'):
    return '<text:p text:style-name="%s">%s</text:p>' % (style, text)


def h(text, level=1, style=None):
    return '<text:h text:style-name="%s" text:outline-level="%d">%s</text:h>' % (
        style or 'Heading_20_%d' % level, level, text)


def span(text, style):
    return '<text:span text:style-name="%s">%s</text:span>' % (style, text)


def items(lst, style=None):
    """a list; a list in it, the item before's sub-list (its next level)"""
    out = '<text:list%s>' % (' text:style-name="%s"' % style if style else '')
    i = 0
    while i < len(lst):
        inner = ''
        if i + 1 < len(lst) and isinstance(lst[i + 1], list):
            inner = items(lst[i + 1])
        out += '<text:list-item>%s%s</text:list-item>' % (p(lst[i]), inner)
        i += 2 if inner else 1
    return out + '</text:list>'


def letter():
    body = [
        p('Nugget Computing Co.', 'Right'),
        p('1 Floppy Lane', 'Right'),
        p('Cupertino, CA 95014', 'Right'),
        p(''),
        p('December 20, 2026'),
        p(''),
        p('Dear Reader,'),
        p('Thank you for trying NugWrite, a word processor for Nugget Linux. This letter was '
          'written in LibreOffice and saved as an OpenDocument file, the format LibreOffice uses '
          'itself. NugWrite opens it as it is: the address set to the right, the date, and these '
          'paragraphs, each with its spacing.'),
        p('Try changing a word, making something ' + span('bold', 'B') + ' or ' + span('italic', 'I') +
          ', and saving it again, as an .odt, a Word document or Rich Text. LibreOffice and Word will '
          'open what you save.'),
        p('With best wishes,'),
        p(''),
        p(''),
        p(span('The Nugget Team', 'I')),
    ]
    return doc(''.join(body))


def report():
    body = [
        p('The Nugget Report', 'Title'),
        p('Nugget Linux on classic Macintosh computers', 'Subtitle'),
        h('Introduction'),
        p('Nugget Linux runs on the Macintosh Plus, the Lisa, the SE/30 and the Color Classic. This '
          'report shows the parts of a document NugWrite reads: headings, lists, a table, a quotation '
          'and a page break.', 'Justify'),
        h('The machines', 2),
        items(['Macintosh Plus: a 68000 at 8 MHz, 4 MB', 'Lisa 2/10: a 68000 at 5 MHz, 2 MB',
               'Macintosh SE/30: a 68030 at 16 MHz', ['128 MB of memory', 'a BlueSCSI for its disk'],
               'Color Classic: a 68040 at 43 MHz, 132 MB'], 'LB'),
        h('Getting started', 2),
        items(['Write the disk image to a BlueSCSI card', 'Start the Mac',
               ['Wait for the desktop', 'Open the Apps menu'], 'Open NugWrite'], 'LN'),
        h('A table', 2),
        '<table:table table:name="Machines"><table:table-column table:number-columns-repeated="3"/>' +
        ''.join('<table:table-row>%s</table:table-row>' % ''.join(
            '<table:table-cell office:value-type="string">%s</table:table-cell>' % p(c) for c in row)
            for row in [['Machine', 'Processor', 'Memory'], ['Plus', '68000', '4 MB'],
                        ['SE/30', '68030', '128 MB'], ['Color Classic', '68040', '132 MB']]) +
        '</table:table>',
        h('A quotation', 2),
        p('“Real artists ship.” And then they port Linux to them.', 'Quotations'),
        h('Appendix', 1, 'Break'),
        p('This heading starts a new page: its paragraph style breaks the page before it.'),
    ]
    return doc(''.join(body))


def formatting():
    body = [p('Formatting', 'Title')]
    body.append(h('Fonts'))
    for f in FONTS:
        body.append('<text:p text:style-name="F_%s">%s: The quick brown fox jumps over the lazy dog. '
                    '0123456789</text:p>' % (f.replace(' ', '_'), f))
    body.append(h('Sizes'))
    for s in (8, 10, 12, 14, 18, 24, 36):
        body.append('<text:p text:style-name="Z%d">%d point</text:p>' % (s, s))
    body.append(h('Styles of text'))
    body.append(p('Plain, ' + span('bold', 'B') + ', ' + span('italic', 'I') + ', ' +
                  span('underlined', 'U') + ', ' + span('struck through', 'S') + ', E = mc' +
                  span('2', 'Sup') + ', H' + span('2', 'Sub') + 'O, and ' + span('monospaced code', 'Mono') + '.'))
    body.append(p('In color: ' + span('red', 'Red') + ', ' + span('blue', 'Blue') + ' and ' +
                  span('green', 'Green') + ' (in black and white on the Plus).'))
    body.append(p('Typography: “curly quotes”, ‘single ones’, an em dash — an en dash – an ellipsis… '
                  'and accents: café, naïve, Zürich, señor, façade, Ærø.'))
    body.append(h('Alignment'))
    lorem = ('NugWrite lays a paragraph out between its indents, breaking its lines at spaces, and '
             'places them on the pages as they would print. ')
    body.append(p('Left aligned. ' + lorem))
    body.append(p('Centered. ' + lorem, 'Center'))
    body.append(p('Right aligned. ' + lorem, 'Right'))
    body.append(p('Justified. ' + lorem * 2, 'Justify'))
    body.append(h('Indents and spacing'))
    body.append(p('Indented a centimeter on the left, with its first line two more. ' + lorem, 'Ind'))
    body.append(p('A hanging indent: the first line out, the rest in, as a glossary has it. ' + lorem, 'Hang'))
    body.append(p('Double spaced. ' + lorem, 'Double'))
    auto = ''.join('<style:style style:name="F_%s" style:family="paragraph" style:parent-style-name="Standard">'
                   '<style:text-properties style:font-name="%s"/></style:style>' % (f.replace(' ', '_'), f)
                   for f in FONTS)
    auto += ''.join('<style:style style:name="Z%d" style:family="paragraph" style:parent-style-name="Standard">'
                    '<style:text-properties fo:font-size="%dpt"/></style:style>' % (s, s)
                    for s in (8, 10, 12, 14, 18, 24, 36))
    auto += ('<style:style style:name="Ind" style:family="paragraph" style:parent-style-name="Standard">'
             '<style:paragraph-properties fo:margin-left="1cm" fo:text-indent="2cm"/></style:style>'
             '<style:style style:name="Hang" style:family="paragraph" style:parent-style-name="Standard">'
             '<style:paragraph-properties fo:margin-left="1.5cm" fo:text-indent="-1.5cm"/></style:style>'
             '<style:style style:name="Double" style:family="paragraph" style:parent-style-name="Standard">'
             '<style:paragraph-properties fo:line-height="200%"/></style:style>')
    return doc(''.join(body), auto)


def story():
    words = ('The little computer sat on the desk, its screen glowing a soft gray, and waited for '
             'someone to type. Outside the window the snow fell on the city, slowly, as it had all '
             'afternoon. ').split()
    body = [p('A Long Story', 'Title'), p('Many pages, to scroll through', 'Subtitle')]
    n = 0
    for ch in range(1, 9):
        body.append(h('Chapter %d' % ch, 1, 'Break' if ch > 1 else None))
        for par in range(9):
            k = 60 + (par * 13 + ch * 7) % 50
            body.append(p(' '.join(words[(n + i) % len(words)] for i in range(k)) + '.', 'Justify'))
            n += k
    return doc(''.join(body), header='A Long Story',
               footer='Page <text:page-number text:select-page="current">1</text:page-number> of '
                      '<text:page-count>8</text:page-count>')


def main():
    out = os.path.abspath(sys.argv[1])
    soffice = shutil.which('soffice') or '/Applications/LibreOffice.app/Contents/MacOS/soffice'
    if not os.path.exists(soffice):
        sys.stderr.write('mkexamples: no LibreOffice (soffice): no examples\n')
        return
    os.makedirs(out, exist_ok=True)
    tmp = tempfile.mkdtemp()
    for name, fn in (('A Letter', letter), ('Nugget Report', report), ('Formatting', formatting),
                     ('Long Story', story)):
        src = os.path.join(tmp, name + '.fodt')
        open(src, 'w', encoding='utf-8').write(fn())
        subprocess.run([soffice, '--headless', '--convert-to', 'odt', '--outdir', out, src],
                       stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
        if not os.path.exists(os.path.join(out, name + '.odt')):
            sys.stderr.write('mkexamples: %s.odt not made\n' % name)
    shutil.rmtree(tmp)


main()
