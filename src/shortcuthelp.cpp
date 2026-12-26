#include "shortcuthelp.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QKeySequence>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace {
struct Shortcut { QString keys; QString action; };
QString section(const QString &title, std::initializer_list<Shortcut> rows)
{
    QString html = "<h2>" + title.toHtmlEscaped() + "</h2><table width='100%' cellspacing='0' cellpadding='6'>";
    for (const auto &row : rows)
        html += "<tr><td width='35%' valign='top'><b>" + row.keys.toHtmlEscaped()
            + "</b></td><td>" + row.action.toHtmlEscaped() + "</td></tr>";
    return html + "</table>";
}
QString standard(QKeySequence::StandardKey key)
{
    return QKeySequence(key).toString(QKeySequence::NativeText);
}
QString content(bool threeD)
{
    QString html = "<html><body><h1>" + QString(threeD ? "3D Mode Shortcuts" : "2D Mode Shortcuts")
        + "</h1><p>Shortcuts apply when the map viewport has focus. This window can stay open while you edit.</p>";
    if (threeD) {
        html += section("Navigation", {
            {"U", "Toggle the wall ruler. Each Duke is 48 units tall, with ticks every half Duke."},
            {"G", "Toggle gravity. Walk at player eye height, climb steps up to 20 units and fall from ledges."},
            {"W / S", "Move forward/backward. Free flight follows pitch, walking stays level."},
            {"A / D", "Strafe left/right. A aligns textures instead when a multi-selection includes walls."}, {"Shift", "Move faster."},
            {"Mouse", "Look around while the mouse is captured."},
            {"Escape", "Clear the selection while keeping mouse look active. With no selection, release the mouse."}, {"Left click in viewport", "Resume mouse look if released. While mouse look is active, select the highlighted surface or sprite; click it again or click empty space to clear selection."},
            {"Shift + left click", "Add or remove a surface or sprite from the selection. A plain click replaces the selection. Returning to 2D clears it."},
            {"Shift + double-click", "Add connected floors or ceilings at the same edge heights, or a connected run of wall sides with the same texture and palette."},
            {"Q", "Return to 2D mode."}, {"H", "Toggle surface and sprite highlighting."},
            {"T", "Show/hide solid labeled TROR connection planes."}
        });
        html += section("Heights and slopes", {
            {"Ctrl + PageDown / PageUp", "Align selected or highlighted sprites to their sector floor / ceiling, matching slope and height."},
            {"Mouse wheel", "Raise/lower the selected (or otherwise highlighted) floor, ceiling, or sprite by 1024 Z units per notch. Wheel-up raises it."},
            {"Shift + wheel", "Raise/lower by a finer 128 Z units per notch."},
            {"Page Up / Page Down", "Raise/lower the selected (or highlighted) floor or ceiling by the same amount as one mouse-wheel notch. Hold Shift for the finer 128-unit step."},
            {"Ctrl + wheel", "Adjust all selected surfaces and sprites (or the highlight when nothing is selected) by 1 shade unit per notch. Wheel-up darkens; wheel-down brightens. Each batch is one undoable edit."},
            {"Alt + wheel", "Change the selected (or otherwise highlighted) floor, ceiling, or floor-aligned sprite slope by 256 per notch."},
            {"Shift + Alt + wheel", "Change slope by a finer 16 per notch."},
            {"First wall (2D properties)", "Choose the slope axis in 2D. A nonzero slope enables the slope flag; returning to zero clears it."}
        });
        html += section("Textures and sprites", {
            {"Right click", "Choose one texture for all multi-selected objects, or the highlighted object otherwise."},
            {"Arrow keys", "Pan multi-selected wall, floor, and ceiling textures, or the highlighted surface otherwise."},
            {"Shift + arrows", "Resize its texture. Right/Up enlarges; Left/Down shrinks. Floors and ceilings support two uniform sizes."},
            {"Ctrl+C / Ctrl+V", "Copy/paste the highlighted wall, floor, or ceiling texture tile. Other properties stay unchanged."},
            {"R", "Reset the highlighted wall side to the default texture scale."},
            {"A (wall multi-selection)", "Align connected selected walls to the pointed-at selected wall, preserving texture scale. Different textures and incompatible sides are skipped. One undo restores the batch."},
            {"O", "Stick the highlighted sprite to the nearest wall of its sector. Position and alignment change; height and tags are retained."}
        });
        html += "<p>Wheel edits keep targeting the orange selection when you look away. Multi-selection supports shade, height, slope, and texture edits as one undoable batch. Heights skip walls; slopes affect floors, ceilings, and floor-aligned sprites; surface panning/scaling skip sprites. Ctrl+C samples the highlight; Ctrl+V applies the copied tile to the multi-selection. "
                "Each 3D session starts in free flight.</p>";
    } else {
        html += section("Modes and view", {
            {"Ctrl+D", "Draw mode."}, {"L", "Lines mode."}, {"V", "Vertices mode."},
            {"Ctrl+Shift+P", "Open the prefab library."},
            {"S", "Sectors mode."}, {"T", "Sprites mode."},
            {"Shift+T", "Show/hide sprites in 2D. Sprites mode always shows sprites."},
            {"Q", "Enter 3D near the pointer (or the viewport center when the pointer is outside)."},
            {"Middle-mouse drag / Space + left-drag", "Pan the map without changing the selection or drawing."}, {"Mouse wheel", "Zoom around the pointer."},
            {"G", "Show/hide the grid."}, {"[ / ]", "Decrease/increase grid spacing."},
            {"F10", "Reorient the grid to the selected line; select exactly one line first."},
            {"F12", "Reset the grid orientation."}
        });
        html += section("Reference image", {
            {"File → Reference Image", "Load a PNG or JPEG as a tracing guide beneath the grid and map. Adjust position, dimensions, rotation, and opacity. Reference edits support Undo/Redo."},
            {"Unlock image", "Drag inside the image to move it; drag a corner to resize. Aspect ratio is preserved by default. Alt disables move snapping; Escape cancels. Lock the image again to draw and select geometry over it."},
            {"Calibrate scale", "Click two points on the image and enter their distance in map units. The first point stays in place."},
            {"Save", "Placement is saved in a .map.dukebuilder.json file beside the map. Keep this file and the source image with the map; the Build map itself contains no image data."}
        });
        html += section("Drawing", {
            {"Connect / Independent dropdown", "Applies to all drawing tools and sector paste. Connect (default) attaches to editable geometry; Independent keeps new geometry separate. The last choice is remembered, and it can be changed during paste preview."},
            {"Drawing tool dropdown", "Freeform places individual vertices. Rectangle uses two opposite corners; Circle and Regular polygon use center then radius. Sides controls the number of walls."},
            {"Shift (Rectangle)", "Constrain the rectangle to a square along the active grid axes."},
            {"Enter / Right click (shapes)", "Commit the preview as one undo operation. Invalid shapes remain adjustable."},
            {"Left click", "Place a connected wall vertex."},
            {"Click the first vertex", "Close the shape and create a sector (at least three vertices)."},
            {"Click an existing wall (Connect)", "Connect to the wall; finish automatically when the chain forms a sector with existing walls."},
            {"Right click / Enter", "Finish the line chain. It is retained when it forms a sector with existing walls."},
            {"Backspace", "Remove the last point from the unfinished drawing."},
            {"Escape", "Cancel the unfinished drawing."},
            {"Alt", "Temporarily disable grid and wall snapping while placing or moving points."}
        });
        html += section("Selection and geometry", {
            {"Ctrl+H / Ctrl+Shift+H", "Hide selected sectors / show hidden sectors. Hidden sectors cannot be picked, snapped to, or connected automatically."},
            {"Sectors → Focus selected height range", "Keep sectors intersecting the selected height range editable; dim and disable other heights. Hide individual sectors to exclude same-height overlaps."},
            {"X / Y during movement", "Move only along map X / Y. Press again to unlock, or the other key to switch. Applies to right-drag and M moves, including sprites, player start, selections, and floating sector pastes. Alt disables snapping but keeps the constraint. A dashed guide shows the axis; each move starts unconstrained."},
            {"X / Y while drawing or picking a pivot", "Constrain the next freeform segment from its last vertex, or pivot placement from its previous position. Drawing resets the constraint after each placed point. Rotated grids snap at intersections with the map-axis guide."},
            {"Left click / left-drag rectangle", "Select objects in the active selection mode."},
            {"Shift + left click", "Add/remove an object from the selection."},
            {"M, then move pointer", "Move selected vertices, lines, sectors, sprites, or the player start. Left click or Enter confirms; Escape cancels. Alt/Option disables grid snapping."},
            {"R / Rotate selection (Edit menu / toolbar)", "Preview pointer rotation in 15° increments (Alt for free rotation), enter an exact clockwise angle, or use ±90°. Pick a custom pivot in the map or enter its coordinates. Click/Enter confirms; Escape cancels."},
            {"Mirror selection horizontally / vertically", "Reflect across the active grid axes through the selection center. Adjust the pivot or axis in the dialog; click/Enter confirms. Also works on floating sector pastes."},
            {"Right-drag selection", "Move selected vertices, lines, sectors, sprites, or the player start. Hold Alt to move freely."},
            {"Double-click shadow vertex", "In Vertices mode, split the hovered line at the preview point. Grid snapping applies; Alt allows free placement."},
            {"Delete", "Delete selected vertices, lines, sectors, or sprites. Deleting an inner sector leaves a hole; the player start cannot be deleted."},
            {"E / Extrude Wall (Edit menu)", "In Lines mode with Connect enabled, select one single-sided wall, press E and move the pointer. Hold Alt/Option to skip snapping. Click or Enter confirms, right-click or Escape cancels."},
            {"J", "Join selected adjacent sectors. Select the donor sector first, then Shift-click the others; its properties are retained."}
        });
        html += section("Sprites", {
            {"Sprite slope (properties)", "Choose Floor aligned or Sloped floor alignment, then enter a signed slope. Zero makes the sprite flat; 4096 is a 45° incline."},
            {"Ctrl + PageDown / PageUp", "Align selected sprites to their sector floor / ceiling. Matches slope and height as one undoable edit; also available in Tools."},
            {"Ctrl+C / Ctrl+V", "Copy selected sprites and paste duplicates one grid cell down and right. Requires Sprites mode."},
            {"A / Add sprite toolbar button", "In Sprites mode, add at the pointer with A, or click a placement point after using the toolbar. Choose a texture; cancelling the picker creates nothing."},
            {"Add starting point (flag)", "Choose DukeMatch or Cooperative. Click to place, drag to aim, Escape to finish."},
            {"Shift+right click", "In Sprites mode, add a sprite or multiplayer start, or move the player start here."},
            {"Right click empty space", "Create a sprite in Sprites mode."},
            {"Enter / Right click a sprite", "Choose the selected sprite’s texture with Enter, or right-click a sprite. Requires Sprites mode and one selected sprite for Enter."},
            {"O", "Stick one selected sprite to the nearest wall of its sector. Requires Sprites mode; preserves height and tags."},
            {"Player-start arrow", "Select and right-drag in Sprites mode. It has no selectable texture."}
        });
        html += section("Overlapping geometry", {
            {"TROR Layers (above Properties)", "Select a sector in a TROR stack to reveal connected layers. Click a row to edit it with surrounding geometry dimmed; Show all layers clears the filter. The list stays available while editing objects in that stack."},
            {"Ambiguous click", "Preview each candidate before choosing it. For sectors, the chooser also offers Hide this sector and Isolate this layer. Cancel leaves the map unchanged."},
            {"Sectors → Toggle sector isolation", "Limit picking, snapping, and drawing to selected sectors; press again or use I to restore the previous scope."},
            {"I", "Toggle sector isolation: isolate selected sectors, then restore the previous editing scope."},
            {"Sectors → Edit height range", "Filter editable sectors by Build Z, including slopes. An ambiguous range still cannot merge independent rooms."},
            {"Sectors → Show all sectors", "Reset the editing filter and show hidden sectors. The status bar shows the current scope."},
            {"Sectors → Draw independent sector", "Draw a separate room without attaching to existing walls, even at identical coordinates."}
        });
    }
    html += section("Files, history, and help", {
        {standard(QKeySequence::New), "New map."}, {standard(QKeySequence::Open), "Open map."},
        {standard(QKeySequence::Save), "Save map."}, {standard(QKeySequence::SaveAs), "Save map as a new file."},
        {standard(QKeySequence::Undo), "Undo the last edit (an unfinished drawing is cancelled first)."},
        {"Ctrl+Y / Ctrl+Shift+Z", "Redo."},
        {"F4", "Check Map using save validation. Show in Map selects the first reported error in 2D."},
        {"F9", "Save and run the map in EDuke32. Configure its executable in Settings first."},
        {"Ctrl+F9 / Ctrl+Shift+F9", threeD ? "Test a temporary map from the camera position and direction."
                           : "Test a temporary map from the cursor position."},
        {"F11", "Toggle full screen."},
        {"F1", "Open the current mode's shortcut reference."},
        {standard(QKeySequence::Quit), "Quit; unsaved work prompts for confirmation."}
    });
    return html + "</body></html>";
}
}

QDialog *createShortcutHelp(QWidget *parent, bool threeDimensional)
{
    auto *dialog = new QDialog(parent, Qt::Window);
    dialog->setObjectName(threeDimensional ? "shortcuts3D" : "shortcuts2D");
    dialog->setWindowTitle(threeDimensional ? "3D Mode Shortcuts" : "2D Mode Shortcuts");
    dialog->setModal(false);
    dialog->resize(600, 650);
    auto *layout = new QVBoxLayout(dialog);
    auto *browser = new QTextBrowser(dialog);
    browser->setOpenLinks(false);
    browser->setOpenExternalLinks(false);
    browser->document()->setDefaultStyleSheet("h1 { font-size: 20pt; } h2 { font-size: 13pt; margin-top: 18px; } td { padding: 6px; }");
    browser->setHtml(content(threeDimensional));
    layout->addWidget(browser);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, dialog);
    QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::reject);
    layout->addWidget(buttons);
    return dialog;
}
