#include "voyant.h"
#include "style.h"

#include <QFontMetrics>
#include <QPainter>
#include <QPaintEvent>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>

Voyant::Voyant(QWidget *parent) : QWidget(parent), couleur(Style::texteDiscret)
{
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void Voyant::setEtat(const QString &t, const QColor &c, bool p)
{
    if (t == texte && c == couleur && p == pulsation)
        return;
    texte = t;
    couleur = c;
    pulsation = p;
    updateGeometry();
    update();
}

void Voyant::flash()
{
    eclat = 1.0;
}

void Voyant::tick()
{
    if (!pulsation && eclat <= 0.0)
        return;
    phase += 0.06;
    eclat = std::max(0.0, eclat - 0.05);
    update();
}

QSize Voyant::sizeHint() const
{
    QFont f = font();
    f.setPixelSize(13);
    f.setBold(true);
    return QSize(QFontMetrics(f).horizontalAdvance(texte) + 54, 36);
}

void Voyant::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
    p.setPen(QPen(Style::alpha(couleur, 110), 1.0));
    p.setBrush(Style::alpha(couleur, 28));
    p.drawRoundedRect(r, r.height() / 2, r.height() / 2);

    /* Point lumineux : pulsation douce + éclair à chaque message */
    const QPointF c(r.left() + 20, r.center().y());
    const double respiration = pulsation ? (0.5 + 0.5 * std::sin(phase)) : 0.0;
    const double rayonHalo = 6.0 + 6.0 * std::max(respiration, eclat);
    QRadialGradient halo(c, rayonHalo);
    halo.setColorAt(0.0, Style::alpha(couleur, 200));
    halo.setColorAt(1.0, Style::alpha(couleur, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(halo);
    p.drawEllipse(c, rayonHalo, rayonHalo);
    p.setBrush(eclat > 0.5 ? QColor(Qt::white) : couleur);
    p.drawEllipse(c, 4.5, 4.5);

    QFont f = font();
    f.setPixelSize(13);
    f.setBold(true);
    p.setFont(f);
    p.setPen(Style::texte);
    p.drawText(r.adjusted(36, 0, -14, 0), Qt::AlignLeft | Qt::AlignVCenter, texte);
}
