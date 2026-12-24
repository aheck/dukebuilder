#pragma once

#include <QStringList>

enum class TextureCategory {
    WallsAndArchitecture,
    FloorsAndCeilings,
    Enemies,
    WeaponsAndAmmo,
    HealthArmorAndPickups,
    EditorAndSpecialTiles,
    Lights,
    SkiesAndBackgrounds,
    DoorsSwitchesAndControls,
    EffectsAndProjectiles,
    SignsAndScreens,
    PropsAndDecorations,
    Characters,
    MultiplayerStartingPoint,
    HudAndFonts,
    Vehicles,
    Others,
};

struct TextureMetadata {
    QString name;
    QStringList categories;
    QString keywords;
};

QString textureCategoryName(TextureCategory category);
QStringList textureCategories();
TextureMetadata textureMetadata(int tile);
bool textureMatchesSearch(int tile, const TextureMetadata &metadata, const QString &query);
