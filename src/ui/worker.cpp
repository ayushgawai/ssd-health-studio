#include "ui/worker.h"
#include <QStringList>
#include <QTimer>
#include <utility>

DriveWorker::DriveWorker(QString device) : device_(std::move(device)) {}

void DriveWorker::start() {
    auto* timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &DriveWorker::refresh);
    timer->start(2000);
    refresh();
}

void DriveWorker::refresh() {
    try {
        if (!device_.isEmpty() && !native_) native_ = ssd::openNative(device_.toStdString());
        auto& drive = native_ ? *native_ : static_cast<ssd::Drive&>(simulator_);
        emit sampleReady(ssd::poll(drive));
    } catch (const std::exception& e) {
        native_.reset();
        emit readFailed(QString::fromLocal8Bit(e.what()));
    }
}

void DriveWorker::install(const QString& imagePath, const QString& digest) {
    if (!device_.isEmpty()) {
        emit updateFinished(tr("Select the simulator to update firmware."));
        return;
    }
    try {
        const auto path = std::filesystem::u8path(imagePath.toUtf8().constData());
        const auto result = ssd::update(simulator_, ssd::readImage(path), digest.toStdString());
        QStringList stages;
        for (auto stage : result.stages) stages << QString::fromLatin1(ssd::stageName(stage));
        QString summary = tr("%1 · active slot %2").arg(stages.join(QStringLiteral(" → "))).arg(simulator_.activeSlot());
        if (!result.succeeded()) summary += QStringLiteral("\n") + QString::fromStdString(result.error);
        emit updateFinished(summary);
        refresh();
    } catch (const std::exception& e) {
        emit updateFinished(QString::fromLocal8Bit(e.what()));
    }
}
