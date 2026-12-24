#pragma once

#include <QList>

#include "git.h"

// A line of the graph in one row: the lane it is in and its color's number.
struct Line {
    int lane = 0, color = 0;
    bool operator==(const Line &other) const { return lane == other.lane && color == other.color; }
};

// What one row of the graph draws. The commit sits in the middle of its lane:
// lines from children come in from above, lines to parents go out below, and
// the others pass by.
struct GraphRow {
    Line commit;
    bool merge = false;
    QList<Line> above, below, passing;
};

struct Graph {
    QList<GraphRow> rows;
    int lanes = 0; // The most used by any row.
};

// Lays out commits listed children first. A line keeps its lane from the child
// to the parent, so it runs straight and only bends where branches meet.
Graph layoutGraph(const QList<Commit> &commits);
