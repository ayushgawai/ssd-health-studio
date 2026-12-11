#pragma once

#include "ui/model.h"
#include "core/simulator.h"
#include <QObject>
#include <QString>

class DriveWorker final : public QObject {
    Q_OBJECT
public:
    explicit DriveWorker(QString device);
public slots:
    void start();
    void refresh();
    void install(const QString& imagePath, const QString& digest);
signals:
    void sampleReady(const ssd::Snapshot& snapshot);
    void readFailed(const QString& message);
    void updateFinished(const QString& summary);
private:
    QString device_;
    ssd::SimulatedDrive simulator_;
    std::unique_ptr<ssd::Drive> native_;
};
