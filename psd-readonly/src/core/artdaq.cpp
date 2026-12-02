#include "core/artdaq.hpp"

#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <utility>

#if defined(Q_OS_WIN) && defined(Q_PROCESSOR_X86_64)
#include <qt_windows.h>
#define PSD_ART_SUPPORTED
#endif

namespace psd {
namespace {

constexpr double usbNominalTotalRate = 250'000;

#ifdef PSD_ART_SUPPORTED

// Minimal read-only ABI from the installed ART-DAQ 1.9.58.331 Art_DAQ.h.
// Windows long and unsigned long are 32-bit even in the 64-bit driver.
using I32 = long;
using U32 = unsigned long;
using Task = void*;
constexpr I32 sysDeviceNames = 0x193B;
constexpr I32 devModel = 0x0631;
constexpr I32 devSimulated = 0x22CA;
constexpr I32 devMaxSingle = 0x298C;
constexpr I32 devMaxAggregate = 0x298D;
constexpr I32 taskChannelCount = 0x2181;
constexpr I32 samplingRate = 0x1344;
constexpr I32 differential = 10106;
constexpr I32 volts = 10348;
constexpr I32 rising = 10280;
constexpr I32 continuous = 10123;
constexpr I32 noOverwrite = 10159;
constexpr U32 scanOrder = 1;
constexpr U32 chunkScans = 2'048;

class Api final {
public:
    Api() = default;
    Api(const Api&) = delete;
    Api& operator=(const Api&) = delete;
    ~Api() { if (module_) FreeLibrary(module_); }

    bool load(QString& error)
    {
        wchar_t systemPath[MAX_PATH]{};
        const auto length = GetSystemDirectoryW(systemPath, MAX_PATH);
        if (!length || length >= MAX_PATH) {
            error = QStringLiteral("无法取得 Windows 系统目录。");
            return false;
        }
        const auto path = QString::fromWCharArray(systemPath) + QStringLiteral("\\Art_DAQ_64.dll");
        module_ = LoadLibraryExW(reinterpret_cast<LPCWSTR>(path.utf16()), nullptr,
                                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!module_) {
            error = QStringLiteral("无法加载 64 位 ART-DAQ 运行库（Windows 错误 %1）。请核对厂商驱动安装。")
                        .arg(GetLastError());
            return false;
        }
        return bind(systemAttribute, "ArtDAQ_GetSystemAttribute", error) &&
               bind(deviceAttribute, "ArtDAQ_GetDeviceAttributeEx", error) &&
               bind(create, "ArtDAQ_CreateTask", error) &&
               bind(voltage, "ArtDAQ_CreateAIVoltageChan", error) &&
               bind(clock, "ArtDAQ_CfgSampClkTiming", error) &&
               bind(buffer, "ArtDAQ_CfgInputBuffer", error) &&
               bind(overwrite, "ArtDAQ_SetReadOverWrite", error) &&
               bind(start, "ArtDAQ_StartTask", error) &&
               bind(timing, "ArtDAQ_GetTimingAttribute", error) &&
               bind(task, "ArtDAQ_GetTaskAttribute", error) &&
               bind(available, "ArtDAQ_GetReadAvailSampPerChan", error) &&
               bind(read, "ArtDAQ_ReadAnalogF64", error) &&
               bind(stop, "ArtDAQ_StopTask", error) &&
               bind(clear, "ArtDAQ_ClearTask", error) &&
               bind(errorText, "ArtDAQ_GetExtendedErrorInfo", error);
    }

    bool check(I32 status, const QString& action, QString& error) const
    {
        if (status >= 0)
            return true;
        describe(status, action, error);
        return false;
    }

    void describe(I32 status, const QString& action, QString& error) const
    {
        std::array<char, 2048> text{};
        if (errorText)
            errorText(text.data(), U32(text.size()));
        text.back() = '\0';
        error = QStringLiteral("%1失败（ART %2）").arg(action).arg(status);
        const auto detail = QString::fromLocal8Bit(text.data()).simplified();
        if (!detail.isEmpty())
            error += QStringLiteral("：") + detail;
    }

    I32 (__stdcall *systemAttribute)(I32, void*, I32){};
    I32 (__stdcall *deviceAttribute)(const char*, I32, void*, I32, Task){};
    I32 (__stdcall *create)(const char*, Task*){};
    I32 (__stdcall *voltage)(Task, const char*, const char*, I32, double, double, I32, const char*){};
    I32 (__stdcall *clock)(Task, const char*, double, I32, I32, I32){};
    I32 (__stdcall *buffer)(Task, U32){};
    I32 (__stdcall *overwrite)(Task, I32){};
    I32 (__stdcall *start)(Task){};
    I32 (__stdcall *timing)(Task, I32, void*, I32){};
    I32 (__stdcall *task)(Task, I32, void*, I32){};
    I32 (__stdcall *available)(Task, U32*){};
    I32 (__stdcall *read)(Task, I32, double, U32, double*, U32, I32*, U32*){};
    I32 (__stdcall *stop)(Task){};
    I32 (__stdcall *clear)(Task){};
    I32 (__stdcall *errorText)(char*, U32){};

private:
    template<typename Function>
    bool bind(Function& value, const char* name, QString& error)
    {
        const FARPROC proc = GetProcAddress(module_, name);
        if (!proc) {
            error = QStringLiteral("ART-DAQ 接口缺失：%1。").arg(QString::fromLatin1(name));
            return false;
        }
        value = reinterpret_cast<Function>(proc);
        return true;
    }

    HMODULE module_{};
};

std::vector<ArtDevice> deviceList(const Api& api, QString& error)
{
    std::array<char, 4096> entries{};
    const auto result = api.systemAttribute(sysDeviceNames, entries.data(), I32(entries.size()));
    if (!api.check(result, QStringLiteral("枚举设备"), error))
        return {};
    if (result >= I32(entries.size()) || entries.back() != '\0') {
        error = QStringLiteral("ART-DAQ 设备列表超出读取缓冲区。");
        return {};
    }
    std::vector<ArtDevice> devices;
    const auto names = QString::fromLocal8Bit(entries.data()).split(QRegularExpression(QStringLiteral("[,;]")));
    for (const auto& item : names) {
        const auto name = item.trimmed();
        if (name.isEmpty())
            continue;
        ArtDevice device{};
        device.name = name;
        const auto encoded = name.toLocal8Bit();
        std::array<char, 256> model{};
        if (api.deviceAttribute(encoded.constData(), devModel, model.data(), I32(model.size()), nullptr) >= 0) {
            model.back() = '\0';
            device.model = QString::fromLocal8Bit(model.data()).trimmed().toUpper();
        }
        U32 simulation = 0;
        if (api.deviceAttribute(encoded.constData(), devSimulated, &simulation, I32(sizeof(simulation)), nullptr) >= 0)
            device.virtualDevice = simulation != 0;
        for (const auto& [attribute, destination] :
             {std::pair{devMaxSingle, &device.maxSingleHz}, std::pair{devMaxAggregate, &device.maxAggregateHz}}) {
            double value = 0;
            if (api.deviceAttribute(encoded.constData(), attribute, &value, I32(sizeof(value)), nullptr) >= 0 &&
                std::isfinite(value) && value > 0)
                *destination = value;
        }
        devices.push_back(std::move(device));
    }
    return devices;
}

#endif

}  // namespace

int ArtDevice::differentialChannels() const
{
    if (model == QStringLiteral("USB3150"))
        return 16;
    if (model == QStringLiteral("USB3132A"))
        return 8;
    return 0;
}

int ArtDevice::maxFourChannelRate() const
{
    if (!differentialChannels())
        return 0;
    auto maxRate = std::min(usbNominalTotalRate, maxAggregateHz > 0 ? maxAggregateHz : usbNominalTotalRate) / 4;
    if (maxSingleHz > 0)
        maxRate = std::min(maxRate, maxSingleHz);
    return static_cast<int>(maxRate);
}

struct ArtDaqSource::Impl {
#ifdef PSD_ART_SUPPORTED
    Api api;
    Task handle{};
    bool started{};

    // 类似 VI 退出时的 Stop/Clear 分支：任务跟随对象生命周期，初始化中途失败也会释放已创建的任务。
    ~Impl()
    {
        if (handle) {
            if (started)
                api.stop(handle);
            api.clear(handle);
        }
    }
#endif
};

ArtDaqSource::ArtDaqSource(ArtInput settings) : input_(std::move(settings)) {}
ArtDaqSource::~ArtDaqSource() = default;

ArtDiscovery ArtDaqSource::discover()
{
    ArtDiscovery result{};
#ifdef PSD_ART_SUPPORTED
    Api api;
    result.driverLoaded = api.load(result.error);
    if (result.driverLoaded)
        result.devices = deviceList(api, result.error);
#else
    result.error = QStringLiteral("ART-DAQ 实卡接入需要 Windows x64。");
#endif
    return result;
}

QString ArtDaqSource::name() const { return QStringLiteral("ART-DAQ"); }
QString ArtDaqSource::error() const { return error_; }

bool ArtDaqSource::start(Mode mode, QString* error)
{
    stop();
    error_.clear();
    const auto fail = [&](const QString& reason) {
        error_ = reason;
        if (error)
            *error = reason;
        return false;
    };
    if (mode != Mode::Continuous)
        return fail(QStringLiteral("ART-DAQ 实卡当前仅开放连续 AI 读入。"));
#ifdef PSD_ART_SUPPORTED
    static const QRegularExpression usableName(QStringLiteral("^[A-Za-z0-9_-]{1,64}$"));
    if (!validArtInput(input_) || !usableName.match(input_.device).hasMatch() ||
        input_.scansPerSecond < artMinBenchRate || input_.scansPerSecond > artMaxBenchRate)
        return fail(QStringLiteral("请选择有效设备、四路不同的差分输入和联调范围内的采样率。"));

    auto pending = std::make_unique<Impl>();
    auto& api = pending->api;
    QString message;
    if (!api.load(message))
        return fail(message);
    const auto devices = deviceList(api, message);
    if (!message.isEmpty())
        return fail(message);
    const auto found = std::find_if(devices.begin(), devices.end(), [&](const ArtDevice& item) {
        return item.name == input_.device && item.model == input_.model;
    });
    if (found == devices.end())
        return fail(QStringLiteral("设备已不在列表中，或设备型号已变化；请刷新。"));
    if (input_.scansPerSecond > found->maxFourChannelRate())
        return fail(QStringLiteral("所选采样率超出设备的四路上限。"));

    auto& handle = pending->handle;
    QStringList channels;
    for (const auto channel : input_.channels)
        channels << QStringLiteral("%1/ai%2").arg(input_.device).arg(channel);
    const auto physical = channels.join(QLatin1Char(',')).toLocal8Bit();
    const auto framesInBuffer = U32(std::max(2'000.0, input_.scansPerSecond * 2));
    if (!api.check(api.create("", &handle), QStringLiteral("创建 AI 任务"), message) || !handle)
        return fail(message.isEmpty() ? QStringLiteral("ART-DAQ 未返回有效任务。") : message);
    if (!api.check(api.voltage(handle, physical.constData(), "", differential, -10.0, 10.0, volts, nullptr),
                   QStringLiteral("配置四路差分 AI"), message) ||
        !api.check(api.clock(handle, "", input_.scansPerSecond, rising, continuous, I32(framesInBuffer)),
                   QStringLiteral("配置内部采样时钟"), message) ||
        !api.check(api.buffer(handle, framesInBuffer), QStringLiteral("配置输入缓冲"), message) ||
        !api.check(api.overwrite(handle, noOverwrite), QStringLiteral("保护未读样本"), message) ||
        !api.check(api.start(handle), QStringLiteral("启动连续 AI"), message))
        return fail(message);
    pending->started = true;

    U32 actualChannels = 0;
    double actualRate = 0;
    if (!api.check(api.task(handle, taskChannelCount, &actualChannels, I32(sizeof(actualChannels))),
                   QStringLiteral("读取任务通道数"), message) ||
        !api.check(api.timing(handle, samplingRate, &actualRate, I32(sizeof(actualRate))),
                   QStringLiteral("读取任务采样率"), message))
        return fail(message);
    if (actualChannels != 4 || !std::isfinite(actualRate) || actualRate <= 0 ||
        actualRate > found->maxFourChannelRate() || actualRate > artMaxBenchRate * 1.01)
        return fail(QStringLiteral("驱动读回的通道数或采样率不符合四路联调范围。"));

    input_.scansPerSecond = actualRate;
    input_.virtualDevice = found->virtualDevice;
    nextIndex_ = 0;
    lastReadAt_ = 0;
    impl_ = std::move(pending);
    return true;
#else
    return fail(QStringLiteral("ART-DAQ 实卡接入需要 Windows x64。"));
#endif
}

std::vector<Event> ArtDaqSource::poll(Ns elapsedNs)
{
    std::vector<Event> events;
#ifdef PSD_ART_SUPPORTED
    if (!impl_ || !error_.isEmpty())
        return events;
    auto& api = impl_->api;
    const auto handle = impl_->handle;
    U32 available = 0;
    if (!api.check(api.available(handle, &available), QStringLiteral("查询 AI 缓冲"), error_))
        return events;
    if (!available) {
        if (elapsedNs - lastReadAt_ > 2 * second)
            error_ = QStringLiteral("超过 2 秒没有 AI 数据，采集已停止；请检查设备与驱动。");
        return events;
    }
    const U32 want = std::min(available, chunkScans);
    std::array<double, chunkScans * 4> values{};
    I32 read = 0;
    const auto status = api.read(handle, I32(want), 0.05, scanOrder, values.data(), want * 4, &read, nullptr);
    if (status != 0) {
        api.describe(status, QStringLiteral("读取 AI 扫描"), error_);
        return events;
    }
    if (read != I32(want)) {
        error_ = QStringLiteral("AI 读取未返回完整扫描块，无法继续保证样本序号。");
        return events;
    }
    events.reserve(want);
    lastReadAt_ = elapsedNs;
    for (U32 scan = 0; scan < want; ++scan) {
        const auto time = std::llround(static_cast<double>(nextIndex_) * double(second) / input_.scansPerSecond);
        const auto i = scan * 4;
        // Scan clock provides spacing between scans, not the conversion offset of each channel.
        events.emplace_back(Scan{++nextIndex_, time, {values[i], values[i + 1], values[i + 2], values[i + 3]}, {}});
    }
#else
    Q_UNUSED(elapsedNs);
#endif
    return events;
}

void ArtDaqSource::stop()
{
    impl_.reset();
}

}  // namespace psd
