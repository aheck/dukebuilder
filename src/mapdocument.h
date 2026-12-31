#pragma once

#include <QPointF>
#include <QRectF>
#include <QString>

#include <cstddef>
#include <optional>
#include <set>
#include <utility>
#include <vector>

class QPainterPath;

class MapDocument
{
public:
    using VertexId = std::size_t;
    using WallId = std::size_t;
    using SpriteId = std::size_t;
    using SectorId = std::size_t;

    struct Vertex {
        bool operator==(const Vertex &other) const;
        QPointF position;
    };

    struct WallSideRef {
        WallId wall = 0;
        bool reversed = false;
        bool operator==(const WallSideRef &other) const { return wall == other.wall && reversed == other.reversed; }
    };

    struct WallSide {
        bool operator==(const WallSide &other) const;
        int texture = 0;
        // Duke 3D expects zero on plain walls behind nuke buttons.
        int overlayTexture = 0;
        int shade = 0;
        int palette = 0;
        int xrepeat = 8;
        int yrepeat = 8;
        int xpanning = 0;
        int ypanning = 0;
        int cstat = 0;
        int hitag = 0;
        int lotag = 0;
        int extra = -1;
        std::optional<WallSideRef> upLink, downLink;
    };

    struct Wall {
        bool operator==(const Wall &other) const;
        VertexId start;
        VertexId end;
        WallSide forwardSide{};
        WallSide reverseSide{};
        // Each side belongs to the sector traversing this edge in that direction.
        std::optional<SectorId> forwardSector = std::nullopt;
        std::optional<SectorId> reverseSector = std::nullopt;

        [[nodiscard]] bool isTwoSided() const
        {
            return forwardSector && reverseSector && forwardSector != reverseSector;
        }
    };

    struct Sector {
        bool operator==(const Sector &other) const;
        std::vector<WallId> walls;
        std::vector<VertexId> vertices;
        // Empty means a single loop. Imported sectors may include holes.
        std::vector<std::size_t> loopStarts;
        [[nodiscard]] std::size_t nextWallIndex(std::size_t index) const;
        qreal floorz = 0.0;
        qreal ceilingz = -64 * 256; // 64 units of clearance in a new room.
        int floorTexture = 0;
        int ceilingTexture = 0;
        int hitag = 0;
        int lotag = 0;
        int floorstat = 0;
        int ceilingstat = 0;
        int floorheinum = 0;
        int ceilingheinum = 0;
        int floorshade = 0;
        int ceilingshade = 0;
        int floorpal = 0;
        int ceilingpal = 0;
        int floorxpanning = 0;
        int floorypanning = 0;
        int ceilingxpanning = 0;
        int ceilingypanning = 0;
        int visibility = 0;
        int extra = -1;
        int filler = 0;
        std::optional<int> ceilingBunch, floorBunch;
    };

    struct Sprite {
        bool operator==(const Sprite &other) const;
        bool floorAligned() const { return (cstat & 32) != 0; }
        int slope() const;
        void setSlope(int value);
        void setAlignment(int alignment);
        QPointF position;
        qreal z = 0.0;
        qreal angle = 0.0;
        int texture = -1;
        int hitag = 0;
        int lotag = 0;
        int cstat = 0;
        int shade = 0;
        int palette = 0;
        int clipdist = 32;
        int xrepeat = 64;
        int yrepeat = 64;
        // EDuke32 sloped sprites ((cstat & 48) == 48) store a signed 16-bit
        // slope in these bytes, low byte first, instead of positional offsets.
        int xoffset = 0;
        int yoffset = 0;
        int statnum = 0;
        int owner = -1;
        int xvel = 0;
        int yvel = 0;
        int zvel = 0;
        int extra = -1;
        int filler = 0;
        std::optional<SectorId> sectorId = std::nullopt;
    };

    struct PlayerStart {
        bool operator==(const PlayerStart &other) const;
        QPointF position;
        qreal z = 0.0;
        qreal angle = 0.0;
        std::optional<SectorId> sectorId = std::nullopt;
    };

    void setWallSide(WallId wallId, bool reversed, const WallSide &side);
    void setSector(SectorId sectorId, const Sector &sector);
    void setSprite(SpriteId spriteId, const Sprite &sprite);
    void clear();
    [[nodiscard]] std::set<int> usedTextureTiles() const;
    bool operator==(const MapDocument &other) const;

    // Read a classic Build map transactionally, retaining imported topology.
    bool openMap(const QString &filename, QString &error);

    // Whether unrestricted planar reconstruction is safe. Drawing also supports
    // validated local edits when this is false.
    [[nodiscard]] bool supportsTopologyEditing() const { return !m_complexTopology; }
    [[nodiscard]] bool supportsLineDeletion() const;
    [[nodiscard]] bool addPolyline(const std::vector<QPointF> &points, bool closed,
                                   QString *error = nullptr,
                                   const std::optional<std::set<SectorId>> &editable = std::nullopt);

    /**
     * Extend a single-sided wall by the translation shown in the editor preview.
     * Connect touching boundaries within the editable scope and return the new outer wall
     * when it remains a single segment. On failure leave the document unchanged.
     */
    bool extrudeWall(WallId id, QPointF offset, const QRectF &bounds,
                     const std::optional<std::set<SectorId>> &editable,
                     std::optional<WallId> &outer, QString &error);

    /** Return the sector footprint with imported holes excluded. */
    [[nodiscard]] QPainterPath sectorPath(SectorId id) const;

    // Include boundaries; coincident but independent sectors remain separate candidates.
    [[nodiscard]] std::vector<SectorId> sectorsAt(const QPointF &position) const;

    // Validate changed boundaries without rejecting unchanged imported effect loops.
    bool validateTopologyChange(const MapDocument &before, QString &error) const;

    [[nodiscard]] bool hasTror() const;

    // Preview can retain imported inverted rooms; editing/export check their heights.
    // A prior snapshot permits unchanged imported inversions during unrelated edits.
    // Connection structure and finite surface heights are always validated.
    bool validateTror(QString &error, bool checkRoomHeights = true,
                      const MapDocument *before = nullptr) const;
    [[nodiscard]] std::set<SectorId> layerSectors(SectorId seed) const;
    [[nodiscard]] std::set<SectorId> verticalNeighbors(SectorId sector, bool floor) const;
    std::optional<SectorId> extendTror(SectorId sector, bool floor, qreal depth, QString &error);
    bool connectTror(SectorId upper, SectorId lower, QString &error);
    bool disconnectTror(SectorId sector, bool floor, QString &error);
    // Copy topology with local IDs; paste allocates independent geometry transactionally.
    bool copySectors(const std::vector<SectorId> &ids, MapDocument &fragment, QString &error) const;
    // Independent copies retain all internal connections. Connect additionally
    // joins matching exposed boundaries to editable destination sectors.
    bool pasteSectors(const MapDocument &fragment, const QPointF &offset, QString &error,
                      bool connect = false,
                      const std::optional<std::set<SectorId>> &editable = std::nullopt);
    // Join a connected selection transactionally; the first ID supplies properties.
    std::optional<SectorId> joinSectors(const std::vector<SectorId> &ids, QString &error);
    // Remove sector interiors, retaining shared boundaries as solid walls.
    bool removeSectors(const std::vector<SectorId> &ids, QString &error);
    bool removeVertices(const std::vector<VertexId> &ids, QString &error);
    void removeWalls(const std::vector<WallId> &wallIds);
    // Split an edge in place, preserving sector order, loops and both wall sides.
    [[nodiscard]] std::optional<VertexId> splitWall(WallId wallId, const QPointF &position);
    struct TransformSelection {
        std::set<VertexId> vertices;
        std::set<SectorId> sectors;
        std::set<SpriteId> sprites;
        bool playerStart = false;
    };
    // Rigid rotation, or reflection across an axis at angleDegrees, around pivot.
    // Sector selection includes its sprites and player start. Failure is atomic.
    bool transformSelection(const TransformSelection &selection, QPointF pivot,
                            qreal angleDegrees, bool mirror, QString &error);

    // A drag reference avoids cumulative rounding across successive mouse moves.
    void setVertexPositions(const std::vector<std::pair<VertexId, QPointF>> &positions,
                            const MapDocument *scaleReference = nullptr);
    [[nodiscard]] int defaultWallXRepeat(WallId wall) const;
    void setSectorFloorZ(std::size_t sectorId, qreal z);
    void setSectorCeilingZ(std::size_t sectorId, qreal z);
    void setSectorFloorTexture(std::size_t sectorId, int texture);
    void setSectorCeilingTexture(std::size_t sectorId, int texture);
    void setSectorHitag(std::size_t sectorId, int hitag);
    void setSectorLotag(std::size_t sectorId, int lotag);
    SpriteId addSprite(const QPointF &position);
    // Snap to the nearest boundary of the sprite's sector; preserve Z/tags.
    bool stickSpriteToWall(SpriteId sprite, QString &error);
    bool alignSpriteToSurface(SpriteId sprite, bool floor, QString &error);
    void removeSprites(const std::vector<SpriteId> &spriteIds);
    void setSpritePositions(const std::vector<std::pair<SpriteId, QPointF>> &positions);
    void setSpriteZ(SpriteId spriteId, qreal z);
    void setSpriteAngle(SpriteId spriteId, qreal angle);
    void setSpriteTexture(SpriteId spriteId, int texture);
    void setSpriteHitag(SpriteId spriteId, int hitag);
    void setSpriteLotag(SpriteId spriteId, int lotag);
    void setPlayerStartPosition(const QPointF &position);
    void setPlayerStartZ(qreal z);
    void setPlayerStartAngle(qreal angle);
    void setPlayerStartSector(SectorId id) { if (id < m_sectors.size()) { m_playerStart.sectorId = id; } }

    [[nodiscard]] const std::vector<Vertex> &vertices() const { return m_vertices; }
    [[nodiscard]] const std::vector<Wall> &walls() const { return m_walls; }
    [[nodiscard]] const std::vector<Sector> &sectors() const { return m_sectors; }
    [[nodiscard]] const std::vector<Sprite> &sprites() const { return m_sprites; }
    [[nodiscard]] const PlayerStart &playerStart() const { return m_playerStart; }

private:
    friend class RecoveryCodec;
    friend struct Prefab;
    std::optional<VertexId> splitWallSingle(WallId wallId, const QPointF &position);
    void propagateTrorPlane(SectorId sector, bool floor);
    VertexId findOrAddVertex(const QPointF &position);
    bool addScopedPolyline(const std::vector<QPointF> &points, bool closed, QString *error,
                           const std::optional<std::set<SectorId>> &editable = std::nullopt);
    std::vector<bool> voidWallSides() const;
    void rebuildSectors(std::vector<bool> voidSides = {});

    std::vector<Vertex> m_vertices;
    std::vector<Wall> m_walls;
    std::vector<Sector> m_sectors;
    std::vector<Sprite> m_sprites;
    PlayerStart m_playerStart{{0.0, 0.0}, -4096.0, 0.0};
    bool m_complexTopology = false;
};
