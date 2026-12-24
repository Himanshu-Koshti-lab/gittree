#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>

#include <atomic>
#include <memory>

class QThread;

// The repositories to choose from: the ones opened before, latest first, then
// the others found under the home folder.
class Repositories : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList list READ list NOTIFY changed)
    Q_PROPERTY(bool searching READ searching NOTIFY changed)

public:
    // Tests pass their own state file and folder to search.
    explicit Repositories(const QString &stateFile = {}, const QString &home = {}, QObject *parent = nullptr);
    ~Repositories() override;

    QVariantList list() const; // { name, path, shown }
    bool searching() const { return m_thread != nullptr; }
    QStringList recent() const { return m_recent; }
    // A path the way people write it, with ~ for the home folder.
    QString shown(const QString &path) const;
    void opened(const QString &path);

    // Looks for repositories again, on a thread of its own.
    Q_INVOKABLE void search();

    // Every folder with a .git in it, a few levels down. Hidden folders and
    // links are left alone, and so is what is inside a repository.
    static QStringList find(const QString &folder, int levels, const std::atomic<bool> &stop);

signals:
    void changed();

private:
    QString m_stateFile, m_home;
    QStringList m_recent, m_found;
    QThread *m_thread = nullptr;
    std::shared_ptr<std::atomic<bool>> m_stop = std::make_shared<std::atomic<bool>>(false);
};
