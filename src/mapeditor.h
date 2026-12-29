#pragma once

#include "mapdocument.h"
#include "stairplan.h"
#include "effectchannels.h"
#include "effectplan.h"
#include "referenceimage.h"
#include <QPointer>

#include <QGraphicsScene>
#include <QGraphicsView>
#include <QImage>
#include <QCache>
#include <QPixmap>
#include <QMap>
#include <QPoint>
#include <QUndoStack>
#include <memory>

#include <functional>
#include <optional>
#include <utility>
#include <vector>

class QDialog;
class QDoubleSpinBox;
class QLabel;
class QGraphicsPathItem;
class QGraphicsEllipseItem;
class QGraphicsSimpleTextItem;
struct MapCheckResult;
class QHideEvent;
class QKeyEvent;
class QMouseEvent;
class QWheelEvent;

class MapScene final : public QGraphicsScene
{
public:
    explicit MapScene(QObject *parent = nullptr);

    void setGridSize(qreal size);
    [[nodiscard]] qreal gridSize() const { return m_gridSize; }
    void setGridVisible(bool visible);
    [[nodiscard]] bool isGridVisible() const { return m_gridVisible; }
    void paintBackground(QPainter *painter, const QRectF &rect);
    std::function<void(QPainter *)> paintReference;
    void setGridAngle(qreal angle);
    [[nodiscard]] qreal gridAngle() const { return m_gridAngle; }
    [[nodiscard]] QPointF toGrid(const QPointF &point) const;
    [[nodiscard]] QPointF fromGrid(const QPointF &point) const;
    [[nodiscard]] QPointF snapToGrid(const QPointF &point) const;

private:
    qreal m_gridSize = 256.0;
    qreal m_gridAngle = 0.0;
    bool m_gridVisible = true;
};

class MapEditor final : public QGraphicsView
{
public:
    enum class Mode {
        Draw,
        Lines,
        Vertices,
        Sectors,
        Sprites,
    };

    enum class GeometryMode { Connect, Independent };
    void setGeometryMode(GeometryMode mode);
    GeometryMode geometryMode() const { return m_geometryMode; }
    std::function<void(GeometryMode)> geometryModeChanged;
    void hideSelectedSectors();
    void showHiddenSectors();
    void focusSelectedHeightRange();

    enum class DrawTool { Freeform, Rectangle, Circle, Polygon };
    void setDrawTool(DrawTool tool);
    DrawTool drawTool() const { return m_drawTool; }
    void setShapeSides(int sides);

    enum class SectorFill { Plain, Floor, Ceiling, Clearance };
    void setSectorFill(SectorFill fill);
    [[nodiscard]] SectorFill sectorFill() const { return m_sectorFill; }

    explicit MapEditor(QWidget *parent = nullptr);
    ~MapEditor() override;

    struct SpriteTexture {
        int tile;
        QImage image;
    };

    using SectorProperties = MapDocument::Sector;

    struct WallProperties {
        MapDocument::WallSide values;
        std::optional<MapDocument::SectorId> forwardSector;
        std::optional<MapDocument::SectorId> reverseSector;
        bool reversed;
        qreal length;
        std::optional<int> oppositeTexture = std::nullopt;
    };

    struct SelectionProperties {
        qreal x;
        qreal y;
        qreal z;
        qreal angle;
        std::optional<int> texture;
        std::optional<int> hitag;
        std::optional<int> lotag;
        std::optional<SectorProperties> sector = std::nullopt;
        std::optional<WallProperties> wall = std::nullopt;
        std::optional<MapDocument::Sprite> sprite = std::nullopt;
        std::optional<MapDocument::SectorId> sectorId = std::nullopt;
    };

    enum class Property {
        X,
        Y,
        Z,
        Angle,
        Texture,
        Hitag,
        Lotag,
        FloorZ,
        CeilingZ,
        RoomHeight,
        FloorTexture,
        CeilingTexture,
        SectorLotag,
        OppositeTexture,
        OverlayTexture,
        WallLotag,
        Shade,
        Palette,
        XRepeat,
        YRepeat,
        XPanning,
        YPanning,
        Cstat,
        Extra,
        FloorStat,
        CeilingStat,
        FloorSlope,
        CeilingSlope,
        FloorShade,
        CeilingShade,
        FloorPalette,
        CeilingPalette,
        FloorXPanning,
        FloorYPanning,
        CeilingXPanning,
        CeilingYPanning,
        Visibility,
        FirstWall,
        Clipdist,
        XOffset,
        YOffset,
        Status,
        Owner,
        XVelocity,
        YVelocity,
        ZVelocity,
        Alignment,
        SpriteSlope,
    };

    [[nodiscard]] const MapDocument &document() const { return m_document; }
    void setSectorValues(std::size_t sector, const MapDocument::Sector &values);
    void setShadeValues(const MapDocument &values);
    void setSurfaceValues(const MapDocument &values, const QString &label);
    void setWallSideValues(std::size_t wall, bool reversed, const MapDocument::WallSide &values);
    void setSectorHeight(std::size_t sector, bool floor, qreal height);
    void resetSelectedWallTextureScale();
    void stickSelectedSpriteToWall();
    void alignSelectedSpritesToSurface(bool floor);
    /** Connect the action to a reusable non-modal effect window with live map previews. */
    QDialog *createEffectWindow(QWidget *parent, QAction *action);
    void moveSelection();
    /** Return whether the selection is a single-sided wall in Lines and Connect mode. */
    [[nodiscard]] bool canExtrudeSelection() const;
    /** Start a wall extrusion preview that the user can position, confirm or cancel. */
    void startExtrusion();
    /** Return whether the selection can start a staircase preview. */
    bool canCreateStairs() const;
    /** Preview stairs in a corridor or extending from selected walls. */
    void startStairs();
    void rotateSelection();
    void mirrorSelection(bool horizontal);
    void copySelectedSectors();
    void pasteCopiedSectors();
    /** Copy selected sectors for a library asset without changing the clipboard. */
    bool prefabSelection(MapDocument &fragment, QString &error) const;
    /** Commit any previous paste before scanning the destination for free channels. */
    bool preparePrefabInsertion(QString &error);
    /** Start grid-snapped placement and reserve automatic channels until commit. */
    void beginFloatingPaste(MapDocument fragment, EffectChannels::Mapping freshChannels = {});
    QList<QAction *> sectorContextActions;
    bool hasFloatingPaste() const { return m_floatingPaste.has_value(); }
    void addSprite();
    enum class StartType { DukeMatch = 0, Cooperative = 1 };
    /** Enter Sprites mode and repeatedly place starts of the given type until Escape. */
    void placeStartingPoints(StartType type);
    std::function<void(std::optional<StartType>)> startPlacementChanged;
    /** Return whether at least three sectors are selected for a height gradient. */
    bool canCreateHeightGradient() const;
    /** Space intermediate floor or ceiling heights evenly between the two end sectors. */
    void createHeightGradient(bool floor);
    bool canJoinSelectedSectors() const;
    void joinSelectedSectors();
    std::function<void(bool)> joinAvailabilityChanged;
    void setSpriteValues(std::size_t sprite, const MapDocument::Sprite &values);
    QUndoStack *undoStack() { return &m_undoStack; }
    void undo();
    void redo();
    std::function<void()> documentRestored;
    // New/open/recover can replace every ID even with an empty undo stack.
    std::function<void()> documentReplaced;
    // Set only for the duration of a continuous 3D edit callback.
    QString continuousEditKey;
    bool canAutosave() const { return !m_referenceGesture && !(m_drawTool != DrawTool::Freeform && !m_drawingPoints.empty()) && !m_floatingPaste && !m_mouseEdit && m_editDepth == 0; }
    const std::vector<QPointF> &drawingPoints() const { return m_drawingPoints; }
    void recoverDocument(const MapDocument &document, const std::vector<QPointF> &points);
    void showMapIssue(const MapCheckResult &issue);
    void newMap();
    /** Select the background image for moving, proportional resizing or deletion. */
    void selectReferenceImage();
    bool loadReferenceImage(const QString &filename, QString &error);
    QJsonObject referenceImageMetadata() const;
    bool restoreReferenceImage(const QJsonObject &metadata, QString &error);
    const std::optional<ReferenceImage> &referenceImage() const { return m_referenceImage; }
    std::function<void(const QString &)> referenceImageWarning;
    [[nodiscard]] std::set<int> usedTextureTiles() const { return m_document.usedTextureTiles(); }
    bool saveMap(const QString &filename, QString &error);
    [[nodiscard]] bool hasUnsavedChanges() const;
    bool openMap(const QString &filename, QString &error, bool asUnsavedCopy = false);
    void setMode(Mode mode);
    std::function<void(Mode)> modeChanged;
    void setSpritesVisible(bool visible);
    void setGameStartDifficulty(int difficulty);
    void setGameStartEnemiesEnabled(bool enabled);
    [[nodiscard]] int gameStartDifficulty() const { return m_gameStartDifficulty; }
    [[nodiscard]] bool gameStartEnemiesEnabled() const { return m_gameStartEnemiesEnabled; }
    void setGridSize(qreal size);
    void reorientGridToSelectedLine();
    void resetGridOrientation();
    void isolateSelectedSectors();
    void toggleSectorIsolation();
    struct TrorLayer {
        std::set<MapDocument::SectorId> sectors;
        std::set<MapDocument::SectorId> above, below;
        qreal ceilingZ = 0, floorZ = 0;
        bool active = false;
    };
    // Retains the current stack while selection changes within it.
    std::vector<TrorLayer> trorLayers();
    bool activateTrorLayer(MapDocument::SectorId seed);
    std::function<void()> trorLayersChanged;
    void isolateCurrentLayer();
    void goTrorLayer(bool floor);
    void extendSelectedTror(bool floor);
    void connectSelectedTror();
    void disconnectSelectedTror(bool floor);
    std::optional<std::set<MapDocument::SectorId>> editingScope() const;
    void filterEditingHeight();
    void clearEditingScope();
    void drawIndependentSector();
    bool setEditingScope(std::optional<std::set<MapDocument::SectorId>> sectors);
    std::function<void(const QString &)> editingScopeChanged;
    void setGridVisible(bool visible);
    [[nodiscard]] bool isGridVisible() const;
    void setZoomPercent(qreal percent);
    void setZoomCallback(std::function<void(qreal)> callback);
    void setTextureSelector(std::function<std::optional<SpriteTexture>(
                                std::optional<int>)> selector);
    void setTextureResolver(std::function<QImage(int, int)> resolver);
    void setPropertiesCallback(
        std::function<void(std::optional<SelectionProperties>)> callback);
    void setSelectedProperty(Property property, qreal value);
    /** Show or hide the 2D overlay for effects connected to the selection. */
    void setEffectConnectionsVisible(bool visible);
    void setSelectedWallSide(bool reversed);
    void setStatusCallback(std::function<void(const QString &)> callback);
    /** @brief Last unsnapped map position, retained while the pointer is over a menu. */
    std::optional<QPointF> lastCursorPosition() const { return m_lastCursorPosition; }
    void setCursorStatusCallback(std::function<void(const QString &)> callback);

protected:
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void leaveEvent(QEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    bool event(QEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void keyReleaseEvent(QKeyEvent *event) override;
    void focusOutEvent(QFocusEvent *event) override;
    void drawBackground(QPainter *painter, const QRectF &rect) override;
    void drawForeground(QPainter *painter, const QRectF &rect) override;
    void hideEvent(QHideEvent *event) override;

private:
    std::optional<ReferenceImage> m_referenceImage, m_savedReferenceImage;
    bool m_referenceSelected = false;
    struct ReferenceGesture {
        ReferenceImage before;
        QPointF start;
        std::optional<QPointF> handle;
    };
    std::optional<ReferenceGesture> m_referenceGesture;
    void referenceImageUpdated();
    void finishReferenceGesture(bool cancel);
    bool referenceMousePress(QMouseEvent *event);
    bool referenceMouseMove(QMouseEvent *event);
    void paintReferenceHandles(QPainter *painter);
    bool saveReferenceImage(const QString &mapFilename, QString &error) const;
    void readReferenceImage(const QString &mapFilename);
    struct FloatingSectorPaste {
        MapDocument fragment;
        EffectChannels::Mapping freshChannels;
        QPointF anchor, offset, dragStart, dragOffset;
        bool dragging = false;
        bool following = false;
    };
    std::optional<MapDocument> m_sectorClipboard;
    std::optional<FloatingSectorPaste> m_floatingPaste;
    QGraphicsPathItem *m_floatingPasteItem = nullptr;
    void updateFloatingPaste();
    void cancelFloatingPaste();
    bool settleFloatingPaste(QString *failure = nullptr);
    struct Selection {
        std::vector<std::pair<int, qulonglong>> items;
        std::vector<MapDocument::SectorId> sectorOrder;
        std::set<MapDocument::SectorId> hiddenSectors;
        Mode mode;
        bool reversed;
        std::optional<std::set<MapDocument::SectorId>> editingScope = std::nullopt;
    };
    struct Snapshot { MapDocument document; Selection selection; std::optional<ReferenceImage> reference; };
    struct TransformGesture {
        Snapshot before;
        MapDocument preview;
        MapDocument::TransformSelection targets;
        QPointF pivot;
        qreal angle = 0;
        std::optional<qreal> pointerAngle;
        qreal pointerBase = 0;
        bool mirror = false, pickingPivot = false, valid = false, floating = false;
        QDialog *dialog = nullptr;
        QDoubleSpinBox *angleBox = nullptr, *pivotX = nullptr, *pivotY = nullptr;
        QLabel *message = nullptr;
    };
    std::optional<TransformGesture> m_transformGesture;
    void startTransform(bool mirror, bool horizontal = false);
    void updateTransformPreview();
    void finishTransform(bool cancel);
    Effects::Plan m_effectPreview;
    void applyEffect(MapDocument result, const QString &label);
    void paintEffectPreview(QPainter *painter) const;
    class Edit;
    class SnapshotCommand;
    Selection selection() const;
    void restore(const Snapshot &snapshot);
    void beginEdit(const QString &label, const QString &mergeKey = {});
    void endEdit();
    void finishPendingEdit();
    void finishKeyboardMove(bool cancel);
    void chooseSpriteTexture(MapDocument::SpriteId spriteId);
    enum class Placement { Sprite, PickTexture, Multiplayer, Player };
    void createSpriteAt(const QPoint &position, bool disableSnapping, Placement placement,
                        StartType type = StartType::DukeMatch, qreal angle = 0);
    void cancelStartPlacement();
    qreal placementAngle(const QPoint &pointer) const;
    void showPlacementMenu(const QPoint &pointer, bool disableSnapping);
    std::optional<StartType> m_startType;
    std::optional<QPoint> m_startPress;
    bool m_startUnsnapped = false;
    QUndoStack m_undoStack;
    std::optional<Snapshot> m_beforeEdit;
    QString m_editLabel, m_editKey;
    int m_editDepth = 0;
    unsigned m_historyGeneration = 0;
    bool m_mouseEdit = false;
    bool m_keyboardMove = false;
    bool m_moveAwaitingPointer = false;
    bool m_addingSprite = false;
    bool m_consumeLeftRelease = false;
    enum class AxisConstraint { None, X, Y };
    AxisConstraint m_axisConstraint = AxisConstraint::None;
    std::optional<QPointF> m_lastCursorPosition;
    QPoint m_axisPointer;
    QPointF m_axisPivotOrigin;
    std::optional<QPointF> axisOrigin() const;
    QPointF constrainPoint(QPointF point, QPointF origin, bool snap) const;
    void clearAxisConstraint();
    QPointF snappedPosition(const QPoint &viewportPosition, bool disableSnapping) const;
    void addDrawingPoint(const QPointF &position);
    bool finishDrawing(bool close, bool discardOnFailure = true);
    void updateExtrusion(bool freeDepth);
    void commitExtrusion();
    void updateStairs();
    void commitStairs();
    void adjustStairs(int key, int delta);
    void clearStairs();
    std::optional<StairPlan> m_stairs;
    QWidget *m_stairBar = nullptr;
    QLabel *m_stairInfo = nullptr;
    enum class StairHandle { None, Width, Bend, Skew };
    StairHandle m_stairHandle = StairHandle::None;
    bool m_stairLocked = false;
    void dragStairHandle();
    void cancelExtrusion();

    struct Extrusion {
        MapDocument::WallId wall;
        QGraphicsPathItem *preview;
        QPointF offset;
    };
    std::optional<Extrusion> m_extrusion;
    bool commitDrawing(const std::vector<QPointF> &points, bool close, bool discardOnFailure);
    std::vector<QPointF> shapePoints(const QPointF &cursor) const;
    void cancelDrawing();
    void updatePreview(const QPointF &cursorPosition);
    void updateSplitPreview(const QPoint &position, bool disableSnapping);
    void clearSplitPreview();
    void rebuildScene();
    void updateScreenSizedItems();
    void updateSectorTextures();
    std::vector<MapDocument::SectorId> gradientChain(bool floor) const;
    void updateProperties() const;
    void reportStatus(const QString &message) const;
    bool wallEditable(MapDocument::WallId id) const;
    bool vertexEditable(MapDocument::VertexId id) const;
    void applyEditingScope();
    void rememberScopeTopology();
    std::optional<MapDocument::SectorId> trorTarget();
    std::optional<MapDocument::SectorId> m_trorLayerSeed;
    bool resolveDrawingScope(const QPointF &position);
    bool resolveAmbiguousPick(const QPoint &position);
    QList<QGraphicsItem *> pickItems(const QPoint &position) const;
    GeometryMode m_geometryMode = GeometryMode::Connect;
    std::set<MapDocument::SectorId> m_hiddenSectors;
    std::optional<std::set<MapDocument::SectorId>> m_previousScope;
    bool m_hasPreviousScope = false;
    std::optional<std::set<MapDocument::SectorId>> m_editingScope;
    std::vector<std::vector<MapDocument::WallId>> m_scopeTopology;
    std::vector<bool> m_editableWalls, m_editableVertices;
    QGraphicsItem *m_resolvedPick = nullptr;

    MapDocument m_document;
    MapDocument m_savedDocument;
    bool m_recoveredDirty = false;
    MapDocument m_vertexDragDocument;
    MapScene *m_scene = nullptr;
    std::vector<QGraphicsItem *> m_screenSizedItems;

    // Shared vertex glyphs and sprite cards/arrows, bounded to 32 MiB of pixel storage.
    QCache<QString, QPixmap> m_markerPaintCache{32 * 1024};

    std::vector<MapDocument::SectorId> m_sectorSelectionOrder;
    QGraphicsPathItem *m_previewItem = nullptr;
    QGraphicsEllipseItem *m_splitPreviewItem = nullptr;
    std::optional<MapDocument::WallId> m_splitWall;
    QPointF m_splitPosition;
    QGraphicsSimpleTextItem *m_previewLengthItem = nullptr;
    std::vector<QPointF> m_drawingPoints;
    std::vector<std::pair<MapDocument::VertexId, QPointF>> m_draggedVertices;
    std::vector<MapDocument::WallId> m_draggedWalls;
    std::vector<std::size_t> m_draggedSectors;
    std::vector<std::pair<MapDocument::SpriteId, QPointF>> m_draggedSprites;
    std::vector<MapDocument::Sprite> m_spriteClipboard;
    unsigned m_spritePasteCount = 0;
    QMap<int, QImage> m_spriteTextures;
    QPointF m_vertexDragStart;
    QPointF m_vertexDragAnchor;
    QPointF m_draggedPlayerStart;
    QPoint m_lastPanPosition;
    QPoint m_spriteRightPressPosition;
    MapDocument::SpriteId m_clickedSprite = 0;
    bool m_panning = false;
    bool m_spaceHeld = false;
    Qt::MouseButton m_panButton = Qt::NoButton;
    bool m_draggingVertices = false;
    bool m_draggingSprites = false;
    bool m_spriteDragMoved = false;
    bool m_draggingPlayerStart = false;
    bool m_clickedPlayerStart = false;
    DrawTool m_drawTool = DrawTool::Freeform;
    int m_shapeSides = 16;
    QPointF m_shapeCursor;
    bool m_shapeSquare = false;
    Mode m_mode = Mode::Draw;
    bool m_spritesVisible = true;
    int m_gameStartDifficulty = 0;
    bool m_gameStartEnemiesEnabled = true;
    void paintEffectConnections(QPainter *painter) const;
    bool m_effectConnectionsVisible = true;
    bool m_wallSideReversed = false;
    SectorFill m_sectorFill = SectorFill::Plain;
    std::function<void(const QString &)> m_statusCallback;
    std::function<void(const QString &)> m_cursorStatusCallback;
    std::function<void(qreal)> m_zoomCallback;
    std::function<std::optional<SpriteTexture>(std::optional<int>)> m_textureSelector;
    std::function<QImage(int, int)> m_textureResolver;
    std::function<void(std::optional<SelectionProperties>)> m_propertiesCallback;
};
