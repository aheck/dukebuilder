#pragma once
#include "mapdocument.h"
// Prepare only a copy's player start for preview; never changes editor data.
bool placePreviewCamera(MapDocument &snapshot, const QPointF &pointer, QString &error,
    const std::optional<std::set<MapDocument::SectorId>> &scope = std::nullopt);

/**
 * @brief Place a playtest start strictly inside one visible sector of a map copy.
 * Use the supplied camera height to distinguish stacked rooms in 3D, or derive
 * the height from the floor in 2D. On failure leave the copy unchanged.
 */
bool placePlaytestStart(MapDocument &snapshot, const QPointF &position,
    std::optional<double> cameraZ, QString &error,
    const std::optional<std::set<MapDocument::SectorId>> &scope = std::nullopt);

/** Return the sloped floor beneath a real player start. Ambiguous or missing rooms have no marker. */
std::optional<double> playerStartFloor(const MapDocument &document, const MapDocument::PlayerStart &start);
