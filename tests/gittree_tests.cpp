#include <QClipboard>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QtTest>

#include "backend.h"
#include "graph.h"
#include "graphcell.h"
#include "lanecolors.h"
#include "repositories.h"
#include "theme.h"
#include "translator.h"

namespace {

bool write(const QString &path, const QByteArray &contents) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(contents) == contents.size();
}

int lines(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll().count('\n') : 0;
}

// The window's item with this objectName. What a Repeater, ListView or Loader
// makes isn't a QObject child of the window, so findChild never finds it; walk
// the items instead. Popups aren't items: find those with findChild.
QQuickItem *item(QQuickItem *from, const QString &name) {
    for (auto *child : from->childItems()) {
        if (child->objectName() == name)
            return child;
        if (auto *found = item(child, name))
            return found;
    }
    return nullptr;
}

// A hyprctl that answers with response.json beside it and counts its calls.
QString fakeHyprctl(const QString &directory) {
    const QString command = directory + "/hyprctl";
    write(command, "#!/bin/bash\necho >> '" + directory.toUtf8() + "/calls'\ncat '" + directory.toUtf8()
                       + "/response.json'\n");
    QFile::setPermissions(command, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    return command;
}

QJsonObject readCatalog(const QString &path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll()).object() : QJsonObject();
}

// The placeholders in a text, sorted: %1 to %99, and the count (%n, %Ln).
QStringList placeholders(const QString &text) {
    static const QRegularExpression placeholder("%L?(?:[1-9][0-9]?|n)");
    QStringList found;
    for (auto it = placeholder.globalMatch(text); it.hasNext();)
        found << it.next().captured();
    found.sort();
    return found;
}

// Every text the sources hand to qsTr() or tr(), and whether a call passes it
// a count. It walks the code a token at a time, so a string never hides a
// comment or the other way round, C++'s adjacent literals join, and QML's
// single quotes count. A text that isn't a literal can't be in a catalog.
QMap<QString, bool> translatables(const QString &folder, QStringList *problems) {
    QMap<QString, bool> found;
    for (const QFileInfo &info : QDir(folder).entryInfoList({"*.qml", "*.js", "*.cpp", "*.h"}, QDir::Files)) {
        QFile file(info.filePath());
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QString code = QString::fromUtf8(file.readAll());
        qsizetype i = 0;
        auto literal = [&](QString *text) {
            const QChar quote = code[i++];
            for (; i < code.size() && code[i] != quote; ++i) {
                if (code[i] == '\\' && i + 1 < code.size()) {
                    const QChar escaped = code[++i];
                    const int digits = escaped == 'u' ? 4 : escaped == 'x' ? 2 : 0;
                    bool hex = false;
                    const ushort unit = code.mid(i + 1, digits).toUShort(&hex, 16);
                    if (digits && hex) {
                        *text += QChar(unit);
                        i += digits;
                    } else {
                        *text += escaped == 'n' ? QChar('\n') : escaped == 't' ? QChar('\t') : escaped;
                    }
                } else {
                    *text += code[i];
                }
            }
            ++i;
        };
        auto skipSpace = [&] {
            while (i < code.size() && code[i].isSpace())
                ++i;
        };
        while (i < code.size()) {
            const QChar c = code[i];
            if (code.mid(i, 2) == "//") {
                i = code.indexOf('\n', i);
                if (i < 0)
                    break;
            } else if (code.mid(i, 2) == "/*") {
                i = code.indexOf("*/", i + 2);
                if (i < 0)
                    break;
                i += 2;
            } else if (c == '"' || c == '\'') {
                QString skipped;
                literal(&skipped);
            } else if (c.isLetter() || c == '_') {
                const qsizetype start = i;
                while (i < code.size() && (code[i].isLetterOrNumber() || code[i] == '_'))
                    ++i;
                const QString word = code.mid(start, i - start);
                skipSpace();
                if ((word != "qsTr" && word != "tr") || i >= code.size() || code[i] != '(')
                    continue;
                ++i;
                skipSpace();
                if (i >= code.size() || (code[i] != '"' && code[i] != '\'')) {
                    *problems << info.fileName() + ": not a literal: " + code.mid(start, 40);
                    continue;
                }
                QString text;
                do {
                    literal(&text);
                    skipSpace();
                } while (i < code.size() && code[i] == '"');
                // The arguments after the text, to the call's closing parenthesis.
                int depth = 0, commas = 0;
                while (i < code.size()) {
                    const QChar d = code[i];
                    if (d == '"' || d == '\'') {
                        QString skipped;
                        literal(&skipped);
                        continue;
                    }
                    if (d == '(' || d == '[' || d == '{')
                        ++depth;
                    else if ((d == ')' || d == ']' || d == '}') && depth-- == 0)
                        break;
                    else if (d == ',' && depth == 0)
                        ++commas;
                    ++i;
                }
                found[text] = found.value(text) || commas >= 2;
            } else {
                ++i;
            }
        }
    }
    return found;
}

// Picks whatever folder it is told to.
class FakePicker : public FilePicker {
public:
    void openFolder(const QString &startIn) override {
        startedIn = startIn;
        emit selected(folder);
    }
    QString folder, startedIn;
};

// Runs git the way a user would and returns what it printed, trimmed. Each
// commit is a minute after the one before, so their order is never a tie.
QString git(const QString &folder, const QStringList &arguments) {
    static int minute = 0;
    auto environment = QProcessEnvironment::systemEnvironment();
    const QString date = QString("2026-01-02T10:%1:00+0000").arg(++minute % 60, 2, 10, QChar('0'));
    environment.insert("GIT_AUTHOR_DATE", date);
    environment.insert("GIT_COMMITTER_DATE", date);
    environment.insert("GIT_CONFIG_GLOBAL", "/dev/null");
    environment.insert("GIT_CONFIG_SYSTEM", "/dev/null");
    QProcess process;
    process.setProcessEnvironment(environment);
    process.setWorkingDirectory(folder);
    process.start("git", QStringList{"-c", "user.name=Ada Example", "-c", "user.email=ada@example.com",
                                     "-c", "init.defaultBranch=main"} + arguments);
    if (!process.waitForFinished() || process.exitCode() != 0)
        qWarning() << "git" << arguments << process.readAllStandardError();
    return QString::fromUtf8(process.readAllStandardOutput()).trimmed();
}

QString commitFile(const QString &folder, const QString &file, const QByteArray &contents, const QString &message) {
    write(folder + '/' + file, contents);
    git(folder, {"add", "-A"});
    git(folder, {"commit", "-m", message});
    return git(folder, {"rev-parse", "HEAD"});
}

// main: first, second, and a merge of feature/login, which has one commit.
struct Sample {
    explicit Sample(const QString &folder) : path(folder) {
        QDir().mkpath(folder);
        git(folder, {"init"});
        first = commitFile(folder, "a.txt", "one\n", "First");
        git(folder, {"checkout", "-b", "feature/login"});
        login = commitFile(folder, "login.txt", "user\npassword\n", "Add login\n\nWith a form.");
        git(folder, {"checkout", "main"});
        second = commitFile(folder, "a.txt", "one\ntwo\n", "Second");
        git(folder, {"merge", "--no-ff", "-m", "Merge login", "feature/login"});
        merge = git(folder, {"rev-parse", "HEAD"});
    }
    QString path, first, second, login, merge;
};

Commit commit(const QString &hash, const QStringList &parents) {
    Commit commit;
    commit.hash = hash;
    commit.parents = parents;
    return commit;
}

QList<int> lanesOf(const QList<Line> &lines) {
    QList<int> lanes;
    for (const Line &line : lines)
        lanes << line.lane;
    return lanes;
}

} // namespace

class GittreeTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase() {
        QQuickStyle::setStyle("Material");
        GraphCell::registerType();
        QVERIFY2(!QStandardPaths::findExecutable("git").isEmpty(), "these tests need git");
    }

    void graphKeepsALineStraight() {
        const Graph graph = layoutGraph({commit("c", {"b"}), commit("b", {"a"}), commit("a", {})});
        QCOMPARE(graph.lanes, 1);
        QCOMPARE(graph.rows.size(), 3);
        QVERIFY(graph.rows[0].above.isEmpty());
        QCOMPARE(lanesOf(graph.rows[1].above), QList<int>{0});
        QCOMPARE(lanesOf(graph.rows[1].below), QList<int>{0});
        QVERIFY(graph.rows[2].below.isEmpty());
        QCOMPARE(graph.rows[2].commit.color, graph.rows[0].commit.color);
    }

    void graphOpensALaneForAMergeAndClosesIt() {
        // m merges f into main; both come from a.
        const Graph graph = layoutGraph({commit("m", {"b", "f"}), commit("f", {"a"}), commit("b", {"a"}),
                                         commit("a", {})});
        QCOMPARE(graph.lanes, 2);
        QVERIFY(graph.rows[0].merge);
        QCOMPARE(lanesOf(graph.rows[0].below), (QList<int>{0, 1}));
        QCOMPARE(graph.rows[1].commit.lane, 1);
        QCOMPARE(lanesOf(graph.rows[1].passing), QList<int>{0});
        QCOMPARE(graph.rows[2].commit.lane, 0);
        QCOMPARE(lanesOf(graph.rows[2].passing), QList<int>{1});
        QCOMPARE(lanesOf(graph.rows[3].above), (QList<int>{0, 1}));
        QCOMPARE(graph.rows[3].commit.lane, 0);
        QVERIFY(graph.rows[1].commit.color != graph.rows[2].commit.color);
    }

    void graphUsesALaneAgain() {
        // Two tips on a; after they meet, the second lane is free for c's branch.
        const Graph graph = layoutGraph({commit("x", {"a"}), commit("y", {"a"}), commit("a", {"b", "c"}),
                                         commit("c", {"b"}), commit("b", {})});
        QCOMPARE(graph.lanes, 2);
        QCOMPARE(graph.rows[1].commit.lane, 1);
        QCOMPARE(graph.rows[3].commit.lane, 1);
    }

    void graphJoinsALineAlreadyOnItsWay() {
        // Both merges have p as second parent; one line to it is enough.
        const Graph graph = layoutGraph({commit("m", {"n", "p"}), commit("n", {"o", "p"}), commit("o", {"p"}),
                                         commit("p", {})});
        QCOMPARE(graph.lanes, 2);
        QCOMPARE(lanesOf(graph.rows[1].below), (QList<int>{0, 1}));
        QCOMPARE(lanesOf(graph.rows[1].passing), QList<int>{1});
    }

    void graphLinesMeetBetweenRows() {
        // Whatever leaves one row at the bottom enters the next at the top.
        QList<Commit> commits;
        for (int i = 0; i < 200; ++i) {
            QStringList parents;
            for (int step : {1, i % 5 == 0 ? 7 : 0, i % 11 == 0 ? 13 : 0})
                if (step && i + step < 200)
                    parents << QString::number(i + step);
            commits << commit(QString::number(i), parents);
        }
        const Graph graph = layoutGraph(commits);
        for (int i = 0; i + 1 < graph.rows.size(); ++i) {
            QSet<int> out, in;
            for (const Line &line : graph.rows[i].below + graph.rows[i].passing)
                out << line.lane;
            for (const Line &line : graph.rows[i + 1].above + graph.rows[i + 1].passing)
                in << line.lane;
            QCOMPARE(in, out);
        }
    }

    void changesKnowRenamesAndBinaries() {
        const Changes changes = parseChanges(QByteArray("Subject\n\nBody\n\0\0\n3\t1\tsrc/a b.cpp\0-\t-\tlogo.png\0"
                                                        "0\t0\t\0old.txt\0new.txt\0", 71));
        QCOMPARE(changes.message, QString("Subject\n\nBody"));
        QCOMPARE(changes.files.size(), 3);
        QCOMPARE(changes.files[0].path, QString("src/a b.cpp"));
        QCOMPARE(changes.files[0].added, 3);
        QCOMPARE(changes.files[0].removed, 1);
        QVERIFY(changes.files[1].binary);
        QCOMPARE(changes.files[2].from, QString("old.txt"));
        QCOMPARE(changes.files[2].path, QString("new.txt"));
    }

    void laneColorsCanBeToldApart() {
        const QColor background("#1a171f");
        // Two alike, and one that sinks into the background.
        const QList<QColor> colors = LaneColors::pick({QColor("#526896"), QColor("#546a98"), QColor("#201c26"),
                                                       QColor("#a0872b")}, background);
        QCOMPARE(colors.size(), LaneColors::count);
        QCOMPARE(colors[0], QColor("#526896"));
        QCOMPARE(colors[1], QColor("#a0872b"));
        QVERIFY(!colors.contains(QColor("#201c26")));
        for (int i = 0; i < colors.size(); ++i)
            for (int j = 0; j < i; ++j)
                QVERIFY(LaneColors::difference(colors[i], colors[j]) > 0.05);
        QCOMPARE(LaneColors::pick({}, QColor("white")).size(), LaneColors::count);
    }

    void repositoriesAreFoundAndRemembered() {
        QTemporaryDir dir;
        const QString home = dir.filePath("home"), state = dir.filePath("state/recent.json");
        for (const char *folder : {"Work/beta/.git", "Work/beta/inner/.git", "Work/Alpha/.git", ".cache/hidden/.git",
                                   "plain/folder"})
            QVERIFY(QDir().mkpath(home + '/' + folder));
        {
            Repositories repositories(state, home);
            QVERIFY(repositories.list().isEmpty());
            repositories.search();
            QVERIFY(repositories.searching());
            QTRY_VERIFY(!repositories.searching());
            QCOMPARE(repositories.list().size(), 2);
            QCOMPARE(repositories.list()[0].toMap().value("name").toString(), QString("Alpha"));
            QCOMPARE(repositories.list()[0].toMap().value("shown").toString(), QString("~/Work/Alpha"));
            repositories.opened(home + "/Work/beta");
            QCOMPARE(repositories.list().size(), 2);
            QCOMPARE(repositories.list()[0].toMap().value("name").toString(), QString("beta"));
            repositories.search(); // Still going when it is destroyed.
        }
        Repositories again(state, home);
        QCOMPARE(again.recent(), QStringList{home + "/Work/beta"});
    }

    void backendReadsARepository() {
        QTemporaryDir dir;
        const Sample sample(dir.filePath("shop"));
        QVERIFY(QDir().mkpath(sample.path + "/deep/down"));
        Repositories repositories(dir.filePath("recent.json"), dir.path());
        FakePicker picker;
        Backend backend(&repositories, &picker);

        // From a folder inside it, too.
        backend.openPath(sample.path + "/deep/down");
        QTRY_COMPARE(backend.commits()->count(), 4);
        QCOMPARE(backend.name(), QString("shop"));
        QCOMPARE(backend.path(), sample.path);
        QCOMPARE(backend.shownPath(), QString("~/shop"));
        QCOMPARE(repositories.recent(), QStringList{sample.path});
        QCOMPARE(backend.commits()->hashAt(0), sample.merge);
        QCOMPARE(backend.commits()->lanes(), 2);
        QVERIFY(backend.commits()->isHead(0));
        QVERIFY(!backend.more());

        QCOMPARE(backend.branches().size(), 2);
        QCOMPARE(backend.branches()[0].toMap().value("name").toString(), QString("main"));
        QVERIFY(backend.branches()[0].toMap().value("current").toBool());
        QCOMPARE(backend.commits()->refs(sample.login)[0].toMap().value("name").toString(), QString("feature/login"));

        // Only what is in the branch.
        backend.show("refs/heads/feature/login");
        QTRY_COMPARE(backend.commits()->count(), 2);
        QCOMPARE(backend.commits()->hashAt(0), sample.login);
        backend.showNext(-1);
        QCOMPARE(backend.shown(), QString("refs/heads/main"));
        backend.showNext(-1);
        backend.showNext(-1);
        QCOMPARE(backend.shown(), QString());
        QTRY_COMPARE(backend.commits()->count(), 4);
    }

    void backendTellsWhatIsInACommit() {
        QTemporaryDir dir;
        const Sample sample(dir.filePath("shop"));
        Repositories repositories(dir.filePath("recent.json"), dir.path());
        FakePicker picker;
        Backend backend(&repositories, &picker);
        backend.openPath(sample.path);
        QTRY_COMPARE(backend.commits()->count(), 4);

        backend.select(sample.login);
        // The id is there at once, before git is asked for the rest.
        QCOMPARE(backend.details().value("hash").toString(), sample.login);
        QCOMPARE(backend.details().value("author").toString(), QString("Ada Example"));
        QTRY_VERIFY(backend.details().value("ready").toBool());
        QCOMPARE(backend.details().value("message").toString(), QString("Add login\n\nWith a form."));
        QCOMPARE(backend.details().value("fileCount").toInt(), 1);
        QCOMPARE(backend.details().value("added").toInt(), 2);
        backend.copyId();
        QCOMPARE(QGuiApplication::clipboard()->text(), sample.login);

        // A merge shows what it brought into its branch.
        backend.select(sample.merge);
        QTRY_VERIFY(backend.details().value("ready").toBool());
        QCOMPARE(backend.details().value("parents").toList().size(), 2);
        QCOMPARE(backend.details().value("files").toList()[0].toMap().value("path").toString(), QString("login.txt"));

        backend.select("not a commit");
        QCOMPARE(backend.selected(), QString());
        QVERIFY(backend.details().isEmpty());
    }

    void backendFollowsTheRepository() {
        QTemporaryDir dir;
        const Sample sample(dir.filePath("shop"));
        Repositories repositories(dir.filePath("recent.json"), dir.path());
        FakePicker picker;
        Backend backend(&repositories, &picker);
        backend.openPath(sample.path);
        QTRY_COMPARE(backend.commits()->count(), 4);
        backend.select(sample.login);
        QTRY_VERIFY(backend.details().value("ready").toBool());

        const QString third = commitFile(sample.path, "b.txt", "three\n", "Third");
        QTRY_COMPARE(backend.commits()->count(), 5);
        QCOMPARE(backend.commits()->hashAt(0), third);
        QCOMPARE(backend.selected(), sample.login);
        QVERIFY(backend.details().value("ready").toBool());

        // In a folder of refs that wasn't there before.
        git(sample.path, {"branch", "topic/one"});
        QTRY_COMPARE(backend.branches().size(), 3);
        git(sample.path, {"branch", "topic/two"});
        QTRY_COMPARE(backend.branches().size(), 4);

        // The branch on show is deleted.
        backend.show("refs/heads/topic/one");
        QTRY_VERIFY(!backend.loading());
        git(sample.path, {"branch", "-D", "topic/one"});
        QTRY_COMPARE(backend.shown(), QString());
        QTRY_VERIFY(!backend.loading());

        // On no branch, with a commit only HEAD knows.
        git(sample.path, {"checkout", "--detach"});
        const QString loose = commitFile(sample.path, "c.txt", "loose\n", "Loose");
        QTRY_COMPARE(backend.commits()->count(), 6);
        QCOMPARE(backend.commits()->hashAt(0), loose);
        QTRY_VERIFY(backend.commits()->isHead(0));
    }

    void backendLoadsWhatAReplacedRefreshMissed() {
        QTemporaryDir dir;
        const Sample sample(dir.filePath("shop"));
        Repositories repositories(dir.filePath("recent.json"), dir.path());
        FakePicker picker;
        Backend backend(&repositories, &picker);
        backend.openPath(sample.path);
        // Asked again at every moment of the first reading.
        for (int i = 0; i < 40; ++i) {
            QTest::qWait(1);
            backend.openPath(sample.path);
        }
        QTRY_COMPARE(backend.commits()->count(), 4);
        QTRY_VERIFY(!backend.loading());
    }

    void backendReadsAPageAtATime() {
        QTemporaryDir dir;
        const Sample sample(dir.filePath("shop"));
        Repositories repositories(dir.filePath("recent.json"), dir.path());
        FakePicker picker;
        Backend backend(&repositories, &picker, nullptr, 3);
        backend.openPath(sample.path);
        QTRY_COMPARE(backend.commits()->count(), 3);
        QVERIFY(backend.more());
        backend.showMore();
        QTRY_COMPARE(backend.commits()->count(), 4);
        QVERIFY(!backend.more());
    }

    void backendSaysWhatIsWrong() {
        QTemporaryDir dir;
        const Sample sample(dir.filePath("shop"));
        QVERIFY(QDir(dir.path()).mkpath("plain"));
        Repositories repositories(dir.filePath("recent.json"), dir.path());
        FakePicker picker;
        Backend backend(&repositories, &picker);

        backend.openPath(dir.filePath("nowhere"));
        QCOMPARE(backend.error(), "There is no folder " + dir.filePath("nowhere"));
        backend.openPath(dir.filePath("plain"));
        QTRY_COMPARE(backend.error(), dir.filePath("plain") + " is not in a Git repository");
        QVERIFY(!backend.isOpen());

        picker.folder = sample.path;
        backend.browse();
        QCOMPARE(picker.startedIn, QDir::homePath());
        QTRY_COMPARE(backend.commits()->count(), 4);
        QVERIFY(backend.error().isEmpty());
        // A wrong turn leaves the open one open.
        backend.openPath(dir.filePath("plain"));
        QTRY_VERIFY(!backend.error().isEmpty());
        QCOMPARE(backend.path(), sample.path);
        QCOMPARE(backend.commits()->count(), 4);
    }

    void backendStartsWhereItMakesSense() {
        QTemporaryDir dir;
        const Sample sample(dir.filePath("shop")), other(dir.filePath("other"));
        QVERIFY(QDir(dir.path()).mkpath("plain"));
        Repositories repositories(dir.filePath("recent.json"), dir.path());
        repositories.opened(other.path);
        FakePicker picker;

        Backend named(&repositories, &picker);
        named.start("../shop", dir.filePath("plain"));
        QTRY_COMPARE(named.path(), sample.path);
        repositories.opened(other.path);
        Backend around(&repositories, &picker);
        around.start({}, sample.path);
        QTRY_COMPARE(around.path(), sample.path);
        repositories.opened(other.path);
        Backend last(&repositories, &picker);
        last.start({}, dir.filePath("plain"));
        QTRY_COMPARE(last.path(), other.path);
        QVERIFY(last.error().isEmpty());
    }

    void backendOpensEveryKindOfRepository() {
        QTemporaryDir dir;
        const Sample sample(dir.filePath("shop"));
        Repositories repositories(dir.filePath("recent.json"), dir.path());
        FakePicker picker;
        Backend backend(&repositories, &picker);

        git(dir.path(), {"init", "empty"});
        backend.openPath(dir.filePath("empty"));
        QTRY_COMPARE(backend.name(), QString("empty"));
        QTRY_VERIFY(!backend.loading());
        QVERIFY2(backend.error().isEmpty(), qPrintable(backend.error()));
        QCOMPARE(backend.commits()->count(), 0);
        commitFile(dir.filePath("empty"), "a.txt", "a\n", "Begin");
        QTRY_COMPARE(backend.commits()->count(), 1);

        git(dir.path(), {"clone", "--bare", "shop", "shop.git"});
        backend.openPath(dir.filePath("shop.git"));
        QTRY_COMPARE(backend.name(), QString("shop.git"));
        QTRY_COMPARE(backend.commits()->count(), 4);

        // Remote branches, but not origin/HEAD, which is another name for one of them.
        git(dir.path(), {"clone", "shop", "copy"});
        backend.openPath(dir.filePath("copy"));
        QTRY_COMPARE(backend.name(), QString("copy"));
        QTRY_COMPARE(backend.branches().size(), 3);
        QCOMPARE(backend.branches()[1].toMap().value("kind").toString(), QString("remote"));

        // A worktree has its own HEAD, and shares the branches.
        git(sample.path, {"worktree", "add", dir.filePath("tree"), "feature/login"});
        backend.openPath(dir.filePath("tree"));
        QTRY_COMPARE(backend.name(), QString("tree"));
        QTRY_COMPARE(backend.commits()->count(), 4);
        QCOMPARE(backend.branches()[0].toMap().value("name").toString(), QString("feature/login"));
        commitFile(dir.filePath("tree"), "t.txt", "t\n", "In the tree");
        QTRY_COMPARE(backend.commits()->count(), 5);
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QColor("black"));
        QVERIFY(!theme.light());
        QCOMPARE(theme.radius(), 0);
    }

    void themeReadsThePalette() {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QVERIFY(write(dir.path() + "/theme/colors.toml", "mode = \"light\"\n"
                                                         "theme_type = \"dark\"\n"
                                                         "accent = \"#112233\"\n"
                                                         "bg = #fafafa # paper\n"
                                                         "foreground = '#202020'\n"
                                                         "color1 = \"#aa0000\"\n"));

        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QColor("#112233"));
        QCOMPARE(theme.accentForeground(), QColor("white"));
        QCOMPARE(theme.background(), QColor("#fafafa"));
        QCOMPARE(theme.foreground(), QColor("#202020"));
        QCOMPARE(theme.colors().value("red").value<QColor>(), QColor("#aa0000"));
        QVERIFY(theme.light());
    }

    void themeAsksHyprlandAgainOnlyWhenItReloads() {
        // The fake Hyprland lives outside the theme directory, whose changes
        // the Theme also follows.
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));

        // Once on start, and once more when the event socket connects.
        Theme theme(dir.path(), nullptr, command, events.fullServerName());
        QTRY_VERIFY(events.hasPendingConnections());
        QLocalSocket *hyprland = events.nextPendingConnection();
        QTRY_COMPARE(lines(hypr.filePath("calls")), 2);
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":10}"));
        QTest::qWait(300);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        // Events arrive in pieces; only a whole configreloaded line counts.
        hyprland->write("activewindow>>kitty,~\nconfigrel");
        hyprland->flush();
        QTest::qWait(100);
        QCOMPARE(lines(hypr.filePath("calls")), 2);
        hyprland->write("oaded>>\n");
        QTRY_COMPARE(theme.radius(), 10);
        QCOMPARE(lines(hypr.filePath("calls")), 3);
    }

    void themeReachesHyprlandOnceItListens() {
        QTemporaryDir dir, hypr;
        const QString command = fakeHyprctl(hypr.path());
        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":4}"));
        Theme theme(dir.path(), nullptr, command, hypr.filePath("events.sock"));
        QTRY_COMPARE(theme.radius(), 4);

        QVERIFY(write(hypr.filePath("response.json"), "{\"int\":8}"));
        QLocalServer events;
        QVERIFY(events.listen(hypr.filePath("events.sock")));
        QTRY_VERIFY_WITH_TIMEOUT(events.hasPendingConnections(), 5000);
        QTRY_COMPARE(theme.radius(), 8);
    }

    void translatorFallsBackToEnglish() {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void translatorFollowsTheLanguageFile() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "pt-BR\n"));
        QVERIFY(write(dir.path() + "/pt.json", R"({"Save": "Guardar", "Open": "Abrir"})"));
        QVERIFY(write(dir.path() + "/pt-BR.json", R"({"Save": "Salvar"})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("pt-BR"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Salvar"));
        QCOMPARE(translator.translate("Main", "Open"), QString("Abrir"));
        QVERIFY(translator.translate("Main", "Quit").isNull());
    }

    void translatorSeesAFirstPick() {
        // Before the first pick there is no ~/.config/omarchy to watch.
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/da.json", R"({"Save": "Gem"})"));
        Translator translator(dir.path() + "/omarchy/language", dir.path());
        QVERIFY(QDir(dir.path()).mkpath("omarchy"));
        QVERIFY(write(dir.path() + "/omarchy/language", "da\n"));
        QTRY_COMPARE(translator.translate("Main", "Save"), QString("Gem"));
    }

    void translatorPicksPluralForms() {
        QTemporaryDir dir;
        QVERIFY(write(dir.path() + "/language", "ru\n"));
        QVERIFY(write(dir.path() + "/en.json", R"({"%n clips": {"one": "%n clip", "other": "%n clips"},
                                                   "%n files": {"one": "%n file", "other": "%n files"}})"));
        QVERIFY(write(dir.path() + "/ru.json", R"({"%n clips": {"one": "%n клип", "few": "%n клипа", "many": "%n клипов", "other": "%n клипа"}})"));

        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 21), QString("%n клип"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 22), QString("%n клипа"));
        QCOMPARE(translator.translate("Main", "%n clips", nullptr, 25), QString("%n клипов"));
        // An untranslated counted string falls back to English, with English rules.
        QCOMPARE(translator.translate("Main", "%n files", nullptr, 21), QString("%n files"));
    }

    void englishCatalogListsEveryString() {
        // en.json is what translators work from: every text the sources
        // translate is in it, as itself or, when counted, as its English
        // plural forms, and nothing else is.
        const QString sources = QFileInfo(QFINDTESTDATA("../src/Main.qml")).absolutePath();
        QStringList problems;
        const QMap<QString, bool> used = translatables(sources, &problems);
        const QJsonObject english = readCatalog(sources + "/i18n/en.json");
        for (auto it = used.begin(); it != used.end(); ++it) {
            const QJsonValue value = english.value(it.key());
            if (value.isUndefined())
                problems << "missing from en.json: " + it.key();
            else if (it.value() && (value.toObject().keys() != QStringList{"one", "other"}
                                    || value.toObject().value("other").toString() != it.key()))
                problems << "counted, so needs its one and other forms: " + it.key();
            else if (!it.value() && value.toString() != it.key())
                problems << "should be itself: " + it.key();
        }
        for (const QString &key : english.keys())
            if (!used.contains(key))
                problems << "in en.json but no source translates it: " + key;
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void catalogsMatchTheEnglishOne() {
        // A catalog may lack a string (it shows in English meanwhile), but what
        // it has translates something in en.json, with the same placeholders,
        // and a counted string has every form its language uses.
        const QString folder = QFileInfo(QFINDTESTDATA("../src/i18n/en.json")).absolutePath();
        const QJsonObject english = readCatalog(folder + "/en.json");
        QStringList problems;
        for (const QFileInfo &file : QDir(folder).entryInfoList({"*.json"}, QDir::Files)) {
            const QString code = file.completeBaseName();
            const QJsonObject catalog = readCatalog(file.filePath());
            if (catalog.isEmpty())
                problems << code + ": not a JSON object, or empty";
            // Some languages reach a form only at a million ("many" in French).
            QSet<QString> categories{"other", Translator::pluralCategory(code, 1000000)};
            for (long long n = 0; n <= 1000; ++n)
                categories << Translator::pluralCategory(code, n);
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const QString where = code + ": " + it.key() + ": ";
                const QJsonValue source = english.value(it.key());
                if (source.isUndefined()) {
                    problems << where + "not in en.json";
                } else if (source.isString()) {
                    if (!it.value().isString() || it.value().toString().isEmpty())
                        problems << where + "needs a translation";
                    else if (placeholders(it.value().toString()) != placeholders(it.key()))
                        problems << where + "has other placeholders than the English";
                } else {
                    const QJsonObject forms = it.value().toObject();
                    const QStringList wanted = placeholders(source.toObject().value("other").toString());
                    for (const QString &category : categories)
                        if (forms.value(category).toString().isEmpty())
                            problems << where + "needs its " + category + " form";
                    // A form other than "other" may say its number in words.
                    for (auto form = forms.begin(); form != forms.end(); ++form) {
                        const QStringList has = placeholders(form.value().toString());
                        QStringList needed = wanted;
                        if (form.key() != "other")
                            needed.removeIf([&](const QString &p) { return p.endsWith('n') && !has.contains(p); });
                        if (has != needed)
                            problems << where + form.key() + " has other placeholders than the English";
                    }
                }
            }
        }
        QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
    }

    void windowShowsTheIdOfTheCommitClicked() {
        // A temp language and theme, so the test never depends on the desktop's.
        QTemporaryDir dir;
        const Sample sample(dir.filePath("home/shop"));
        const Sample other(dir.filePath("home/other"));
        Translator translator(dir.path() + "/language");
        QCoreApplication::installTranslator(&translator);
        Theme theme(dir.path());
        LaneColors laneColors(&theme);
        Repositories repositories(dir.filePath("recent.json"), dir.filePath("home"));
        FakePicker picker;
        Backend backend(&repositories, &picker);

        QQmlApplicationEngine engine;
        QStringList warnings;
        connect(&engine, &QQmlEngine::warnings, this, [&](const QList<QQmlError> &errors) {
            for (const auto &error : errors)
                warnings << error.toString();
        });
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("laneColors", &laneColors);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        window->requestActivate();
        QVERIFY(QTest::qWaitForWindowActive(window));
        auto find = [&](const QString &name) { return item(window->contentItem(), name); };
        auto click = [&](QQuickItem *target) {
            QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                              target->mapToScene(QPointF(target->width() / 2, target->height() / 2)).toPoint());
        };

        QCOMPARE(find("emptyMessage")->property("text").toString(), QString("Open a repository to see its commits"));

        // O lists the repositories there are; typing narrows it down, Enter opens.
        auto *chooser = window->findChild<QObject *>("chooser");
        QTest::keyClick(window, Qt::Key_O);
        QTRY_VERIFY(chooser->property("opened").toBool());
        QTRY_VERIFY(find("repository:shop") && find("repository:other"));
        for (const char key : {'s', 'h', 'o'})
            QTest::keyClick(window, key);
        QTRY_VERIFY(!find("repository:other"));
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_VERIFY(!chooser->property("visible").toBool());
        QTRY_VERIFY(find("commit:" + sample.login));
        QCOMPARE(find("repositoryName")->property("text").toString(), QString("shop"));

        // A click on a commit shows its id.
        QVERIFY(!find("details")->isVisible());
        click(find("commit:" + sample.login));
        QTRY_VERIFY(find("details")->isVisible());
        QCOMPARE(find("commitId")->property("text").toString(), sample.login);
        QTRY_COMPARE(find("message")->property("text").toString(), QString("Add login\n\nWith a form."));
        QTRY_COMPARE(find("fileCount")->property("text").toString(), QString("1 file changed"));

        // Copied with the button and with the key.
        QTRY_VERIFY(find("copy")->width() > 0);
        click(find("copy"));
        QCOMPARE(QGuiApplication::clipboard()->text(), sample.login);
        QTRY_COMPARE(find("copy")->property("text").toString(), QString("Copied"));
        QTest::keyClick(window, Qt::Key_Home);
        QCOMPARE(find("commitId")->property("text").toString(), sample.merge);
        QTest::keyClick(window, Qt::Key_C);
        QCOMPARE(QGuiApplication::clipboard()->text(), sample.merge);

        // To a parent, up and down, and away.
        QTRY_VERIFY(find("parent:" + sample.second));
        QTest::qWait(50);
        click(find("parent:" + sample.second));
        QTRY_COMPARE(find("commitId")->property("text").toString(), sample.second);
        QTest::keyClick(window, Qt::Key_End);
        QCOMPARE(find("commitId")->property("text").toString(), sample.first);
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!find("details")->isVisible());

        // One branch only, then all of them again.
        click(find("branch:refs/heads/feature/login"));
        QTRY_COMPARE(backend.commits()->count(), 2);
        QTest::keyClick(window, Qt::Key_A);
        QTRY_COMPARE(backend.commits()->count(), 4);
        QTest::keyClick(window, Qt::Key_Down, Qt::ShiftModifier);
        QCOMPARE(backend.shown(), QString("refs/heads/main"));

        // A path that leads nowhere is explained, and the dialog stays.
        QTest::keyClick(window, Qt::Key_O);
        QTRY_VERIFY(chooser->property("opened").toBool());
        for (const char key : {'/', 'n', 'o'})
            QTest::keyClick(window, key);
        QTest::keyClick(window, Qt::Key_Return);
        QTRY_COMPARE(find("repositoryError")->property("text").toString(), QString("There is no folder /no"));
        QVERIFY(chooser->property("opened").toBool());
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!chooser->property("visible").toBool());

        auto *help = window->findChild<QObject *>("help");
        QTest::keyClick(window, '?');
        QTRY_VERIFY(help->property("opened").toBool());
        // A Material popup animates out: `opened` drops at once, `visible` after.
        QTest::keyClick(window, Qt::Key_Escape);
        QTRY_VERIFY(!help->property("visible").toBool());

        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join('\n')));
        QCoreApplication::removeTranslator(&translator);
    }

    void windowKeepsItsPlaceWhenCommitsArrive() {
        QTemporaryDir dir;
        const QString folder = dir.filePath("long");
        QDir().mkpath(folder);
        git(folder, {"init"});
        for (int i = 0; i < 60; ++i)
            git(folder, {"commit", "--allow-empty", "-m", QString("Commit %1").arg(i)});
        Translator translator(dir.path() + "/language");
        Theme theme(dir.path());
        LaneColors laneColors(&theme);
        Repositories repositories(dir.filePath("recent.json"), dir.filePath("home"));
        FakePicker picker;
        Backend backend(&repositories, &picker);
        QQmlApplicationEngine engine;
        engine.rootContext()->setContextProperty("translator", &translator);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("laneColors", &laneColors);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl("qrc:/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *list = item(window->contentItem(), "commits");
        auto firstShown = [&] {
            int row = -1;
            QMetaObject::invokeMethod(list, "firstShown", Q_RETURN_ARG(int, row));
            return backend.commits()->hashAt(row);
        };

        backend.openPath(folder);
        QTRY_COMPARE(backend.commits()->count(), 60);
        QCOMPARE(firstShown(), backend.commits()->hashAt(0));
        // At the top, the new one shows.
        git(folder, {"commit", "--allow-empty", "-m", "New"});
        QTRY_COMPARE(backend.commits()->count(), 61);
        QTRY_COMPARE(firstShown(), backend.commits()->hashAt(0));

        QMetaObject::invokeMethod(list, "positionViewAtIndex", Q_ARG(int, 20), Q_ARG(int, 0));
        const QString reading = firstShown();
        QCOMPARE(reading, backend.commits()->hashAt(20));
        git(folder, {"commit", "--allow-empty", "-m", "Newer"});
        QTRY_COMPARE(backend.commits()->count(), 62);
        QTRY_COMPARE(firstShown(), reading);

        // A long message and many files open at the first line of the message...
        for (int i = 0; i < 60; ++i)
            QVERIFY(write(folder + QString("/file%1.txt").arg(i), "text\n"));
        const QString large = commitFile(folder, "last.txt", "text\n", "Large\n\n" + QString("A line.\n").repeated(12));
        QTRY_COMPARE(backend.commits()->count(), 63);
        backend.select(large);
        QTRY_VERIFY(backend.details().value("ready").toBool());
        auto *files = item(window->contentItem(), "files");
        auto scrolled = [&] { return files->property("contentY").toReal() - files->property("originY").toReal(); };
        QTest::qWait(100);
        QCOMPARE(scrolled(), 0.0);
        auto *message = item(window->contentItem(), "message");
        QVERIFY(message->height() > 150);
        QVERIFY(message->mapToItem(files, QPointF(0, 0)).y() >= 0);

        // ...and for someone further down, the files stay where they are on
        // screen when a commit arrives, though this one loses its branch label.
        files->setProperty("contentY", files->property("contentY").toReal() + 300);
        QTest::qWait(50);
        QCOMPARE(scrolled(), 300.0);
        const qreal place = files->property("contentY").toReal();
        git(folder, {"commit", "--allow-empty", "-m", "Newest"});
        QTRY_COMPARE(backend.commits()->count(), 64);
        QTest::qWait(100);
        QVERIFY(backend.details().value("refs").toList().isEmpty());
        QCOMPARE(files->property("contentY").toReal(), place);
    }
};

QTEST_MAIN(GittreeTests)
#include "gittree_tests.moc"
