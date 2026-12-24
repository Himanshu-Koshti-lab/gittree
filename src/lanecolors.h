#pragma once

#include <QColor>
#include <QObject>
#include <QVariantList>

#include "theme.h"

// The colors the graph's lines take in turn. They come from the theme, but
// many themes have two that look alike, or one that sinks into the background,
// and lines side by side must be told apart. Those are left out and other hues
// fill in.
class LaneColors : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList colors READ colors NOTIFY changed)

public:
    static constexpr int count = 7;

    explicit LaneColors(Theme *theme, QObject *parent = nullptr);

    QVariantList colors() const { return m_colors; }

    static QList<QColor> pick(const QList<QColor> &candidates, const QColor &background);
    // How different two colors look: about 0.02 is just noticeable.
    static double difference(const QColor &a, const QColor &b);

signals:
    void changed();

private:
    void refresh();

    Theme *m_theme;
    QVariantList m_colors;
};
