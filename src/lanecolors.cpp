#include "lanecolors.h"

#include <array>
#include <cmath>

namespace {

// OKLab, where distance follows what the eye sees.
std::array<double, 3> lab(const QColor &color) {
    auto linear = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    const double r = linear(color.redF()), g = linear(color.greenF()), b = linear(color.blueF());
    const double l = std::cbrt(.4122214708 * r + .5363325363 * g + .0514459929 * b);
    const double m = std::cbrt(.2119034982 * r + .6806995451 * g + .1073969566 * b);
    const double s = std::cbrt(.0883024619 * r + .2817188376 * g + .6299787005 * b);
    return {.2104542553 * l + .7936177850 * m - .0040720468 * s,
            1.9779984951 * l - 2.4285922050 * m + .4505937099 * s,
            .0259040371 * l + .7827717662 * m - .8086757660 * s};
}

} // namespace

LaneColors::LaneColors(Theme *theme, QObject *parent) : QObject(parent), m_theme(theme) {
    connect(theme, &Theme::changed, this, &LaneColors::refresh);
    refresh();
}

double LaneColors::difference(const QColor &a, const QColor &b) {
    const auto x = lab(a), y = lab(b);
    return std::hypot(x[0] - y[0], x[1] - y[1], x[2] - y[2]);
}

QList<QColor> LaneColors::pick(const QList<QColor> &candidates, const QColor &background) {
    QList<QColor> picked;
    auto consider = [&](const QColor &color, double apart) {
        if (picked.size() >= count || !color.isValid())
            return;
        if (std::abs(lab(color)[0] - lab(background)[0]) < 0.22)
            return;
        for (const QColor &other : std::as_const(picked))
            if (difference(color, other) < apart)
                return;
        picked << color;
    };
    for (const QColor &color : candidates)
        consider(color, 0.1);
    // Each round settles for hues a little closer to the ones there are.
    const double lightness = lab(background)[0] > 0.6 ? 0.4 : 0.65;
    for (double apart = 0.1; picked.size() < count && apart > 0; apart -= 0.02)
        for (int hue : {210, 130, 30, 280, 180, 350, 55, 95, 245, 315})
            consider(QColor::fromHslF(hue / 360.0, 0.55, lightness), apart);
    return picked;
}

void LaneColors::refresh() {
    const QVariantMap theme = m_theme->colors();
    QList<QColor> candidates{m_theme->accent()};
    for (const char *name : {"green", "magenta", "orange", "cyan", "yellow", "red", "blue"}) {
        // The bright ones stand out from a dark background; on a light one the plain do.
        const QColor bright = theme.value(QString("bright_") + name).value<QColor>();
        const QColor plain = theme.value(name).value<QColor>();
        candidates << (!m_theme->light() && bright.isValid() ? bright : plain);
    }
    QVariantList colors;
    for (const QColor &color : pick(candidates, m_theme->background()))
        colors << color;
    if (colors == m_colors)
        return;
    m_colors = colors;
    emit changed();
}
