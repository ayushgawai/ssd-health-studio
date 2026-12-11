#include "ui/worker.h"
#include <QAbstractItemModelTester>
#include <QSignalSpy>
#include <QThread>
#include <QtTest>

class ModelTests final : public QObject {
    Q_OBJECT
private slots:
    void displaysSnapshot() {
        HealthModel model;
        QAbstractItemModelTester tester(&model, QAbstractItemModelTester::FailureReportingMode::QtTest);
        QCOMPARE(model.rowCount(), 5);
        QCOMPARE(model.columnCount(), 2);
        QCOMPARE(model.data(model.index(0, 1)).toString(), QStringLiteral("—"));
        QSignalSpy changes(&model, &HealthModel::dataChanged);
        ssd::SimulatedDrive drive;
        auto sample = ssd::poll(drive);
        model.apply(sample);
        QCOMPARE(changes.count(), 1);
        QCOMPARE(changes.first().at(0).value<QModelIndex>(), model.index(0, 1));
        QCOMPARE(changes.first().at(1).value<QModelIndex>(), model.index(4, 1));
        const QStringList values{"7%", QStringLiteral("33.85 °C"), "99%", "1", "12480"};
        for (int row = 0; row < values.size(); ++row)
            QCOMPARE(model.data(model.index(row, 1)).toString(), values[row]);
        sample.health.temperatureC.reset();
        model.apply(sample);
        QCOMPARE(model.data(model.index(1, 1)).toString(), QStringLiteral("Unavailable"));
    }

    void workerDeliversSampleToModel() {
        qRegisterMetaType<ssd::Snapshot>();
        HealthModel model;
        QSignalSpy changes(&model, &HealthModel::dataChanged);
        QThread thread;
        auto* worker = new DriveWorker(QString{});
        worker->moveToThread(&thread);
        connect(&thread, &QThread::started, worker, &DriveWorker::start);
        connect(&thread, &QThread::finished, worker, &QObject::deleteLater);
        connect(worker, &DriveWorker::sampleReady, &model, &HealthModel::apply);
        thread.start();
        const bool delivered = changes.wait(5000);
        thread.quit();
        thread.wait();
        QVERIFY(delivered);
        QCOMPARE(model.data(model.index(4, 1)).toString(), QStringLiteral("12480"));
    }
};
QTEST_GUILESS_MAIN(ModelTests)
#include "model_tests.moc"
