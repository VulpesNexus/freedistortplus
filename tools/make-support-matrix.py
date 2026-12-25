"""Generates docs/FREE_DISTORT_SUPPORT_MATRIX.md from the probes' results.

Each feature row names the evidence cases that prove it. A measured row's
status is read from docs/evidence/*.tsv, never written by hand: "verified"
(or "safe refusal" for a refusal) when every named case passed, "FAILED" when
any failed, "untested" when a case has not been run. Rows that state a design
limit, something Adobe's effect cannot represent, or something not built yet
say so.

Some rows also name a check that a person makes at Illustrator. When every
other case passed and that check was not made for this version, the row reads
"verified by script", and the table of checks by hand at the end says what a
script covered of it and what nothing covered.

The two editions each have a status: Illustrator 2026's results are in
docs/evidence, Illustrator 2027's in docs/evidence/2027. The tests that run
outside Illustrator use no Adobe SDK, so one run of them counts for both.
"""

import csv
import pathlib
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
EVIDENCE = ROOT / "docs" / "evidence"
OUT = ROOT / "docs" / "FREE_DISTORT_SUPPORT_MATRIX.md"

# kind, feature, Adobe's dialog, this editor, stored as vanilla Free Distort?, [(probe, case substring)]
#
# kind decides what a row's status can be (see STATUS below): "capability" and
# "refusal" rows are measured; "limit", "unrepresentable", and "unbuilt" rows
# state a fact with nothing to measure, or nothing built yet to measure.
FEATURES = [
    ("capability", "Move one corner freely", "yes, in a wireframe preview about 300 × 210 px", "yes, on the artwork at any zoom", "yes",
     [("editor", "a free drag leaves the corner where it was released")]),
    ("capability", "See the result on the real artwork", "no: wireframe preview only", "yes: Adobe's effect redraws the document when a drag is released", "nothing stored",
     [("support", "dragging a corner redraws the art")]),
    ("capability", "Precision", "whole points; 1.8 pt per preview pixel for a 250 pt object", "the pointer's artwork coordinates, unrounded", "yes",
     [("poc", "the destination corner the plugin wrote is in the dictionary")]),
    ("capability", "Numeric corner input", "no", "yes: positions on Illustrator's ruler, or offsets from the undistorted corner, with a live preview; one undo step", "yes",
     [("numeric", "OK with nothing typed changes nothing"), ("numeric", "...and adds no undo step"), ("numeric", "an offset of 25 pt"), ("numeric", "...as exactly one undo step"),
      ("numeric", "...which one Undo takes back"), ("numeric", "a position of 200 pt"), ("numeric", "Cancel after typing"), ("numeric", "...and leaves no undo step"),
      ("numeric", "the up arrow in a field"), ("numeric", "Enter in a field"), ("corner-dialog", "OK with nothing typed"),
      ("windows", "opens the corners dialog on the selected object"), ("manual", "double-click on the tool icon opens")]),
    ("capability", "The corners dialog follows the scale of the monitor it is on", "n/a", "yes: laid out again when Windows says the scale changed, with what was typed kept", "nothing stored",
     [("corner-dialog", "on a monitor with twice the scale"), ("corner-dialog", "...and back on the first monitor"), ("corner-dialog", "...and what was typed before the move"),
      ("windows", "told of a change to 125 percent"), ("windows", "told of a change to 150 percent"), ("windows", "told of a change to 200 percent"),
      ("windows", "told of a change to 100 percent"), ("windows", "...and still answers"),
      ("manual", "dragged between two monitors")]),
    ("capability", "Undo in the corners dialog, and Reset with Alt", "Alt turns Cancel into Reset", "Undo puts every corner back where it is with no distortion; with Alt it reads Reset and puts back what the dialog opened with; Cancel stays Cancel", "nothing stored",
     [("corner-dialog", "Undo puts every corner"), ("corner-dialog", "the button reads Undo"), ("corner-dialog", "with Alt held, Undo reads Reset"),
      ("corner-dialog", "Reset puts back every corner"), ("corner-dialog", "with Alt held, Cancel still cancels"),
      ("numeric", "Undo puts every corner where it is"), ("numeric", "with Alt held, Undo reads Reset")]),
    ("capability", "Linked edges in the corners dialog", "no", "yes: the other corner of the same edge takes the mirror image of each X or Y offset, so the edge narrows or widens and stays centered; remembered between dialogs", "yes",
     [("corner-dialog", "linked, an X offset"), ("corner-dialog", "linked, a Y position"), ("corner-dialog", "linked, the arrow keys mirror"),
      ("corner-dialog", "unlinked, a field moves"), ("corner-dialog", "linked, from an uneven edge"), ("numeric", "linked, a top-left X offset"), ("numeric", "the link is remembered")]),
    ("capability", "Numbers typed as Illustrator's own fields take them: either decimal separator, units, expressions, full precision", "whole points", "yes", "nothing stored",
     [("numeric", "a field typed '12.5'"), ("numeric", "a field typed '12,5'"), ("numeric", "a field typed '1 in'"), ("numeric", "a field typed '3 mm'"),
      ("numeric", "a field typed '10+5'"), ("numeric", "a field typed '-15.5 pt'"), ("numeric", "a field typed '12.3456789'"), ("numeric", "a field typed 'abc'"),
      ("numeric", "the dialog's positions are the ruler's"), ("numeric", "round-trips exactly")]),
    ("capability", "A bare number in a field is in the document's own ruler unit", "points", "yes: in a document measured in millimeters, 10 is 10 mm, and the arrows step 1 mm", "nothing stored",
     [("numeric", "in a document measured in millimeters, a field typed '10'"), ("numeric", "in a document measured in millimeters, a field typed '2,5'"),
      ("numeric", "in a document measured in millimeters, a field typed '1 in'"), ("numeric", "in a document measured in millimeters, a field typed '12 pt'"),
      ("numeric", "in a document measured in millimeters, a field typed '10+5'"), ("numeric", "...and a length is shown in millimeters"),
      ("numeric", "puts the top-left corner 10 mm from the ruler origin")]),
    ("capability", "A length typed in a document on a large canvas is the length its rulers show", "whole points", "yes, measured in millimeters, points, and inches", "nothing stored",
     [("numeric", "on a large canvas measured in millimeters"), ("numeric", "on the ruler of the document in millimeters"),
      ("numeric", "on a large canvas measured in points"), ("numeric", "on the ruler of the document in points"),
      ("numeric", "on a large canvas measured in inches"), ("numeric", "on the ruler of the document in inches"),
      ("windows", "a shown value retyped in the dialog"), ("windows", "typed for a corner puts it at 100 mm on the ruler")]),
    ("capability", "Arrow keys move the selected corner by Illustrator's keyboard increment, Shift by ten", "no", "yes: click a handle to select it; one undo step per key", "yes",
     [("numeric", "with a corner selected, Right then Up"), ("numeric", "...one undo step per key"), ("windows", "keyboard increment is the preference"),
      ("windows", "Right three times moves the selected corner"), ("windows", "an arrow key, Undo, and the arrow key again"), ("manual", "Right three times and Shift+Right once"),
      ("manual", "...one undo step per key press"), ("manual", "does not also nudge the art"), ("manual", "keyboard increment is the one"), ("manual", "a real click on a handle selects")]),
    ("capability", "A selected corner stays with its object", "n/a", "yes: selecting another object lets the corner go, so an arrow key does not distort that object", "nothing stored",
     [("lifecycle", "a selected corner stays selected while its object does"), ("lifecycle", "through an Undo of an edit to it"), ("lifecycle", "is let go when another object is selected"),
      ("windows", "gives that object no Free Distort")]),
    ("capability", "The tool's icon and the About window follow Illustrator's theme", "n/a", "yes", "nothing stored",
     [("windows", "the tool's icon is drawn in its slot"), ("windows", "opens the About window, which names this version"), ("manual", "the tool icon matches"), ("manual", "opens the templated About window")]),
    ("capability", "One undo step per drag", "one per dialog OK", "yes", "nothing stored",
     [("editor", "four drag steps make one undo step"), ("editor", "one Undo takes the whole drag back")]),
    ("capability", "Cancel restores exactly", "Cancel", "Esc during a drag", "nothing stored",
     [("editor", "Escape part-way through a drag restores the dictionary exactly"), ("editor", "a canceled drag leaves no undo step")]),
    ("capability", "No drift from wandering drags", "n/a", "yes", "nothing stored",
     [("editor", "sixty wild steps")]),
    ("capability", "Axis lock, as Free Transform's Shift in its Free Distort mode", "no", "Shift", "yes: eight numbers",
     [("editor", "axis (Shift)"), ("mathtest", "Free Transform's corners: Ctrl+Shift")]),
    ("capability", "Converging sides, the corners of Free Transform's Perspective Distort", "no", "Shift+Alt", "yes: eight numbers",
     [("editor", "converging (Shift+Alt): a mostly horizontal"), ("editor", "converging (Shift+Alt): a mostly vertical"),
      ("mathtest", "Free Transform's corners: Ctrl+Alt+Shift"), ("mathtest", "Perspective Distort mode")]),
    ("capability", "Symmetric, as Free Transform's Alt in its Free Distort mode", "no", "Alt", "yes: eight numbers",
     [("editor", "symmetric (Alt)"), ("mathtest", "Free Transform's corners: Ctrl+Alt,")]),
    ("capability", "Free Transform's keys, measured by hand, reproduced at the corners", "n/a", "yes, with Ctrl ignored, so Free Transform habits carry over", "nothing stored",
     [("mathtest", "Free Transform's corners")]),
    ("unrepresentable", "True perspective foreshortening, which Free Transform's distort modes apply to the interior", "no", "no: the renderer is bilinear", "cannot be", []),
    ("capability", "Snapping, through Illustrator's own Smart Guides", "no", "yes: art, guides, grid, artboards, and the undistorted corners, center, and edges; tolerance in screen pixels; follows View > Smart Guides", "yes",
     [("manual-snap", "lands on the anchor exactly"), ("snap", "lands there exactly"), ("snap", "undistorted center"), ("snap", "far from every target"),
      ("snap", "never breaks the axis lock"), ("snap", "does not snap back"), ("snap", "half a point still does"), ("snap", "own targets do not snap")]),
    ("capability", "Never writes into something it is no longer editing: object deleted, effect removed or moved, document closed, undo and redo", "n/a", "yes", "nothing stored",
     [("lifecycle", "object is deleted"), ("lifecycle", "Free Distort is removed"), ("lifecycle", "moved ahead of it"), ("lifecycle", "after an Undo"),
      ("lifecycle", "Undo, Undo, Redo"), ("lifecycle", "closing the editor's document"), ("lifecycle", "in the document opened next")]),
    ("capability", "Repeated use without crashing or leaking window resources", "n/a", "yes", "nothing stored",
     [("lifecycle", "cycles of open"), ("lifecycle", "without GDI or USER objects growing")]),
    ("unbuilt", "Reference point, rotate, scale handles", "no", "not yet", "would be eight numbers", []),
    ("unbuilt", "Copy and paste a normalized distortion", "no", "not yet", "would be eight numbers", []),
    ("capability", "Edits a duplicate without moving the original", "yes", "yes", "yes",
     [("editor", "editing a duplicate leaves the original")]),
    ("capability", "Follows the art when it moves", "yes (Adobe renormalizes)", "yes", "yes",
     [("editor", "after the art moves, the handles move with it"), ("semantics", "the drawing moves with the art")]),
    ("capability", "Adobe's dialog reads the editor's edit", "yes", "yes", "yes",
     [("poc", "Adobe's dialog opens on the plugin's edit")]),
    ("capability", "The editor reads the dialog's edit", "yes", "yes", "yes",
     [("poc", "a corner dragged in Adobe's dialog is what the plugin reads"), ("poc", "the editor's quad is Adobe's new state")]),
    ("capability", "Only Adobe's keys in the document", "yes", "yes", "yes",
     [("poc", "the dictionary holds only the sixteen Adobe keys"), ("poc", "the appearance holds Adobe Free Distort and nothing of this plugin")]),
    ("capability", "Save and reopen", "yes", "yes", "yes",
     [("poc", "save, close, and reopen keep all sixteen numbers")]),
    ("capability", "Copy and paste", "yes", "yes", "yes",
     [("persistence", "copy and paste carry the edited Free Distort")]),
    ("capability", "PDF with Illustrator editing capabilities, and SVG", "yes", "yes, and neither file names the plugin", "yes",
     [("persistence", "a PDF saved with Illustrator editing capabilities reopens"), ("persistence", "the PDF names no part"),
      ("persistence", "SVG export writes"), ("persistence", "the SVG names no part")]),
    ("capability", "Several Free Distorts on one object", "each from its own Appearance entry", "one at a time, wherever each sits: the one in focus in the Appearance panel, or the one reported", "yes",
     [("editor", "two Free Distorts on one object are both found"), ("editor", "a drag edits only the Free Distort the editor chose"),
      ("appearance", "a Free Distort inside a fill and one on the whole object are both found"), ("appearance", "the one the Appearance panel has in focus"),
      ("appearance", "moving the focus while the tool stays active moves the editor")]),
    ("capability", "A Free Distort inside a fill or a stroke", "yes, from its row in the Appearance panel", "yes: drag, corners dialog, and arrow keys, each one undo step; Adobe draws it with the same map, on that paint alone", "yes",
     [("appearance", "can be put inside the fill"), ("appearance", "answers for one inside the fill"), ("appearance", "draws one inside the fill"),
      ("appearance", "can be put inside the stroke"), ("appearance", "answers for one inside the stroke"), ("appearance", "draws one inside the stroke"),
      ("appearance", "the other paint keeps the undistorted path"), ("appearance", "the editor takes a Free Distort inside a fill"),
      ("appearance", "a drag writes into the fill's Free Distort"), ("appearance", "adding nothing to the whole object"), ("appearance", "which one Undo takes back"),
      ("appearance", "the corners dialog commits into the fill's"), ("appearance", "an arrow key moves the selected corner of the fill's"),
      ("appearance", "a drag writes into a stroke's Free Distort"), ("manual-appearance", "a Free Distort put inside a fill from the Appearance panel")]),
    ("capability", "A Free Distort above every fill and stroke", "yes", "yes", "yes",
     [("appearance", "can be put above the fill and stroke"), ("appearance", "answers for one above the fill and stroke"),
      ("appearance", "draws one above the fill and stroke"), ("appearance", "and into a pre-effect")]),
    ("capability", "An object with no Free Distort yet", "Effect > Distort & Transform > Free Distort adds one on OK", "yes: handles on the input bounds Adobe would use; the first drag, dialog OK, or arrow key adds the effect in that same undo step, and opening the editor adds nothing", "yes",
     [("appearance", "an object with no Free Distort gets handles"), ("appearance", "point text: the handles' bounds"), ("appearance", "the first drag on point text with no Free Distort writes the glyphs' bounds"),
      ("appearance", "a drag canceled with Escape adds nothing"), ("appearance", "the first drag adds the Free Distort"),
      ("appearance", "one Undo takes the effect away again"), ("appearance", "Redo puts it back"),
      ("appearance", "closed with OK and nothing typed adds nothing"), ("appearance", "Cancel after a previewed value adds nothing"),
      ("appearance", "OK after a typed value adds it"), ("appearance", "an arrow key adds it too"),
      ("appearance", "the menu command selects the editor and adds nothing"), ("editor", "the command selects the editor on an object with no Free Distort")]),
    ("capability", "Says why when there is nothing it can edit", "n/a", "yes: a double-click on the tool, the menu command, or a click on the canvas explains, in an alert", "nothing stored",
     [("appearance", "with two objects selected opens no dialog and says why"), ("appearance", "on an embedded image, it says"),
      ("appearance", "the menu command says why too"), ("appearance", "the explanation is shown in an alert"),
      ("windows", "with two objects selected shows an alert"), ("windows", "with a linked file selected shows an alert"),
      ("manual-appearance", "a double-click on the tool icon shows an alert saying why"), ("manual-appearance", "a click on the canvas with the tool explains once")]),
    ("capability", "Live text stays live and editable", "yes", "yes", "yes",
     [("support", "retyping the live text redraws it")]),
    ("capability", "Adobe's Free Distort item and Apply Last Effect beside this command", "yes", "unaffected", "n/a",
     [("persistence", "Apply Last Effect repeats it")]),
    ("refusal", "Declines what it cannot show truthfully: images, embedded or linked, and a source frame with no width or height", "n/a", "yes, with a reason", "nothing stored",
     [("support", "the editor declines art"), ("editor", "source frame has no width is not edited")]),
    ("capability", "Reads a source quad that is not a rectangle exactly as Adobe's renderer does", "converts it to a rectangle on OK, drawing unchanged", "yes, and checks its reading against Adobe's own commit", "yes",
     [("source-reading", "fits every case"), ("source-reading", "without changing the drawing"), ("source-reading", "control: the obvious readings")]),
    ("capability", "Edits a Free Distort whose source is not a rectangle", "yes", "yes: handles where Adobe draws, and the first drag writes a rectangle the way Adobe's OK does, without moving the art", "yes",
     [("editor", "source is not a rectangle is edited"), ("editor", "first drag writes the source"), ("preview", "handles where Adobe's own commit"),
      ("preview", "before the pointer moves"), ("preview", "the artwork does not move"), ("preview", "from a converted source")]),
    ("capability", "The source follows the art through Illustrator's own transforms, reshaping, and blends", "yes", "yes", "yes: the dictionary is untouched",
     [("source-follow", "leaves the dictionary as it was"), ("source-follow", "writes a rectangular source"), ("source-follow", "does not change the drawing"),
      ("source-follow", "every blend step"), ("source-reading", "after each of Illustrator's own operations")]),
    ("capability", "A drag with the real mouse, through Illustrator's own tool dispatch", "n/a", "yes: one undo step, pointer coordinates unrounded", "yes",
     [("mouse", "reaches the editor"), ("mouse", "one undo step"), ("mouse", "commits its corners"), ("mouse", "back exactly")]),
    ("capability", "The live outline during a drag, and Adobe's render on release, on the screen", "n/a", "yes", "nothing stored",
     [("windows", "with the corner at (370, 345)"), ("windows", "with the corner at (400, 360)"), ("windows", "after the release, Adobe's fill covers"), ("mouse", "captured before the mouse-down"), ("mouse", "preview outline follows a real drag"), ("mouse", "fill updates when a real drag is released")]),
    ("limit", "Illustrator can crash or hang after a script closes and reopens documents", "the same", "the same: with no third-party plugin loaded, 30.8.3 and 31.0.1 crash at the addresses the churn probe died at (churn-control evidence), as 30.7.0 did (crash-ab evidence)", "n/a", []),
    ("limit", "Adobe's own rendering updates during a drag", "yes, in the preview", "no: Illustrator does not repaint the document inside a tool's drag loop; the outline below stands in, and Adobe's render lands on release", "nothing stored", []),
    ("capability", "A live outline during the drag of exactly where Adobe will draw every anchor and handle", "n/a", "yes, for any art, when Free Distort's result is the whole appearance: the last effect, or inside the only fill or stroke drawn", "nothing stored",
     [("preview", "a drag opens with a preview"), ("preview", "every previewed anchor and handle is where Adobe draws it"), ("preview", "matches the glyph outlines"),
      ("appearance", "inside the only paint there is, the drag's outline is exactly where Adobe draws"), ("appearance", "the outline is not offered")]),
    ("capability", "Opens without the plugin, no warning", "yes", "yes", "yes",
     [("missing-plugin", "opening the document raises no alert at all"), ("missing-plugin", "the drawing is exactly what was saved")]),
    ("capability", "Dialog edits after the plugin is removed, and the plugin reads them back", "yes", "yes", "yes",
     [("missing-plugin", "Adobe's own dialog edits the effect with the plugin absent"), ("missing-plugin", "the plugin reads exactly what Adobe's dialog wrote")]),
]

ART = ["path", "compound path", "group", "clipping group", "point text", "area text", "symbol instance", "embedded raster", "linked image"]


HOST_FREE = {"mathtest", "corner-dialog"}

# The checks a person makes, by the probe that records them.
HAND = {"mouse", "manual", "manual-appearance", "manual-snap"}

# check, (probe, case substring) of its record, what a script does instead, what only a person can show
BY_HAND = [
    ("A corner dragged with the real mouse, and one *Undo*", ("mouse", "reaches the editor"),
     "the same drag code, run through the plugin's test bridge: the corner lands where it is put, unrounded, as one undo step; the outline is on the screen at two places of the corner, and Adobe's fill follows on release",
     "that Illustrator hands the tool a real press, drag, and release, and how the outline follows the pointer"),
    ("A click on a handle", ("manual", "a real click on a handle selects"),
     "the same corner, selected through the test bridge", "the click itself"),
    ("Arrow keys, one of them with *Shift*", ("manual", "Right three times and Shift+Right once"),
     "arrow keys posted to the document's window move the corner, one undo step each, and leave another object selected afterward undistorted",
     "*Shift* for ten times the distance, and that the arrow keys move the artwork again once no corner is selected"),
    ("*Keyboard Increment* read in Illustrator's settings", ("manual", "keyboard increment is the one"),
     "the same preference, read by script", "nothing"),
    ("How the tool's icon looks", ("manual", "the tool icon matches"),
     "the icon is drawn in its place in the *Tools* panel, light and without color; its lightest gray and its neighbors' are recorded",
     "whether it goes well with the icons beside it, at any interface brightness"),
    ("A double-click on the tool's icon", ("manual", "double-click on the tool icon opens"),
     "the same double-click, posted to the *Tools* panel, opens the corners dialog", "nothing"),
    ("*Help > About VulpesNexus Plug-ins > FreeDistort+*", ("manual", "opens the templated About window"),
     "the menu's own command opens the window, which is captured and closed", "nothing"),
    ("A double-click on the tool's icon with two objects selected", ("manual-appearance", "a double-click on the tool icon shows an alert"),
     "the same double-click, posted, shows the alert", "nothing"),
    ("A click on the canvas with two objects selected, and a second one", ("manual-appearance", "a click on the canvas with the tool explains once"),
     "nothing", "that the first click explains and the second does not"),
    ("A *Free Distort* put inside a fill from the *Appearance* panel, and dragged", ("manual-appearance", "a Free Distort put inside a fill"),
     "one put inside a fill through the test bridge is found, dragged through the bridge, typed into, and drawn",
     "choosing the fill's row in the panel, and the real drag"),
    ("A corner snapped onto another path's corner", ("manual-snap", "lands on the anchor exactly"),
     "snapping onto the art's own bounding-box guide and the editor's own targets",
     "Smart Guides offering an anchor the pointer passed over, and its label"),
    ("The corners dialog dragged to a monitor with another scale", ("manual", "dragged between two monitors"),
     "Windows' message for a change of scale, sent to the open dialog at 125, 150, 200, and 100 percent, on a monitor that stays at its own scale",
     "a real move between two monitors, and the title bar"),
]


def load(folder):
    rows = []
    for path in sorted(folder.glob("*.tsv")):
        with open(path, newline="", encoding="utf-8") as fh:
            reader = csv.DictReader(fh, delimiter="\t")
            if not reader.fieldnames or "probe" not in reader.fieldnames:
                continue
            rows.extend(reader)
    return rows


STATUS = {
    "limit": "design limit",
    "unrepresentable": "not representable by Adobe Free Distort",
    "unbuilt": "not built",
}


def status(rows, kind, cases):
    if kind in STATUS:
        return STATUS[kind]
    found = []
    unmade = False
    for probe, needle in cases:
        hits = [r for r in rows if r["probe"] == probe and needle in r["case"]]
        if not hits and probe in HAND:
            unmade = True
            continue
        if not hits:
            return "untested"
        found.extend(hits)
    if not found or any(r["status"] == "NOT RUN" for r in found):
        return "untested"
    if any(r["status"] == "FAIL" for r in found):
        return "**FAILED**"
    if all(r["status"] == "PASS" for r in found):
        return "safe refusal" if kind == "refusal" else "verified by script" if unmade else "verified"
    return "measured"


def main():
    rows = load(EVIDENCE)
    editions = {"2026": rows, "2027": load(EVIDENCE / "2027") + [r for r in rows if r["probe"] in HOST_FREE]}
    lines = [
        "# Free Distort support matrix",
        "",
        "Generated by *tools/make-support-matrix.py* from the probe results in [evidence/](evidence/); do not edit by hand. Status values:",
        "",
        "- *verified*: every probe case the row names passed in that Illustrator.",
        "- *verified by script*: every scripted case the row names passed, and a check by hand it also names was not made for this version; the table of [checks by hand](#checks-by-hand) says what that leaves open.",
        "- *safe refusal*: the editor declines the case, says why, and changes nothing, and the probe cases showing that passed.",
        "- *design limit*: something the host does not allow, with what stands in for it, or a fault of the host itself.",
        "- *not representable by Adobe Free Distort*: no editor could store it, because the effect's own model cannot express it.",
        "- *not built*: not implemented yet.",
        "- *untested*: implemented, but a case the row names was not run for this version.",
        "",
        "Everything the editor adds is an editing capability. The document only ever stores Adobe's own sixteen numbers, so the column on storage is about what the result *is*, not about anything extra being kept.",
        "",
        "| Feature | Adobe's dialog | FreeDistort+ | Stored as vanilla Free Distort? | Status in Illustrator 2026 | Status in Illustrator 2027 |",
        "| --- | --- | --- | --- | --- | --- |",
    ]
    for kind, feature, adobe, ours, stored, cases in FEATURES:
        lines.append(f"| {feature} | {adobe} | {ours} | {stored} | " + " | ".join(status(r, kind, cases) for r in editions.values()) + " |")

    lines += ["", "## Art types", "", "Measured by *tools/probe-support.ps1*. The editor goes wherever Adobe's effect goes; Adobe's effect takes groups, paths, and compound paths directly, and everything else through Illustrator's conversion to paths."]
    for year, rows in editions.items():
        lines += ["", f"### Illustrator {year}", "",
                  "| Art | Effect added | Editor drag redraws, geometry untouched | Art keeps its type and contents | Adobe's edit path keeps the corners |",
                  "| --- | --- | --- | --- | --- |"]
        for art in ART:
            cells = []
            declined = [r for r in rows if r["probe"] == "support" and r["group"] == art and "declines art" in r["case"]]
            for needle in ("the effect can be added", "dragging a corner redraws", "keeps its type and contents", "Adobe's own edit path keeps"):
                hits = [r for r in rows if r["probe"] == "support" and r["group"] == art and needle in r["case"]]
                if hits:
                    cells.append(hits[0]["status"].lower())
                elif declined and declined[0]["status"] == "PASS":
                    cells.append("declined: Adobe's effect leaves it unchanged")
                else:
                    cells.append("not measured")
            lines.append(f"| {art} | " + " | ".join(cells) + " |")

    lines += ["", "## Checks by hand", "", "What a person looked at for earlier versions, and what stands in for it when nobody did for this one. The scripted part is *tools/probe-windows.ps1* and the probes named in the rows above; the earlier records are in [evidence/history/](evidence/history/).", "",
              "| Check | By hand for this version | Covered by script | Covered by nothing |",
              "| --- | --- | --- | --- |"]
    for check, record, scripted, left in BY_HAND:
        made = [year for year, rows in editions.items() if any(r["probe"] == record[0] and record[1] in r["case"] for r in rows)]
        lines.append(f"| {check} | {'in Illustrator ' + ' and '.join(made) if made else 'no'} | {scripted} | {left} |")

    OUT.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
    print(f"wrote {OUT.relative_to(ROOT)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
