#include "desktopintegration.h"
#include <QCoreApplication>
#include <QFile>
#include <QTemporaryDir>

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

static QByteArray read(const QString &path)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::ReadOnly), "Read installed file");
    return file.readAll();
}

class DesktopIntegrationTest : public QObject {
    Q_OBJECT

private slots:
    void testInstallAndUpdateLauncher();
};

void DesktopIntegrationTest::testInstallAndUpdateLauncher()
{
    QTemporaryDir temporary;
    QVERIFY2(temporary.isValid(), "Create isolated desktop directory");
    const QString image = temporary.path() + "/Duke $cash `tick` \\\"quoted\" 100%.AppImage";
    QFile executable(image);
    QVERIFY2(executable.open(QIODevice::WriteOnly), "Create AppImage fixture");
    executable.close();
    QVERIFY2(executable.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner),
             "Make fixture executable");
    const QString data = temporary.path() + "/user data";
    QString error;
    QVERIFY2(installAppImageDesktopEntry(image, data, "icon bytes", error), "Install desktop entry");
    const QString desktop = data + "/applications/dukebuilder-appimage.desktop";
    const auto entry = read(desktop);
    QVERIFY2(entry.contains("100%%.AppImage\"\n"), "Escape desktop field codes");
    QVERIFY2(entry.contains("\\\\$cash") && entry.contains("\\\\`tick\\\\`"), "Escape command metacharacters");
    QVERIFY2(entry.contains("\\\\\\\\\\\\\"quoted\\\\\""), "Escape literal backslash and quotes in Exec");
    QVERIFY2(read(data + "/icons/hicolor/256x256/apps/dukebuilder-appimage.png") == "icon bytes",
             "Install persistent icon");
    QVERIFY2(installAppImageDesktopEntry(image, data, "icon bytes", error) && read(desktop) == entry,
             "Repeated launch is idempotent");
    const QString moved = temporary.path() + "/Moved.AppImage";
    QVERIFY2(executable.rename(moved), "Move AppImage");
    QVERIFY2(installAppImageDesktopEntry(moved, data, "new icon", error), "Update moved AppImage");
    QVERIFY2(read(desktop).contains("Moved.AppImage") && !read(desktop).contains("100%%"),
             "Launcher follows moved image");
    QVERIFY2(!installAppImageDesktopEntry(image, data, "icon", error), "Reject missing image");
    QVERIFY2(read(desktop).contains("Moved.AppImage"), "Failed update preserves launcher");
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    DesktopIntegrationTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "desktopintegration_test.moc"
