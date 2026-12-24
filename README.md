# FreeDistort+

An on-canvas editor for Adobe Illustrator's built-in *Free Distort* effect.

## Why

Adobe's own dialog edits the effect in a thumbnail-sized wireframe and rounds every corner to a whole point.
<p align="center"><img src="docs/wtfisthis.jpg" alt="The default editor in big 2026." width="880"></p>

This plugin lets you drag the four corners directly over your artwork, at any zoom, at the pointer's exact position, while an outline shows where Illustrator will draw the result.
<p align="center"><img src="docs/freedistort+.jpg" alt="FreeDistort+." width="880"></p>

By double-clicking on the tool, you get access to a numerical editor for precise fine-tuning.
<p align="center"><img src="docs/doubleclickmenu.jpg" alt="Menu accessible by double-clicking the tool."></p>

**It edits Adobe's effect; it does not replace it.** The *Appearance* panel still says *Free Distort*, because it is Adobe's *Free Distort*. A document edited with this plugin opens normally on a machine without it, draws the same, and can still be edited there in Adobe's own *Free Distort* dialog. When the plugin is back, it picks up whatever that dialog changed.

## Install

**Do not double-click *FreeDistortPlus.aip*.** It is a plugin, not a document; double-clicking it makes Illustrator try to open it as artwork and answer that the file format is unknown.

1. Quit Illustrator. It reads its plugin folders only at startup, and holds a loaded plugin open.
2. Download the archive for your Illustrator from the [latest release](../../releases/latest), and put the *FreeDistortPlus.aip* it holds in the shared plugin folder for that Illustrator, creating the folder if it is not there. With both installed, each gets the file from its own archive. Other plugins live there too; do not make a folder of its own.

   | Illustrator | Archive | Folder |
   | --- | --- | --- |
   | 2026 | *FreeDistortPlus-0.2.1-Illustrator-2026.zip* | *%LOCALAPPDATA%\Adobe Illustrator Plug-ins\30* |
   | 2027 | *FreeDistortPlus-0.2.1-Illustrator-2027.zip* | *%LOCALAPPDATA%\Adobe Illustrator Plug-ins\31* |

3. If you have not already, point *Edit > Preferences > Plug-ins & Scratch Disks > Additional Plug-ins Folder* at that folder once, then restart Illustrator. Each Illustrator version keeps its own preference.

The two editions are the same program, each built against its own year's Illustrator SDK. [TO FILL IN: the Illustrator 2026 and Illustrator 2027 versions they were tested on.]

No administrator rights are needed. Install only one copy: the same file name in both Illustrator's own *Plug-ins* folder and the additional folder makes Illustrator ignore the additional folder entirely. To uninstall, quit Illustrator and delete the *.aip*. *INSTALL.txt* in the archive says all of this in full.

## Use

1. Select one object.
2. Choose *Effect > Distort & Transform > FreeDistort+…* (if Illustrator put it elsewhere, *Object > Transform > FreeDistort+…*), or pick the *FreeDistort+* tool in the *Tools* panel. The handles appear on the object's *Free Distort*, wherever it sits: on the whole object, or inside a fill or a stroke. With several, the one selected in the *Appearance* panel is edited. An object with no *Free Distort* gets handles too, and the first edit adds one, in that edit's own undo step.
3. Drag a corner handle. While you drag, a magenta outline shows exactly where Illustrator will draw every edge; the artwork itself updates when you release. The keys are those of Illustrator's *Free Transform* tool in its *Free Distort* mode: *Shift* keeps the corner on one axis, *Alt* moves the opposite corner the other way, and *Shift+Alt* moves the other corner of the edge the other way, like *Free Transform*'s perspective. *Ctrl* changes nothing, so the keys you hold for *Free Transform* work here too. *Esc* during a drag cancels it.
4. For exact numbers, double-click the *FreeDistort+* tool icon, or *Alt*-click a handle. The *Free Distort Corners* dialog takes each corner as a position on Illustrator's rulers or as an offset from the undistorted corner, in any unit and with arithmetic, the way Illustrator's own fields do: a number typed without a unit is in the document's own units, the ones its rulers show. *Undo* puts every corner back where it is with no distortion; holding *Alt* turns *Undo* into *Reset*, which puts back the values the dialog opened with. With *Link edges* on, the other corner of the same edge takes the mirror image of each X or Y offset you type, so that edge narrows or widens and stays centered.
5. With *View > Smart Guides* on, a dragged corner snaps where Illustrator's tools snap, and back to where it is undistorted, to the undistorted center, and to where the other corners are.
6. Click a handle to select that corner, then use the arrow keys to move it by Illustrator's *Keyboard Increment*, ten times as far with *Shift*. With no corner selected, the arrow keys move the artwork as usual.
7. Each drag, each dialog, and each arrow key press is one step in *Edit > Undo*.

Double-clicking *Free Distort* in the *Appearance* panel still opens Adobe's dialog. When there is nothing the plugin can edit, such as several objects selected or an image, a double-click on the tool, the menu command, or a click on the canvas says why.

## What it does not do

- No macOS build, and one object at a time.
- *Shift+Alt* makes the edge converge, but the artwork inside is not foreshortened the way *Free Transform*'s perspective foreshortens it: Adobe's *Free Distort* cannot store that.
- The outline during a drag needs the *Free Distort*'s result to be the whole appearance: the last effect, or inside the only fill or stroke that is drawn. Otherwise a drag shows only the handles until you release. Illustrator itself does not redraw the artwork inside a tool's drag.
- No reference point, rotate, or scale handles yet. Images, embedded or linked, are declined, with a reason.

Every feature and its status is in [docs/FREE_DISTORT_SUPPORT_MATRIX.md](docs/FREE_DISTORT_SUPPORT_MATRIX.md).

## More

- [RELEASE_NOTES.md](RELEASE_NOTES.md): what each release contains, and what was tested
- [docs/FREEDISTORT_PLUS_INVESTIGATION.md](docs/FREEDISTORT_PLUS_INVESTIGATION.md): what Adobe's effect actually does, and why the plugin is built this way
- [docs/BUILDING.md](docs/BUILDING.md): building, installing from source, the tests, and making a release

## License

GPL-3.0-or-later, with an Adobe Illustrator SDK linking exception: see [LICENSE](LICENSE) and [LICENSE-EXCEPTION](LICENSE-EXCEPTION). Copyright © 2026 Vixen420.
