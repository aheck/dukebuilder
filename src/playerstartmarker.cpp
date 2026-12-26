#include "playerstartmarker.h"
#include "previewcamera.h"
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QtMath>
#include <libduke/art.h>
#include <cmath>

void PlayerStartMarker::clear()
{
    frames = {};
    // Qt drops its internal vertex array on destroy. Recreate the whole
    // blitter on the next 3D session instead of reusing the destroyed one.
    blitter.reset();
}

void PlayerStartMarker::load(DukeGrpFile *archive)
{
    clear();
    constexpr int firstTile = 1405;
    std::unique_ptr<DukePaletteFile, decltype(&duke_palette_free)> palette(duke_palette_new(), duke_palette_free);
    void *bytes = nullptr;
    size_t size = 0;
    if (!palette || !duke_grp_get_file_data_by_filename(archive, "PALETTE.DAT", &bytes, &size)
        || !duke_palette_read_from_memory(palette.get(), bytes, size)) {
        return;
    }

    // Follow the renderer's ART override order. Missing player art is harmless.
    for (uint32_t index = 0; index < archive->header.entry_count; ++index) {
        const auto *entry = duke_grp_get_entry_by_index(archive, index);
        if (!entry || !QString::fromLatin1(entry->filename).endsWith(".ART", Qt::CaseInsensitive)) {
            continue;
        }
        std::unique_ptr<DukeArtFile, decltype(&duke_art_free)> art(duke_art_new(), duke_art_free);
        if (!art || !duke_grp_get_file_data_by_index(archive, index, &bytes, &size)
            || !duke_art_open_memory(art.get(), bytes, size) || !duke_art_read_tiles_sparse(art.get())) {
            continue;
        }
        for (size_t i = 0; i < frames.size(); ++i) {
            const int tile = firstTile + int(i);
            const auto *info = duke_art_get_tile_by_number(art.get(), tile);
            void *pixels = nullptr;
            size_t count = 0;
            if (!info || info->width <= 0 || info->height <= 0
                || !duke_art_get_tile_data_by_number(art.get(), tile, &pixels, &count)) {
                continue;
            }
            QImage image(info->width, info->height, QImage::Format_RGBA8888);
            if (image.isNull() || !duke_art_tile_to_rgba(info, static_cast<uint8_t *>(pixels), count,
                                                         palette.get(), image.bits(), image.sizeInBytes())) {
                continue;
            }
            auto &frame = frames[i];
            frame.xOffset = qint8(info->picanm >> 8);
            frame.yOffset = qint8(info->picanm >> 16);
            frame.texture = std::make_unique<QOpenGLTexture>(image, QOpenGLTexture::DontGenerateMipMaps);
            frame.texture->setMinMagFilters(QOpenGLTexture::Nearest, QOpenGLTexture::Nearest);
        }
    }
    if (frames.front().texture) {
        blitter.emplace().create();
    }
}

void PlayerStartMarker::setStart(const MapDocument &document, const MapDocument::PlayerStart &start)
{
    player = start;
    updateFloor(document);
}

void PlayerStartMarker::updateFloor(const MapDocument &document)
{
    floorZ = playerStartFloor(document, player);
}

void PlayerStartMarker::draw(const DukeCamera &camera, const float *viewProjection)
{
    if (!floorZ || !blitter || !blitter->isCreated()) {
        return;
    }
    const float x = player.position.x() / 1024.0;
    const float z = player.position.y() / 1024.0;
    const float dx = camera.position[0] - x, dz = camera.position[2] - z;
    if (dx * dx + dz * dz < 0.25f) {
        return;
    }

    // Five standing frames cover eight directions by mirroring the right side.
    const auto relative = qRadiansToDegrees(std::atan2(dz, dx)) - player.angle;
    const int octant = qRound(std::remainder(relative, 360.0) / 45.0);
    const auto &frame = frames[std::abs(octant)];
    if (!frame.texture) {
        return;
    }
    const float flip = octant > 0 && octant < 4 ? -1.f : 1.f;
    // Stock standing player repeats (JF Duke3D premap.c), converted as in libduke's sprite_quad.
    constexpr float pixelX = 42.f / (4 * 1024);
    constexpr float pixelY = 36.f * 4 / 16384;
    const float halfWidth = frame.texture->width() * pixelX / 2;
    const float halfHeight = frame.texture->height() * pixelY / 2;
    const QVector3D right(-std::sin(camera.yaw), 0, std::cos(camera.yaw));
    const QVector3D feet(x, -*floorZ / 16384.0, z);
    QMatrix4x4 model;
    model.setColumn(0, QVector4D(right * (halfWidth * flip), 0));
    model.setColumn(1, QVector4D(0, halfHeight, 0, 0));
    model.setColumn(2, QVector4D());
    model.setColumn(3, QVector4D(feet - right * (frame.xOffset * pixelX * flip)
                               + QVector3D(0, halfHeight + frame.yOffset * pixelY, 0), 1));

    // The map pass owns the depth buffer. Test against it without modifying it or picking.
    auto *gl = QOpenGLContext::currentContext()->extraFunctions();
    gl->glEnable(GL_DEPTH_TEST);
    gl->glDepthFunc(GL_LEQUAL);
    gl->glDepthMask(GL_FALSE);
    gl->glDisable(GL_CULL_FACE);
    gl->glEnable(GL_BLEND);
    gl->glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    gl->glActiveTexture(GL_TEXTURE0);
    gl->glBindSampler(0, 0);
    blitter->bind();
    blitter->blit(frame.texture->textureId(), QMatrix4x4(viewProjection).transposed() * model,
                 QOpenGLTextureBlitter::OriginTopLeft);
    blitter->release();
    gl->glDepthMask(GL_TRUE);
    gl->glDisable(GL_BLEND);
    gl->glDisable(GL_DEPTH_TEST);
}
