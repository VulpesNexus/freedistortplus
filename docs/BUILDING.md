# Building and testing FreeDistort+

Everything here was done on Windows 11 with Visual Studio 2022, against Adobe Illustrator 2026 (30.7.0, and 30.8.3 for 0.2.1) and, since 0.2.1, against Adobe Illustrator 2027 (31.0.1) as well. The plugin is Windows-only today; the geometry in *plugin/Source/QuadMath.h* is platform-neutral, but nothing has been built or tested on macOS.

## What you need

| | |
| --- | --- |
| Toolchain | Visual Studio 2022, *Desktop development with C++* workload (platform toolset v143, C++17) |
| Windows SDK | 10.0 or later |
| Illustrator SDK | Adobe Illustrator 2026 SDK, build 114, or Adobe Illustrator 2027 SDK, build 84 |
| Python | 3.x on *PATH*: the SDK's *tools/pipl/create_pipl.py* runs as a prebuild step, and *tools/solve-mapping.py* reads the mapping evidence |
| Architecture | x64 only |

The Adobe SDK is not redistributable, so it is not vendored here and no path to it is baked in:

```powershell
$env:AI_SDK_ROOT = "<path to>\Adobe Illustrator 2026 SDK"
.\tools\build.ps1
```

The build writes *build\2026\Release\FreeDistortPlus.aip*, or *build\2027\Release\FreeDistortPlus.aip* with the 2027 SDK. There is one edition for each Illustrator. Both are the same program, built against that year's SDK. With `-Year`, an SDK of the other year is refused:

```powershell
.\tools\build.ps1 -Year 2026 -SdkRoot "<path to>\Adobe Illustrator 2026 SDK"
.\tools\build.ps1 -Year 2027 -SdkRoot "<path to>\Adobe Illustrator 2027 SDK"
```

## Installing what you built

The plugin goes in Illustrator's Additional Plug-ins Folder, the one per-generation folder every plugin shares: *%LOCALAPPDATA%\Adobe Illustrator Plug-ins\30* for Illustrator 2026, *%LOCALAPPDATA%\Adobe Illustrator Plug-ins\31* for Illustrator 2027 (`-Year 2027`). Point *Edit > Preferences > Plug-ins & Scratch Disks > Additional Plug-ins Folder* at it once. Then, with Illustrator closed:

```powershell
.\tools\install.ps1              # copy the 2026 build into Illustrator 2026's folder
.\tools\install.ps1 -Year 2027   # copy the 2027 build into Illustrator 2027's folder
.\tools\install.ps1 -Uninstall   # take it out again
```

To install another file than the Release build of that year, name it with `-Binary`.

The script touches only *FreeDistortPlus.aip*; other plugins in the folder are left alone. It refuses to run while Illustrator is open, because Illustrator reads plugin folders only at startup and holds a loaded plugin open.

## Tests

Two tests need no Illustrator. The first compiles *QuadMath.h* unmodified and checks it against host measurements and against the invariants of every editing mode; the second checks, on made-up processes and a made-up SDK, that the tools act only on the Illustrator they drive and build only with the SDK of the year they are asked for:

```powershell
.\tools\run-mathtest.ps1
.\tools\test-helpers.ps1
```

The rest drive a real Illustrator over COM, with the plugin installed. They drive Illustrator 2026, or Illustrator 2027 when the environment variable `AI_GENERATION` is `31`, and some of them quit and restart that version without saving, so save your work there first. A session of another version is never quit or ended: while one is open, the tools do not start Illustrator, and a tool that has to restart it stops with a message. They work only in their own documents, *fdp-probe.ai* in points, *fdp-probe-mm.ai* in millimeters, and *fdp-probe-large.ai*, *fdp-probe-large-pt.ai*, and *fdp-probe-large-in.ai* on a large canvas in millimeters, points, and inches, in the temp folder, found by name, and never in whatever document happens to be open. They leave them open: a script that closes one document and activates another is where Illustrator 30.7.0 crashes (section M of the investigation):

```powershell
.\tools\probe-poc.ps1            # the plugin and Adobe's own dialog edit the same state
.\tools\probe-mapping.ps1        # what the renderer does to a point
python .\tools\solve-mapping.py  # which model fits
.\tools\probe-semantics.ps1      # what each dictionary key means; source and destination under art changes
.\tools\probe-editor.ps1         # drags, undo, Escape, drift, modes, duplicates, moved art, several instances
.\tools\probe-support.ps1        # every kind of artwork
.\tools\probe-persistence.ps1    # copy and paste, PDF, SVG, the menu command, cost per drag step
.\tools\probe-preview.ps1        # the drag outline against what Adobe draws on release
.\tools\probe-source-quads.ps1   # non-rectangular sources: the drawing, and Adobe's own commit, over 121 cases
.\tools\probe-source-follow.ps1  # Illustrator's own operations on distorted art
python .\tools\solve-source-quads.py    # which reading of a source fits
.\tools\probe-numeric.ps1        # the corners dialog and arrow keys, in the host, in several units and on a large canvas
.\tools\probe-appearance.ps1     # Free Distort inside a fill or stroke, above them, and on objects with none yet; explanations
.\tools\probe-snap.ps1           # Illustrator's Smart Guides during a drag, with this tool's own targets
.\tools\probe-windows.ps1        # the tool's icon, a double-click on it, the About window, the outline on the screen, and the dialog at other display scales
.\tools\probe-lifecycle.ps1      # the object, the effect, or the document changing under the editor; a leak watch
python .\tools\make-support-matrix.py   # regenerates docs/FREE_DISTORT_SUPPORT_MATRIX.md from the results
```

A drag with the real mouse cannot be scripted (section F of the investigation), so a person makes it and *tools/record-manual-drag.ps1* reads everything back over COM; its own help lists the steps before and after the drag. The same holds for *tools/record-free-transform.ps1* (one drag with Illustrator's *Free Transform* tool at a time, classified by *python .\tools\solve-free-transform.py*), *tools/record-manual-checks.ps1* (the icon, the dialog, the About window, a real click and real arrow keys), *tools/record-manual-appearance.ps1* (the explanations a double-click and a canvas click give, and a Free Distort put inside a fill from the *Appearance* panel), and *tools/record-manual-snap.ps1* (a snap onto another path's anchor, which Smart Guides offer only once the pointer has passed over it; `-Phase setup`, the drag, then `-Phase read`).

*probe-windows.ps1* covers what a script can reach of those checks: Illustrator's *Tools* panel, menu bar, and dialogs take posted window messages, though its canvas does not. The support matrix ends with a table of the checks by hand that says, for each, what the script covers and what nothing covers when no person makes it. It looks for the tool in the *Tools* panel, and leaves the rows about its icon *NOT RUN* when the panel does not show it.

Two windows can be looked at without Illustrator. Each harness builds the plugin's own source file unmodified:

```powershell
.\tools\CornerHarness\build.ps1 -Test        # the corners dialog, with its scripted checks
.\tools\AboutHarness\build.cmd               # the About window; from a Visual Studio x64 prompt
.\tools\capture-harness.ps1                  # both, captured in Illustrator's darkest colors
```

Each writes its raw output under *docs/evidence/*, or under *docs/evidence/2027/* when it drives Illustrator 2027, through `Hide-Personal` in *tools/ai.ps1*, so paths that name the machine are redacted as they are written.

*probe-poc.ps1* opens Adobe's Free Distort dialog twice. The call that opens it blocks, so a background job (*tools/dialog-driver.ps1*) finds the window and drives it with posted window messages, which do not move the real pointer or take the keyboard. The dialog does take the foreground while it is open, which matters if someone else is using the desktop.

Keep the computer unlocked while *probe-persistence.ps1* runs: with the screen locked, Windows refuses the clipboard to every program, and copying and pasting fails. The probe keeps what is on the clipboard and puts it back right after the paste (*tools/keep-clipboard.ps1*, tried by *tools/test-keep-clipboard.ps1* in a virtual machine only). Set the environment variable `FDP_NO_CLIPBOARD` to 1 to leave copying and pasting out: its two rows then read *NOT RUN*, and *make-release.ps1* packs only if the release notes say that it was not checked.

All of them, in order, with the solvers and the matrix at the end and a count of results per probe: `.\tools\run-detached.ps1 -Probe run-suite.ps1` (an hour or more). It covers one edition, the one of the Illustrator it drives; set `$env:AI_GENERATION = '31'` first for Illustrator 2027. The math test and the dialog harness use no Adobe SDK, so one run of them covers both editions.

Four probes restart Illustrator, and are run as detached processes so that nothing killing the calling shell can leave Illustrator without its plugins:

```powershell
.\tools\run-detached.ps1 -Probe probe-missing-plugin.ps1 -Arguments '-Phase all'   # the document without the plugin, and back
.\tools\run-detached.ps1 -Probe probe-churn.ps1                                    # document churn with and without the editor active
.\tools\run-detached.ps1 -Probe probe-crash-host.ps1 -Arguments '-Rounds 2 -Arms installed,removed,bare'   # the crashing document work, no plugin call
.\tools\run-detached.ps1 -Probe probe-crash-sequence.ps1                           # the copy, PDF, close, and reopen sequence, one fresh Illustrator per run
```

Move the crash-sequence files to *docs/evidence/history/* afterward; their failed rows would stop *make-release.ps1*.

*probe-crash-host.ps1* takes plugins out of the Additional Plug-ins Folder for its *removed* and *bare* arms, every *.aip* for *bare*, and puts them all back when it ends, however it ends. Nobody else should be using Illustrator while it runs: Illustrator 30.7.0 crashes in about half its trials whatever is installed (section M of the investigation).

*probe-missing-plugin.ps1* takes *FreeDistortPlus.aip*, and only that file, out of the Additional Plug-ins Folder and puts it back from *build\2026\Release* or *build\2027\Release*, however it ends; it does not start unless the installed file is that one. If Illustrator stops answering, the probe can wait on it with the plugin still out: end Illustrator, and the probe puts it back. While it opens the document without the plugin, *tools/watch-alerts.ps1* watches from a second process for any alert Illustrator raises, captures it, and dismisses it; the expected number is zero. Opening Adobe's dialog with this plugin absent needs another plugin's bridge, and uses LiveShear's when it is installed.

`.\tools\capture-view.ps1 -Path <png>` captures Illustrator's document view with `PrintWindow`, without bringing Illustrator forward or touching the mouse or keyboard. `.\tools\canvas-driver.ps1` posts a mouse gesture to the document view; it is kept to show that Illustrator's tools do not receive posted input, and the editor's status line `tool messages` counts what does arrive.

After changing the plugin, `.\tools\redeploy.ps1` builds, quits Illustrator (closing every document without saving), installs, and starts it again.

Probe scripts share *tools/fixtures.jsx*, and work only in their own documents, *fdp-probe.ai*, *fdp-probe-mm.ai*, and the three *fdp-probe-large* ones in the temp folder. Two Illustrator scripting behaviors shape them, and both cost a run before they were understood:

- **A document made active in one call is not yet the current document to a plugin in that call.** Session setup activates the probe document in a call of its own.
- **After page items are removed in a call, items added later in that call are missing from every collection** (`pageItems`, `pathItems`, `getByName`) until the next call. Fixtures register what they create, and `FDP.named` falls back to that registry.

## The test bridge

The plugin answers `app.sendScriptMessage("FreeDistortPlus", selector, arguments)`. The probes use these selectors. A *location* names one Free Distort in an appearance: `2` is post-effect 2, `pre:0` is pre-effect 0, and `paint:1:0` is effect 0 of paint field 1, a fill or a stroke.

| Selector | Arguments | Does |
| --- | --- | --- |
| `version` | | product, version, and a decimal-point check |
| `appearance`, `geometry`, `registry`, `menu groups`, `menu` | | read-only dumps |
| `apply effect` | `name\|key=r:1;key=b:true` | append any live effect by unique name |
| `set param`, `delete param` | `index\|key\|type\|value`, `index\|key` | edit one key of a post-effect, in a fresh copy of its dictionary |
| `edit effect` | `index` | Adobe's own editor for that post-effect, as a double-click would open it |
| `remove effect`, `move effect` | `index`, `from,to` | restack post-effects |
| `undo count`, `undo clear` | | undo and redo transaction counts; forget the current document's history |
| `fd list` | | every Free Distort's location, and the one in focus |
| `fd read`, `fd bounds` | location; `none` for bounds | read, and measure input bounds; `none` asks about the Free Distort an object with none would get |
| `fd write` | `location\|l,t,r,b\|8 numbers` | write a source rectangle and destination quad |
| `fd corner` | `location\|corner\|h,v` | move one corner in on-canvas coordinates |
| `fd append` | none, `paint:field`, or `pre` | add an empty Free Distort on the whole object, inside a fill or stroke, or above them |
| `fd whole` | location | whether that Free Distort's result is the whole appearance, which the drag outline needs, and why not |
| `appearance focus` | `paint:field`, `effect:post:n`, `effect:paint:field:n`, or `none` | move the *Appearance* panel's focus |
| `interaction` | | whether Illustrator may show alerts now |
| `editor open`, `editor status`, `editor refresh`, `editor handles` | `measure` for refresh | the editor's own state |
| `editor command`, `editor double-click` | | what the menu command and a double-click on the tool run, explanations included |
| `editor drag` | `corner\|mode\|cancelAt\|h,v;h,v;...` | run a drag through the editor's drag code; mode is `free`, `axis`, `symmetric`, or `converging`, with `+snap` appended to send the points through snapping as a mouse drag does |
| `editor preview open`, `editor preview points`, `editor preview close` | `corner\|mode\|h,v`, none, none | leave a drag open, read the outline it draws, then release it |
| `editor reset` | | zero the editor's tool-message counters |
| `editor numeric` | `corner\|activate` | open the corners dialog; `0` for activate keeps it from taking the foreground |
| `editor dialog settings` | `offsets=0\|1,preview=0\|1,linked=0\|1`, any of them | set what the corners dialog remembers, and answer what it was; the probes that open the dialog start from positions, preview on, and unlinked, and put a person's settings back |
| `editor corner` | `corner` | select a corner as a click on its handle does; `-1` for none |
| `snap info` | `h,v`, or none | whether Smart Guides answer for the null view and the first view, and what Illustrator's snapping does with a point |
| `units format`, `units parse` | points, text | how the dialog shows a length, and how it takes a field |
| `coords` | `h,v` | a point on Illustrator's ruler, and back |
| `pref` | name | an application preference read as real, integer, and Boolean |
| `tools`, `tool select`, `view` | tool name for select | tool and view inspection |

**Status: a test interface, not an API.** It is unsupported and may change or disappear between any two versions. It ships in the binary so the binary that passes the tests is the binary that ships. Everything it reaches is reachable through Illustrator's own scripting, and it opens no files, sockets, or processes.

**Numbers cross the bridge with a decimal point**, whatever the machine's locale; `Format-AiNumber` in *tools/ai.ps1* formats them that way, and `version` reports how the plugin itself prints 0.25.

## Making a release

The binary that ships is the binary that was tested, so nothing is rebuilt after the tests. MSVC stamps a link time, and the same source built twice gives two different files.

1. Set the version in *plugin/Source/FDPID.h* and commit, so the working tree is clean.
2. `.\tools\probe-build.ps1 -Year 2026 -SdkRoot "<path to>\Adobe Illustrator 2026 SDK"`, and the same for 2027, rebuild both configurations and record the Release binary in *docs/evidence/build.txt* or *docs/evidence/2027/build.txt*: warnings, identity, runtime, dependencies, embedded paths, and its SHA-256.
3. `.\tools\install.ps1`, start Illustrator 2026, and `.\tools\run-detached.ps1 -Probe run-suite.ps1`. When it has finished, quit Illustrator 2026, set `$env:AI_GENERATION = '31'`, and do the same for Illustrator 2027. The suite checks before every probe that Illustrator renders a Free Distort, and stops if it does not. Keep Illustrator's window restored rather than minimized: a capture of the document view behind the corners dialog came out blank from a minimized one. `Start-Ai` in *tools/ai.ps1* shows it without taking the foreground.
4. The checks made by hand, when a person makes them: *record-manual-drag.ps1*, *record-manual-checks.ps1*, *record-manual-appearance.ps1*, and *record-manual-snap.ps1*. They too record the Illustrator that `AI_GENERATION` names. Records of an earlier version move to *docs/evidence/history/*, with their date in the name. Rows whose check by hand was not made read *verified by script* or *untested* in the support matrix, and the release page has to name what nothing covered. Then `.\tools\CornerHarness\build.ps1 -Test`, `.\tools\capture-harness.ps1`, *tools/capture-view.ps1* for *editor-handles-on-canvas.png*, and `python .\tools\make-support-matrix.py`.
5. Replace each *TO FILL IN* in *README.md* and *RELEASE_NOTES.md* with what the tests gave.
6. `.\tools\make-release.ps1` packs both editions, or neither: it refuses unless each binary is the one its year's *build.txt* records and the one installed for that Illustrator, every evidence file postdates the build, the suite has run in both, no check failed, and no *TO FILL IN* is left. It writes *dist\FreeDistortPlus-\<version>-Illustrator-2026.zip* and *-2027.zip*, and the symbol files beside them rather than inside them.

Files in *docs/evidence/history/* are older runs kept for the record, dated in their names, and are not claimed to describe the current binary.

## Before committing

```powershell
python .workspace\tools\housestyle.py --check FreeDistort+
python .workspace\tools\privacy.py --check --tracked FreeDistort+
```
