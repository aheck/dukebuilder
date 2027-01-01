#include "prefab.h"
#include "documentfields.h"
#include "effectchannels.h"
#include "prefabzip.h"
#include <QBuffer>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <type_traits>

namespace
{
void require(bool condition)
{
    if (!condition) {
        throw std::runtime_error("Invalid prefab metadata, thumbnail or geometry.");
    }
}

// One named-field traversal drives both JSON directions. Null means an absent
// optional reference. A missing key is a schema error, never an implicit zero.
struct Json {
    bool reading;
    template <class T> void field(QJsonValue &json, T &v) const
    {
        if constexpr (std::is_same_v<T, bool>) {
            if (reading) {
                require(json.isBool());
                v = json.toBool();
            } else {
                json = v;
            }
        } else if constexpr (std::is_arithmetic_v<T>) {
            require(!reading || json.isDouble());
            const double n = reading ? json.toDouble() : double(v);
            if constexpr (std::is_integral_v<T>) {
                require(n == std::trunc(n) && n >= (std::is_signed_v<T> ? -65536 : 0) && n <= 65535);
            } else {
                require(std::abs(n) <= 2147483648.);
            }
            if (reading) {
                v = static_cast<T>(n);
            } else {
                json = n;
            }
        } else {
            require(!reading || json.isObject());
            auto object = json.toObject();
            auto member = [&](const char *key, auto &item) {
                auto value = object.value(key);
                field(value, item);
                if (!reading) {
                    object.insert(key, value);
                }
            };
            if constexpr (std::is_same_v<T, QPointF>) {
                member("x", v.rx());
                member("y", v.ry());
            } else {
                DocumentFields::visit(v, member, true);
            }
            if (!reading) {
                json = object;
            }
        }
    }
    template <class T> void field(QJsonValue &json, std::optional<T> &value) const
    {
        if (reading) {
            require(!json.isUndefined());
            if (!json.isNull()) {
                value.emplace();
            }
        }
        if (value) {
            field(json, *value);
        } else {
            json = QJsonValue::Null;
        }
    }
    template <class T> void field(QJsonValue &json, std::vector<T> &values) const
    {
        require(values.size() <= 65536);
        if (reading) {
            require(json.isArray() && json.toArray().size() <= 65536);
            const auto array = json.toArray();
            values.resize(array.size());
            for (qsizetype i = 0; i < array.size(); ++i) {
                auto item = array.at(i);
                field(item, values[i]);
            }
        } else {
            QJsonArray array;
            for (auto &v : values) {
                QJsonValue item;
                field(item, v);
                array.append(item);
            }
            json = array;
        }
    }
};

void validate(const MapDocument &doc)
{
    require(!doc.sectors().empty());
    std::set<std::pair<size_t, bool>> seen;
    for (size_t id = 0; id < doc.sectors().size(); ++id) {
        const auto &s = doc.sectors()[id];
        require(s.walls.size() >= 3 && s.walls.size() == s.vertices.size());
        size_t end = s.walls.size();
        for (auto it = s.loopStarts.rbegin(); it != s.loopStarts.rend(); ++it) {
            require(*it + 3 <= end);
            end = *it;
        }
        require(s.loopStarts.empty() || end == 0);
        for (size_t i = 0; i < s.walls.size(); ++i) {
            require(s.walls[i] < doc.walls().size() && s.vertices[i] < doc.vertices().size());
            const auto &w = doc.walls()[s.walls[i]];
            const bool reverse = w.start != s.vertices[i];
            require((reverse ? w.end : w.start) == s.vertices[i] &&
                    (reverse ? w.start : w.end) == s.vertices[s.nextWallIndex(i)] &&
                    (reverse ? w.reverseSector : w.forwardSector) == id &&
                    seen.emplace(s.walls[i], reverse).second);
        }
    }
    for (size_t i = 0; i < doc.walls().size(); ++i) {
        const auto &w = doc.walls()[i];
        require((w.forwardSector || w.reverseSector) &&
                (seen.count({i, false}) != 0) == w.forwardSector.has_value() &&
                (seen.count({i, true}) != 0) == w.reverseSector.has_value());
        for (const auto *side : {&w.forwardSide, &w.reverseSide}) {
            for (auto link : {side->upLink, side->downLink}) {
                require(!link || link->wall < doc.walls().size());
            }
        }
    }
    for (const auto &s : doc.sprites()) {
        require(s.sectorId && *s.sectorId < doc.sectors().size() && s.owner >= -1 &&
                s.owner < int(doc.sprites().size()));
    }
    QString error;
    require(doc.validateTror(error));
}

QImage preview(const MapDocument &doc)
{
    QImage image(256, 256, QImage::Format_RGB32);
    image.fill(QColor("#18212e"));
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    QPolygonF vertices;
    for (const auto &v : doc.vertices()) {
        vertices << v.position;
    }
    auto bounds = vertices.boundingRect();
    const double scale = 224 / std::max({1., bounds.width(), bounds.height()});
    const auto point = [&](QPointF p) { return (p - bounds.center()) * scale + QPointF(128, 128); };
    for (const auto &s : doc.sectors()) {
        QPainterPath path;
        for (size_t i = 0; i < s.vertices.size(); ++i) {
            auto p = point(vertices[s.vertices[i]]);
            if (!i || std::binary_search(s.loopStarts.begin(), s.loopStarts.end(), i)) {
                path.moveTo(p);
            } else {
                path.lineTo(p);
            }
        }
        painter.fillPath(path, QColor::fromHsv(190 + std::abs(s.floorTexture % 35), 125, 120));
    }
    for (const auto &w : doc.walls()) {
        painter.setPen(w.isTwoSided() ? QPen(QColor("#829fb3"), 1) : QPen(Qt::white, 2));
        painter.drawLine(point(vertices[w.start]), point(vertices[w.end]));
    }
    for (const auto &s : doc.sprites()) {
        const auto pos = point(s.position);
        painter.setPen(QPen(s.texture >= 1 && s.texture <= 10 ? QColor("#ffd065") : QColor("#71e8c1"), 2));
        painter.drawEllipse(pos, 3, 3);
        painter.drawLine(QLineF::fromPolar(8, -s.angle).translated(pos));
    }
    return image;
}
} // namespace

void Prefab::capture(MapDocument selection, const MapDocument &source)
{
    fragment = std::move(selection);
    thumbnail = preview(fragment);
    externalChannels.clear();
    const auto all = EffectChannels::analyze(source);
    const auto local = EffectChannels::analyze(fragment);
    for (const auto &[tag, uses] : local.uses) {
        auto it = all.uses.find(tag);
        if (it != all.uses.end() && it->second.size() > uses.size()) {
            externalChannels.insert(tag);
        }
    }
}

void Prefab::geometry(MapDocument &doc, QJsonObject &object, bool reading)
{
    const auto member = [&](const char *key, auto &value) {
        auto json = object.value(key);
        Json{reading}.field(json, value);
        if (!reading) {
            object.insert(key, json);
        }
    };
    member("vertices", doc.m_vertices);
    member("walls", doc.m_walls);
    member("sectors", doc.m_sectors);
    member("sprites", doc.m_sprites);
    member("complexTopology", doc.m_complexTopology);
}

bool Prefab::save(const QString &path, QString &error) const
{
    error.clear();
    try {
        require(!name.trimmed().isEmpty() && !id.isNull());
        validate(fragment);
        QJsonArray external;
        for (auto tag : externalChannels) {
            external.append(tag);
        }
        QJsonObject manifest{{"version", 1},
                             {"id", id.toString(QUuid::WithoutBraces)},
                             {"name", name},
                             {"category", category},
                             {"description", description},
                             {"keywords", keywords},
                             {"externalChannels", external},
                             {"anchorVertex", 0}};
        QJsonObject object;
        auto copy = fragment;
        geometry(copy, object, false);
        QBuffer png;
        require(thumbnail.size() == QSize(256, 256) && png.open(QIODevice::WriteOnly) &&
                thumbnail.save(&png, "PNG"));
        PrefabZip::write(path, {{"manifest.json", QJsonDocument(manifest).toJson(QJsonDocument::Compact)},
                                {"geometry.json", QJsonDocument(object).toJson(QJsonDocument::Compact)},
                                {"thumbnail.png", png.data()}});
        return true;
    } catch (const std::exception &e) {
        error = QString::fromUtf8(e.what());
        return false;
    }
}

std::optional<Prefab> Prefab::load(const QString &path, QString &error, bool previewOnly)
{
    error.clear();
    try {
        auto entries = PrefabZip::read(path, previewOnly);
        auto manifest = QJsonDocument::fromJson(entries["manifest.json"]).object();
        if (manifest["version"].toInt() != 1) {
            throw std::runtime_error("Missing or unsupported prefab format version.");
        }
        Prefab result;
        result.id = QUuid(manifest["id"].toString());
        result.name = manifest["name"].toString().trimmed();
        result.category = manifest["category"].toString();
        result.description = manifest["description"].toString();
        result.keywords = manifest["keywords"].toString();
        require(!result.id.isNull() && !result.name.isEmpty() && manifest["anchorVertex"].toInt(-1) == 0);
        for (auto value : manifest["externalChannels"].toArray()) {
            require(value.toInt() > 0);
            result.externalChannels.insert(value.toInt());
        }
        if (!previewOnly) {
            auto object = QJsonDocument::fromJson(entries["geometry.json"]).object();
            geometry(result.fragment, object, true);
            validate(result.fragment);
        }
        QBuffer png(&entries["thumbnail.png"]);
        require(png.open(QIODevice::ReadOnly));
        QImageReader reader(&png, "PNG");
        reader.setAutoDetectImageFormat(false);
        require(reader.size() == QSize(256, 256));
        result.thumbnail = reader.read();
        require(!result.thumbnail.isNull());
        return result;
    } catch (const std::exception &e) {
        error = QString::fromUtf8(e.what());
        return std::nullopt;
    }
}
