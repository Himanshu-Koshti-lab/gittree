#pragma once

#include <QObject>

// Asks for a folder. Tests put a fake one in its place.
class FilePicker : public QObject {
    Q_OBJECT

public:
    explicit FilePicker(QObject *parent = nullptr) : QObject(parent) {}
    ~FilePicker() override = default;

    virtual void openFolder(const QString &startIn) = 0;

signals:
    void selected(const QString &path);
    void failed(const QString &message);
};
