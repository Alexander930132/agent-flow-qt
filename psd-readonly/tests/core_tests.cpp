#include "core/recording.hpp"
#include "core/artdaq.hpp"
#include "core/simulator.hpp"

#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <limits>

using namespace psd;

namespace {

Session session(Mode mode, Calibration c = simulatedCalibration())
{
    return {mode, QStringLiteral("simulator"), 1'790'000'000'000, std::move(c)};
}

Scan scan(Id id, Ns ns, Ns span = 90 * us)
{
    return {id, ns, {1.0, 2.0, 1.0, 1.0}, std::array<Ns, 4>{0, span / 3, 2 * span / 3, span}};
}

}  // namespace

class CoreTests final : public QObject {
    Q_OBJECT

private slots:
    void calibrationAndInvalidData();
    void oneCoherentScanPerTrigger();
    void gapsWithinShotDoNotProducePosition();
    void simulatedClocksAndLossOfLight();
    void logRoundTripAndTruncation();
    void artRawLogAndInterruption();
};

void CoreTests::calibrationAndInvalidData()
{
    auto c = simulatedCalibration();
    c.electrodeToAi = {2, 0, 3, 1};  // Corrected electrode values: TL=3 TR=4 BR=2 BL=1.
    c.darkV = {0.1, 0.2, 0.3, 0.4};
    c.gains = {1.0, 2.0, 1.0, 0.5};
    c.matrix = {4, 1, -1, 3};
    c.originMm = {0.1, -0.2};
    Processor processor(session(Mode::Continuous, c));
    QString error;
    auto input = scan(1, 10 * ms);
    input.volts = {4.1, 0.7, 3.3, 4.4};
    auto result = processor.accept(input, &error);
    QVERIFY2(result && result->xyMm && result->rawSumV, qPrintable(error));
    QCOMPARE(result->quality, Quality::Valid);
    QVERIFY(std::abs((*result->xyMm)[0] - 1.3) < 1e-12);
    QVERIFY(std::abs((*result->xyMm)[1] - 0.8) < 1e-12);
    QVERIFY(std::abs(*result->rawSumV - 12.5) < 1e-12);

    input.sequence++;
    input.firstNs += 20 * ms;
    input.volts = c.darkV;
    result = processor.accept(input, &error);
    QVERIFY(result);
    QCOMPARE(result->quality, Quality::NoLight);
    QVERIFY(!result->xyMm);
    QVERIFY(result->rawSumV);

    input.sequence++;
    input.firstNs += 20 * ms;
    input.volts[1] = 10;
    result = processor.accept(input, &error);
    QVERIFY(result);
    QCOMPARE(result->quality, Quality::Saturated);
    QVERIFY(!result->xyMm);

    input.sequence++;
    input.firstNs += 20 * ms;
    input.volts[0] = std::numeric_limits<double>::quiet_NaN();
    result = processor.accept(input, &error);
    QVERIFY(result);
    QCOMPARE(result->quality, Quality::BadSample);
    QVERIFY(!result->xyMm && !result->rawSumV);

    c.electrodeToAi[0] = c.electrodeToAi[1];
    Processor unconfigured(session(Mode::Continuous, c));
    QVERIFY(!unconfigured.accept(input, &error));
}

void CoreTests::oneCoherentScanPerTrigger()
{
    QString error;
    Processor processor(session(Mode::External));
    Shot shot{7, second, second + 500 * us, true, Interval{100 * us, 300 * us},
              {scan(1, second + 40 * us, 75 * us),
               scan(2, second + 120 * us, 45 * us),
               scan(3, second + 210 * us, 90 * us)}};
    const auto valid = processor.accept(shot, &error);
    QVERIFY2(valid && valid->scan && valid->xyMm && valid->trigger, qPrintable(error));
    QCOMPARE(*valid->trigger, Id{7});
    // The third scan is closer to the center but its last channel is outside.
    QCOMPARE(valid->scan->sequence, Id{2});
    QVERIFY(!processor.accept(shot, &error));  // A second result for trigger 7 is forbidden.

    Shot shortShot{8, 2 * second, 2 * second + 500 * us, true, Interval{100 * us, 145 * us},
                 {scan(4, 2 * second + 102 * us, 60 * us), scan(5, 2 * second + 200 * us, 10 * us)}};
    const auto rejected = processor.accept(shortShot, &error);
    QVERIFY(rejected && rejected->scan && rejected->rawSumV);
    QCOMPARE(rejected->quality, Quality::NoCoherentScan);
    QVERIFY(!rejected->xyMm);

    Shot unknown{9, 3 * second, 3 * second + 500 * us, true, {}, {scan(6, 3 * second + 150 * us)}};
    const auto untimed = processor.accept(unknown, &error);
    QVERIFY(untimed);
    QCOMPARE(untimed->quality, Quality::WindowUnverified);
    QVERIFY(!untimed->xyMm);

    Shot incomplete{10, 4 * second, 4 * second + 500 * us, false, Interval{100 * us, 300 * us},
                    {scan(7, 4 * second + 150 * us)}};
    const auto partial = processor.accept(incomplete, &error);
    QVERIFY(partial);
    QCOMPARE(partial->quality, Quality::WindowIncomplete);
    QVERIFY(!partial->xyMm);
}

void CoreTests::gapsWithinShotDoNotProducePosition()
{
    Processor processor(session(Mode::External));
    QString error;
    const Shot gap{1, second, second + 500 * us, true, Interval{100 * us, 400 * us},
                   {scan(30, second + 110 * us, 30 * us), scan(32, second + 180 * us, 30 * us)}};
    const auto invalid = processor.accept(gap, &error);
    QVERIFY2(invalid && invalid->scan && invalid->rawSumV, qPrintable(error));
    QCOMPARE(invalid->quality, Quality::WindowIncomplete);
    QVERIFY(!invalid->xyMm);

    const Shot recovered{3, 2 * second, 2 * second + 500 * us, true, Interval{100 * us, 400 * us},
                         {scan(100, 2 * second + 110 * us, 30 * us), scan(101, 2 * second + 180 * us, 30 * us)}};
    const auto valid = processor.accept(recovered, &error);
    QVERIFY2(valid && valid->xyMm, qPrintable(error));
    QCOMPARE(valid->quality, Quality::Valid);
}

void CoreTests::simulatedClocksAndLossOfLight()
{
    Simulator source;
    QString error;
    source.start(Mode::Continuous);
    QVERIFY(source.poll(60 * us).empty());
    const auto scans = source.poll(60 * ms);
    QCOMPARE(scans.size(), std::size_t{3});
    QCOMPARE(std::get<Scan>(scans[2]).firstNs - std::get<Scan>(scans[1]).firstNs, 20 * ms);

    source.start(Mode::Periodic);
    Processor periodic(session(Mode::Periodic));
    QVERIFY(source.poll(second).empty());
    const auto first = source.poll(second + 3 * ms);
    QCOMPARE(first.size(), std::size_t{1});
    const auto& shot = std::get<Shot>(first[0]);
    QVERIFY(shot.scans.size() > 1);
    QCOMPARE(shot.edgeNs, second);
    const auto result = periodic.accept(first[0], &error);
    QVERIFY2(result && result->xyMm, qPrintable(error));
    QVERIFY(source.poll(2 * second).empty());
    source.setScenario(Scenario::Dark);
    const auto next = source.poll(2 * second + 3 * ms);
    QCOMPARE(next.size(), std::size_t{1});
    QCOMPARE(std::get<Shot>(next[0]).edgeNs - shot.edgeNs, second);
    const auto dark = periodic.accept(next[0], &error);
    QVERIFY(dark);
    QCOMPARE(dark->quality, Quality::NoLight);
    QVERIFY(!dark->xyMm);

    source.start(Mode::External);
    QVERIFY(source.poll(20 * second).empty());
    QVERIFY(source.injectEdge(20 * second));
    QVERIFY(!source.injectEdge(20 * second + us));
    QCOMPARE(source.poll(20 * second + 3 * ms).size(), std::size_t{1});
    QVERIFY(source.poll(21 * second).empty());
}

void CoreTests::logRoundTripAndTruncation()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto path = temp.filePath(QStringLiteral("触发记录.psdlog"));
    auto c = simulatedCalibration();
    c.version = QStringLiteral("SIM-REPLAY-001");
    c.originMm = {0.123, -0.857};
    const auto meta = session(Mode::External, c);
    QString error;
    LogWriter writer;
    QVERIFY2(writer.open(path, meta, &error), qPrintable(error));
    const Id big = 9'007'199'254'740'993;
    Shot shot{big, second, second + 500 * us, true, Interval{100 * us, 300 * us},
              {scan(big, second + 150 * us)}};
    auto bad = Shot{big + 1, 3 * second, 3 * second + 500 * us, true, Interval{100 * us, 300 * us},
                    {scan(big + 1, 3 * second + 150 * us)}};
    bad.scans[0].volts[1] = std::numeric_limits<double>::quiet_NaN();
    QVERIFY2(writer.append(shot, &error) && writer.append(bad, &error), qPrintable(error));
    QVERIFY2(writer.finish(&error), qPrintable(error));
    QVERIFY(!writer.open(path, meta, &error));

    LogReader reader;
    Session recorded{};
    QVERIFY2(reader.open(path, recorded, &error), qPrintable(error));
    QCOMPARE(recorded.originUtcMs, meta.originUtcMs);
    QCOMPARE(recorded.calibration.version, c.version);
    QCOMPARE(recorded.calibration.originMm[0], c.originMm[0]);
    Processor direct(meta), replay(recorded);
    Event loaded;
    for (const auto& expected : {shot, bad}) {
        QCOMPARE(reader.next(loaded, &error), LogReader::Read::EventReady);
        const auto original = direct.accept(expected, &error);
        const auto restored = replay.accept(loaded, &error);
        QVERIFY2(original && restored && restored->scan && restored->trigger, qPrintable(error));
        QCOMPARE(restored->scan->sequence, expected.scans[0].sequence);
        QCOMPARE(*restored->trigger, expected.trigger);
        QCOMPARE(restored->availableNs, expected.closedNs);
        QCOMPARE(restored->quality, original->quality);
        QCOMPARE(restored->xyMm.has_value(), original->xyMm.has_value());
        if (original->xyMm)
            QCOMPARE((*restored->xyMm)[0], (*original->xyMm)[0]);
        else
            QVERIFY(std::isnan(restored->scan->volts[1]));
    }
    QCOMPARE(reader.next(loaded, &error), LogReader::Read::End);

    QFile intact(path), partial(temp.filePath(QStringLiteral("partial.psdlog")));
    QVERIFY(intact.open(QIODevice::ReadOnly));
    QVERIFY(partial.open(QIODevice::WriteOnly));
    const auto data = intact.readAll();
    const auto cutoff = data.lastIndexOf('\n', data.size() - 2) + 1;
    QVERIFY(cutoff > 0 && cutoff < data.size());
    QCOMPARE(partial.write(data.left(cutoff)), cutoff);
    partial.close();
    QVERIFY(reader.open(partial.fileName(), recorded, &error));
    QCOMPARE(reader.next(loaded, &error), LogReader::Read::EventReady);
    QCOMPARE(reader.next(loaded, &error), LogReader::Read::EventReady);
    QCOMPARE(reader.next(loaded, &error), LogReader::Read::Error);
    QVERIFY(!error.isEmpty());
}

void CoreTests::artRawLogAndInterruption()
{
    const ArtInput input{QStringLiteral("Dev2"), QStringLiteral("USB3150"), {1, 2, 6, 7}, 10'000, false};
    QVERIFY(validArtInput(input));
    auto duplicate = input;
    duplicate.channels[2] = 1;
    QVERIFY(!validArtInput(duplicate));
    auto range = input;
    range.model = QStringLiteral("USB3132A");
    range.channels[3] = 8;
    QVERIFY(!validArtInput(range));
    ArtDaqSource unqualified(input);
    QString error;
    QVERIFY(!unqualified.start(Mode::External, &error));
    QVERIFY(error.contains(QStringLiteral("连续")));

    const Session recorded{Mode::Continuous, QStringLiteral("ART-DAQ"), 1'790'000'000'000,
                           uncalibratedArtInput(), input};
    Processor measure(recorded);
    Scan first{1, 0, {0.3, 0.4, -0.5, 0.6}, {}};
    auto result = measure.accept(first, &error);
    QVERIFY2(result && !result->xyMm && result->rawSumV, qPrintable(error));
    QCOMPARE(result->quality, Quality::RawOnly);
    Scan secondScan{2, 100 * us, {1.1, 9.999, 0.9, 0.7}, {}};
    result = measure.accept(secondScan, &error);
    QVERIFY(result && !result->xyMm);
    QCOMPARE(result->quality, Quality::Saturated);
    auto invented = scan(3, 200 * us);
    QVERIFY(!measure.accept(invented, &error));

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath(QStringLiteral("art.psdlog"));
    LogWriter writer;
    QVERIFY2(writer.open(path, recorded, &error), qPrintable(error));
    QVERIFY(writer.append(first, &error));
    QVERIFY(writer.append(secondScan, &error));
    QVERIFY(writer.finish(&error, QStringLiteral("测试断开")));
    LogReader reader;
    Session restored{};
    QVERIFY2(reader.open(path, restored, &error), qPrintable(error));
    QVERIFY(restored.artInput);
    QCOMPARE(restored.artInput->model, input.model);
    QCOMPARE(restored.artInput->channels, input.channels);
    QCOMPARE(restored.artInput->scansPerSecond, input.scansPerSecond);
    QVERIFY(restored.artInput->virtualDevice && !*restored.artInput->virtualDevice);
    Event event;
    Processor replay(restored);
    QCOMPARE(reader.next(event, &error), LogReader::Read::EventReady);
    result = replay.accept(event, &error);
    QVERIFY2(result && !result->xyMm && result->scan && !result->scan->offsetsNs, qPrintable(error));
    QCOMPARE(result->scan->volts, first.volts);
    QCOMPARE(reader.next(event, &error), LogReader::Read::EventReady);
    QCOMPARE(reader.next(event, &error), LogReader::Read::Error);
    QVERIFY(error.contains(QStringLiteral("测试断开")));
}

QTEST_GUILESS_MAIN(CoreTests)
#include "core_tests.moc"
