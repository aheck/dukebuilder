#pragma once
#include "mapdocument.h"
#include <QImage>
#include <QJsonObject>
#include <QUuid>

struct Prefab {
private:
    static void geometry(MapDocument &doc, QJsonObject &object, bool reading);

public:
    QUuid id = QUuid::createUuid();
    QString name, category, description, keywords;
    MapDocument fragment;
    QImage thumbnail;
    std::set<int> externalChannels;

    /** Generate a preview and record links shared with unselected geometry. */
    void capture(MapDocument selection, const MapDocument &source);
    /** Atomically save a versioned .dukeprefab archive. */
    bool save(const QString &path, QString &error) const;
    /** Load a portable prefab. Preview mode skips decoding and validating geometry until insertion. */
    static std::optional<Prefab> load(const QString &path, QString &error, bool previewOnly = false);
};
