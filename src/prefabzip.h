#pragma once
#include <QByteArray>
#include <QMap>

namespace PrefabZip
{
using Entries = QMap<QByteArray, QByteArray>;
/** Write a portable ZIP32 prefab atomically, using raw DEFLATE streams. */
void write(const QString &path, const Entries &entries);
/** Read the three prefab entries into bounded memory without extracting paths. */
Entries read(const QString &path, bool previewOnly = false);
} // namespace PrefabZip
