#include "graphcell.h"

#include <QPainter>
#include <QPainterPath>
#include <QQmlEngine>

GraphCell::GraphCell(QQuickItem *parent) : QQuickPaintedItem(parent) {
    setAntialiasing(true);
}

void GraphCell::registerType() {
    qmlRegisterType<GraphCell>("Gittree", 1, 0, "GraphCell");
    qmlRegisterUncreatableType<CommitModel>("Gittree", 1, 0, "CommitModel", "The backend has the one there is");
}

void GraphCell::paint(QPainter *painter) {
    const GraphRow *row = m_commits ? m_commits->graphRow(m_row) : nullptr;
    if (!row || m_colors.isEmpty())
        return;
    if (m_mirrored) {
        painter->translate(width(), 0);
        painter->scale(-1, 1);
    }

    const qreal middle = height() / 2;
    // Lanes that don't fit share the last place, so a commit always shows.
    auto x = [this](int lane) { return std::min((lane + 0.5) * m_laneWidth, width() - m_laneWidth / 2); };
    auto color = [this](int number) { return m_colors[number % m_colors.size()].value<QColor>(); };
    auto stroke = [&](const QPainterPath &path, int number) {
        painter->setBrush(Qt::NoBrush);
        painter->setPen(QPen(color(number), 2, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin));
        painter->drawPath(path);
    };

    for (const Line &line : row->passing) {
        QPainterPath path(QPointF(x(line.lane), 0));
        path.lineTo(x(line.lane), height());
        stroke(path, line.color);
    }
    // Straight along the lane, then round the corner to the commit.
    const qreal center = x(row->commit.lane);
    auto connect = [&](const Line &line, qreal edge) {
        const qreal from = x(line.lane), away = edge < middle ? -1 : 1;
        QPainterPath path(QPointF(from, edge));
        if (qFuzzyCompare(from, center)) {
            path.lineTo(center, middle);
        } else {
            const qreal side = from > center ? 1 : -1;
            const qreal bend = std::min({middle, std::abs(from - center), qreal(10)});
            path.lineTo(from, middle + away * bend);
            path.quadTo(from, middle, from - side * bend, middle);
            path.lineTo(center, middle);
        }
        stroke(path, line.color);
    };
    for (const Line &line : row->above)
        connect(line, 0);
    for (const Line &line : row->below)
        connect(line, height());

    // A merge is hollow, and what is checked out has a ring around it.
    const qreal radius = std::min(row->merge ? 3.5 : 4.5, m_laneWidth / 2);
    const QPointF at(center, middle);
    painter->setPen(Qt::NoPen);
    painter->setBrush(m_background);
    painter->drawEllipse(at, radius + 2, radius + 2);
    if (row->merge) {
        painter->setPen(QPen(color(row->commit.color), 2));
        painter->drawEllipse(at, radius, radius);
    } else {
        painter->setBrush(color(row->commit.color));
        painter->drawEllipse(at, radius, radius);
    }
    if (m_commits->isHead(m_row)) {
        painter->setPen(QPen(color(row->commit.color), 1.5));
        painter->setBrush(Qt::NoBrush);
        painter->drawEllipse(at, radius + 3, radius + 3);
    }
}
