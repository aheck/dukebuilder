# Duke Builder

![Duke Builder Icon](./icons/icon-256x256.png)

A level editor for Duke 3D built with Qt.

## 2D Mode

![Duke Builder in 2D mode](./pics/DukeBuilder2D.png)

## 3D Mode

![Duke Builder in 3D mode](./pics/DukeBuilder3D.jpg)

## 2D Mode Editor Controls

- **Drawing tool dropdown:** choose Freeform, Rectangle, Circle, or Regular polygon.
  Rectangle uses two opposite corners along the active grid axes; hold Shift on
  the second click for a square. Circle and Regular polygon use a center click
  followed by a radius click. The Sides control sets 3–128 straight walls;
  polygon rotation follows the pointer. Alt disables control-point snapping.
  Click again or press Enter to commit; Escape cancels. Invalid shapes stay
  available for adjustment. Each completed shape is one undo operation.
- **Left click:** place connected wall vertices. Lines can be drawn at any angle.
- **Click the first vertex:** close the current shape and create a sector.
- **Click an existing wall:** connect to it, splitting it at the connection if needed.
  The drawing finishes automatically when the chain and existing walls form a sector.
- **Right click or Enter:** finish the current line chain. It is kept only if its
  walls, together with existing walls, create a sector.
- **Backspace:** remove the last point from the active drawing.
- **Escape:** cancel the active drawing.
- **Middle-mouse drag / Space + left-drag:** pan the map. Hold Space before
  pressing the left button; releasing the mouse ends the pan.
- **Mouse wheel:** zoom around the cursor.
- **Zoom:** the default 100% is a level-design working scale (1024 map units
  span about 82 pixels). Use the status-bar zoom selector to return to 100%.
- **[ / ]:** decrease or increase the snapping grid size, also selectable in the
  status bar. Sizes range from 1 to 4096 map units; the default is 256 (about
  20 pixels at 100% zoom). The drawn grid uses this same spacing at every zoom;
  every eighth line is brighter for orientation.
- **G or the Grid toolbar button:** show or hide the grid.
- **F10 / View → Reorient Grid to Line:** with one line selected, rotate the
  nearest grid axis parallel to it. Drawing and vertex-insertion snapping follow
  the rotated grid; its origin and spacing stay unchanged.
- **F12 / View → Reset Grid Orientation:** restore the default grid axes.
- **T:** enter Sprites mode.
- **Lines mode:** select one or more lines and press Delete to remove them.
  Connected selected lines collapse onto their lowest-numbered endpoint, keeping
  the remaining sector boundaries closed. Surviving sectors retain their
  properties and relative order. Sectors collapsed below three edges disappear.
- **Vertices mode:** hover over a line to preview a new vertex; double-click to
  split the line there. The preview snaps to grid crossings along the line;
  hold Alt for a free position on the line. Shared walls split on both sides.
  Right-drag selected vertices to move them: the grabbed vertex snaps to the
  active grid, including its rotation. Hold Alt to move freely. Multiple selected
  vertices move together without changing their relative positions.
- **Sectors mode, Ctrl+C / Ctrl+V:** copy one or more selected sectors, including
  their sprites, and paste a floating group at the pointer. Right-drag or use M
  to position it; grid snapping applies, with Alt/Option for free movement.
  Releasing the drag or confirming M leaves the group floating. Click outside
  or select something else to settle it; Escape or Delete cancels it. Saving or
  changing editing mode also settles it. Placement is one undo step. The toolbar
  **Connect / Independent** choice also applies during paste preview: Connect
  joins matching exposed destination boundaries (splitting partial edges);
  Independent keeps touching and overlapping geometry separate. Internal portals and
  complete TROR bunches are preserved; connections outside the copy are removed.
  Tags are preserved, so copied effects may still share tag-based behavior.
- **M / Edit → Move selection / Move toolbar button:** move selected vertices,
  lines, sectors, sprites, or the player start without holding a mouse button.
  Move the pointer, then left-click or press Enter to confirm; Escape or changing
  focus cancels. Grid snapping applies; hold Alt/Option to move freely. Each
  confirmed move is one undo step. From the toolbar, movement starts when the
  pointer enters the map; when the toolbar is outside the map, the cursor is
  centered over the selection as movement starts.
- **R / Edit → Rotate selection / Rotate toolbar button:** rotate selected vertices,
  lines, sectors, sprites, or the player start around the selection center. Move
  the pointer for 15° angle increments (Alt for free rotation), enter an exact
  clockwise angle, or use the ±90° buttons. Use **Pick pivot in map** or the
  pivot coordinate fields to change the center. Click or Enter confirms;
  Escape or Cancel discards the preview. Middle-drag and wheel navigation remain
  available. The preview does not change map data; committing creates one undo step.
- **Edit → Mirror selection horizontally/vertically / Mirror toolbar buttons:**
  preview a reflection through the selection center along the active grid axes.
  Horizontal flips the grid X coordinate; vertical flips grid Y. The dialog also
  accepts a custom mirror-axis angle and pivot. Confirm or cancel as for rotation.
  Sector transforms include their sprites and player start, including facing angles.
  Floating sector pastes can be rotated or mirrored before placement; these edits
  remain part of the single paste undo operation.

- **A / Add sprite toolbar button:** in Sprites mode, press A to add a sprite at
  the pointer, then choose its texture. From the toolbar, click a placement point
  first. Escape cancels pending placement; cancelling the texture picker creates
  nothing. Also available in the Edit menu.
- **Sprites mode:** right-click empty space to add a sprite; left-click or
  rubber-band to select; right-drag to move; press Enter with one sprite selected
  (or right-click a sprite) to choose its texture; Delete removes selected sprites.
- **Add starting point** (flag next to Add sprite, also in Edit) switches to
  Sprites mode. Use its dropdown to choose DukeMatch (red DM) or Cooperative
  (blue CO). The flag repeats the last choice. Click inside a sector to place
  a floor-level start facing right, or drag to aim before releasing. Repeat
  until Escape or right-click. The status bar counts the shared player start
  and displays targets set under **Tools → Multiplayer Validation**.
- **Shift+right-click** in Sprites mode opens a menu to add a sprite or either
  multiplayer start, or move the regular player start to the clicked location.
- Select a multiplayer start to edit its **Type**, coordinates and angle.
  **Advanced** includes the original sprite fields, including custom lotags.
- **Player start:** the permanent green P arrow can be selected and right-dragged only
  in Sprites mode; it has no selectable texture and is omitted from selections
  containing ordinary sprites.
- **Alt:** temporarily disable snapping while placing or previewing a point.

Transforms preserve portal connections, loop ordering, wall-side properties,
and complete TROR stacks. Moving selected shared vertices also changes adjoining
sectors; the preview includes their affected walls. Mirroring a whole sector
requires including its connected neighbors. Partial edits to sloped sectors,
incomplete TROR transforms, and mirrored relative-aligned floor/ceiling textures
are rejected with an explanation. World-aligned textures retain their map-axis
alignment; texture properties are retained rather than baking a texture rotation.
Invalid boundaries, newly overlapping sector interiors, and out-of-range geometry
are rejected without changing the map. Arbitrary angles round positions to integer
map coordinates, so undo is the exact way to reverse a committed arbitrary rotation.


Drawing snaps to existing vertices first, then to nearby walls, and otherwise to
the grid. The wall preview shows where the new connection vertex will be placed;
click to start or finish the sector there. Sector fills are shown when a chain is
closed with three or more walls.

The Editor toolbar's **Floor textures** and **Ceiling textures** buttons tile
the corresponding images inside sectors. **Plain fill** restores the original
untextured appearance (the default). Missing textures use the plain fill.
Selection and hover highlighting remain visible in all fill modes.

### Duke for Scale

One **Duke** (`1d`) is 48 height units, or 12,288 Build Z. It approximates the
standing sprite. Eye height and movement clearance are separate measurements.

- In **Sectors** mode, edit **Height** in units or Dukes. Both `72` and `1.5d`
  set a 72-unit room by moving the ceiling while keeping the floor fixed.
  Rooms with varying clearance show a read-only range. Edit their planes directly.
- Floor, ceiling, sprite and player start Z fields accept signed Dukes.
  `-1.5d` means Z −18432. Plain numbers in Z fields retain their Build Z meaning.
  The height filter and TROR extension dialog also accept `d`.
- In **Lines** mode, hover over a shared wall to compare floor heights at that point.
  The step hint checks the 20-unit rise limit only.
- In **3D**, press **U** or use **View → Duke Height Ruler in 3D**. Point at a wall
  to measure it from its base, including individual ledges and overhead sections.
  Ticks start at half-Duke intervals and thin out with distance.

**Player Clearance** colors the local floor-to-ceiling gap for a normal Duke
on level ground. Green means standing (44 units or more), yellow means crouching
(22 to under 44), and red means too low (under 22). On slopes the colors follow
the changing gap. Select a sector to see its height range and tightest clearance
in Properties. In 3D, point at a floor or ceiling for the gap at that point.

These estimates use stock EDuke32 eye heights plus 4 units of overhead clearance.
They measure each sector separately. Steps, open TROR connections, blocking
sprites and moving geometry can change whether Duke can get through.

The Texture Browser has a category sidebar, including **All**, **Used in this
map**, and **Others** for unmapped tiles. Search accepts tile numbers, original
tile names, and aliases such as "pistol" or "pig cop"; multiple words narrow
the results together with the selected category. Double-click a tile to select it.
Used textures refresh whenever the browser opens and include both wall sides,
active overlays, floors, ceilings, and sprites.

The catalog uses the original Atomic Edition
[tile definitions](https://github.com/videogamepreservation/dukenukem3d/blob/master/source/NAMES.H),
with categories and animation-family names added by the editor. Surface categories
also include tile IDs used on walls, floors, and ceilings in the 41 shipped
Atomic Edition maps, covering unnamed building materials. This metadata is
bundled; no game archive is needed to build the catalog. Original tiles
without a known name or family remain searchable by number in Others. Custom
GRPs may replace the artwork at those IDs, so names describe the original game.

To add a neighboring sector, start on an existing wall, draw the new boundary,
and click back on the existing boundary. The sector finishes automatically;
there is no need to retrace the shared wall. Connection points split existing
walls as needed. Boundaries shared by two sectors automatically become two-sided walls
and appear red; outer boundaries remain light gray. Shared vertices move both
sides together. Hover and selection highlighting still apply to either kind of
wall.

When a drawn line splits an existing sector, both pieces keep that sector's floor
and ceiling heights and textures. This also applies to raised inner sectors.

Standalone rooms start 64 units tall (floor Z 0, ceiling Z −16384). This leaves
24 units above Duke’s standing eye height in gravity mode.

New rooms attached to existing sector vertices inherit that sector's floor and
ceiling heights and textures. If several sectors qualify, the first attachment point in
drawing order chooses the source, with the lowest sector number breaking ties.
Other properties are not copied, and existing rooms keep their own heights and textures.

Drawing a closed sector entirely inside another sector creates an inner loop
in the surrounding room and two-sided walls connecting the sectors. Raise the
inner floor (use a smaller Z value) to make a box or platform. Maps saved by
older versions with disconnected overlapping sectors need their topology
repaired; opening them does not automatically join intentional overlaps.

Maps containing overlapping rooms still allow drawing in non-overlapping areas:
create rooms, extend ordinary rooms, or split them between existing vertices.
Only the sectors touched by the drawing are reconstructed; unrelated rooms,
including stacked rooms, keep their geometry and properties. Drawings that affect
an overlapping sector or unsupported loops are rejected when completed, with a
status message and no change to the map. Insert vertices before drawing across
existing wall edges. Splits that would change the first wall used by a slope or
relative texture alignment are also rejected. Editing directly within stacked
rooms does not yet have a floor-selection context.

In Lines mode, select one wall to edit its texture, overlay texture, shade,
palette, texture repeat and panning, flags (`cstat`), hitag, and lotag. For a
two-sided wall, use the Properties panel's Side dropdown to choose Front or
Back, labeled with its sector number. The tick on the selected line points
toward the active side. Each side retains its own values; a one-sided wall
shows only its available side.

Sprite lotag suggestions follow the selected tile: Sector Effectors show effects,
standard enemies and supported pickups show minimum difficulty, and player
sprites show multiplayer start types. Other recognized special sprites explain
channels, sounds, waypoints, lighting phase, or speed in the lotag tooltip.
Unknown tiles keep a numeric editor. All types accept custom numeric tags;
these suggestions assume standard Duke 3D / Atomic tile definitions, which mods
can change. Changing a sprite texture refreshes suggestions without altering tags.

Sanitizers are disabled by default. The debug example above explicitly enables
AddressSanitizer; omit that flag if your development toolchain does not support it.
For a release build, use `Release` for Conan's `build_type` and a separate build
directory, explicitly disabling sanitizers:

```sh
conan install . --output-folder=conan-release --build=missing -s build_type=Release
meson setup build-release --native-file=conan-release/conan_meson_native.ini --buildtype=release -Db_sanitize=none
meson compile -C build-release
```

Existing build directories retain their configured options. Before using an
existing directory for a release, set `meson configure build-release
--buildtype=release -Db_sanitize=none` and rebuild. Switching only `--buildtype`
does not clear an explicitly enabled sanitizer.

## Creating effects

In Sectors mode (**S**), select geometry and choose **Sectors → Create Effect…**
or right-click a selected sector and choose **Create Effect…**. Change the
selection or settings with the window open. Green outlines show the affected
rooms, markers show new sprites, and dashed lines connect linked sprites.
Inspect the changes, then choose **Apply** to commit one undoable edit.
Press **Esc**, choose **Cancel**, or close the window to discard the preview.

| Effect | Selection and settings |
| --- | --- |
| Ceiling door | Select an empty door sector adjoining a higher ceiling. The ceiling closes against the floor. Set the auto-close delay in ticks or choose Off for manual operation. |
| Floor lift | Select a platform adjoining two flat landing heights. Start its floor level with either landing so it can return. |
| Two-way teleporter | Select two sectors. The window places a floor-level effector in each. Set each exit’s facing angle independently. |
| Light switch | Select the room to light. Optionally Shift-click a second room to host the switch. Choose a solid wall and an off shade. The helper replaces the room's floor, ceiling and wall shades and uses the original floor shade for the on state. |

These helpers target flat, untagged sectors outside TROR. The window explains
why a selection cannot be used. Teleporters and switches receive unused channels
across the whole map. The results are ordinary Duke tags and sprites that you
can edit in Properties. Use **F9** to test gameplay.

## Prefab library

Open **Tools → Prefab Library…** (**Ctrl+Shift+P**) and select **Built-in** to see the seven
starter prefabs. Right-click a starter and choose **Save a Copy…** to make
an editable personal version. The originals stay available after updates.

| Starter | How to use it |
| --- | --- |
| Auto-close door | Connect the left and right ends to rooms. Use the door to open it. It closes after 200 ticks. |
| Switch door | Use either wall switch to operate the door. Keep fresh channels selected for independent copies. |
| Teleporter pair | Step onto either central pad. To reposition one end, select both the pad and its surrounding sector. |
| Straight stairs | Connect the left end at floor Z 0 and the right at −8192. |
| Corner corridor | Rotate or mirror the turn to join two 1024-unit passages. |
| Four-way hub | Connect up to four passages to the octagonal room. |
| Shallow pool | Connect the surrounding walkway to a courtyard or indoor room. |

In Sectors mode, select one or more sectors and choose **Edit → Save as Prefab…**
or right-click a selected sector. Give the group a name and optionally add a
category, description and search keywords. The preview includes wall outlines
and sprite markers. Saving leaves the sector clipboard intact.

The library remembers its window size, position, search and sidebar filter.
Double-click a thumbnail or select it and click **Insert** to place a copy.
The window hides when placement begins. Enable **Keep open after insertion**
to keep the library visible across 2D and 3D mode changes. You can browse in
3D and return to 2D to insert prefabs or save a selection. Move the pointer into the map, click to stop
moving, then click outside the selection to commit. Escape cancels placement.
Connect and Independent work as they do for a regular sector paste. Each
placement is one undo operation.

For a self-contained door, include its switch and activators in the selection.
The default **Allocate fresh channels** option keeps linked effects together
and gives each copy unused positive channels. The editor checks hidden geometry
too and keeps multiswitch ranges consecutive. The dialog flags recognized
channels also used outside the original selection. Choose **Preserve original
channels** to keep those connections or **Configure manually** to edit the New
column. Manual values may intentionally link existing effects.

Detection uses standard Duke tiles and selected Sector Effector types.
Unrecognized fields are preserved. Check custom CON effects and remapped
tiles after insertion. A prefab references the active GRP's tile numbers and
does not embed artwork.

Right-click a library entry to rename it, edit details, replace its geometry,
export it or delete it. Use **Import…** to add a shared file to the local
library. Each `.dukeprefab` is a ZIP archive stored in the application's
`prefabs` data directory. Version 1 has exactly three files at the archive root.

- `manifest.json` contains the ID, metadata, version, external channels and placement anchor (vertex 0).
- `geometry.json` contains vertices, walls, sectors and sprites with zero-based local references.
- `thumbnail.png` is a 256 × 256 top-down preview.

Use standard ZIP storage or Deflate compression without encryption or archive
comments. Archives and expanded geometry are limited to 32 MiB each. The
manifest and thumbnail are each limited to 1 MiB.

## 3D Mode Editor Controls

**View → Use In-Game Sprite Sizes in 3D** is on by default. It previews the
standard Duke 3D / Atomic spawn sizes for weapons, ammo, health, inventory,
enemies, multiplayer starts and selected effects. For example, shotgun pickups
use 32 × 32 repeats and most enemies use 40 × 40. Ordinary scenery such as
cacti keeps its map size. Picking follows the displayed size.

Turn this option off to inspect the stored repeats or work with custom CON
scripts and remapped tiles. The setting persists across sessions. It affects
only the preview. Property values, saved maps and prefab data stay unchanged.
The preview does not run game scripts or simulate changes during gameplay.

**View → Show Player Start in 3D** displays a standing player at the map start
using the configured game archive. The marker faces the starting direction
and stands on the local floor. It hides within 512 horizontal map units of
the camera. Use it to judge the size of doors, furniture and rooms. The marker
is a visual guide only. It cannot be selected and adds no sprite to the map.
The visibility setting persists between sessions.

Configure a game archive containing ART tiles and PALETTE.DAT (normally
DUKE3D.GRP) in **Settings → Game Data**. While mouse look is active, left-click a
highlighted surface or sprite to select it in orange; click it again to deselect.
After mouse look is released, the first left click resumes it without changing the selection.
**Shift+click** adds or removes a surface or sprite. A plain click replaces a
multi-selection. **Ctrl+wheel** shades the entire selection relative to each
surface's current value, as one undoable edit. Wheel height, Alt+wheel slope,
texture choice/paste, panning, scaling, and wall-scale reset also support
multi-selection. Each action validates and commits the whole batch together.
Height edits skip walls; slope edits affect only floors and ceilings. Texture
choice and paste include sprites, while surface panning/scaling skip them.
Right-click opens one texture picker for the selection; Ctrl+C still samples
the highlighted texture. Relative heights and texture offsets are preserved.
Selection survives property edits and undo/redo, but clears when returning to 2D
or when restored geometry changes invalidate its identities.
Mouse-wheel edits keep targeting the selection when you look away. Escape clears
the selection while keeping mouse look active. Press Escape with no selection to
release the mouse. Press **Q** over the map to enter 3D,
and **Q** again to return to the same 2D view. **View → 3D Mode** also switches
views; when the pointer is outside the viewport it uses the 2D view's center.

The slim 3D status bar keeps control help on one line beside operation messages.
A separate field shows shade once: for the selected surface when present,
otherwise for the highlighted surface.
With multiple selections it shows the count and their shared shade, or “mixed”.

The camera starts at the map point under the cursor, or just inside the nearest
sector when the cursor is outside. Its height is placed between the local floor
and ceiling, accounting for slopes; its initial angle follows the player start.
Each entry renders a fresh snapshot of the current edits, without saving the map
or modifying the player start. Invalid/incomplete maps produce an explanatory
message and remain in 2D. The renderer currently uses the first configured GRP
it can render with; it does not combine multiple archives.

- **G:** toggle gravity in 3D. Each session starts in free flight. Gravity
  settles the camera 40 units above the floor where space allows, climbs
  steps up to 20 units high and lets you fall from ledges.
- **W/S:** move forward/backward. Only free flight follows the viewing pitch.
- **A/D:** strafe horizontally. With a multi-selection containing walls, **A**
  instead aligns connected selected wall textures to the pointed-at selected
  wall. The reference and texture scales stay unchanged; the operation is one
  undoable edit. Different textures, incompatible vertical scales/flips,
  disconnected walls, and ambiguous portal sides are skipped with a status
  message. Integer panning can leave small errors, and closed loops may retain
  a seam. **Shift:** move faster.
- **Mouse:** look around (captured on entry).
- **Escape:** clear the selection; with no selection, release the mouse.
  **Left click:** capture it again.
- **H:** toggle surface highlighting (enabled on entry). A crosshair marks the
  aim point while captured; a cross cursor follows the released mouse.
- **Mouse wheel:** raise/lower the highlighted sprite, floor or ceiling by 1024 Build Z
  units per notch, or 128 with **Shift** held. Wheel-up raises it; wheel-down lowers it. Walls are unaffected.
  Height edits update the map, persist on return to 2D, and are saved normally.
  Changes that would invalidate the map are rejected with a status message.
- **Ctrl+wheel:** change the selected surface's shade, or the highlighted surface
  when nothing is selected. Works on floors, ceilings, wall sides, and sprites.
  Wheel-up darkens and wheel-down brightens by 1 per notch, limited to -128–127.
- **Alt+wheel:** change the highlighted floor/ceiling slope by 256 per notch.
  **Shift+Alt+wheel:** use fine steps of 16. Wheel-up
  increases the signed slope; wheel-down decreases it. Nonzero slopes enable
  the sloping flag; returning to zero clears it. Set the first wall in 2D to
  choose the slope axis. Changes that invalidate the sector are rejected.
- **Ctrl+C / Ctrl+V:** copy/paste the highlighted surface's texture tile between
  walls, floors and ceilings. Offsets, scale and other properties are preserved.
  The copied tile remains available when switching between 2D and 3D.
- **Right click:** choose a texture for the highlighted sprite, wall, floor or ceiling.
  Cancel leaves the map unchanged; mouse look resumes if it was captured.
- **Arrow keys:** pan the highlighted wall, floor or ceiling in texture X/Y
  coordinates, one offset unit per press (wrapping from 0 to 255).
- **Shift+arrows:** resize the highlighted texture. Right/Up enlarges; Left/Down
  shrinks. Walls have independent horizontal/vertical scaling. Build floors and
  ceilings support only two uniform sizes, selected with these same keys.
  Texture edits persist in the map and save normally.
- **Q:** return to 2D.

Gravity checks sector walls and slopes. Sprites and gameplay effects are ignored. The
libduke renderer's current rendering limitations also apply here.

`meson test -C build` includes camera-placement and snapshot tests. For a desktop
OpenGL integration check, run `./build/view3d-smoke /path/to/DUKE3D.GRP`; it checks
repeated Q toggles, textured frames, resizing, surface-height editing, validation
and save persistence.

## Full screen

Press **F11** or choose **View → Full Screen** in either 2D or 3D mode.
Press **F11** again to return to the previous window size or maximized state.

## Shortcut help

**Help → 2D Mode Shortcuts** and **Help → 3D Mode Shortcuts** open resizable,
scrollable rich-text references. **F1** opens the reference for the current mode.
The windows can stay open while you edit; reopening one brings the same window
forward. Opening help releases the mouse in 3D. Click the viewport to resume
mouse navigation afterward.

## Checking a map

Use **Tools → Check Map** (**F4**) to run the same validation used by Save,
without writing a file. It checks exported geometry, references, field ranges,
format limits, sprite placement, and the player start. Finish or cancel any
unfinished drawing before checking.

**F4** opens or refreshes the **Map Problems** window. Leave it open while
editing. Click a finding to select and center its sector, line side, sprite or
player start in 2D with properties visible. Map-wide findings have no location.
Edits invalidate old results. Press **F4** or click **Recheck** after a fix.
Checking leaves map data and undo history unchanged.

**Save errors** prevent export. Independent errors are listed together.
Structural problems can prevent later checks, and some geometry checks report
only the first failure. Recheck after repairs to see any remaining errors.

**Effect warnings** flag suspicious standard Duke links, including missing or
ambiguous teleporter destinations and unmatched switches, touchplates or
activators. The checks recognize one-way exits and multiswitch channels.
Custom CON logic, remapped tiles and indirect triggers may explain a warning.
Warnings never block saving. Use **F9** to test behavior in game.

For multiplayer maps, choose **Tools → Multiplayer Validation** and set
DukeMatch and Cooperative independently to Off or 2–8 players. Both default
to Off. Settings apply to all maps in the current window until changed or
closed. Press **F4** to see the report after save validation passes.

Each enabled mode counts the regular player start plus its own APLAYER sprites
(tile 1405, lotag 0 for DukeMatch or 1 for Cooperative). Check Map flags missing
starts, more than 16 total starts per mode, and unsupported APLAYER lotags.
Click a location-specific finding to inspect it.

The checks estimate standing clearance (10,240 Build Z units), wall clearance
(164 map units), same-sector overlaps and hazardous floor textures. They use
the saved geometry and cannot predict moving sectors or mod-specific behavior.
Multiplayer findings never block saving.

3D mode uses less restrictive preview validation: it retains field-range and
reference checks but permits intersecting walls and imported effect geometry.
Existing sprite sector membership is preserved for rendering. This lets maps
such as the original E1L1 enter 3D mode even when strict geometry checks fail.
Save and Check Map still apply the full validation rules.

## Autosave and recovery

Duke Builder writes a recovery snapshot every minute while there are unsaved
changes. These snapshots are separate from your `.map` files and do not change
the saved/unsaved state. They preserve unfinished drawings, untextured sprites,
and other work that cannot yet be exported as a valid Build map. Active drags and unfinished rectangle, circle, or regular-polygon previews
are skipped until the next interval. Both 2D and 3D edits are included; the 3D
preview's temporary player position is never stored.

After an interrupted session, startup offers **Recover**, **Discard**, or
**Later**. Recovery opens the work as an unsaved map and requires **Save As**;
it never overwrites the original automatically. Later leaves the snapshot for
a future launch. If multiple interrupted sessions exist, the newest is offered
first; recovering one leaves the others available on a subsequent launch.
Undo history and camera/selection state are not recovered.

Successful saves, successful New/Open operations, and an accepted normal close
remove the current session's recovery snapshot. Cancelling a close or failing
a save keeps it. Each running instance has its own locked snapshot, replaced
atomically. Invalid or unsupported snapshots are reported and left on disk.
Autosave write errors appear in the status bar.

Snapshots are stored in the `recovery` subdirectory of Qt's application-local
data directory (normally `$XDG_DATA_HOME/Duke Builder/Duke Builder` on Linux,
falling back to `~/.local/share/Duke Builder/Duke Builder`, and beneath
`%LOCALAPPDATA%` on Windows). No game artwork is copied into recovery files.

### Editing overlapping rooms

The toolbar **Connect / Independent** choice applies to every drawing tool and
sector paste. **Connect is the default**, and the last choice is remembered.
Independent creates fresh geometry without splitting or welding existing sectors.
Paste connections join opposing exposed edges, not arbitrary overlapping interiors;
ambiguous destinations require isolation or Independent mode.

Overlapping object clicks offer a target chooser with a live outline preview and
sector actions to edit, hide, or isolate the chosen layer. Starting a drawing at an
ambiguous location asks which sector to attach to and grays out the others.
Alternatively, select sectors and use **Sectors → Toggle sector isolation** (or
press **I**) or use **Edit height range…** to set an optional editing scope.
Press **I** again to restore the previous scope. Grayed-out geometry is excluded from picking,
snapping, and drawing. The status bar shows the scope; **Show all sectors** resets
it and unhides everything. **Focus selected height range** derives the range from
selected sectors. **Hide selected sectors** (Ctrl+H) excludes even same-height
rooms completely; **Show hidden sectors** (Ctrl+Shift+H) restores them while
retaining the height filter. Hidden and dimmed sectors cannot be picked, snapped
to, or used as automatic connection targets. Height filtering uses Build Z (smaller values are higher), including slope
bounds. A filter containing ambiguous overlapping rooms still does not authorize
merging them: the drawing is rejected until its target is resolved.

**Draw independent sector** switches the toolbar choice to Independent and starts a separate room without attaching to existing
geometry, even at coincident coordinates. Scoped drawing supports splitting rooms,
inserting inner loops, and attaching rooms. Intersections with editable boundaries
are split transactionally; real portal counterparts are updated even when the
neighbor is outside the filter. Unrelated overlapping rooms are retained.

Drawing and moving geometry are undoable; undo/redo also restores the editing
scope. Invalid changed boundaries are rolled back instead of silently deleting
sectors. Topology operations other than drawing may reset the scope when sector
identities change. Unsupported splits that would change a slope or relative
texture alignment's first wall, and ambiguous effect loops, remain blocked with
an explanation. Sprite creation in overlapping rooms also resolves the target
sector and uses its local floor height.

### Editing TROR layers

New to TROR? Open **Help → Mini Tutorials → TROR: Stacked Rooms (Beginner)** for a
step-by-step example with a larger upper room and a smaller lower room.

Select a sector in a TROR stack to reveal **TROR Layers** above Properties in
2D. Each row groups sectors connected by ordinary wall portals; rows follow
TROR connections from top to bottom. Height ranges include slopes, and tooltips
show sector IDs, connected layers above/below, and bunch IDs. Branches appear as
separate rows. Cyclic connections use height and sector ID as a stable fallback.

Click a row to edit that layer. The active row is marked **editing**, while
surrounding geometry is dimmed. Camera position and zoom stay unchanged.
**Show all layers** clears the editing filter for the whole map. The list stays
available when selecting walls, vertices, or sprites in the stack, or when
clearing selection; selecting an unrelated area hides it. Layer navigation
creates no undo entries, and the list refreshes after edits and undo/redo.

**TROR** provides layer isolation, navigation above/below,
and commands to extend a selected sector's ceiling upward or floor downward.
Extension creates a matching room and isolates it for editing. To connect two
existing rooms, select both sectors and choose **Connect selected sectors**;
their boundaries and connecting planes must match. Disconnecting a ceiling or
floor removes its entire bunch connection, leaving the rooms intact. These map
changes are undoable. Layer navigation itself does not change the map.

Layers use ordinary wall-portal connectivity, not fixed height bands. Isolation
limits picking and drawing, but explicit TROR constraints still apply: moving a
linked vertex or splitting a linked wall updates its counterparts even in hidden
layers. Connected plane heights and slopes also change together. Textures and
shades remain independent. Entering 3D respects the isolated layer; **View → Show
solid TROR planes** (**T** in 3D) displays the interfaces as a labeled texture on
black, making them available for surface editing.

Version 9 repurposes connected surfaces' X panning and linked walls' lotag/extra
fields. Creation asks for confirmation before resetting these fields; properties
show bunch/link information instead. Recovery files retain the connections.
Existing multi-sector bunches are supported, but creation connects one sector
to one sector, and sloped connections currently require that arrangement.
Drawing that reconstructs a connected sector is rejected; drawing in unrelated
rooms remains available. Sector joining and sector, wall, or vertex deletion
are blocked while the map contains TROR. Disconnect the relevant connections
(all connections for these deletion/join operations) before restructuring rooms.

Use **File → Save** (Ctrl+S) or **Save As** (Ctrl+Shift+S) to write a
Build `.map` file. Saving automatically uses version 7 for maps with at most
1,024 sectors, 8,192 wall sides, and 4,096 sprites; exceeding any of those limits
selects version 8 (up to 4,096 sectors, 16,384 wall sides, and 16,384 sprites).
Maps with TROR connections always use version 9, with the version-8 count limits;
removing all connections restores automatic version-7/version-8 selection.
Shared lines count as two wall sides. This also means a version-8 map that fits
the version-7 limits is saved as version 7. Save remembers the filename until you start a new
map. Existing files are replaced only after validation and writing succeed.

Finish or cancel any active drawing before saving. The player start must lie
inside a closed sector, between its ceiling and floor. Sprites must have a
texture and lie inside a sector. Errors identify invalid placement, geometry,
field values, or format limits so they can be corrected in the editor.

Export preserves numeric X/Y/Z coordinates, rounds fractional coordinates to
integers, and converts degree angles to Build's 0–2047 angle range. Sector
numbers and first-wall selections are preserved; shared lines produce two
linked wall records with independent properties. Sprite and player sector
numbers are determined from the exported geometry, retaining imported sector
membership when it still matches the position. Ambiguous placement inside
overlapping sectors without a matching imported membership is rejected.

The classic limits are 1,024 sectors, 8,192 wall sides, 4,096 sprites, and texture
numbers 0–6,143, matching the original
[Duke 3D definitions](https://github.com/videogamepreservation/dukenukem3d/blob/master/source/BUILD.H).
Textures are referenced by tile number; their artwork is supplied by the game.

Configure the executable in **Settings → EDuke32**, then use
**Testing → Run in eDuke32** (F9) to test the current map. New or modified maps
are saved first. Canceling or failing to save stops the launch.

Use **Ctrl+F9** to test a temporary copy, including unsaved edits, without
saving the original map or changing its player start. This also works for
unnamed maps. If your desktop reserves Ctrl+F9 for workspace switching,
use **Ctrl+Shift+F9** instead.

- In 2D, **Testing → Run in eDuke32 from Cursor** uses the unsnapped cursor
  position and the map's original facing direction. The menu uses the last
  position in the viewport. For overlapping sectors, isolate the desired
  sector first.
- In 3D, **Testing → Run in eDuke32 from Camera** uses the camera position,
  height, and horizontal facing direction. Move inside a sector before testing.

The editor removes the temporary map when the game exits. Both commands
use the same difficulty and enemy settings.

The executable receives `-usecwd -nosetup -j <map directory> -map <map filename> -s#`, mapping
Piece of Cake through Damn I'm Good to EDuke32 skills 1 through 4. **Enemies: Off** adds EDuke32's `-m` option
before the skill option, so the no-monsters flag and selected difficulty both take
effect. On macOS, you can select an EDuke32 `.app` bundle or its executable.
For an app bundle, the launcher looks in `Contents/MacOS` for `eduke32`
(case-insensitive), or uses the only executable file when there is exactly one.
If multiple other executables exist, select the desired binary directly.
The executable receives the same map arguments. The working directory
is the directory containing the configured bundle or binary.
On Windows, select `eduke32.exe`; the launcher
uses its absolute path and passes arguments directly through Qt, supporting
spaces in both the executable and map paths without a command shell.

## Wall texture scale

New walls use 16 horizontal map units per texture pixel (`xrepeat` is wall
length / 128, rounded and limited to Build's 1–255 range). Vertical repeat starts
at 8. Imported maps retain their stored repeats. Resizing walls preserves their
current density, including custom scales; splitting also continues texture
panning along both wall sides. Build's integer repeat/panning limits can cause
rounding differences, particularly on very short or very long walls.

Use **View → Reset Texture Scale** on the selected wall side in 2D or highlighted
wall in 3D; **R** does the same in 3D. This resets horizontal density and vertical
repeat without changing textures or offsets.

## Stick sprites to walls

In **2D sprite mode**, select a sprite and press **O**. In **3D**, point the
crosshair at a visible sprite and press **O**. The sprite is highlighted when
selected. **Sprites → Stick Sprite to Wall** is also available.

The sprite snaps to the nearest wall of its own sector (including two-sided
walls), regardless of its angle. It becomes wall-aligned, faces into the room,
and sits slightly off the wall to avoid flicker. Height, texture, tags and
unrelated flags are preserved. This is a one-time placement; it does not follow
later wall movement. This intentionally differs from Build's directional
ornament command.

## Create stairs

Choose **Create Stairs** next to the gradient buttons in the 2D toolbar.
Your selection determines where the stairs go.

- In **Sectors mode**, select one four-sided corridor. The tool prefers
  opposite portals and otherwise uses the longest run. The corridor can
  taper or skew if the cuts fit on its walls at integer map coordinates.
- In **Lines mode** with **Connect** enabled, select one single-sided wall
  and move the pointer outward. Hold **Alt** for unsnapped depth. Press
  **Space** to lock the length and drag the **Width**, **Shift** and **Bend**
  handles. Press **Space** again to resume positioning.
- Select two facing single-sided walls to bridge the gap between them.
  The walls can have different widths.

Use the **wheel** or **− / +** to change the count. **Click** or press
**Enter** to apply as one undoable edit. **Right-click** or press **Esc**
to cancel. The generated sectors stay selected in Sectors mode.

With two landings at different heights, **Fit** distributes the height
difference using the same rounding as Floor Gradient. Eight rises between
two existing landings need seven new treads because the destination supplies
the last surface. **Rise − / +** adjusts the desired rise in 256 Z increments.
In Fit mode this changes the count to keep both landings fixed. **Reverse**
switches to manual heights and reverses the rise. **Level** creates the
geometry with a flat floor for later editing.

**Ceiling** cycles through keeping the original height, following the floor
to preserve headroom, and matching both landing ceilings when available.
The preview reports the tightest tread clearance and warns about high steps.
These estimates do not account for sprites or effects. The tool requires
flat, unlinked landing and corridor planes. If a placement fails, adjust
the preview or cancel without changing the map.

## Floor and ceiling gradients

In **Sectors mode**, select at least three sectors of any height.
Click **Create Floor Gradient** or **Create Ceiling Gradient**
on the toolbar. The two end sectors stay fixed. Each intermediate sector gets
an equal step in height, rounded to the nearest Build Z coordinate. Selection
order does not affect the steps. Shared walls define the order along a single
chain, including bends. For independent rooms, branches or loops, the editor
sorts sector centers left to right or top to bottom. It prefers the axis
whose endpoints span both floor and ceiling changes, using the full selection
width and height to break ties. This also applies when the ends of a chain
are level on the chosen surface. If neither axis gives a height difference,
the selection stays unchanged. The status bar reports the endpoints and step size.

The selection stays active so you can apply both gradients. Each button press
is one undoable edit. Existing slopes are preserved.

## Joining sectors

In **Sectors mode**, select the sector whose properties you want to keep, then
Shift-click additional adjacent sectors. Choose **Tools → Join Sectors** or press
**J**. The selection must be connected through shared two-sided walls.

Shared boundaries are removed; the resulting sector takes all sector properties
from the first selected sector. Surviving boundary walls retain their own side
properties, including links to unselected neighbors. Inner sectors can be joined
into their surroundings; unselected holes remain. Sprite and player-start sector
references are remapped without changing their positions. The resulting sector
remains selected. Sector numbers after removed records may change.

When several sectors are added in one selection-change event, sector number is
the tie-breaker. Click the desired source first to make the property choice
explicit. Disconnected or branching boundaries are rejected without changing the
map. If the source first wall would disappear and is needed for a slope or
relative texture alignment, choose a surviving outer first wall before joining.
The source heights replace those of the other selected sectors; check player and
sprite placement afterward. A source slope that crosses the opposite surface in
the enlarged sector is rejected.

## Deleting sectors

In **Sectors mode**, select a sector (Shift-click to select more) and press
**Delete**. This removes the selected sector interiors and their sprites.
Boundaries still used by neighboring sectors remain, with those neighbors' wall
properties intact, and become one-sided solid walls. Deleting an inner sector
therefore leaves a void hole in its surrounding sector; it does not fill the hole
or merge the two sectors. The result saves and reloads as a sector with inner loops.

The player-start marker is retained. If its sector was deleted, move it into a
remaining sector before saving. Maps containing void holes remain editable: continue drawing rooms and platforms,
splitting surrounding sectors, or editing and deleting boundary edges. Empty
interiors remain empty through these edits and through saving and reopening.
You can also draw a separate room inside a void without filling the space around
it. Restrictions on overlapping or effect geometry still apply.

In **Vertices mode**, **Delete** removes selected vertices and reconnects their
neighboring walls, including both sides of a shared wall midpoint. Each surviving
sector side uses its incoming wall's properties. Sector properties and loops are
preserved. Junctions with more than two incident walls, loops reduced below three
vertices, intersecting/inverted boundaries, and changes to a first wall needed by
slopes or relative texture alignment are rejected without changing the map.

Sprites display a facing arrow in every 2D mode. It follows the sprite's Angle
property (0° right, 90° down, 180° left, 270° up), while the texture thumbnail
stays upright. The arrow stays visible at a fixed screen size when zooming.

## GRP File Manager

Select a file to preview CON/text contents, MAP information, or paged ART
thumbnails. ART previews use the archive's `PALETTE.DAT` when available, otherwise
a labeled grayscale palette. Text previews show up to 256 KiB. Previews include
unsaved archive edits. Double-click a MAP to open an unsaved copy in DukeBuilder;
saving that map asks for a separate filename and does not modify the archive.

A compact toolbar provides the common archive actions; hover an icon for its
label. The **File** and **Edit** menus contain all commands. Right-click the file
list for extraction, replacement, deletion, append, and undo/redo commands.
Right-clicking within a multi-selection keeps that selection. The status bar
shows file count, total contents size, selected count, and pending changes.

Shortcuts: **Ctrl+N** New, **Ctrl+O** Open, **Ctrl+S** Save,
**Ctrl+Shift+S** Save As, **Ctrl+I** Append, **Ctrl+E** Extract Selected,
**Ctrl+Shift+E** Extract All, **Ctrl+A** Select All, and **Delete** to delete
selected entries. Standard shortcuts follow platform conventions.

The **Edit** menu provides undo/redo for appending, replacing, and deleting files
(Ctrl+Z / Ctrl+Y). A multi-file operation is one undo step. The **Change** column
marks added and replaced entries; the status bar also counts pending deletions.
Saving resets the change indicators without discarding undo history. Undoing back
to the saved contents clears the unsaved marker. Opening or creating another
archive clears history. Selection and scroll position are retained across list
refreshes, and undoing a deletion restores the deleted selection.

When appended files have names already present in the archive, choose **Replace**,
**Skip**, or **Cancel**. **Apply to all remaining conflicts** repeats that choice
for the current batch. Replacements keep the existing entry's position. Cancelling
an append discards the whole pending batch, including any replacements.

Extraction asks before overwriting existing destination files, with the same
choices. Conflict prompts are resolved before extraction starts, so cancelling
at a prompt writes no files. Individual files are written through temporary files
to avoid truncating an existing destination if its write fails. An I/O failure
after extraction begins can still leave earlier files successfully extracted.

## Requirements

- Qt 6 (Core, Gui, Widgets, OpenGL, OpenGLWidgets, and Test)
- zlib (included in the Conan Qt dependency graph)
- Python 3 (including the packaging and prefab interoperability tests)
- Conan 2 when using the Conan dependency setup below
- Meson
- Ninja
- A C++17 compiler
- A configured and built `../libduke` checkout with its renderer enabled
- Desktop OpenGL 4.1

Create a Conan profile once if you do not already have one:

```sh
conan profile detect
```

Install the dependencies and generate the Meson native file:

```sh
conan install . --output-folder=conan --build=missing -s build_type=Debug
```

Build the libduke renderer (after its Conan dependency setup):

```sh
meson setup ../libduke/build ../libduke \
  --native-file ../libduke/build/conan_meson_native.ini \
  -Drenderer=enabled
meson compile -C ../libduke/build
```

Duke Builder statically links libduke and libduke-render from `../libduke/build`.
Both archives are required; no libduke shared libraries are needed at runtime.
On Windows, the build explicitly selects `libduke.a` and `libduke-render.a` when
present, instead of assuming MSVC-style `.lib` filenames. Otherwise it uses the
compiler's normal static-library lookup. Build both projects for the same target
architecture with compatible toolchains; renaming an archive does not make
incompatible object files compatible.
Qt's OpenGLWidgets module hosts the renderer; no Sokol window or event loop is used.

For static Qt on Linux, configuration checks whether Qt's declared dependencies
can link its hashing implementation. Only if that fails and adding `libb2` fixes
it does the build add the workaround for incomplete Qt package metadata. Windows
and shared Qt builds do not acquire an explicit `b2` dependency from this workaround.

Configure and build the application:

```sh
meson setup build --native-file conan/conan_meson_native.ini --buildtype debug -Db_sanitize=address
meson compile -C build
```

Run it:

```sh
./build/dukebuilder
```

## Running tests

After configuring the `build` directory, use `./run-tests.sh` or `meson test -C build`
to run all automated tests. Each test belongs to one primary suite.

| Script | Meson suite | Coverage |
| --- | --- | --- |
| `./run-unit-tests.sh` | `unit` | Geometry, camera, textures, tags and launch arguments |
| `./run-integration-tests.sh` | `integration` | GUI workflows, map files, recovery and bundled resources |
| `./run-system-tests.sh` | `system` | Windows installer helper and Linux desktop integration |

Two additional scripts select subsets of the integration tests. Use
`./run-gui-tests.sh` for headless Qt workflows and `./run-persistence-tests.sh`
for map serialization, TROR, recovery and the MainWindow suite. Each script forwards arguments to
Meson, so `./run-unit-tests.sh --list` lists the unit tests. On platforms
without Bash, use `meson test -C build --suite gui` or substitute another
suite name.

Test sources live in `tests/unit`, `tests/integration` and `tests/system`.
Shared test helpers live in `tests/fixtures`. Run the optional 3D smoke test
separately on a desktop with `./build/view3d-smoke /path/to/DUKE3D.GRP`.

### Integration checks

The MainWindow tests exercise save and recovery dialogs, interrupted sessions,
property edits, shortcuts and the callbacks that transfer 3D edits into the
document. They also verify that a failed 3D startup returns to the editor.
Rendering and picking require the desktop smoke test.

The geometry sequence tests replay undo and redo after each operation, including
200 edits with a fixed random seed. Run a specific group with Meson.

```sh
meson test -C build geometry-sequences map-roundtrip --print-errorlogs
meson test -C build mainwindow --test-args="testStartupRecovery testPartialSaveAndRetry"
```

The round-trip tests generate fixtures for effects, holes, overlapping rooms,
TROR and large maps. To check local maps too, pass their paths before any Qt
Test arguments.

```sh
./build/map-roundtrip-test /path/to/maps/*.MAP
```

The test writes temporary copies, reopens them and compares the imported
document both unchanged and after one floor texture edit. It reports import
errors, strict export validation failures and changes to unrelated map data.
Local maps are optional and are never overwritten.

## Continuous integration

[The build-and-test workflow](.github/workflows/ci.yml) runs on pushes, pull
requests, and manual dispatches. It builds the application, manual GPU smoke
test executable, and regression tests on Ubuntu 24.04, macOS 15, and Windows
Server 2022 with MSVC x64. It runs the automated Meson tests, including the
Windows installer helper tests, and uploads Meson build/test logs on every run.
The GPU smoke test still requires a desktop OpenGL context and local game data;
it is compiled but not run in this workflow. Release packaging, signing, and
publishing are separate from these jobs.

CI uses **Conan 2.28.1** to install the dependencies in `conanfile.txt`, with
[profiles/ci](profiles/ci) selecting shared Qt on every platform. It detects
the runner's compiler, builds in Release mode with C++17 (GNU extensions enabled
on Linux for Qt's required `__int128` support), and uses the shared
release runtime (`/MD`) on MSVC. Meson 1.12.1 and Ninja 1.13.0 are pinned too.
Both projects consume the generated Conan native file. The sibling libduke
checkout is pinned in the workflow; update its `ref` when adopting new APIs.
Its renderer is enabled, while its viewer and Check-based tests are disabled.

Conan downloads matching binary packages when available and builds missing
ones. CI caches a Conan package archive keyed by OS, architecture, resolved
compiler profiles, dependency recipe, and CI configuration. Compatible older
caches can supply unchanged dependencies. The archive excludes source/build
trees and is saved immediately after dependency installation, before application
builds or tests can fail. A cold Qt build can take considerably longer; jobs
allow up to three hours. Conan's system-package integration installs required
OS libraries on the runner, including after restoring cached packages.

To reproduce the build, use the libduke revision listed in the workflow in
`../libduke`. On Windows, start from an x64 Visual Studio 2022 developer shell.
CI activates Conan's build and runtime environments using Bash on Linux/macOS
and PowerShell 7 on Windows. These environments supply the Qt plugin and shared-library
paths; no separate Qt installation is needed.

```sh
python -m pip install conan==2.28.1 meson==1.12.1 ninja==1.13.0
```

On Linux, use your distribution's `pkg-config` so system OpenGL libraries are
discoverable. On Ubuntu, install the prerequisites with:

```sh
sudo apt-get update
sudo apt-get install -y pkg-config libgl1-mesa-dev libxkbcommon-dev libegl1-mesa-dev
pkg-config --print-provides gl --print-errors
```

On macOS and Windows, install `pkgconf` with `python -m pip install pkgconf`.
Then install the Conan dependencies:

```sh
conan profile detect
conan install . --output-folder=conan-ci --build=missing -pr:a=profiles/ci -g VirtualBuildEnv -g VirtualRunEnv
```

On Linux/macOS, activate the generated environments in Bash:

```sh
source conan-ci/conanbuild.sh
source conan-ci/conanrun.sh
```

On Windows, activate them in PowerShell 7:

```powershell
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
. ./conan-ci/conanbuild.ps1
. ./conan-ci/conanrun.ps1
```

Then configure, compile, and test in the same shell:

```sh
meson setup ../libduke/build-ci ../libduke --native-file=conan-ci/conan_meson_native.ini --buildtype=release -Db_sanitize=none -Drenderer=enabled -Dviewer=disabled -Dcheck_tests=false
meson compile -C ../libduke/build-ci
meson setup build-ci --native-file=conan-ci/conan_meson_native.ini --buildtype=release -Db_sanitize=none -Dlibduke_build_dir=build-ci
meson compile -C build-ci
meson test -C build-ci --no-rebuild --print-errorlogs
```

The GUI regression tests select Qt's `minimal` platform plugin and built-in
`Fusion` style, and need no display server.
The AppImage script continues to use the separate static-Qt configuration
described below.

## Linux AppImage

The AppImage uses the artwork from `icons/`, with a 256-pixel PNG for its
desktop icon and 16, 32, 48, 64, 128, and 256-pixel PNGs installed in the hicolor
icon theme and embedded for window icons. Larger source artwork is reserved for
the macOS bundle icon.

The optional packaging script creates a single x86-64 AppImage, with libduke
and its renderer linked statically and the remaining redistributable runtime
libraries collected by linuxdeploy. Game data and EDuke32 are not included.

After configuring and building libduke with its renderer enabled, configure a
separate release build (the debug example above opts into AddressSanitizer):

```sh
meson setup build-appimage --native-file=conan/conan_meson_native.ini \
  --buildtype=release -Db_sanitize=none --prefix=/usr
./scripts/build-appimage.sh build-appimage
```

The result is `dist/DukeBuilder-0.1.0-x86_64.AppImage`, using the version from
Meson. An optional second argument chooses the output directory. The script
builds the project, stages only runtime installation files, bundles dependencies,
and removes its temporary AppDir after packaging. Existing artifacts are replaced
only after packaging succeeds. It requires Meson, Python 3, curl, coreutils and
binutils (`readelf` and `strip`). The first invocation downloads a pinned linuxdeploy release
with its bundled AppImage output plugin and a pinned AppImage runtime; every
invocation verifies both SHA-256 checksums.
The tool is cached in `dist/.tools`. Packaging uses extraction mode, so FUSE is
not required on the build machine. The current Conan Qt configuration links its
XCB and GLX plugins statically; a dynamic Qt build would need additional deployment
support.

For public releases, build **all dependencies, including Qt and libduke**, on the
oldest Linux baseline you intend to support, ideally in a reproducible container.
Building an AppImage on a newer distribution does not lower its glibc requirement.
The host still needs working graphics drivers and OpenGL 4.1. Test the artifact
on a clean supported desktop, including loading game data and entering 3D mode.
Users can run it with:

```sh
chmod +x DukeBuilder-0.1.0-x86_64.AppImage
./DukeBuilder-0.1.0-x86_64.AppImage
# Without FUSE:
./DukeBuilder-0.1.0-x86_64.AppImage --appimage-extract-and-run
```

The desktop entry intentionally takes no filename argument: opening maps is
currently handled through Duke Builder's File menu.

## macOS application bundle

`build-mac-app.py` deletes and recreates `build-mac`, configures Meson with
`--buildtype=release -Db_sanitize=none`, builds the `dukebuilder` target, and
links Qt 6.11.1 and the Cocoa and JPEG plugins statically by default. Existing files and Meson
settings in the selected build directory are discarded on every invocation.
Run it on macOS with Python 3.9 or newer, Meson, Ninja, and the Xcode command
line tools installed. The script also configures and builds `../libduke` and
its renderer in `../libduke/build-mac-release` with sanitizers disabled and
links the app against those static archives. The development build in
`../libduke/build` is preserved. Release archives and bundled binaries are
checked for sanitizer symbols before publication.

Generate Conan's native file in `build` before packaging. The script checks
the Qt version against `conanfile.txt` and rejects a fallback to shared Qt.

```sh
./conan-install.sh
python3 build-mac-app.py
```

To use shared Qt instead, make that installation available to Meson and pass
its deployment tool explicitly:

```sh
python3 build-mac-app.py --macdeployqt /path/to/Qt/bin/macdeployqt
```

Pass any necessary Meson native file using `--native-file /path/to/native.ini`
(repeatable), or set the Qt discovery environment before running the script.
Native files must be stored outside the build directory. An optional positional
argument selects another dedicated build directory directly inside the repository;
an existing custom directory must be a Meson build. The deployment tool must come from the Qt installation
used to compile the application; it can also be found on `PATH`.

The result is `dist/DukeBuilder-<version>-<architecture>.app`. Both the version
and executable location come from Meson introspection. Architecture is read
from the executable (`arm64`, `x86_64`, or `universal2`); the script does not
cross-compile or combine builds. Apple numeric version fields use the three
numeric components of the Meson version; any prerelease suffix is retained in
the output name and the `DukeBuilderProjectVersion` plist field.

For shared Qt, the script deploys frameworks and plugins using
[macdeployqt](https://doc.qt.io/qt-6/macos-deployment.html), checks the Cocoa
and JPEG plugins, and repairs missing dependencies as described below.
Both build modes check bundled Mach-O architectures and dependency paths
and verify signatures before moving the result into place. If macdeployqt
misses dependencies because Homebrew plugin rpaths no longer match the bundle
layout, the script copies the missing libraries recursively, rewrites their
load paths to bundle-relative locations, and signs the completed bundle again.
Dependency checks
support each library's own rpaths and those inherited from the main executable;
unresolved paths fail packaging. Existing output bundles are never overwritten.
These checks do not replace running the application on a clean Mac.

Options include `--output-dir PATH`, `--icon PATH.icns`, `--bundle-id ID`, and
`--licenses-dir PATH` for dependency redistribution notices. The project license
is included automatically. The default app icon is generated from `icons/` using
macOS's `iconutil`, with standard 16, 32, 128, 256, and 512-point representations
at 1x and 2x resolution. `--icon` overrides it with a custom ICNS. macOS uses this
bundle icon directly, without also embedding the PNGs in the executable.
Mini Tutorials are embedded in the executable; game data and EDuke32 are supplied
separately by the user.

By default the bundle is ad-hoc signed for local use. For distribution, pass
`--sign-identity "Developer ID Application: ..."` to enable Developer ID signing,
hardened runtime, and a timestamp. Notarization and stapling are separate steps.
The supported macOS baseline is determined by the application and its dependencies
at build time. Packaging and signature verification have been exercised on macOS arm64
with Homebrew Qt 6.7.2. Verify launching from Finder, loading game data, Mini Tutorials, and OpenGL 4.1 rendering
before distributing a release.

## Windows NSIS installer

Windows builds embed `icons/dukebuilder.ico` in the application executable. The
NSIS installer and uninstaller use the same icon, assembled from the supplied
16–256 pixel PNGs in `icons/`. The ICO is checked in, so building on Windows does
not require an image conversion tool.

The CI workflow builds and tests Duke Builder natively for Windows x64.
The installer script packages an existing build; it does not cross-compile
Duke Builder or install its build dependencies.
It uses NSIS 3 (`makensis`) and Python 3 and can run on either Linux or Windows.

Prepare a clean deployment directory, for example:

```text
windows-stage/
  dukebuilder.exe
  ...required runtime DLLs...
  platforms/qwindows.dll      # for dynamic Qt builds
  ...other required Qt plugins...
  licenses/...               # redistribution notices for bundled components
```

Put the executable at the root, not in `bin/`. Include the Windows dependencies
of the actual release build. The packaging script automatically runs
`windeployqt --release --no-compiler-runtime` on a temporary copy of this folder,
then includes the deployed Qt DLLs and plugins in the installer. Use the
`windeployqt` from the **same Windows Qt installation used to build the app**;
it is discovered on PATH or supplied with `--windeployqt PATH`. For static Qt, ensure
the Windows platform plugin is linked into the executable. Pass
`--vc-redist PATH` with Microsoft's `vc_redist.x64.exe`; the installer embeds
this package and runs it before installing or upgrading Duke Builder. Obtain it
from [Microsoft's redistributable downloads](https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist)
and use a version at least as new as the MSVC toolchain used for the application
and its dependencies. The package is supplied separately from the staging folder;
no download is needed on the user's machine. Header checks do not authenticate
its publisher: use the original Microsoft-signed package.

For a build whose application and dependencies do not require the shared MSVC
runtime (such as an entirely static runtime or MinGW build), explicitly use
`--skip-vc-redist` instead and supply any other toolchain runtime DLLs yourself.
This is independent of `--skip-qt-deploy`: static Qt alone does not imply a static
MSVC runtime. Keep libduke and its
renderer statically linked. The staging folder must not contain game archives,
maps, EDuke32, debug symbols or development libraries. Users supply game data
and configure EDuke32 separately after installation.

From the repository root on either operating system:

```sh
python scripts/build-windows-installer.py windows-stage --vc-redist C:/redist/vc_redist.x64.exe --check-only
python scripts/build-windows-installer.py windows-stage --vc-redist C:/redist/vc_redist.x64.exe
```

Use `python3` on Linux if necessary. If NSIS is not on PATH, pass its compiler:

```powershell
python scripts/build-windows-installer.py windows-stage --vc-redist C:/redist/vc_redist.x64.exe --makensis "C:\Program Files (x86)\NSIS\makensis.exe" --windeployqt "C:\Qt\6.8.3\msvc2022_64\bin\windeployqt.exe"
```

Automatic deployment requires a runnable Windows `windeployqt`. To package on
Linux, first deploy the folder on Windows, then use `--skip-qt-deploy`. That option
also supports static Qt builds. Missing tools or failed/incomplete Qt deployment
stop packaging; there is no silent fallback. `--check-only` performs deployment
and validation but does not compile an installer. The input folder is never
modified, and temporary deployed files are removed after the command finishes.

The output is `dist/DukeBuilder-0.1.0-x64-Setup.exe`. The version defaults to
`meson.build`; `--version 0.1.0-beta.1` and `--output-dir PATH` override it.
The wrapper checks PE headers for x64 executable/DLL payloads, rejects Linux
binaries and invalid Windows filenames, generates an explicit installation and
uninstallation file list, and runs the compiler with warnings treated as errors.
An existing output installer is replaced only after successful compilation.
These checks cannot establish that every runtime DLL is present or that the
application runs correctly on Windows.

Installer behavior:

- Choose **current user** (the default) or **all users** on the installation-mode
  page. Defaults are `%LOCALAPPDATA%\Programs\Duke Builder` and
  `%ProgramFiles%\Duke Builder`, respectively. Shortcuts and installed-apps
  registration follow the selected scope.
- Setup requests the highest available privileges: administrators see a UAC
  prompt at startup, even when choosing current-user installation. Standard users
  install for themselves; to select all users, start setup with **Run as
  administrator**. When supplying another account's credentials, current-user
  installation refers to that account. The shared MSVC runtime may separately
  require administrator approval.
- Runtime installation failures or cancellation stop setup before removing the
  previous application. An already installed newer runtime is accepted. A required
  restart is reported without forcing a reboot; successful setup returns code
  `3010` when a restart is needed (including in silent mode). Silent mode does not
  bypass Windows elevation requirements.
- The shared MSVC runtime is left installed when Duke Builder is uninstalled.
- Windows 10 or newer, 64-bit; the application's OpenGL 4.1 requirement remains.
- Start Menu shortcuts, an optional desktop shortcut, and an entry in Windows'
  installed-apps list.
- Upgrades replace the previous installation in the selected scope, including
  older current-user releases. Current-user and all-users installations can
  coexist in separate directories; setup refuses to reuse the other scope's
  folder. Close Duke Builder before installing or uninstalling.
- Uninstall removes only explicitly packaged files and empty directories. It
  preserves user maps, game data and Qt application settings. Installer metadata
  uses a separate registry key from those settings.
- Silent setup supports `/S /CurrentUser` and `/S /AllUsers` (the latter requires
  elevation). Uninstallation supports `/S` and restores its scope from installed
  metadata, including when `Uninstall.exe` is launched directly. Do not remove
  `install-scope.ini` from the installation folder. No `.map` file association is
  registered because command-line map opening is not yet implemented.

`python3 tests/system/windows_installer_test.py` checks payload validation and manifest
handling without Windows. The NSIS script has also been compiled with NSIS 3.11
on Linux using synthetic test payloads; those are **not runnable Duke Builder
releases**. Before distributing a real installer, test installation, 3D rendering,
upgrades, silent mode, and uninstall preservation of user files on Windows with
no development tools installed. Release signing is a separate step and is not
configured here.
