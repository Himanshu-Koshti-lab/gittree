#include "graph.h"

namespace {

// A lane in use is waiting for the commit at the other end of its line.
struct Lane {
    QString waitingFor;
    int color = 0;
};

int freeLane(QList<Lane> &lanes, int from) {
    for (int i = from; i < lanes.size(); ++i)
        if (lanes[i].waitingFor.isEmpty())
            return i;
    while (lanes.size() <= from)
        lanes.append(Lane());
    if (lanes[from].waitingFor.isEmpty())
        return from;
    lanes.append(Lane());
    return int(lanes.size()) - 1;
}

} // namespace

Graph layoutGraph(const QList<Commit> &commits) {
    Graph graph;
    graph.rows.reserve(commits.size());
    QList<Lane> lanes;
    int nextColor = 0;

    for (const Commit &commit : commits) {
        GraphRow row;
        row.merge = commit.parents.size() > 1;
        for (int i = 0; i < lanes.size(); ++i) {
            if (lanes[i].waitingFor.isEmpty())
                continue;
            (lanes[i].waitingFor == commit.hash ? row.above : row.passing) << Line{i, lanes[i].color};
        }
        if (row.above.isEmpty()) // The tip of a branch starts a line of its own.
            row.commit = {freeLane(lanes, 0), nextColor++};
        else
            row.commit = row.above.first();
        for (const Line &line : std::as_const(row.above))
            lanes[line.lane].waitingFor.clear();

        for (int p = 0; p < commit.parents.size(); ++p) {
            const QString &parent = commit.parents[p];
            Line line = row.commit;
            if (p > 0) {
                // Joins a line already on its way to that parent, if there is one.
                int lane = 0;
                while (lane < lanes.size() && lanes[lane].waitingFor != parent)
                    ++lane;
                if (lane < lanes.size())
                    line = {lane, lanes[lane].color};
                else
                    line = {freeLane(lanes, row.commit.lane + 1), nextColor++};
            }
            lanes[line.lane] = {parent, line.color};
            if (!row.below.contains(line))
                row.below << line;
        }

        graph.lanes = std::max(graph.lanes, int(lanes.size()));
        while (!lanes.isEmpty() && lanes.last().waitingFor.isEmpty())
            lanes.removeLast();
        graph.rows << row;
    }
    return graph;
}
