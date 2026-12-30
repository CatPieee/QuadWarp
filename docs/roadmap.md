# Where QuadWarp is, and what comes next

_Written 2026-12-31, after 1.6.0 (cleanup modes, multi-page PDF, 300 dpi metadata) and updated for 1.7.0._

## What a scan app is judged on

Read ten of them (Zoho Scanner, Paperwren, Doc Scanner, Adobe Scan, Universal Scanner,
Zency Scan, CamScanner) and the feature list is nearly identical. It is not four corners — we
already do that, and in some ways more honestly (supersampled warp, magnetic corners, a real
magnifier). The list splits into four groups:

1. **Geometry after the crop.** Edges, perspective, then: straighten the last degree or two,
   trim the sliver of table that came with the page, and a slim white border so the scan does
   not look cut off.
2. **Cleanup.** Shadows and uneven light gone, "clean colour" white paper, black & white for
   printing, quality presets with the file size shown *before* saving.
3. **The document.** Multi-page PDF, page size (A4 / Letter / auto), margins, reorder and
   delete pages, merge and split.
4. **Text.** OCR, searchable PDF, search inside scans. Platform-bound; deliberately out of scope
   here (Apple Vision / Windows.Media.Ocr / nothing on Linux — a three-way split that belongs
   in a separate decision, not in a one-hour pass).

## Done

| Version | What |
| --- | --- |
| 1.5.x | Perspective warp with 4× supersampling, detection, batch queue with a ledger that survives restarts, magnifier, undo, themes, both languages |
| 1.5.2 | Magnetic corners with a Cmd/Ctrl override, a magnet that lets go when fought, brackets as feedback |
| 1.6.0 | Cleanup (Original / Grayscale / Black & white / Shadow off) on preview *and* file, multi-page PDF, 300 dpi written into PNG and JPEG |
| 1.7.0 | Refine (straighten ±6°, trim the margin) on preview *and* file, PDF on A4 / Letter with an 18 pt margin or the scan's own size, PDF info dictionary (Title / Producer / CreationDate), file size in the status line after a save |

## This pass (1.7.0, shipped)

Chosen because they are the geometry and document gaps that every one of those apps has and we
do not, they need no new dependency, and they are cheap to test:

- **Refine** — one toolbar button cycling `Off / Straighten / Straighten + trim`.
  - _Straighten_: residual skew from the projection profile of the ink mask, ±6°, applied only
    when it is worth at least a quarter of a degree. The warp leaves the last degree or two;
    this is what makes lines sit flat instead of "almost flat".
  - _Trim_: cut uniform paper-coloured bands from the four edges (a sliver of table, the shadow
    line at the fold), then keep a 2 px inset so nothing is clipped.
- **PDF page size and margins** — A4 or Letter (orientation from the scan) with a small margin,
  or "fit the scan" as before. A scan is made to print; a page that is 428.88 pt wide prints
  nowhere.
- **PDF document info** — Title, Producer, CreationDate, so a reader shows something sane.
- **File size in the status line** after every save, because "is this small enough to email" is
  the question the next click always asks.

## Next, in order, when there is another hour

1. Page reorder / delete before the PDF (needs a list UI, so it is not a one-hour item).
2. Quality presets exposed in the UI (the save path already takes quality; only the control is missing).
3. Edge-midpoint control points for a page the four corners cannot describe (a folded corner).
4. Windows DPI awareness — needs a 150% machine to verify on, which this one is not.
5. OCR, if it is wanted: a per-platform adapter behind one interface, greyed out where the
   platform has nothing. Searchable PDF would follow from the same text layer.
