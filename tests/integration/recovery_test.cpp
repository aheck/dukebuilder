#include "recovery.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <QProcess>
#include <QJsonDocument>
#include <QCryptographicHash>
#include <cstdlib>

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

namespace {
struct RecoveryFixture {
    QTemporaryDir directory;
    QString path;

    RecoveryFixture()
    {
        QVERIFY(directory.isValid());
        path = RecoveryFile::newPath(directory.path());
    }

    RecoverySnapshot createSnapshot() const
    {
        RecoverySnapshot snapshot;
        QVERIFY2(snapshot.document.addPolyline({{0, 0}, {4096, 0}, {4096, 4096}, {0, 4096}}, true), "outer room");
        QVERIFY2(snapshot.document.addPolyline({{1024, 1024}, {3072, 1024}, {3072, 3072}, {1024, 3072}}, true),
                 "inner room");
        QString error;
        QVERIFY2(snapshot.document.removeSectors({1}, error), "void hole");
        const auto sprite = snapshot.document.addSprite({12.25, 18.75}); // No texture yet: not exportable.
        auto values = snapshot.document.sprites()[sprite];
        values.lotag = 65535;
        values.owner = -1;
        values.z = 123.5;
        snapshot.document.setSprite(sprite, values);
        auto sector = snapshot.document.sectors()[0];
        sector.ceilingheinum = -256;
        sector.ceilingstat = 2;
        sector.floorTexture = 142;
        snapshot.document.setSector(0, sector);
        snapshot.document.setPlayerStartPosition({-9000, 0}); // Also not exportable.
        snapshot.drawingPoints = {{4000.5, 1000.25}, {5000, 1000}};
        snapshot.sourceFilename = directory.filePath("original.map");
        snapshot.timestamp = QDateTime::currentDateTimeUtc();
        snapshot.referenceImage = {
            {"file", "/tmp/guide.png"}, {"x", 12.5},      {"y", 40},       {"width", 1024}, {"height", 512},
            {"rotation", 30},           {"opacity", 0.5}, {"locked", true}};
        return snapshot;
    }
};
}

class RecoveryTest : public QObject {
    Q_OBJECT

private slots:
    void testLockAndRestoreSnapshot();
    void testReadVersionTwo();
    void testRejectDamagedSnapshot();
    void testRecoverInterruptedSession();
};

void RecoveryTest::testLockAndRestoreSnapshot()
{
    RecoveryFixture fixture;
    auto snapshot = fixture.createSnapshot();
    QString error;
    {
        RecoveryFile file(fixture.path);
        QVERIFY2(file.locked() && file.write(snapshot, error), "write snapshot");
        RecoveryFile competing(fixture.path);
        QVERIFY2(!competing.locked() && !competing.remove() && !competing.write(snapshot, error),
                 "active session protected");
        QVERIFY2(RecoveryFile::candidates(fixture.directory.path()).contains(fixture.path), "discover snapshot");
    }
    RecoveryFile abandoned(fixture.path);
    RecoverySnapshot recovered;
    QVERIFY2(abandoned.locked() && abandoned.read(recovered, error), "recover abandoned snapshot");
    QVERIFY2(recovered.document == snapshot.document && recovered.drawingPoints == snapshot.drawingPoints
                 && recovered.sourceFilename == snapshot.sourceFilename && recovered.timestamp == snapshot.timestamp,
             "lossless recovery of invalid map, holes, fields and unfinished drawing");
    QVERIFY2(recovered.referenceImage == snapshot.referenceImage, "Recovery preserves reference-image metadata");
    snapshot.document.setPlayerStartAngle(123.25);
    QVERIFY2(abandoned.write(snapshot, error) && abandoned.read(recovered, error)
                 && recovered.document == snapshot.document,
             "replace snapshot atomically");
    QVERIFY2(abandoned.remove() && !QFile::exists(fixture.path), "explicit cleanup");
    QVERIFY2(!QFile::exists(snapshot.sourceFilename), "recovery never writes source map");
}

void RecoveryTest::testReadVersionTwo()
{
    RecoveryFixture fixture;
    auto snapshot = fixture.createSnapshot();
    QString error;
    // Version 2 had the same map payload without the trailing reference JSON.
    auto oldPayload = RecoveryCodec::encode(snapshot).mid(QByteArray("DUKE-RECOVERY-3\n").size() + 32);
    oldPayload.chop(4 + QJsonDocument(snapshot.referenceImage).toJson(QJsonDocument::Compact).size());
    const auto oldData =
        QByteArray("DUKE-RECOVERY-2\n") + QCryptographicHash::hash(oldPayload, QCryptographicHash::Sha256) + oldPayload;
    RecoverySnapshot oldSnapshot;
    QVERIFY2(RecoveryCodec::decode(oldData, oldSnapshot, error) && oldSnapshot.referenceImage.isEmpty()
                 && oldSnapshot.document == snapshot.document,
             "Recovery version 2 remains readable");
}

void RecoveryTest::testRejectDamagedSnapshot()
{
    RecoveryFixture fixture;
    auto snapshot = fixture.createSnapshot();
    QString error;
    RecoverySnapshot recovered = snapshot;
    const auto previous = recovered.document;
    auto data = RecoveryCodec::encode(snapshot);
    data[data.size() - 1] = char(data.back() ^ 1);
    QVERIFY2(!RecoveryCodec::decode(data, recovered, error) && recovered.document == previous,
             "corruption rejected transactionally");
    QVERIFY2(!RecoveryCodec::decode(data.left(10), recovered, error), "truncation rejected");
}

void RecoveryTest::testRecoverInterruptedSession()
{
    RecoveryFixture fixture;
    RecoverySnapshot recovered;
    QString error;
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(), {"--interrupt", fixture.path});
    QVERIFY2(child.waitForFinished(10000) && child.exitCode() == 0, "interrupt child process");
    RecoveryFile crashed(fixture.path);
    QVERIFY2(crashed.locked() && crashed.read(recovered, error), "dead process lock permits recovery");
    QVERIFY2(crashed.remove(), "remove recovered crash snapshot");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--interrupt") {
        RecoveryFile file(QString::fromLocal8Bit(argv[2]));
        QString error;
        if (!file.write(RecoverySnapshot{}, error)) {
            qCritical() << error;
            return EXIT_FAILURE;
        }
        std::_Exit(0); // Leave both the snapshot and lock behind, as a crash would.
    }

    RecoveryTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "recovery_test.moc"
