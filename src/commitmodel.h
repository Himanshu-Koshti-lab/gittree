#pragma once

#include <QAbstractListModel>
#include <QHash>
#include <QVariantList>

#include "git.h"
#include "graph.h"

// The commits shown, newest first, each with its row of the graph and the
// branches and tags that point at it.
class CommitModel : public QAbstractListModel {
    Q_OBJECT
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(int lanes READ lanes NOTIFY changed)

public:
    enum Role { Hash = Qt::UserRole, Subject, Author, Time, Refs, Head };

    explicit CommitModel(QObject *parent = nullptr) : QAbstractListModel(parent) {}

    int rowCount(const QModelIndex &parent = {}) const override { return parent.isValid() ? 0 : count(); }
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void set(const QList<Commit> &commits, const QList<Ref> &refs, const QString &head);

    int count() const { return int(m_commits.size()); }
    int lanes() const { return m_graph.lanes; }
    const Commit *commit(const QString &hash) const;
    const GraphRow *graphRow(int row) const;
    bool isHead(int row) const { return row >= 0 && row < count() && m_commits[row].hash == m_head; }
    // The labels on a commit: { name, kind, current }, the checked out branch first.
    QVariantList refs(const QString &hash) const { return m_refs.value(hash); }

    // Where a commit is in the list, or -1, and which one is at a place in it.
    Q_INVOKABLE int rowOf(const QString &hash) const { return m_rows.value(hash, -1); }
    Q_INVOKABLE QString hashAt(int row) const { return row >= 0 && row < count() ? m_commits[row].hash : QString(); }

signals:
    void changed();

private:
    QList<Commit> m_commits;
    Graph m_graph;
    QHash<QString, int> m_rows;
    QHash<QString, QVariantList> m_refs;
    QString m_head;
};
