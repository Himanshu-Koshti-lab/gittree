#include "git.h"

#include <QProcess>
#include <QProcessEnvironment>

namespace {

QProcessEnvironment gitEnvironment() {
    auto environment = QProcessEnvironment::systemEnvironment();
    // Set when started from a git hook or alias, and would win over the folder.
    for (const char *name : {"GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_COMMON_DIR", "GIT_NAMESPACE"})
        environment.remove(name);
    environment.insert("LC_ALL", "C");
    environment.insert("GIT_OPTIONAL_LOCKS", "0");
    environment.insert("GIT_NO_LAZY_FETCH", "1");
    environment.insert("GIT_TERMINAL_PROMPT", "0");
    return environment;
}

// Git explains itself over several lines; the one marked fatal or error is the reason.
QString reason(const QByteArray &stderrText) {
    const QStringList lines = QString::fromUtf8(stderrText).trimmed().split('\n');
    for (const char *mark : {"fatal: ", "error: "})
        for (const QString &line : lines)
            if (line.startsWith(mark))
                return line.mid(7).left(400);
    return lines.last().left(400);
}

} // namespace

void runGit(QObject *context, const QString &folder, const QStringList &arguments,
            std::function<void(const Result &)> done) {
    auto *process = new QProcess(context);
    process->setProcessEnvironment(gitEnvironment());
    QObject::connect(process, &QProcess::errorOccurred, context, [process, done](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart)
            return;
        Result result;
        result.started = false;
        result.code = -1;
        process->deleteLater();
        done(result);
    });
    QObject::connect(process, &QProcess::finished, context, [process, done](int code, QProcess::ExitStatus status) {
        Result result;
        result.code = status == QProcess::NormalExit ? code : -1;
        result.out = process->readAllStandardOutput();
        result.error = reason(process->readAllStandardError());
        process->deleteLater();
        done(result);
    });
    process->start("git", QStringList{"-C", folder, "--no-pager", "-c", "core.fsmonitor=false", "-c",
                                      "core.quotePath=false", "-c", "log.showSignature=false"}
                              + arguments);
}

// Fields are parted by the unit separator and commits by NUL. The subject is
// last, so whatever is in it stays in it.
QStringList logArguments(int count) {
    return {"log", "-z", "--topo-order", "--no-color", "--encoding=UTF-8", "--max-count=" + QString::number(count),
            "--format=%H%x1f%P%x1f%at%x1f%an%x1f%ae%x1f%s"};
}

QList<Commit> parseLog(const QByteArray &out) {
    QList<Commit> commits;
    for (const QByteArray &record : out.split('\0')) {
        const QString line = QString::fromUtf8(record);
        if (line.count(QChar(0x1f)) < 5)
            continue;
        Commit commit;
        commit.hash = line.section(QChar(0x1f), 0, 0);
        commit.parents = line.section(QChar(0x1f), 1, 1).split(' ', Qt::SkipEmptyParts);
        commit.time = line.section(QChar(0x1f), 2, 2).toLongLong();
        commit.author = line.section(QChar(0x1f), 3, 3);
        commit.email = line.section(QChar(0x1f), 4, 4);
        commit.subject = line.section(QChar(0x1f), 5);
        commits << commit;
    }
    return commits;
}

QStringList refsArguments() {
    return {"for-each-ref", "--sort=-committerdate",
            "--format=%(HEAD)%00%(refname)%00%(objectname)%00%(*objectname)%00%(symref)",
            "refs/heads", "refs/remotes", "refs/tags"};
}

QList<Ref> parseRefs(const QByteArray &out) {
    QList<Ref> refs;
    for (const QByteArray &line : out.split('\n')) {
        const QList<QByteArray> fields = line.split('\0');
        // A symbolic one, such as origin/HEAD, only points at another in the list.
        if (fields.size() < 5 || !fields[4].isEmpty())
            continue;
        Ref ref;
        ref.current = fields[0] == "*";
        ref.full = QString::fromUtf8(fields[1]);
        // An annotated tag is an object of its own; what it points at is the commit.
        ref.commit = QString::fromLatin1(fields[3].isEmpty() ? fields[2] : fields[3]);
        ref.kind = ref.full.startsWith("refs/heads/") ? Ref::Branch
                 : ref.full.startsWith("refs/remotes/") ? Ref::Remote : Ref::Tag;
        ref.name = ref.full.section('/', 2);
        refs << ref;
    }
    return refs;
}

// A merge is compared with its first parent: what it brought into the branch.
QStringList changesArguments(const QString &hash) {
    return {"show", "-z", "--format=%B%x00", "--encoding=UTF-8", "--numstat", "--find-renames", "--no-color",
            "--no-ext-diff", "--no-textconv", "--diff-merges=first-parent", hash, "--"};
}

Changes parseChanges(const QByteArray &out) {
    Changes changes;
    const qsizetype end = out.indexOf('\0');
    changes.message = QString::fromUtf8(out.left(end)).trimmed();
    if (end < 0)
        return changes;
    const QList<QByteArray> fields = out.mid(end + 1).split('\0');
    for (qsizetype i = 0; i < fields.size(); ++i) {
        // "added<tab>removed<tab>path", and for a rename an empty path with
        // the old and the new one in the two fields after.
        const QByteArray field = fields[i].startsWith('\n') ? fields[i].mid(1) : fields[i];
        const qsizetype first = field.indexOf('\t'), second = field.indexOf('\t', first + 1);
        if (first < 0 || second < 0)
            continue;
        ChangedFile file;
        file.binary = field.startsWith('-');
        file.added = field.left(first).toInt();
        file.removed = field.mid(first + 1, second - first - 1).toInt();
        file.path = QString::fromUtf8(field.mid(second + 1));
        if (file.path.isEmpty() && i + 2 < fields.size()) {
            file.from = QString::fromUtf8(fields[i + 1]);
            file.path = QString::fromUtf8(fields[i + 2]);
            i += 2;
        }
        changes.files << file;
    }
    return changes;
}
