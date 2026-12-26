#pragma once

#include "mapdocument.h"
#include <QOpenGLTexture>
#include <QOpenGLTextureBlitter>
#include <array>
#include <memory>
#include <libduke/camera.h>
#include <libduke/grp.h>

// An editor overlay with its own textures. It never acquires a map sprite ID.
class PlayerStartMarker
{
public:
    /** Load standing views from the active game archive, with the preview GL context current. */
    void load(DukeGrpFile *archive);
    /** Release the marker's GPU resources before the preview context goes away. */
    void clear();
    /** Anchor the marker to the original start, independently of the free camera. */
    void setStart(const MapDocument &document, const MapDocument::PlayerStart &start);
    /** Follow floor edits while retaining the original start position and facing. */
    void updateFloor(const MapDocument &document);
    /** Draw a depth-tested standing view on the current preview framebuffer. */
    void draw(const DukeCamera &camera, const float *viewProjection);

private:
    struct Frame {
        std::unique_ptr<QOpenGLTexture> texture;
        int xOffset = 0;
        int yOffset = 0;
    };
    std::array<Frame, 5> frames;
    std::optional<QOpenGLTextureBlitter> blitter;
    MapDocument::PlayerStart player;
    std::optional<double> floorZ;
};
