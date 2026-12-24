#pragma once

#include <QFileSystemWatcher>
#include <QObject>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include "commitmodel.h"
#include "filepicker.h"
#include "git.h"
#include "repositories.h"

// The open repository: its branches, the commits of the one shown, and what is
// in the selected commit. It only reads, and follows the repository as it changes.
class Backend : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool open READ isOpen NOTIFY repositoryChanged)
    Q_PROPERTY(QString name READ name NOTIFY repositoryChanged)
    Q_PROPERTY(QString shownPath READ shownPath NOTIFY repositoryChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged)
    Q_PROPERTY(QVariantList branches READ branches NOTIFY branchesChanged)
    Q_PROPERTY(QString shown READ shown NOTIFY shownChanged)
    Q_PROPERTY(CommitModel *commits READ commits CONSTANT)
    Q_PROPERTY(bool more READ more NOTIFY loaded)
    Q_PROPERTY(QString selected READ selected NOTIFY selectedChanged)
    Q_PROPERTY(QVariantMap details READ details NOTIFY detailsChanged)
    Q_PROPERTY(Repositories *repositories READ repositories CONSTANT)

public:
    // How many commits are read at first, and how many more each time after.
    static constexpr int page = 5000;

    explicit Backend(Repositories *repositories, FilePicker *picker, QObject *parent = nullptr, int pageSize = page);
    ~Backend() override;

    bool isOpen() const { return !m_folder.isEmpty(); }
    QString name() const { return m_name; }
    QString path() const { return m_folder; }
    QString shownPath() const { return m_repositories->shown(m_folder); }
    bool loading() const { return m_loading; }
    // Why the last thing asked for didn't happen, or empty.
    QString error() const;
    // { full, name, kind, current }: the checked out one, then the latest first.
    QVariantList branches() const { return m_branches; }
    // The full name of the branch shown, or empty for all of them.
    QString shown() const { return m_shown; }
    CommitModel *commits() { return &m_commits; }
    bool more() const { return m_more; }
    QString selected() const { return m_selected; }
    // The selected commit: { hash, subject, message, author, email, time,
    // parents, refs, files, fileCount, added, removed, ready }.
    QVariantMap details() const { return m_details; }
    Repositories *repositories() const { return m_repositories; }

    // Opens what the command line names; else the repository around the
    // folder it was started in; else the last one.
    void start(const QString &argument, const QString &startedIn);
    Q_INVOKABLE void openPath(const QString &path);
    Q_INVOKABLE void browse();
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void show(const QString &branch);
    Q_INVOKABLE void showNext(int step); // The branch below (1) or above (-1).
    Q_INVOKABLE void showMore();
    Q_INVOKABLE void select(const QString &hash);
    Q_INVOKABLE void copyId();
    // Says kept messages again in the language there is now.
    void retranslate() { emit errorChanged(); }

signals:
    void repositoryChanged();
    void loadingChanged();
    void errorChanged();
    void branchesChanged();
    void shownChanged();
    void selectedChanged();
    void detailsChanged();
    void copied();
    // Around the commits being replaced, so the window can keep its place.
    void aboutToLoad();
    void loaded();

private:
    enum class Problem { None, NoGit, NoFolder, NotRepository, Git, Picker };

    void openFirstOf(QStringList paths, bool quiet);
    void enter(const QString &folder, const QString &gitFolder, const QString &commonFolder);
    void refresh();
    void readLog(const QList<Ref> &refs, const QString &head, const QByteArray &seen, int generation);
    void finish(const QList<Commit> &commits, const QList<Ref> &refs, const QString &head);
    QVariantMap describe(const Commit &commit) const;
    void readChanges();
    void watch();
    void setLoading(bool loading);
    void fail(Problem problem, const QString &detail = {});
    void fail(const Result &result);

    Repositories *m_repositories;
    FilePicker *m_picker;
    int m_page;

    QString m_folder, m_name, m_gitFolder, m_commonFolder;
    bool m_loading = false, m_more = false;
    Problem m_problem = Problem::None;
    QString m_problemDetail;
    QVariantList m_branches;
    QString m_shown;
    int m_limit;
    CommitModel m_commits;
    QString m_selected;
    QVariantMap m_details;

    // Answers to a question that has been replaced by a newer one are dropped.
    int m_opening = 0, m_reading = 0;
    QByteArray m_seen; // What the commits shown were read from.
    QFileSystemWatcher m_watcher;
    QTimer m_changed, m_settled;
};
