#include "app/mainwindow.hpp"
#include "app/artdialog.hpp"
#include "app/spotplot.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFontDatabase>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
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
    void artDeviceSelection();
    void artRawReplay();
    void denseArtReplayReachesEnd();
    void installedArtDriverProbe();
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

void UiTests::artDeviceSelection()
{
    ArtDialog dialog;
    const auto* start = dialog.findChild<QPushButton*>(QStringLiteral("artStart"));
    auto* confirmed = dialog.findChild<QCheckBox*>(QStringLiteral("artWiringConfirmed"));
    auto* rate = dialog.findChild<QSpinBox*>(QStringLiteral("artRate"));
    auto* route = dialog.findChild<QSpinBox*>(QStringLiteral("artChannel3"));
    QVERIFY(start && confirmed && rate && route);
    dialog.setDiscovery({true, {}, {}});
    QVERIFY(!start->isEnabled());
    dialog.setDiscovery({true, {{QStringLiteral("Dev1"), QStringLiteral("USB3150"), false, 250'000, 22'000}}, {}});
    QCOMPARE(rate->maximum(), 5'500);
    QVERIFY(!start->isEnabled());
    route->setValue(0);
    confirmed->setChecked(true);
    QVERIFY(!start->isEnabled());
    route->setValue(7);
    QVERIFY(!confirmed->isChecked());
    confirmed->setChecked(true);
    QVERIFY(start->isEnabled());
    QVERIFY(dialog.selected());
    QCOMPARE(dialog.selected()->channels[3], 7);
}

void UiTests::artRawReplay()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto file = dir.filePath(QStringLiteral("art.psdlog"));
    const ArtInput art{QStringLiteral("Dev8"), QStringLiteral("USB3150"), {1, 2, 6, 7}, 10'000, {}};
    LogWriter writer;
    QString error;
    QVERIFY2(writer.open(file, {Mode::Continuous, QStringLiteral("ART-DAQ"), 1'790'000'000'000,
                               uncalibratedArtInput(), art}, &error), qPrintable(error));
    QVERIFY(writer.append(Scan{1, 0, {1.25, 2.5, -0.2, 4.0}, {}}, &error));
    QVERIFY(writer.finish(&error));
    MainWindow window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    window.loadReplay(file);
    QTRY_VERIFY(button(window, "step")->isEnabled());
    button(window, "step")->click();
    QTRY_COMPARE(value(window, "measurementState"), QStringLiteral("有 AI 数据 · 未标定"));
    QCOMPARE(value(window, "trendTitle"), QStringLiteral("四路电压趋势"));
    QCOMPARE(value(window, "ai0"), QStringLiteral("1.2500"));
    QCOMPARE(ui<QLabel>(window, "ai2")->accessibleName(), QStringLiteral("AI 6 V"));
    QCOMPARE(value(window, "positionX"), blank);
    QCOMPARE(value(window, "positionY"), blank);
    QVERIFY(!ui<SpotPlot>(window, "spotPlot")->hasCurrentSample());
    QVERIFY(ui<QLabel>(window, "timestamp")->toolTip().contains(QStringLiteral("主机估计")));
}

void UiTests::denseArtReplayReachesEnd()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto file = dir.filePath(QStringLiteral("dense-art.psdlog"));
    const ArtInput art{QStringLiteral("Dev8"), QStringLiteral("USB3150"), {0, 1, 2, 3}, 62'500, {}};
    LogWriter writer;
    QString error;
    QVERIFY2(writer.open(file, {Mode::Continuous, QStringLiteral("ART-DAQ"), 1'790'000'000'000,
                               uncalibratedArtInput(), art}, &error), qPrintable(error));
    constexpr Id total = 25'000;
    constexpr Id clipped = total - 1;
    for (Id sample = 1; sample <= total; ++sample) {
        const double voltage = sample == clipped ? 10.0 : 1.0;
        QVERIFY2(writer.append(Scan{sample, Ns(sample - 1) * 16 * us, {voltage, 2, 3, 4}, {}}, &error),
                 qPrintable(error));
    }
    QVERIFY2(writer.finish(&error), qPrintable(error));

    SessionWorker worker;
    QSignalSpy samples(&worker, &SessionWorker::observation);
    QSignalSpy states(&worker, &SessionWorker::stateChanged);
    worker.openReplay(file);
    worker.togglePlayback();
    QTRY_VERIFY_WITH_TIMEOUT(!states.isEmpty() &&
        qvariant_cast<ViewState>(states.last()[0]).activity == Activity::ReplayEnded, 2'500);
    QVERIFY(!samples.isEmpty());
    const auto last = qvariant_cast<Observation>(samples.last()[0]);
    QVERIFY(last.scan && !last.xyMm);
    QCOMPARE(last.scan->sequence, total);
    bool sawClipping = false;
    for (const auto& sample : samples) {
        const auto observation = qvariant_cast<Observation>(sample[0]);
        sawClipping |= observation.scan && observation.scan->sequence == clipped &&
                       observation.quality == Quality::Saturated;
    }
    QVERIFY(sawClipping);
    QVERIFY(samples.size() < 200); // Recording density must not become repaint rate.
}

void UiTests::installedArtDriverProbe()
{
    if (!qEnvironmentVariableIsSet("PSD_QA_ART_DRIVER"))
        QSKIP("Native ART-DAQ runtime is not required for the portable test suite.");
    const auto discovered = ArtDaqSource::discover();
    QVERIFY2(discovered.driverLoaded && discovered.error.isEmpty(), qPrintable(discovered.error));
    qInfo("ART-DAQ enumerated %zu devices", discovered.devices.size());
    // Exercise the actual modal dialog and queued SDK discovery without creating a task.
    MainWindow window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.show();
    const auto screenshotDir = qEnvironmentVariable("PSD_QA_SCREENSHOT_DIR");
    bool resultChecked = false;
    bool saved = screenshotDir.isEmpty();
    auto* poll = new QTimer(&window);
    connect(poll, &QTimer::timeout, &window, [&] {
        auto* dialog = window.findChild<ArtDialog*>();
        if (!dialog)
            return;
        auto* status = dialog->findChild<QLabel*>(QStringLiteral("artConnection"));
        if (!status || status->text().startsWith(QStringLiteral("正在读取")))
            return;
        resultChecked = status->text().contains(QStringLiteral("驱动"));
        if (!screenshotDir.isEmpty())
            saved = dialog->grab().save(QDir(screenshotDir).filePath(QStringLiteral("art-device.png")));
        dialog->reject();
    });
    poll->start(40);
    QTimer::singleShot(4'000, &window, [&] {
        if (auto* dialog = window.findChild<ArtDialog*>())
            dialog->reject();
    });
    button(window, "artSetup")->click();
    poll->stop();
    QVERIFY(resultChecked);
    QVERIFY(saved);
}

QTEST_MAIN(UiTests)
#include "ui_tests.moc"
