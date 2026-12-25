# Release notes

## 0.2.1

- **The outline on small objects far from the ruler origin.** Dragging a corner of one no longer goes without its outline, as if the object were folded.
- **A selected corner stays with its object.** Selecting another object lets the corner go, so an arrow key no longer distorts that object.
- **The corners dialog follows the monitor.** Dragged to a monitor with another scale, the *Free Distort Corners* dialog is laid out again at that scale.
- **Typed lengths on a large canvas.** In a document on a large canvas measured in millimeters, or in any other unit than points, a length typed in the *Free Distort Corners* dialog is now the length Illustrator shows, instead of ten times that length.
- **Linked files are declined, with a reason.** Adobe's *Free Distort* leaves them unchanged, so the handles moved nothing.
- **An archive for each Illustrator.** One is for Illustrator 2026 and one for Illustrator 2027. They hold the same program, each built against its own year's SDK, and an *INSTALL.txt* that names that Illustrator alone. With both installed, each gets its own.
- ***INSTALL.txt* brought up to date.** It says that opening the editor adds nothing until the first edit, and counts the three settings the corners dialog remembers.

**Tested** on Windows 11, each edition in its own Illustrator, with the exact files offered here. Illustrator 2026 (30.8.3): 295 checks passed and none failed. Illustrator 2027 (31.0.1): 295 checks passed and none failed. Another 89 checks passed outside Illustrator, on the two builds and on the source they share. All of them were run by script; nobody checked this version by hand. Every row is in [docs/FREE_DISTORT_SUPPORT_MATRIX.md](https://github.com/VulpesNexus/freedistortplus/blob/v0.2.1/docs/FREE_DISTORT_SUPPORT_MATRIX.md).

**Not checked in this version**, by script or by hand:

- a click, a drag, and a Smart Guides snap onto another path's corner made on the canvas with a real mouse; the scripts run the same drag code without one
- *Shift* with the arrow keys, and the arrow keys moving the artwork again once no corner is selected
- the alert that a click on the canvas gives when there is nothing to edit; the same alert was checked with a double-click on the tool
- choosing a fill's or a stroke's row in the *Appearance* panel before adding a *Free Distort* there
- a real move of the corners dialog between two monitors with different scales; it was sent the message Windows sends for that
- how the tool's icon looks beside the others

While a script saved, closed, and reopened documents, Illustrator crashed once in 16 cycles in each version during these tests. With no plugin loaded, it crashed at the same address, in 2026 and in 2027.

## 0.2.0

- **Every place Illustrator accepts a *Free Distort*.** The editor finds and edits one inside a fill or a stroke, and one above every fill and stroke, as well as one on the whole object. With several, it edits the one selected in the *Appearance* panel, and follows a click on another one's row while the tool is active. Before, an object whose *Free Distort* sat inside its fill showed no handles, and a double-click on the tool did nothing, without saying why.
- **Objects with no *Free Distort* yet.** The handles appear on the input bounds Adobe's effect would use, and the first drag, dialog *OK*, or arrow key adds the effect in that same undo step. Opening the editor, from the tool or the menu command, no longer adds anything by itself.
- **Says why** when there is nothing it can edit, such as several objects or an embedded image: a double-click on the tool, the menu command, and a click on the canvas each show an alert. A click on the canvas says it once for each selection.
- **Numbers in the document's units.** A number typed without a unit in the *Free Distort Corners* dialog is now in the document's ruler units, and the up and down arrows step one of them. Before, it was always points, even when the field beside it showed millimeters.
- **Undo and Reset.** The dialog's *Undistort* button is now *Undo*, and holding *Alt* turns *Undo*, rather than *Cancel*, into *Reset*.
- **Link edges.** With the link on, the other corner of the same edge takes the mirror image of each X or Y offset typed, so that edge narrows or widens and stays centered. The dialog remembers it.
- **Fewer crashes.** Measuring where the handles go, the editor used to have Adobe's own *Free Distort* commit silently and then undo it, and undoing that commit now and then corrupted Illustrator's memory, most often on objects holding an image. It now does so only for text, symbols, and objects with other effects, and never for images.
- **Shorter alerts.** Each one says what cannot be edited and, when there is something to do, what: *FreeDistort+ cannot edit multiple objects at once. Select only one object.* A *Free Distort* whose stored corners are flat says to repair it with *OK* in Adobe's own dialog.
- **The outline after a folded corner.** A drag that drops a corner onto another corner no longer leaves the next drag without its outline.
- **Illustrator's own look.** The corners dialog shows Illustrator's own link icons and its interface typeface, *Adobe Clean UX*, both read from Illustrator itself, and draws its buttons the way Illustrator's dialogs do; the About window uses the same typeface and button. *Position*, *Offset*, and the link explain themselves on hover.

**Tested** against this exact binary, on Illustrator 30.7.0 and Windows 11: 357 checks passed and none failed, with 59 more values measured and recorded. 22 of those checks were made by hand in Illustrator. Every row is in [docs/FREE_DISTORT_SUPPORT_MATRIX.md](https://github.com/VulpesNexus/freedistortplus/blob/v0.2.0/docs/FREE_DISTORT_SUPPORT_MATRIX.md), and the raw results are in [docs/evidence/](https://github.com/VulpesNexus/freedistortplus/tree/v0.2.0/docs/evidence). The same binary loads in Illustrator 2027 (31.0.1), where a hand test on 2026-12-12 found it behaving as expected.

**Known limitations:** no macOS build; *Shift+Alt* cannot foreshorten the interior, because *Free Distort* is bilinear; the drag outline needs the *Free Distort*'s result to be the whole appearance; no reference point, rotate, or scale handles yet. Illustrator 30.7.0 itself can crash after a script closes and reopens documents, or rasterizes objects, with no third-party plugin loaded at all. Measuring text, symbols, and objects with other effects still goes through Adobe's edit path, whose undo can corrupt Illustrator's memory; see section M of [the investigation](https://github.com/VulpesNexus/freedistortplus/blob/v0.2.0/docs/FREEDISTORT_PLUS_INVESTIGATION.md).

## 0.1.0

The first release: an on-canvas editor for Adobe Illustrator's own *Free Distort* effect, for Illustrator 2026 on Windows.

- **Drag the four corners on the artwork**, at any zoom, at the pointer's unrounded position, where Adobe's dialog offers a thumbnail wireframe and whole points. A magenta outline shows during the drag exactly where Illustrator will draw every anchor and handle, and Adobe's own render lands on release.
- **Free Transform's keys:** *Shift* locks an axis, *Alt* moves the opposite corner the other way, *Shift+Alt* makes the edge converge, and *Ctrl* is ignored so the habit carries over. *Esc* cancels a drag.
- **Exact numbers** in the *Free Distort Corners* dialog, opened by double-clicking the tool or *Alt*-clicking a handle: positions on Illustrator's rulers or offsets from the undistorted corner, in any unit, with arithmetic, and a live preview. *Undistort* puts every corner back, and *Alt* turns *Cancel* into *Reset*.
- **Arrow keys** move a clicked corner by Illustrator's *Keyboard Increment*, ten times as far with *Shift*.
- **Snapping** through Illustrator's own Smart Guides, plus the undistorted corners, the undistorted center, and the other corners.
- **One undo step** per drag, per dialog, and per arrow key press.
- **Documents keep only Adobe's state.** A document edited with the plugin opens with no warning and draws the same on a machine without it, and Adobe's dialog can still edit it there. Copy and paste, save and reopen, PDF with editing capabilities, and SVG all keep the sixteen numbers exactly.
- **Sources that are not rectangles**, which only other scripts and plugins write, are read exactly as Adobe's renderer reads them, and checked against Adobe's own commit.

**Tested** against this exact binary, on Illustrator 30.7.0 and Windows 11: 284 checks passed and none failed, with 57 more values measured and recorded. 19 of those checks were made by hand with the real mouse and keyboard: a drag, a click, the arrow keys, the icon, both windows, and a Smart Guides snap. Every row is in [docs/FREE_DISTORT_SUPPORT_MATRIX.md](https://github.com/VulpesNexus/freedistortplus/blob/v0.1.0/docs/FREE_DISTORT_SUPPORT_MATRIX.md), and the raw results in [docs/evidence/](https://github.com/VulpesNexus/freedistortplus/tree/v0.1.0/docs/evidence).

**Known limitations:** no macOS build; no editing of a *Free Distort* on a fill or stroke; *Shift+Alt* cannot foreshorten the interior, because *Free Distort* is bilinear; the drag outline needs *Free Distort* to be the last effect; no reference point, rotate, or scale handles yet. Illustrator 30.7.0 itself can crash or hang after a script closes and reopens documents. That reproduces with no third-party plugin loaded at all, and it is described in section M of [the investigation](https://github.com/VulpesNexus/freedistortplus/blob/v0.1.0/docs/FREEDISTORT_PLUS_INVESTIGATION.md).
