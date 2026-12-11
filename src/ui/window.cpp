#include "ui/window.h"
#include "ui/worker.h"

#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableView>
#include <QVBoxLayout>

Window::Window(const QString& device) {
    setWindowTitle(tr("SSD Health Studio"));
    resize(700, 620);
    setStyleSheet(QStringLiteral(
        "QWidget {background:#f5f7f6; color:#17312a; font-size:14px;}"
        "QLabel#source {color:#246c55; font-weight:bold;}"
        "QLabel#title {font-size:30px; font-weight:bold;}"
        "QLabel#section {font-size:18px; font-weight:bold;}"
        "QTableView {background:white; border:1px solid #c8d5ce; padding:4px;}"
        "QHeaderView::section {background:#e5ede8; padding:8px; border:0; font-weight:bold;}"
        "QPushButton {background:#245a47; color:white; padding:7px 14px; border-radius:4px;}"
        "QPushButton:disabled {background:#778c83;} QLineEdit {background:white; padding:5px;}"));
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(28, 24, 28, 24);
    layout->setSpacing(10);
    auto* source = new QLabel(device.isEmpty() ? tr("Simulated drive") : device);
    source->setTextFormat(Qt::PlainText);
    source->setObjectName("source");
    layout->addWidget(source);
    auto* title = new QLabel(tr("Reading controller…"));
    title->setObjectName("title");
    title->setTextFormat(Qt::PlainText);
    layout->addWidget(title);
    auto* identity = new QLabel;
    identity->setTextFormat(Qt::PlainText);
    layout->addWidget(identity);
    auto* model = new HealthModel(this);
    auto* table = new QTableView;
    table->setModel(model);
    table->setSelectionMode(QAbstractItemView::NoSelection);
    table->setFocusPolicy(Qt::NoFocus);
    table->setShowGrid(false);
    table->verticalHeader()->hide();
    table->verticalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    layout->addWidget(table, 1);
    auto* controls = new QHBoxLayout;
    auto* status = new QLabel(tr("Waiting for the first sample"));
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    controls->addWidget(status, 1);
    auto* refresh = new QPushButton(tr("Refresh now"));
    controls->addWidget(refresh);
    layout->addLayout(controls);

    auto* worker = new DriveWorker(device);
    worker->moveToThread(&thread_);
    qRegisterMetaType<ssd::Snapshot>();
    connect(&thread_, &QThread::started, worker, &DriveWorker::start);
    connect(&thread_, &QThread::finished, worker, &QObject::deleteLater);
    connect(refresh, &QPushButton::clicked, this, &Window::refreshRequested);
    connect(this, &Window::refreshRequested, worker, &DriveWorker::refresh);
    connect(this, &Window::updateRequested, worker, &DriveWorker::install);
    connect(worker, &DriveWorker::sampleReady, model, &HealthModel::apply);
    connect(worker, &DriveWorker::sampleReady, this, [=](const ssd::Snapshot& s) {
        title->setText(QString::fromStdString(s.controller.model));
        identity->setText(tr("Serial %1   ·   Firmware %2").arg(QString::fromStdString(s.controller.serial),
                                                               QString::fromStdString(s.controller.revision)));
        status->setText(tr("Updated %1   ·   every 2 s").arg(QTime::currentTime().toString("HH:mm:ss")));
    });
    connect(worker, &DriveWorker::readFailed, this, [=](const QString& error) {
        status->setText(tr("Read failed · %1. Retrying in 2 s. Displayed values may be stale.").arg(error));
    });

    if (device.isEmpty()) {
        auto* section = new QLabel(tr("Firmware slots"));
        section->setObjectName("section");
        layout->addWidget(section);
        auto* result = new QLabel(tr("Active slot 1"));
        result->setTextFormat(Qt::PlainText);
        result->setWordWrap(true);
        layout->addWidget(result);
        auto* install = new QPushButton(tr("Stage firmware image…"));
        layout->addWidget(install, 0, Qt::AlignLeft);
        connect(install, &QPushButton::clicked, this, [=] {
            const auto path = QFileDialog::getOpenFileName(this, tr("Select firmware image"));
            if (path.isEmpty()) return;
            QDialog dialog(this);
            dialog.setWindowTitle(tr("Verify simulated firmware update"));
            QVBoxLayout form(&dialog);
            QLabel filename(QFileInfo(path).fileName());
            filename.setTextFormat(Qt::PlainText);
            form.addWidget(&filename);
            form.addWidget(new QLabel(tr("Expected SHA-256")));
            QLineEdit digest;
            digest.setMinimumWidth(450);
            form.addWidget(&digest);
            QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
            form.addWidget(&buttons);
            connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
            connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
            if (dialog.exec() != QDialog::Accepted) return;
            install->setEnabled(false);
            result->setText(tr("Updating simulated firmware…"));
            emit updateRequested(path, digest.text().trimmed());
        });
        connect(worker, &DriveWorker::updateFinished, this, [=](const QString& message) {
            result->setText(message);
            install->setEnabled(true);
        });
    }
    thread_.start();
}

Window::~Window() {
    thread_.quit();
    thread_.wait();
}
