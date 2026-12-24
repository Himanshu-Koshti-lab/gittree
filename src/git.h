#pragma once

#include <QList>
#include <QObject>
#include <QStringList>

#include <functional>

struct Result {
    bool started = true; // false when git isn't installed
    int code = 0;
    QByteArray out;
    QString error; // What git said went wrong, in its own words.
    bool ok() const { return started && code == 0; }
};

// Runs git in a folder without blocking and calls back once, with what it
// printed. Nothing is called after `context` is gone. Only ever used to read:
// it takes no locks, runs no program the repository's config names, and
// fetches nothing.
void runGit(QObject *context, const QString &folder, const QStringList &arguments,
            std::function<void(const Result &)> done);

struct Commit {
    QString hash;
    QStringList parents;
    QString author, email, subject;
    qint64 time = 0; // When it was written, in seconds since 1970.
};

struct Ref {
    enum Kind { Branch, Remote, Tag };
    QString full, name; // refs/heads/main and main
    Kind kind = Branch;
    QString commit;
    bool current = false; // The branch that is checked out.
};

struct ChangedFile {
    QString path, from; // `from` is what a renamed file was called.
    int added = 0, removed = 0;
    bool binary = false;
};

struct Changes {
    QString message;
    QList<ChangedFile> files;
};

// The arguments that print what the parser of the same name reads.
QStringList logArguments(int count);
QList<Commit> parseLog(const QByteArray &out);

QStringList refsArguments();
QList<Ref> parseRefs(const QByteArray &out);

QStringList changesArguments(const QString &hash);
Changes parseChanges(const QByteArray &out);
