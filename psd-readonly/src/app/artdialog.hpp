#pragma once

#include "core/artdaq.hpp"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;

namespace psd {

class ArtDialog final : public QDialog {
    Q_OBJECT
public:
    explicit ArtDialog(QWidget* parent = nullptr);
    void refresh();
    void setDiscovery(const ArtDiscovery& result);
    std::optional<ArtInput> selected() const;

signals:
    void refreshRequested();

private:
    void updateSetup();
    const ArtDevice* device() const;
    std::vector<ArtDevice> devices_;
    QComboBox* list_{};
    QLabel* connection_{};
    QLabel* limits_{};
    QPushButton* refresh_{};
    QPushButton* start_{};
    std::array<QSpinBox*, 4> channels_{};
    QSpinBox* rate_{};
    QCheckBox* checkedWiring_{};
};

}  // namespace psd
