#include "backend.h"

#include <QClipboard>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QGuiApplication>
#include <QProcess>

namespace {
// More than anyone reads through; the first commit of a big project can add a hundred thousand.
constexpr int listedFiles = 500;
}

Backend::Backend(Repositories *repositories, FilePicker *picker, QObject *parent, int pageSize)
    : QObject(parent), m_repositories(repositories), m_picker(picker), m_page(pageSize), m_limit(pageSize) {
    connect(picker, &FilePicker::selected, this, &Backend::openPath);
    connect(picker, &FilePicker::failed, this, [this](const QString &message) { fail(Problem::Picker, message); });

    // One git command touches several files, so wait for it to be done.
    m_changed.setSingleShot(true);
    m_changed.setInterval(150);
    connect(&m_watcher, &QFileSystemWatcher::directoryChanged, &m_changed, qOverload<>(&QTimer::start));
    connect(&m_changed, &QTimer::timeout, this, &Backend::refresh);

    // Holding an arrow key passes many commits; read only the one it stops at.
    m_settled.setSingleShot(true);
    m_settled.setInterval(60);
    connect(&m_settled, &QTimer::timeout, this, &Backend::readChanges);
}

Backend::~Backend() {
    // Whatever git is still reading, nobody is waiting for any more.
    for (auto *process : findChildren<QProcess *>()) {
        process->disconnect();
        process->kill();
        process->waitForFinished(1000);
    }
}

QString Backend::error() const {
    switch (m_problem) {
    case Problem::None: return {};
    case Problem::NoGit: return tr("Git isn't installed.");
    case Problem::NoFolder: return tr("There is no folder %1").arg(m_problemDetail);
    case Problem::NotRepository: return tr("%1 is not in a Git repository").arg(m_problemDetail);
    case Problem::Git: return tr("Git says: %1").arg(m_problemDetail);
    case Problem::Picker: return m_problemDetail;
    }
    return {};
}

void Backend::fail(Problem problem, const QString &detail) {
    if (m_problem == problem && m_problemDetail == detail)
        return;
    m_problem = problem;
    m_problemDetail = detail;
    emit errorChanged();
}

void Backend::fail(const Result &result) {
    if (result.started)
        fail(Problem::Git, result.error);
    else
        fail(Problem::NoGit);
}

void Backend::clearError() {
    fail(Problem::None);
}

void Backend::setLoading(bool loading) {
    if (m_loading == loading)
        return;
    m_loading = loading;
    emit loadingChanged();
}

void Backend::start(const QString &argument, const QString &startedIn) {
    if (!argument.isEmpty()) {
        openFirstOf({QDir(startedIn).absoluteFilePath(argument)}, false);
        return;
    }
    // The launcher starts everything in the home folder, which says nothing.
    QStringList paths;
    if (startedIn != QDir::homePath())
        paths << startedIn;
    openFirstOf(paths + m_repositories->recent(), true);
}

void Backend::openPath(const QString &path) {
    QString whole = path.trimmed();
    if (whole == "~" || whole.startsWith("~/"))
        whole.replace(0, 1, QDir::homePath());
    openFirstOf({whole}, false);
}

void Backend::browse() {
    m_picker->openFolder(m_folder.isEmpty() ? QDir::homePath() : QFileInfo(m_folder).absolutePath());
}

// Opens the first path that leads to a repository. When none does, `quiet`
// leaves it at that, and otherwise the last one's reason is reported.
void Backend::openFirstOf(QStringList paths, bool quiet) {
    const int generation = ++m_opening;
    if (paths.isEmpty())
        return;
    const QString path = QDir::cleanPath(paths.takeFirst());
    if (!QFileInfo(path).isDir()) {
        if (!paths.isEmpty())
            openFirstOf(paths, quiet);
        else if (!quiet)
            fail(Problem::NoFolder, path);
        return;
    }
    // A repository without a work tree fails on the last question, having answered the others.
    runGit(this, path, {"rev-parse", "--path-format=absolute", "--git-dir", "--git-common-dir", "--show-toplevel"},
           [=, this](const Result &result) {
        if (generation != m_opening)
            return;
        const QStringList lines = QString::fromUtf8(result.out).split('\n', Qt::SkipEmptyParts);
        if (lines.size() >= 2) {
            enter(lines.value(2, lines[0]), lines[0], lines[1]);
        } else if (!paths.isEmpty() && result.started) {
            openFirstOf(paths, quiet);
        } else if (result.error.startsWith("not a git repository")) {
            if (!quiet)
                fail(Problem::NotRepository, path);
        } else {
            fail(result);
        }
    });
}

void Backend::enter(const QString &folder, const QString &gitFolder, const QString &commonFolder) {
    clearError();
    m_repositories->opened(folder);
    if (folder == m_folder) {
        emit repositoryChanged(); // Asked for and there, so a dialog can close.
        refresh();
        return;
    }
    m_folder = folder;
    m_gitFolder = gitFolder;
    m_commonFolder = commonFolder;
    m_name = QFileInfo(folder).fileName();
    if (m_name == ".git") // From inside the .git folder of an ordinary one.
        m_name = QFileInfo(QFileInfo(folder).absolutePath()).fileName();
    m_shown.clear();
    m_limit = m_page;
    m_more = false;
    m_seen.clear();
    m_branches.clear();
    m_commits.set({}, {}, {});
    select({});
    if (!m_watcher.directories().isEmpty())
        m_watcher.removePaths(m_watcher.directories());
    emit repositoryChanged();
    emit branchesChanged();
    emit shownChanged();
    refresh();
}

// Git replaces a file by renaming a new one over it, which shows on its
// folder. HEAD and packed-refs are at the top; a branch is a file under refs,
// in folders of its own when there are slashes in its name.
void Backend::watch() {
    QStringList folders{m_gitFolder, m_commonFolder, m_commonFolder + "/refs"};
    if (QFileInfo(m_commonFolder + "/reftable").isDir())
        folders << m_commonFolder + "/reftable";
    QDirIterator under(m_commonFolder + "/refs", QDir::Dirs | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (under.hasNext())
        folders << under.next();
    const QStringList watched = m_watcher.directories();
    folders.removeDuplicates();
    folders.removeIf([&](const QString &folder) { return watched.contains(folder); });
    if (!folders.isEmpty())
        m_watcher.addPaths(folders);
}

void Backend::refresh() {
    if (m_folder.isEmpty())
        return;
    const int generation = ++m_reading;
    watch();
    setLoading(true);
    runGit(this, m_folder, refsArguments(), [this, generation](const Result &refs) {
        if (generation != m_reading)
            return;
        if (!refs.ok()) {
            setLoading(false);
            fail(refs);
            return;
        }
        // Answers nothing in a repository that has no commits yet.
        runGit(this, m_folder, {"rev-parse", "--quiet", "--verify", "HEAD^{commit}"},
               [this, generation, refs](const Result &result) {
            if (generation != m_reading)
                return;
            const QString head = QString::fromLatin1(result.out).trimmed();
            const QList<Ref> list = parseRefs(refs.out);

            QVariantList branches;
            bool stillThere = m_shown.isEmpty();
            for (const Ref &ref : list) {
                if (ref.kind == Ref::Tag)
                    continue;
                stillThere = stillThere || ref.full == m_shown;
                const QVariantMap branch{{"full", ref.full}, {"name", ref.name}, {"current", ref.current},
                                         {"kind", ref.kind == Ref::Remote ? "remote" : "branch"}};
                ref.current ? branches.prepend(branch) : branches.append(branch);
            }
            std::stable_partition(branches.begin(), branches.end(),
                                  [](const QVariant &branch) { return branch.toMap().value("kind") == "branch"; });
            if (branches != m_branches) {
                m_branches = branches;
                emit branchesChanged();
            }
            if (!stillThere) { // The branch shown was deleted.
                m_shown.clear();
                emit shownChanged();
            }

            // Git writes to its folder for many reasons; most change nothing here.
            const QByteArray seen = refs.out + '\n' + head.toLatin1() + '\n' + m_shown.toUtf8() + '\n'
                + QByteArray::number(m_limit);
            if (seen == m_seen) {
                setLoading(false);
                return;
            }
            readLog(list, head, seen, generation);
        });
    });
}

void Backend::readLog(const QList<Ref> &refs, const QString &head, const QByteArray &seen, int generation) {
    // Asked for by name rather than with --all, which has the stash in it too.
    QStringList from{m_shown};
    if (m_shown.isEmpty()) {
        from = {"--branches", "--remotes", "--tags"};
        if (!head.isEmpty()) // May be on no branch at all.
            from << head;
    }
    if (refs.isEmpty() && head.isEmpty()) {
        m_seen = seen;
        finish({}, refs, head);
        return;
    }
    // One more than wanted tells whether there are more.
    runGit(this, m_folder, logArguments(m_limit + 1) + from + QStringList{"--"},
           [=, this](const Result &result) {
        if (generation != m_reading)
            return;
        if (!result.ok()) {
            m_seen.clear();
            setLoading(false);
            fail(result);
            return;
        }
        // Noted only now: a refresh that replaced this one before it got here
        // must not take the commits for up to date.
        m_seen = seen;
        finish(parseLog(result.out), refs, head);
    });
}

void Backend::finish(const QList<Commit> &commits, const QList<Ref> &refs, const QString &head) {
    emit aboutToLoad();
    m_more = commits.size() > m_limit;
    m_commits.set(commits.mid(0, m_limit), refs, head);
    clearError();
    setLoading(false);
    // The selected one may be gone, or have a new branch on it.
    if (!m_selected.isEmpty()) {
        const QString selected = m_selected;
        const QVariantMap before = m_details;
        select({});
        select(selected);
        if (before.value("ready").toBool() && !m_selected.isEmpty()) {
            // What a commit changed never does, so there's no need to read it again.
            m_settled.stop();
            for (const char *key : {"message", "files", "fileCount", "added", "removed", "ready"})
                m_details.insert(key, before.value(key));
            emit detailsChanged();
        }
    }
    emit loaded();
}

void Backend::show(const QString &branch) {
    if (branch == m_shown || m_folder.isEmpty())
        return;
    m_shown = branch;
    m_limit = m_page;
    emit shownChanged();
    refresh();
}

void Backend::showNext(int step) {
    int at = -1; // All of them comes before the first.
    for (int i = 0; i < m_branches.size(); ++i)
        if (m_branches[i].toMap().value("full") == m_shown)
            at = i;
    const int next = std::clamp(at + step, -1, int(m_branches.size()) - 1);
    show(next < 0 ? QString() : m_branches[next].toMap().value("full").toString());
}

void Backend::showMore() {
    if (!m_more || m_loading)
        return;
    m_limit += m_page;
    refresh();
}

void Backend::select(const QString &hash) {
    const Commit *commit = m_commits.commit(hash);
    const QString id = commit ? hash : QString();
    if (id == m_selected)
        return;
    m_selected = id;
    m_details.clear();
    m_settled.stop();
    if (commit) {
        QVariantList parents;
        for (const QString &parent : commit->parents) {
            const Commit *known = m_commits.commit(parent);
            parents << QVariantMap{{"hash", parent}, {"subject", known ? known->subject : QString()},
                                   {"known", known != nullptr}};
        }
        m_details = {{"hash", hash},
                     {"subject", commit->subject},
                     {"author", commit->author},
                     {"email", commit->email},
                     {"time", commit->time * 1000.0},
                     {"parents", parents},
                     {"refs", m_commits.refs(hash)},
                     {"ready", false}};
        m_settled.start();
    }
    emit selectedChanged();
    emit detailsChanged();
}

void Backend::readChanges() {
    const QString hash = m_selected;
    runGit(this, m_folder, changesArguments(hash), [this, hash](const Result &result) {
        if (hash != m_selected || m_details.value("ready").toBool())
            return;
        if (!result.ok()) {
            fail(result);
            return;
        }
        const Changes changes = parseChanges(result.out);
        QVariantList files;
        int added = 0, removed = 0;
        for (const ChangedFile &file : changes.files) {
            added += file.added;
            removed += file.removed;
            if (files.size() < listedFiles)
                files << QVariantMap{{"path", file.path}, {"from", file.from}, {"added", file.added},
                                     {"removed", file.removed}, {"binary", file.binary}};
        }
        m_details.insert("message", changes.message);
        m_details.insert("files", files);
        m_details.insert("fileCount", changes.files.size());
        m_details.insert("added", added);
        m_details.insert("removed", removed);
        m_details.insert("ready", true);
        emit detailsChanged();
    });
}

void Backend::copyId() {
    if (m_selected.isEmpty())
        return;
    QGuiApplication::clipboard()->setText(m_selected);
    emit copied();
}
