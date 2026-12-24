#include "eduke32launch.h"

#define QTEST_THROW_ON_FAIL
#include <QtTest/QTest>

class EDuke32LaunchTest : public QObject {
    Q_OBJECT

private slots:
    void testMapArguments_data();
    void testMapArguments();
};

void EDuke32LaunchTest::testMapArguments_data()
{
    QTest::addColumn<int>("difficulty");
    QTest::addColumn<bool>("enemies");
    QTest::addColumn<QStringList>("options");
    QTest::newRow("piece of cake") << 0 << true << QStringList{"-s1"};
    QTest::newRow("come get some") << 2 << true << QStringList{"-s3"};
    QTest::newRow("no monsters") << 3 << false << QStringList{"-m", "-s4"};
    QTest::newRow("clamp difficulty") << 99 << true << QStringList{"-s4"};
}

void EDuke32LaunchTest::testMapArguments()
{
    QFETCH(int, difficulty);
    QFETCH(bool, enemies);
    QFETCH(QStringList, options);
    const QStringList base{"-usecwd", "-nosetup", "-j", "/maps", "-map", "test.map"};
    QCOMPARE(eduke32MapArguments("/maps", "test.map", difficulty, enemies), base + options);
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    EDuke32LaunchTest tests;
    return QTest::qExec(&tests, argc, argv);
}

#include "eduke32launch_test.moc"
