#include "app/mainwindow.hpp"
#include "app/spotplot.hpp"

#include <QComboBox>
#include <QDir>
#include <QFontDatabase>
#include <QLabel>
#include <QPushButton>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QtTest>

using namespace psd;

namespace {

const auto blank = QStringLiteral("—");

template <class T>
T* ui(MainWindow& window, const char* name)
{
    auto* item = window.findChild<T*>(QString::fromLatin1(name));
    Q_ASSERT(item);
    return item;
}

QString value(MainWindow& window, const char* name) { return ui<QLabel>(window, name)->text(); }
QPushButton* button(MainWindow& window, const char* name) { return ui<QPushButton>(window, name); }

void select(MainWindow& window, const char* name, int data)
{
    auto* combo = ui<QComboBox>(window, name);
    combo->setCurrentIndex(combo->findData(data));
}

}  // namespace

class UiTests final : public QObject {
    Q_OBJECT

private slots:
    void initTestCase();
    void liveRecordAndReplay();
    void periodicSnapshotExpires();
    void bundledExample();
};

void UiTests::initTestCase()
{
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    if (QFontDatabase::families().contains(QStringLiteral("Microsoft YaHei UI")))
        qApp->setFont(QFont(QStringLiteral("Microsoft YaHei UI"), 10));
}

void UiTests::liveRecordAndReplay()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto path = temp.filePath(QStringLiteral("单镜触发.psdlog"));
    const auto screenshotDir = qEnvironmentVariable("PSD_QA_SCREENSHOT_DIR");
    MainWindow window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    auto* spot = ui<SpotPlot>(window, "spotPlot");

    button(window, "capture")->click();
    QTRY_VERIFY(value(window, "positionX") != blank);
    QVERIFY(spot->hasCurrentSample());
    QCOMPARE(value(window, "measurementState"), QStringLiteral("有效"));
    QVERIFY(value(window, "sum").toDouble() > 1);
    QCOMPARE(value(window, "triggerId"), blank);
    if (!screenshotDir.isEmpty()) {
        QTest::qWait(6'500);
        QVERIFY(window.grab().save(QDir(screenshotDir).filePath(QStringLiteral("psd-live.png"))));
        const auto originalSize = window.size();
        window.resize(window.minimumSize());
        QCoreApplication::processEvents();
        QVERIFY(window.grab().save(QDir(screenshotDir).filePath(QStringLiteral("psd-compact.png"))));
        window.resize(originalSize);
    }

    select(window, "scenario", static_cast<int>(Scenario::Dark));
    QTRY_COMPARE(value(window, "measurementState"), QStringLiteral("无有效光"));
    QCOMPARE(value(window, "positionX"), blank);
    QCOMPARE(value(window, "positionY"), blank);
    QVERIFY(!spot->hasCurrentSample());
    QVERIFY(value(window, "ai0") != blank);
    button(window, "capture")->click();
    QTRY_COMPARE(value(window, "sourceBadge"), QStringLiteral("待机"));

    select(window, "mode", static_cast<int>(Mode::External));
    select(window, "scenario", static_cast<int>(Scenario::Nominal));
    button(window, "capture")->click();
    QTRY_VERIFY(button(window, "edge")->isEnabled());
    QCOMPARE(value(window, "positionX"), blank);
    window.beginRecording(path);
    QTRY_COMPARE(button(window, "record")->text(), QStringLiteral("停止录制"));
    button(window, "edge")->click();
    QTRY_COMPARE(value(window, "triggerId"), QStringLiteral("1"));
    const auto firstX = value(window, "positionX");
    QVERIFY(firstX != blank);
    QVERIFY(spot->hasCurrentSample());
    const auto firstVersion = value(window, "calibration");
    QTRY_COMPARE_WITH_TIMEOUT(value(window, "positionX"), blank, 1'000);
    QVERIFY(!spot->hasCurrentSample());
    QVERIFY(value(window, "ai0") != blank);

    select(window, "scenario", static_cast<int>(Scenario::ShortPulse));
    button(window, "edge")->click();
    QTRY_COMPARE(value(window, "triggerId"), QStringLiteral("2"));
    QCOMPARE(value(window, "measurementState"), QStringLiteral("稳定窗内无完整四路扫描"));
    QCOMPARE(value(window, "positionX"), blank);
    QVERIFY(!spot->hasCurrentSample());

    select(window, "scenario", static_cast<int>(Scenario::Nominal));
    button(window, "edge")->click();
    QTRY_COMPARE(value(window, "triggerId"), QStringLiteral("3"));
    QVERIFY(value(window, "positionX") != blank);
    button(window, "record")->click();
    QTRY_VERIFY(value(window, "notice").startsWith(QStringLiteral("已保存")));
    button(window, "capture")->click();
    QTRY_COMPARE(value(window, "sourceBadge"), QStringLiteral("待机"));

    window.loadReplay(path);
    QTRY_VERIFY(button(window, "step")->isEnabled());
    QCOMPARE(value(window, "calibration"), firstVersion);
    button(window, "step")->click();
    QTRY_COMPARE(value(window, "triggerId"), QStringLiteral("1"));
    QCOMPARE(value(window, "positionX"), firstX);
    QVERIFY(spot->hasCurrentSample());
    button(window, "step")->click();
    QTRY_COMPARE(value(window, "triggerId"), QStringLiteral("2"));
    QCOMPARE(value(window, "positionX"), blank);
    QCOMPARE(value(window, "measurementState"), QStringLiteral("稳定窗内无完整四路扫描"));
    QVERIFY(!spot->hasCurrentSample());
    if (!screenshotDir.isEmpty())
        QVERIFY(window.grab().save(QDir(screenshotDir).filePath(QStringLiteral("psd-replay.png"))));
    button(window, "restart")->click();
    QTRY_COMPARE(value(window, "triggerId"), blank);
    button(window, "play")->click();
    QTRY_COMPARE(value(window, "triggerId"), QStringLiteral("3"));
    QTRY_VERIFY(value(window, "sourceBadge").endsWith(QStringLiteral("已结束")));
    QVERIFY(!button(window, "edge")->isEnabled());
}

void UiTests::periodicSnapshotExpires()
{
    MainWindow window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    select(window, "mode", static_cast<int>(Mode::Periodic));
    button(window, "capture")->click();
    QTRY_COMPARE_WITH_TIMEOUT(value(window, "triggerId"), QStringLiteral("1"), 2'700);
    QVERIFY(value(window, "positionY") != blank);
    QVERIFY(!button(window, "edge")->isEnabled());
    QTRY_COMPARE_WITH_TIMEOUT(value(window, "positionY"), blank, 1'000);
    QCOMPARE(value(window, "measurementState"), QStringLiteral("等待下一发触发"));
    QTRY_COMPARE_WITH_TIMEOUT(value(window, "triggerId"), QStringLiteral("2"), 2'000);
    QVERIFY(value(window, "positionY") != blank);
}

void UiTests::bundledExample()
{
    const auto path = QFINDTESTDATA("../examples/1hz-demo.psdlog");
    QVERIFY(!path.isEmpty());
    MainWindow window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    window.loadReplay(path);
    auto* step = button(window, "step");
    QTRY_VERIFY(step->isEnabled());
    const std::array qualities{QStringLiteral("有效"), QStringLiteral("稳定窗内无完整四路扫描"),
                               QStringLiteral("无有效光"), QStringLiteral("有效")};
    for (std::size_t i = 0; i < qualities.size(); ++i) {
        step->click();
        QTRY_COMPARE(value(window, "triggerId"), QString::number(i + 1));
        QCOMPARE(value(window, "measurementState"), qualities[i]);
        QCOMPARE(value(window, "positionX") != blank, i == 0 || i == 3);
    }
    QTRY_VERIFY(value(window, "sourceBadge").endsWith(QStringLiteral("已结束")));
}

QTEST_MAIN(UiTests)
#include "ui_tests.moc"
