#include "core/recording.hpp"

#include <QJsonArray>
#include <QJsonDocument>

#include <cmath>
#include <limits>
#include <type_traits>
#include <utility>

namespace psd {
namespace {

constexpr qsizetype maxLineBytes = 2 * 1024 * 1024;
const auto formatName = QStringLiteral("psd-read-only");
const auto algorithm = QStringLiteral("ratio-affine-v1");
const auto rawAlgorithm = QStringLiteral("art-raw-v1");
constexpr int schema = 1;

bool fail(QString* error, const QString& message)
{
    if (error)
        *error = message;
    return false;
}

template <class T>
bool readNumber(const QJsonValue& value, T& number)
{
    if (!value.isString())
        return false;
    const auto text = value.toString();
    bool ok = false;
    if constexpr (std::is_unsigned_v<T>)
        number = text.toULongLong(&ok);
    else
        number = text.toLongLong(&ok);
    return ok && text == QString::number(number);
}

template <class T, std::size_t N, class Convert>
QJsonArray arrayJson(const std::array<T, N>& values, Convert convert)
{
    QJsonArray output;
    for (const auto& value : values)
        output.append(convert(value));
    return output;
}

template <class T, std::size_t N, class Parse>
bool readArray(const QJsonValue& value, std::array<T, N>& output, Parse parse)
{
    if (!value.isArray() || value.toArray().size() != static_cast<qsizetype>(N))
        return false;
    const auto values = value.toArray();
    for (std::size_t i = 0; i < N; ++i)
        if (!parse(values.at(static_cast<qsizetype>(i)), output[i]))
            return false;
    return true;
}

bool readDouble(const QJsonValue& value, double& number)
{
    number = value.toDouble(std::numeric_limits<double>::quiet_NaN());
    return std::isfinite(number);
}

auto asNumber = [](auto v) { return QJsonValue(v); };

QJsonObject artInputJson(const ArtInput& input)
{
    return {{"device", input.device}, {"model", input.model},
            {"channels", arrayJson(input.channels, asNumber)}, {"scans_per_second", input.scansPerSecond},
            {"virtual_device", input.virtualDevice ? QJsonValue(*input.virtualDevice) : QJsonValue(QJsonValue::Null)},
            {"connection", "differential"}, {"range_v", 10}, {"clock", "internal-scan-index"},
            {"utc_origin", "host-estimated"}};
}

bool readArtInput(const QJsonObject& input, ArtInput& parsed)
{
    parsed.device = input.value("device").toString();
    parsed.model = input.value("model").toString();
    const auto simulated = input.value("virtual_device");
    if (!simulated.isBool() && !simulated.isNull())
        return false;
    if (simulated.isBool())
        parsed.virtualDevice = simulated.toBool();
    return input.value("connection").toString() == QStringLiteral("differential") &&
           input.value("range_v").toInt() == 10 &&
           input.value("clock").toString() == QStringLiteral("internal-scan-index") &&
           input.value("utc_origin").toString() == QStringLiteral("host-estimated") &&
           readDouble(input.value("scans_per_second"), parsed.scansPerSecond) &&
           readArray(input.value("channels"), parsed.channels, [](auto value, int& channel) {
               channel = value.toInt(-1);
               return channel >= 0;
           });
}

QJsonObject calibrationJson(const Calibration& c)
{
    return {{"version", c.version},
            {"electrode_to_ai", arrayJson(c.electrodeToAi, asNumber)},
            {"dark_v", arrayJson(c.darkV, asNumber)}, {"gains", arrayJson(c.gains, asNumber)},
            {"matrix_mm", arrayJson(c.matrix, asNumber)},
            {"origin_mm", arrayJson(c.originMm, asNumber)},
            {"max_abs_mm", arrayJson(c.maxAbsMm, asNumber)},
            {"min_sum_v", c.minSumV}, {"low_rail_v", c.lowRailV}, {"high_rail_v", c.highRailV},
            {"max_scan_span_ns", QString::number(c.maxScanSpanNs)}};
}

bool readCalibration(const QJsonObject& obj, Calibration& c)
{
    c.version = obj.value("version").toString();
    return readArray(obj.value("electrode_to_ai"), c.electrodeToAi, [](auto v, int& ai) {
               ai = v.toInt(-1);
               return ai >= 0 && ai < 4;
           }) &&
           readArray(obj.value("dark_v"), c.darkV, readDouble) &&
           readArray(obj.value("gains"), c.gains, readDouble) &&
           readArray(obj.value("matrix_mm"), c.matrix, readDouble) &&
           readArray(obj.value("origin_mm"), c.originMm, readDouble) &&
           readArray(obj.value("max_abs_mm"), c.maxAbsMm, readDouble) &&
           readDouble(obj.value("min_sum_v"), c.minSumV) &&
           readDouble(obj.value("low_rail_v"), c.lowRailV) &&
           readDouble(obj.value("high_rail_v"), c.highRailV) &&
           readNumber(obj.value("max_scan_span_ns"), c.maxScanSpanNs);
}

QJsonObject scanJson(const Scan& scan)
{
    const QJsonValue offsets = scan.offsetsNs
        ? QJsonValue(arrayJson(*scan.offsetsNs, [](Ns ns) { return QString::number(ns); }))
        : QJsonValue(QJsonValue::Null);
    return {{"sequence", QString::number(scan.sequence)}, {"first_ns", QString::number(scan.firstNs)},
            {"offsets_ns", offsets}, {"v", arrayJson(scan.volts, [](double voltage) {
                return std::isfinite(voltage) ? QJsonValue(voltage) : QJsonValue(QJsonValue::Null);
            })}};
}

bool readScan(const QJsonObject& obj, Scan& scan)
{
    const auto offsets = obj.value("offsets_ns");
    if (offsets.isNull()) {
        scan.offsetsNs.reset();
    } else {
        scan.offsetsNs.emplace();
        if (!readArray(offsets, *scan.offsetsNs, readNumber<Ns>))
            return false;
    }
    return readNumber(obj.value("sequence"), scan.sequence) &&
           readNumber(obj.value("first_ns"), scan.firstNs) &&
           readArray(obj.value("v"), scan.volts, [](auto value, double& volts) {
               if (value.isNull()) {
                   volts = std::numeric_limits<double>::quiet_NaN();
                   return true;
               }
               return readDouble(value, volts);
           });
}

QJsonObject eventJson(const Event& event)
{
    if (const auto* scan = std::get_if<Scan>(&event)) {
        auto obj = scanJson(*scan);
        obj.insert("kind", "scan");
        return obj;
    }
    const auto& shot = std::get<Shot>(event);
    QJsonArray scans;
    for (const auto& scan : shot.scans)
        scans.append(scanJson(scan));
    const QJsonValue window = shot.stable
        ? QJsonValue(QJsonArray{QString::number(shot.stable->beginNs), QString::number(shot.stable->endNs)})
        : QJsonValue(QJsonValue::Null);
    return {{"kind", "shot"}, {"trigger", QString::number(shot.trigger)},
            {"edge_ns", QString::number(shot.edgeNs)}, {"closed_ns", QString::number(shot.closedNs)},
            {"complete", shot.complete}, {"stable_ns", window}, {"scans", scans}};
}

bool readEvent(const QJsonObject& obj, Event& event)
{
    const auto kind = obj.value("kind").toString();
    if (kind == QStringLiteral("scan")) {
        Scan scan;
        if (!readScan(obj, scan))
            return false;
        event = scan;
        return true;
    }
    if (kind != QStringLiteral("shot"))
        return false;

    Shot shot;
    const auto complete = obj.value("complete");
    const auto scans = obj.value("scans");
    const auto window = obj.value("stable_ns");
    if (!complete.isBool() || !scans.isArray() ||
        scans.toArray().size() > static_cast<qsizetype>(maxScansPerShot) ||
        !readNumber(obj.value("trigger"), shot.trigger) ||
        !readNumber(obj.value("edge_ns"), shot.edgeNs) ||
        !readNumber(obj.value("closed_ns"), shot.closedNs))
        return false;
    shot.complete = complete.toBool();
    if (!window.isNull()) {
        std::array<Ns, 2> limits{};
        if (!readArray(window, limits, readNumber<Ns>))
            return false;
        shot.stable = Interval{limits[0], limits[1]};
    }
    const auto list = scans.toArray();
    shot.scans.reserve(static_cast<std::size_t>(list.size()));
    for (const auto v : list) {
        Scan scan;
        if (!v.isObject() || !readScan(v.toObject(), scan))
            return false;
        shot.scans.push_back(scan);
    }
    event = std::move(shot);
    return true;
}

}  // namespace

bool LogWriter::open(const QString& path, const Session& session, QString* error)
{
    if (isOpen() || !validSession(session))
        return fail(error, QStringLiteral("当前会话无法新建录制。"));
    file_.setFileName(path);
    if (!file_.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return fail(error, QStringLiteral("无法创建录制（不会覆盖已有文件）：%1").arg(file_.errorString()));
    count_ = 0;
    // 文件头保存录制当时的输入或标定快照，回放不会借用当前界面设置来解释旧样本。
    QJsonObject header{{"kind", "header"}, {"format", formatName}, {"schema", schema},
                       {"algorithm", session.artInput ? rawAlgorithm : algorithm},
                       {"mode", modeKey(session.mode)}, {"source", session.source},
                       {"origin_utc_ms", QString::number(session.originUtcMs)}};
    if (session.artInput)
        header.insert("art_input", artInputJson(*session.artInput));
    else
        header.insert("calibration", calibrationJson(session.calibration));
    return write(header, error);
}

bool LogWriter::append(const Event& event, QString* error)
{
    if (!write(eventJson(event), error))
        return false;
    ++count_;
    return true;
}

bool LogWriter::finish(QString* error, const QString& interruption)
{
    if (!isOpen())
        return true;
    QJsonObject footer{{"kind", "end"}, {"records", QString::number(count_)}};
    if (!interruption.isEmpty())
        footer.insert("interrupted", interruption.left(2'048));
    if (!write(footer, error))
        return false;
    const bool flushed = file_.flush();
    const auto reason = file_.errorString();
    file_.close();
    return flushed || fail(error, QStringLiteral("录制未完整写入：%1").arg(reason));
}

bool LogWriter::write(const QJsonObject& object, QString* error)
{
    auto line = QJsonDocument(object).toJson(QJsonDocument::Compact);
    line.append('\n');
    if (line.size() <= maxLineBytes && isOpen() && file_.write(line) == line.size())
        return true;
    const auto reason = line.size() > maxLineBytes ? QStringLiteral("单条记录过大") : file_.errorString();
    file_.close();
    return fail(error, QStringLiteral("录制写入失败：%1").arg(reason));
}

bool LogReader::open(const QString& path, Session& session, QString* error)
{
    close();
    line_ = 0;
    count_ = 0;
    file_.setFileName(path);
    if (!file_.open(QIODevice::ReadOnly))
        return fail(error, QStringLiteral("无法打开记录：%1").arg(file_.errorString()));
    const auto obj = read(error);
    if (!obj) {
        close();
        return false;
    }
    const auto mode = modeFromKey(obj->value("mode").toString());
    Session parsed{};
    parsed.source = obj->value("source").toString();
    const auto method = obj->value("algorithm").toString();
    bool configRead = false;
    if (method == rawAlgorithm) {
        parsed.artInput.emplace();
        configRead = !obj->contains("calibration") && readArtInput(obj->value("art_input").toObject(), *parsed.artInput);
        parsed.calibration = uncalibratedArtInput();
    } else if (method == algorithm) {
        configRead = !obj->contains("art_input") && readCalibration(obj->value("calibration").toObject(), parsed.calibration);
    }
    if (obj->value("kind").toString() != QStringLiteral("header") ||
        obj->value("format").toString() != formatName || obj->value("schema").toInt() != schema ||
        !mode || !readNumber(obj->value("origin_utc_ms"), parsed.originUtcMs) || !configRead) {
        close();
        return fail(error, QStringLiteral("记录格式或标定配置不受支持。"));
    }
    parsed.mode = *mode;
    if (!validSession(parsed)) {
        close();
        return fail(error, QStringLiteral("记录头中的时间、来源或标定参数无效。"));
    }
    session = std::move(parsed);
    return true;
}

LogReader::Read LogReader::next(Event& event, QString* error)
{
    const auto obj = read(error);
    if (!obj) {
        close();
        return Read::Error;
    }
    if (obj->value("kind").toString() == QStringLiteral("end")) {
        Id expected = 0;
        const bool clean = readNumber(obj->value("records"), expected) && expected == count_ && file_.atEnd();
        close();
        if (clean && !obj->contains("interrupted"))
            return Read::End;
        if (clean && obj->value("interrupted").isString()) {
            fail(error, QStringLiteral("记录的采集提前中断：%1").arg(obj->value("interrupted").toString()));
            return Read::Error;
        }
        fail(error, QStringLiteral("记录尾计数不符，或文件有多余数据。"));
        return Read::Error;
    }
    if (!readEvent(*obj, event)) {
        fail(error, QStringLiteral("第 %1 行：采集记录字段无效。").arg(line_));
        close();
        return Read::Error;
    }
    ++count_;
    return Read::EventReady;
}

std::optional<QJsonObject> LogReader::read(QString* error)
{
    const auto line = file_.readLine(maxLineBytes + 2);
    ++line_;
    if (line.isEmpty() || line.size() > maxLineBytes || !line.endsWith('\n')) {
        fail(error, QStringLiteral("第 %1 行：记录缺失、未写完或过大。").arg(line_));
        return {};
    }
    const auto doc = QJsonDocument::fromJson(line);
    if (!doc.isObject()) {
        fail(error, QStringLiteral("第 %1 行：不是有效的记录。").arg(line_));
        return {};
    }
    return doc.object();
}

}  // namespace psd
