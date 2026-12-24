#include "commitmodel.h"

QVariant CommitModel::data(const QModelIndex &index, int role) const {
    if (!checkIndex(index, CheckIndexOption::IndexIsValid))
        return {};
    const Commit &commit = m_commits[index.row()];
    switch (role) {
    case Hash: return commit.hash;
    case Subject: return commit.subject;
    case Author: return commit.author;
    case Time: return commit.time * 1000.0; // JavaScript's Date counts milliseconds.
    case Refs: return m_refs.value(commit.hash);
    case Head: return commit.hash == m_head;
    }
    return {};
}

QHash<int, QByteArray> CommitModel::roleNames() const {
    return {{Hash, "hash"}, {Subject, "subject"}, {Author, "author"}, {Time, "time"}, {Refs, "refs"}, {Head, "head"}};
}

void CommitModel::set(const QList<Commit> &commits, const QList<Ref> &refs, const QString &head) {
    beginResetModel();
    m_commits = commits;
    m_graph = layoutGraph(commits);
    m_head = head;
    m_rows.clear();
    for (int i = 0; i < m_commits.size(); ++i)
        m_rows.insert(m_commits[i].hash, i);
    m_refs.clear();
    for (const Ref &ref : refs) {
        static const char *const kinds[] = {"branch", "remote", "tag"};
        QVariantList &labels = m_refs[ref.commit];
        const QVariantMap label{{"name", ref.name}, {"kind", kinds[ref.kind]}, {"current", ref.current}};
        if (ref.current)
            labels.prepend(label);
        else
            labels.append(label);
    }
    endResetModel();
    emit changed();
}

const Commit *CommitModel::commit(const QString &hash) const {
    const int row = rowOf(hash);
    return row < 0 ? nullptr : &m_commits[row];
}

const GraphRow *CommitModel::graphRow(int row) const {
    return row < 0 || row >= m_graph.rows.size() ? nullptr : &m_graph.rows[row];
}
