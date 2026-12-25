#include "prefabzip.h"
#include <QFile>
#include <QSaveFile>
#include <QtEndian>
#include <stdexcept>
#include <zlib.h>

namespace
{
constexpr int limit = 32 * 1024 * 1024;
void check(bool valid)
{
    if (!valid) {
        throw std::runtime_error("Invalid, oversized or unsupported prefab ZIP archive.");
    }
}

quint32 checksum(const QByteArray &bytes)
{
    return crc32(0, reinterpret_cast<const Bytef *>(bytes.constData()), bytes.size());
}

QByteArray deflated(const QByteArray &data)
{
    // Strip the zlib header and Adler-32 trailer for a raw ZIP deflate stream.
    uLongf length = compressBound(data.size());
    QByteArray bytes(length, Qt::Uninitialized);
    check(compress(reinterpret_cast<Bytef *>(bytes.data()), &length,
                   reinterpret_cast<const Bytef *>(data.constData()), data.size()) == Z_OK);
    return bytes.mid(2, length - 6);
}

QByteArray inflated(QByteArrayView data, int size)
{
    QByteArray output(size, Qt::Uninitialized);
    z_stream stream{};
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(data.data()));
    stream.avail_in = data.size();
    stream.next_out = reinterpret_cast<Bytef *>(output.data());
    stream.avail_out = size;
    check(inflateInit2(&stream, -MAX_WBITS) == Z_OK);
    const int status = inflate(&stream, Z_FINISH);
    inflateEnd(&stream);
    check(status == Z_STREAM_END && stream.total_out == uLong(size) && !stream.avail_in);
    return output;
}

struct Buffer : QByteArray {
    void word(quint16 n)
    {
        append(char(n));
        append(char(n >> 8));
    }
    void number(quint32 n)
    {
        word(n);
        word(n >> 16);
    }
};
} // namespace

void PrefabZip::write(const QString &path, const Entries &entries)
{
    Buffer data, directory;
    for (auto it = entries.begin(); it != entries.end(); ++it) {
        const auto &name = it.key();
        const auto &bytes = it.value();
        check(!bytes.isEmpty() && bytes.size() <= (name == "geometry.json" ? limit : 1024 * 1024));
        auto compressed = deflated(bytes);
        const auto offset = data.size();
        data.number(0x04034b50);
        directory.number(0x02014b50);
        directory.word(20);
        for (auto *header : {&data, &directory}) {
            header->word(20);
            header->word(0);
            header->word(8);
            header->number(0x00210000); // DOS epoch, 1980-01-01
            header->number(checksum(bytes));
            header->number(compressed.size());
            header->number(bytes.size());
            header->word(name.size());
            header->word(0);
        }
        directory.word(0);
        directory.number(0);
        directory.number(0);
        directory.number(offset);
        directory.append(name);
        data.append(name);
        data.append(compressed);
    }
    const auto start = data.size();
    data.append(directory);
    data.number(0x06054b50);
    data.number(0);
    data.word(entries.size());
    data.word(entries.size());
    data.number(directory.size());
    data.number(start);
    data.word(0);
    check(data.size() <= limit);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() || !file.commit()) {
        throw std::runtime_error(file.errorString().toStdString());
    }
}

PrefabZip::Entries PrefabZip::read(const QString &path, bool previewOnly)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        throw std::runtime_error(file.errorString().toStdString());
    }
    const auto bytes = file.read(limit + 1);
    const qint64 end = bytes.size() - 22;
    check(end >= 0 && bytes.size() <= limit);
    const auto word = [&](qint64 pos) {
        check(pos >= 0 && pos + 2 <= bytes.size());
        return qFromLittleEndian<quint16>(bytes.constData() + pos);
    };
    const auto number = [&](qint64 pos) -> qint64 {
        check(pos >= 0 && pos + 4 <= bytes.size());
        return qFromLittleEndian<quint32>(bytes.constData() + pos);
    };
    // Only single-disk archives with exactly the expected entries are accepted.
    check(number(end) == 0x06054b50 && number(end + 4) == 0 && word(end + 8) == 3 && word(end + 10) == 3 &&
          word(end + 20) == 0);
    const auto directory = number(end + 16);
    check(directory + number(end + 12) == end);
    qint64 pos = directory;
    Entries entries;
    for (int i = 0; i < 3; ++i) {
        check(number(pos) == 0x02014b50 && !(word(pos + 8) & 1));
        const auto method = word(pos + 10);
        const auto packed = number(pos + 20), size = number(pos + 24);
        const auto local = number(pos + 42);
        const auto name = bytes.mid(pos + 46, word(pos + 28));
        check(!entries.contains(name) && size > 0 &&
              ((name == "manifest.json" && size <= 1024 * 1024) ||
               (name == "geometry.json" && size <= limit) ||
               (name == "thumbnail.png" && size <= 1024 * 1024)));
        check(number(local) == 0x04034b50 && word(local + 8) == method &&
              bytes.mid(local + 30, word(local + 26)) == name);
        const auto start = local + 30 + word(local + 26) + word(local + 28);
        check(start + packed <= directory && (method == 8 || (method == 0 && packed == size)));
        const auto expectedCrc = number(pos + 16);
        pos += 46 + word(pos + 28) + word(pos + 30) + word(pos + 32);
        if (previewOnly && name == "geometry.json") {
            entries.insert(name, QByteArray{});
            continue;
        }
        auto payload = QByteArrayView(bytes).sliced(start, packed);
        auto content = method == 8 ? inflated(payload, size) : payload.toByteArray();
        check(checksum(content) == expectedCrc);
        entries.insert(name, content);
    }
    check(pos == end);
    return entries;
}
