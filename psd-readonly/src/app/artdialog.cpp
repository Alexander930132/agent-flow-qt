#include "app/artdialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

namespace psd {

ArtDialog::ArtDialog(QWidget* parent) : QDialog(parent)
{
    setObjectName(QStringLiteral("artDialog"));
    setWindowTitle(QStringLiteral("阿尔泰数采卡 · 只读接入"));
    setMinimumWidth(520);
    auto* panel = new QVBoxLayout(this);
    panel->setContentsMargins(18, 17, 18, 14);
    panel->setSpacing(10);

    auto* heading = new QLabel(QStringLiteral("ART-DAQ 设备"));
    heading->setProperty("role", QStringLiteral("section"));
    panel->addWidget(heading);
    connection_ = new QLabel;
    connection_->setObjectName(QStringLiteral("artConnection"));
    connection_->setTextFormat(Qt::PlainText);
    connection_->setWordWrap(true);
    panel->addWidget(connection_);
    auto* meter = new QFormLayout;
    auto* choose = new QWidget;
    auto* chooseRow = new QHBoxLayout(choose);
    chooseRow->setContentsMargins(0, 0, 0, 0);
    list_ = new QComboBox;
    list_->setObjectName(QStringLiteral("artDeviceList"));
    chooseRow->addWidget(list_, 1);
    refresh_ = new QPushButton(QStringLiteral("刷新设备"));
    chooseRow->addWidget(refresh_);
    meter->addRow(QStringLiteral("选择设备"), choose);

    auto* four = new QWidget;
    auto* inputs = new QHBoxLayout(four);
    inputs->setContentsMargins(0, 0, 0, 0);
    for (std::size_t i = 0; i < channels_.size(); ++i) {
        auto* field = channels_[i] = new QSpinBox;
        field->setObjectName(QStringLiteral("artChannel%1").arg(i));
        field->setAccessibleName(QStringLiteral("扫描顺序第 %1 路").arg(i + 1));
        field->setPrefix(QStringLiteral("AI "));
        field->setRange(0, 15);
        field->setValue(int(i));
        inputs->addWidget(field);
        connect(field, &QSpinBox::valueChanged, this, [this] {
            checkedWiring_->setChecked(false);
            updateSetup();
        });
    }
    meter->addRow(QStringLiteral("通道扫描顺序"), four);

    rate_ = new QSpinBox;
    rate_->setObjectName(QStringLiteral("artRate"));
    rate_->setRange(artMinBenchRate, artMaxBenchRate);
    rate_->setValue(1'000);
    rate_->setSingleStep(100);
    rate_->setSuffix(QStringLiteral(" S/s/路"));
    rate_->setGroupSeparatorShown(true);
    meter->addRow(QStringLiteral("每通道采样率"), rate_);
    panel->addLayout(meter);

    limits_ = new QLabel;
    limits_->setTextFormat(Qt::PlainText);
    limits_->setWordWrap(true);
    limits_->setProperty("role", QStringLiteral("caption"));
    panel->addWidget(limits_);
    auto* note = new QLabel(QStringLiteral(
        "输入固定为差分 ±10 V、内部时钟、连续采集。首轮记录原始电压；靶面 XY 需另行实机标定。"));
    note->setWordWrap(true);
    note->setProperty("role", QStringLiteral("caption"));
    panel->addWidget(note);
    checkedWiring_ = new QCheckBox(QStringLiteral("已核对所选四路的物理接线与扫描顺序"));
    checkedWiring_->setObjectName(QStringLiteral("artWiringConfirmed"));
    panel->addWidget(checkedWiring_);
    auto* actions = new QDialogButtonBox;
    start_ = actions->addButton(QStringLiteral("开始只读采集"), QDialogButtonBox::AcceptRole);
    start_->setObjectName(QStringLiteral("artStart"));
    start_->setProperty("primary", true);
    start_->setAutoDefault(false);
    auto* cancel = actions->addButton(QStringLiteral("关闭"), QDialogButtonBox::RejectRole);
    cancel->setAutoDefault(false);
    panel->addWidget(actions);
    connect(start_, &QPushButton::clicked, this, [this] { if (selected()) accept(); });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(refresh_, &QPushButton::clicked, this, &ArtDialog::refresh);
    connect(list_, &QComboBox::currentIndexChanged, this, [this] {
        checkedWiring_->setChecked(false);
        updateSetup();
    });
    connect(rate_, &QSpinBox::valueChanged, this, &ArtDialog::updateSetup);
    connect(checkedWiring_, &QCheckBox::toggled, this, &ArtDialog::updateSetup);
    updateSetup();
}

const ArtDevice* ArtDialog::device() const
{
    const auto index = list_->currentIndex();
    return index >= 0 && std::size_t(index) < devices_.size() ? &devices_[std::size_t(index)] : nullptr;
}

std::optional<ArtInput> ArtDialog::selected() const
{
    const auto* current = device();
    if (!current || current->maxFourChannelRate() < rate_->value() || !checkedWiring_->isChecked())
        return {};
    ArtInput result{current->name, current->model, {}, double(rate_->value()), current->virtualDevice};
    for (std::size_t i = 0; i < channels_.size(); ++i)
        result.channels[i] = channels_[i]->value();
    return validArtInput(result) ? std::optional<ArtInput>(result) : std::nullopt;
}

void ArtDialog::refresh()
{
    refresh_->setEnabled(false);
    list_->clear();
    devices_.clear();
    checkedWiring_->setChecked(false);
    connection_->setText(QStringLiteral("正在读取 ART-DAQ 设备列表…"));
    updateSetup();
    emit refreshRequested();
}

void ArtDialog::setDiscovery(const ArtDiscovery& result)
{
    devices_ = result.devices;
    const QSignalBlocker blocked(list_);
    list_->clear();
    for (const auto& item : devices_) {
        const auto type = item.virtualDevice ? (*item.virtualDevice ? QStringLiteral("虚拟") : QStringLiteral("驱动报告为实卡")) :
                                              QStringLiteral("设备类型未确认");
        list_->addItem(QStringLiteral("%1 · %2 · %3").arg(item.name, item.model.isEmpty() ? QStringLiteral("型号未知") : item.model, type));
    }
    list_->setEnabled(!devices_.empty());
    refresh_->setEnabled(true);
    if (!result.error.isEmpty())
        connection_->setText(result.error);
    else if (!result.driverLoaded)
        connection_->setText(QStringLiteral("ART-DAQ 驱动不可用。"));
    else if (devices_.empty())
        connection_->setText(QStringLiteral("ART-DAQ 驱动已加载，未枚举到设备。接入采集卡后点「刷新设备」。"));
    else
        connection_->setText(QStringLiteral("驱动枚举到 %1 台设备；启动 AI 后才确认是否有数据。").arg(devices_.size()));
    updateSetup();
}

void ArtDialog::updateSetup()
{
    const auto* info = device();
    const int maxHardware = info ? info->maxFourChannelRate() : 0;
    const bool supported = maxHardware >= artMinBenchRate;
    for (auto* channel : channels_) {
        const QSignalBlocker blocker(channel);
        channel->setEnabled(supported);
        if (supported)
            channel->setMaximum(info->differentialChannels() - 1);
    }
    {
        const QSignalBlocker blocker(rate_);
        rate_->setEnabled(supported);
        if (supported)
            rate_->setMaximum(std::min(artMaxBenchRate, maxHardware));
    }
    checkedWiring_->setEnabled(supported);
    start_->setEnabled(supported && selected().has_value());
    if (supported) {
        const auto locale = QLocale();
        limits_->setText(QStringLiteral("总转换率 %1 S/s · 四路每通道上限 %2 S/s；本版联调上限 %3 S/s/路。")
                             .arg(locale.toString(rate_->value() * 4), locale.toString(maxHardware),
                                  locale.toString(std::min(artMaxBenchRate, maxHardware))));
        if (checkedWiring_->isChecked() && !selected())
            limits_->setText(limits_->text() + QStringLiteral(" 请选择四路不同的输入。"));
    } else {
        limits_->setText(info ? QStringLiteral("本版仅开放 USB3150 / USB3132A 的四路差分连续 AI。") : QString{});
    }
}

}  // namespace psd
