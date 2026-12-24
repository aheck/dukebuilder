#include <QCoreApplication>
#include <QImageReader>
#include <QFile>
#include <QtPlugin>

#ifdef DUKE_BUILDER_STATIC_JPEG_PLUGIN
Q_IMPORT_PLUGIN(QJpegPlugin)
#endif

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

class TutorialResourceTest : public QObject {
    Q_OBJECT

private slots:
    void testIcons_data();
    void testIcons();
    void testTutorialHtml();
    void testDoorImage();
};

void TutorialResourceTest::testIcons_data()
{
    QTest::addColumn<int>("size");
    for (int size : {16, 32, 48, 64, 128, 256}) {
        QTest::addRow("%d px", size) << size;
    }
}

void TutorialResourceTest::testIcons()
{
#ifdef Q_OS_MACOS
    QSKIP("macOS bundles its application icon outside the Qt resources.");
#else
    QFETCH(int, size);
    QImageReader iconReader(QString(":/icons/icon-%1x%1.png").arg(size));
    const QImage icon = iconReader.read();
    QVERIFY2(!icon.isNull(), qPrintable(iconReader.errorString()));
    QCOMPARE(icon.size(), QSize(size, size));
#endif
}

void TutorialResourceTest::testTutorialHtml()
{
    QFile tutorial(":/tutorials/tror-stacked-rooms/index.html");
    QVERIFY2(tutorial.open(QIODevice::ReadOnly), qPrintable(tutorial.errorString()));
    const auto html = tutorial.readAll();
    QVERIFY(html.contains("Extend floor downward"));
    QVERIFY(html.contains("16384"));
    QVERIFY(html.contains("Layer above"));
    QVERIFY(html.contains("</html>"));
}

void TutorialResourceTest::testDoorImage()
{
    QImageReader reader(":/tutorials/vertical-doors/images/door-sector-select.jpg");
    QVERIFY2(reader.canRead(), qPrintable(reader.errorString()));
    const QImage image = reader.read();
    QCOMPARE(image.size(), QSize(320, 214));
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    TutorialResourceTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "tutorial_resource_test.moc"
