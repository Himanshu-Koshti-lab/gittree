#include "repositories.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThread>

#include <algorithm>

namespace {
constexpr int remembered = 12;
constexpr int searchedLevels = 4;
}

Repositories::Repositories(const QString &stateFile, const QString &home, QObject *parent)
    : QObject(parent),
      m_stateFile(!stateFile.isEmpty() ? stateFile
                                       : QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation)
                                             + "/gittree/recent.json"),
      m_home(home.isEmpty() ? QDir::homePath() : home) {
    QFile file(m_stateFile);
    if (file.open(QIODevice::ReadOnly))
        for (const QJsonValue &path : QJsonDocument::fromJson(file.readAll()).object().value("recent").toArray())
            if (QFileInfo(path.toString()).isDir())
                m_recent << path.toString();
}

Repositories::~Repositories() {
    if (!m_thread)
        return;
    *m_stop = true;
    m_thread->wait();
    delete m_thread;
}

QString Repositories::shown(const QString &path) const {
    return path == m_home || path.startsWith(m_home + '/') ? "~" + path.mid(m_home.size()) : path;
}

QVariantList Repositories::list() const {
    QVariantList list;
    QStringList paths = m_recent;
    for (const QString &path : m_found)
        if (!m_recent.contains(path))
            paths << path;
    for (const QString &path : std::as_const(paths)) {
        list << QVariantMap{{"name", QFileInfo(path).fileName()}, {"path", path}, {"shown", shown(path)}};
    }
    return list;
}

void Repositories::opened(const QString &path) {
    if (!m_recent.isEmpty() && m_recent.first() == path)
        return;
    m_recent.removeAll(path);
    m_recent.prepend(path);
    m_recent = m_recent.mid(0, remembered);
    emit changed();

    // Only a convenience, so a list that can't be saved is not worth a message.
    QDir().mkpath(QFileInfo(m_stateFile).absolutePath());
    QSaveFile file(m_stateFile);
    file.setDirectWriteFallback(false);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(QJsonDocument(QJsonObject{{"recent", QJsonArray::fromStringList(m_recent)}}).toJson());
        file.commit();
    }
}

QStringList Repositories::find(const QString &folder, int levels, const std::atomic<bool> &stop) {
    QStringList found;
    if (stop)
        return found;
    if (QFileInfo::exists(folder + "/.git")) // A file in a worktree or submodule.
        return {folder};
    if (levels == 0)
        return found;
    const QDir directory(folder);
    for (const QString &name : directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::NoSort))
        if (name != "node_modules")
            found << find(directory.filePath(name), levels - 1, stop);
    return found;
}

void Repositories::search() {
    if (m_thread)
        return;
    auto found = std::make_shared<QStringList>();
    m_thread = QThread::create([found, home = m_home, stop = m_stop] {
        // The home folder may be a repository itself, for dotfiles; the ones in it count too.
        if (QFileInfo::exists(home + "/.git"))
            *found << home;
        const QDir directory(home);
        for (const QString &name : directory.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks))
            *found << find(directory.filePath(name), searchedLevels - 1, *stop);
        std::sort(found->begin(), found->end(), [](const QString &a, const QString &b) {
            const int order = QFileInfo(a).fileName().compare(QFileInfo(b).fileName(), Qt::CaseInsensitive);
            return order != 0 ? order < 0 : a < b;
        });
    });
    connect(m_thread, &QThread::finished, this, [this, found] {
        m_thread->deleteLater();
        m_thread = nullptr;
        m_found = *found;
        emit changed();
    });
    m_thread->start();
    emit changed();
}
