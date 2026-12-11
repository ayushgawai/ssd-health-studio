#pragma once

#include <QThread>
#include <QWidget>

class Window final : public QWidget {
    Q_OBJECT
public:
    explicit Window(const QString& device);
    ~Window() override;
signals:
    void refreshRequested();
    void updateRequested(const QString& path, const QString& digest);
private:
    QThread thread_;
};
