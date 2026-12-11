#include "ui/model.h"
#include <QString>

int HealthModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : 5; }
int HealthModel::columnCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : 2; }

QVariant HealthModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || role != Qt::DisplayRole) return {};
    static const char* const labels[] = {"Percentage used (wear)", "Composite temperature",
                                         "Available spare", "Media errors", "Power-on hours"};
    if (index.column() == 0) return QString::fromLatin1(labels[index.row()]);
    if (!health_) return QStringLiteral("—");
    switch (index.row()) {
    case 0: return QString::number(health_->percentageUsed) + "%";
    case 1: return health_->temperatureC ? QStringLiteral("%1 °C").arg(*health_->temperatureC, 0, 'f', 2)
                                         : QStringLiteral("Unavailable");
    case 2: return QString::number(health_->availableSpare) + "%";
    case 3: return QString::fromStdString(health_->mediaErrors);
    case 4: return QString::fromStdString(health_->powerOnHours);
    }
    return {};
}

QVariant HealthModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole || section < 0 || section > 1) return {};
    return section == 0 ? QStringLiteral("Health indicator") : QStringLiteral("Latest reading");
}

void HealthModel::apply(const ssd::Snapshot& snapshot) {
    health_ = snapshot.health;
    emit dataChanged(index(0, 1), index(4, 1), {Qt::DisplayRole});
}
