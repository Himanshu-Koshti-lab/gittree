#pragma once

#include <QColor>
#include <QPointer>
#include <QQuickPaintedItem>
#include <QVariantList>

#include "commitmodel.h"

// Draws one row's part of the graph. Rows stacked without a gap make the lines
// run on from one to the next.
class GraphCell : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(CommitModel *commits READ commits WRITE setCommits NOTIFY changed)
    Q_PROPERTY(int row READ row WRITE setRow NOTIFY changed)
    Q_PROPERTY(qreal laneWidth READ laneWidth WRITE setLaneWidth NOTIFY changed)
    Q_PROPERTY(QVariantList colors READ colors WRITE setColors NOTIFY changed)
    Q_PROPERTY(QColor background READ background WRITE setBackground NOTIFY changed)
    Q_PROPERTY(bool mirrored READ mirrored WRITE setMirrored NOTIFY changed)

public:
    explicit GraphCell(QQuickItem *parent = nullptr);

    // Makes GraphCell available to QML as `import Gittree`.
    static void registerType();

    CommitModel *commits() const { return m_commits; }
    void setCommits(CommitModel *commits) { set(m_commits, QPointer<CommitModel>(commits)); }
    int row() const { return m_row; }
    void setRow(int row) { set(m_row, row); }
    qreal laneWidth() const { return m_laneWidth; }
    void setLaneWidth(qreal width) { set(m_laneWidth, width); }
    QVariantList colors() const { return m_colors; }
    void setColors(const QVariantList &colors) { set(m_colors, colors); }
    // What is behind the row, for the gap around a commit's dot.
    QColor background() const { return m_background; }
    void setBackground(const QColor &background) { set(m_background, background); }
    // Right to left: the first lane is the rightmost.
    bool mirrored() const { return m_mirrored; }
    void setMirrored(bool mirrored) { set(m_mirrored, mirrored); }

    void paint(QPainter *painter) override;

signals:
    void changed();

private:
    template <typename T> void set(T &member, const T &value) {
        if (member == value)
            return;
        member = value;
        emit changed();
        update();
    }

    QPointer<CommitModel> m_commits;
    int m_row = -1;
    qreal m_laneWidth = 14;
    QVariantList m_colors;
    QColor m_background;
    bool m_mirrored = false;
};
