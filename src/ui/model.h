#pragma once

#include "core/nvme.h"
#include <QAbstractTableModel>
#include <QMetaType>

Q_DECLARE_METATYPE(ssd::Snapshot)

class HealthModel final : public QAbstractTableModel {
    Q_OBJECT
public:
    using QAbstractTableModel::QAbstractTableModel;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

public slots:
    void apply(const ssd::Snapshot& snapshot);

private:
    std::optional<ssd::Health> health_;
};
