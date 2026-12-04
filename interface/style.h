/* Couleurs et éléments graphiques communs du tableau de bord. */
#ifndef STYLE_H
#define STYLE_H

#include <QColor>
#include <QFont>
#include <QFontMetricsF>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QRadialGradient>
#include <QRectF>
#include <QString>
#include <QTransform>
#include <QVector>
#include <QtMath>
#include <cmath>

namespace Style {

inline const QColor texte(226, 232, 240);
inline const QColor texteDiscret(148, 163, 184);
inline const QColor cyan(34, 211, 238);
inline const QColor violet(139, 92, 246);
inline const QColor vert(52, 211, 153);
inline const QColor orange(245, 158, 11);
inline const QColor rouge(244, 63, 94);

/* Mélange de deux couleurs (t entre 0 et 1). */
inline QColor melange(const QColor &a, const QColor &b, double t)
{
    t = qBound(0.0, t, 1.0);
    return QColor::fromRgbF(a.redF() + (b.redF() - a.redF()) * t,
                            a.greenF() + (b.greenF() - a.greenF()) * t,
                            a.blueF() + (b.blueF() - a.blueF()) * t);
}

/* Même couleur avec une autre transparence (0 à 255). */
inline QColor alpha(const QColor &c, int a)
{
    QColor r = c;
    r.setAlpha(qBound(0, a, 255));
    return r;
}

/* Police avec taille en pixels, graisse et espacement des lettres. */
inline QFont police(const QFont &base, double taillePx, int graisse = QFont::Normal,
                    double espacement = 0.0)
{
    QFont f = base;
    f.setPixelSize(qMax(8, int(taillePx)));
    f.setWeight(QFont::Weight(graisse));
    if (espacement != 0.0)
        f.setLetterSpacing(QFont::AbsoluteSpacing, espacement);
    return f;
}

/* Texte centré sur un point. */
inline void texteCentre(QPainter &p, const QPointF &c, const QString &t)
{
    p.drawText(QRectF(c.x() - 2000, c.y() - 500, 4000, 1000), Qt::AlignCenter, t);
}

/* Point sur un cercle (angle en degrés, sens trigonométrique, 0° = droite). */
inline QPointF surCercle(const QPointF &c, double r, double angle)
{
    const double a = qDegreesToRadians(angle);
    return QPointF(c.x() + r * std::cos(a), c.y() - r * std::sin(a));
}

/* Disque sombre derrière une jauge : garantit la lisibilité au-dessus
 * du décor, avec un bord qui se fond dans le fond. */
inline void disque(QPainter &p, const QPointF &c, double rayon)
{
    QRadialGradient g(c, rayon);
    g.setColorAt(0.0, QColor(5, 8, 16, 240));
    g.setColorAt(0.75, QColor(5, 8, 16, 215));
    g.setColorAt(1.0, QColor(5, 8, 16, 0));
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(c, rayon, rayon);
    p.restore();
}

/* Contour à coins coupés (haut-gauche et bas-droite), style cockpit. */
inline QPainterPath formeChanfrein(const QRectF &r, double c)
{
    c = qMin(c, qMin(r.width(), r.height()) * 0.3);
    QPainterPath f;
    f.moveTo(r.left() + c, r.top());
    f.lineTo(r.right(), r.top());
    f.lineTo(r.right(), r.bottom() - c);
    f.lineTo(r.right() - c, r.bottom());
    f.lineTo(r.left(), r.bottom());
    f.lineTo(r.left(), r.top() + c);
    f.closeSubpath();
    return f;
}

/* Panneau futuriste : verre sombre à coins coupés, bordure lumineuse en
 * dégradé cyan -> violet, reflet en haut, arêtes vives sur les coupes. */
inline void panneau(QPainter &p, const QRectF &r, double rayon = 18.0)
{
    p.save();
    const QRectF b = r.adjusted(0.5, 0.5, -0.5, -0.5);
    const double c = rayon;
    const QPainterPath forme = formeChanfrein(b, c);

    QLinearGradient fond(b.topLeft(), b.bottomRight());
    fond.setColorAt(0.0, QColor(10, 18, 36, 215));
    fond.setColorAt(1.0, QColor(6, 9, 20, 205));
    p.setPen(Qt::NoPen);
    p.setBrush(fond);
    p.drawPath(forme);

    QLinearGradient bord(b.topLeft(), b.bottomRight());
    bord.setColorAt(0.0, QColor(34, 211, 238, 150));
    bord.setColorAt(0.45, QColor(34, 211, 238, 28));
    bord.setColorAt(0.75, QColor(139, 92, 246, 28));
    bord.setColorAt(1.0, QColor(139, 92, 246, 130));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QBrush(bord), 1.2));
    p.drawPath(forme);

    /* Reflet lumineux sur le bord haut */
    QLinearGradient reflet(QPointF(b.left() + c, 0), QPointF(b.right(), 0));
    reflet.setColorAt(0.0, QColor(34, 211, 238, 140));
    reflet.setColorAt(0.6, QColor(34, 211, 238, 0));
    p.setPen(QPen(QBrush(reflet), 1.6));
    p.drawLine(QPointF(b.left() + c, b.top()), QPointF(b.left() + c + b.width() * 0.5, b.top()));

    /* Arêtes vives sur les deux coins coupés */
    const double cc = qMin(c, qMin(b.width(), b.height()) * 0.3);
    p.setPen(QPen(QColor(34, 211, 238, 230), 2.4, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(b.left(), b.top() + cc), QPointF(b.left() + cc, b.top()));
    p.setPen(QPen(QColor(139, 92, 246, 210), 2.4, Qt::SolidLine, Qt::FlatCap));
    p.drawLine(QPointF(b.right() - cc, b.bottom()), QPointF(b.right(), b.bottom() - cc));
    /* petits repères */
    p.setPen(QPen(QColor(34, 211, 238, 160), 1.0));
    p.drawLine(QPointF(b.right() - 22, b.top() + 5), QPointF(b.right() - 6, b.top() + 5));
    p.drawLine(QPointF(b.left() + 6, b.bottom() - 5), QPointF(b.left() + 22, b.bottom() - 5));
    p.restore();
}

/* Titre de panneau en petites capitales espacées. */
inline void titrePanneau(QPainter &p, const QRectF &r, const QString &titre, int taille)
{
    p.save();
    p.setFont(police(p.font(), taille, QFont::Bold, 2.0));
    p.setPen(texteDiscret);
    p.drawText(r, Qt::AlignLeft | Qt::AlignVCenter, titre.toUpper());
    p.restore();
}

/* Pastille arrondie avec texte (ex. « 2524 tr/min »). */
inline void pastille(QPainter &p, const QPointF &centre, const QString &t,
                     const QColor &couleur, double taille)
{
    p.save();
    const QFont f = police(p.font(), taille, QFont::Bold);
    p.setFont(f);
    const double l = QFontMetricsF(f).horizontalAdvance(t) + taille * 2.2;
    const double h = taille * 1.9;
    const QRectF r(centre.x() - l / 2, centre.y() - h / 2, l, h);
    p.setPen(QPen(alpha(couleur, 120), 1.0));
    p.setBrush(alpha(couleur, 32));
    p.drawRoundedRect(r, h / 2, h / 2);
    p.setPen(texte);
    p.drawText(r, Qt::AlignCenter, t);
    p.restore();
}


/* Titre « néon holographique » : lettres creuses au contour lumineux
 * animé (cyan -> violet), remplissage sombre strié de lignes de balayage,
 * halo, reflet au sol, glitch et lettre qui vacille de temps en temps,
 * crochets de visée autour. t = temps en secondes. */
inline void titreHolo(QPainter &p, const QRectF &zone, const QString &texte, const QFont &f,
                      double t, bool centre, double apparition = 1.0)
{
    if (apparition <= 0.0)
        return;
    /* contours des lettres (gardés en cache) */
    struct Cache { QString texte; int taille = -1; QVector<QPainterPath> lettres; QPainterPath tout; };
    static Cache caches[4];
    int ic = 0;
    while (ic < 4 && caches[ic].taille >= 0
           && !(caches[ic].texte == texte && caches[ic].taille == f.pixelSize()))
        ic++;
    if (ic == 4)
        ic = 0;
    QVector<QPainterPath> &lettres = caches[ic].lettres;
    QPainterPath &tout = caches[ic].tout;
    if (caches[ic].texte != texte || caches[ic].taille != f.pixelSize()) {
        caches[ic].texte = texte;
        caches[ic].taille = f.pixelSize();
        lettres.clear();
        tout = QPainterPath();
        const QFontMetricsF fm(f);
        for (int i = 0; i < texte.size(); i++) {
            QPainterPath l;
            l.addText(fm.horizontalAdvance(texte.left(i)), 0, f, QString(texte[i]));
            lettres.append(l);
            tout.addPath(l);
        }
    }
    const QRectF b0 = tout.boundingRect();
    const double dx = (centre ? zone.center().x() - b0.width() / 2.0 : zone.left()) - b0.left();
    const double dy = zone.center().y() - b0.center().y();
    const QRectF b = b0.translated(dx, dy);
    const double h = b.height();

    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setOpacity(p.opacity() * apparition);
    p.translate(dx, dy);

    /* glitch : de temps en temps, tout le titre tremble */
    const double g1 = std::sin(t * 1.7) * std::sin(t * 2.9);
    const bool glitch = g1 > 0.90;
    const double tremble = glitch ? std::sin(t * 90.0) * h * 0.04 : 0.0;

    /* 1. reflet au sol, inversé et estompé */
    {
        p.save();
        QTransform miroir;
        miroir.translate(0, 2.0 * b0.bottom() + h * 0.06);
        miroir.scale(1.0, -1.0);
        p.setTransform(miroir, true);
        QLinearGradient fondu(QPointF(0, b0.bottom()), QPointF(0, b0.bottom() - h * 0.6));
        fondu.setColorAt(0.0, QColor(34, 211, 238, 55));
        fondu.setColorAt(1.0, QColor(139, 92, 246, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(fondu);
        p.drawPath(tout);
        p.restore();
    }

    /* 2. halo : plusieurs contours larges et transparents */
    QLinearGradient neon(QPointF(b0.left(), 0), QPointF(b0.right(), 0));
    neon.setColorAt(0.0, QColor(34, 211, 238));
    neon.setColorAt(0.5, QColor(120, 160, 255));
    neon.setColorAt(1.0, QColor(139, 92, 246));
    p.setBrush(Qt::NoBrush);
    for (int i = 3; i >= 1; i--) {
        QColor c1(34, 211, 238, 22), c2(139, 92, 246, 22);
        QLinearGradient gh(QPointF(b0.left(), 0), QPointF(b0.right(), 0));
        gh.setColorAt(0.0, c1);
        gh.setColorAt(1.0, c2);
        p.setPen(QPen(QBrush(gh), h * 0.035 * i, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.drawPath(tout);
    }

    /* 3. aberration chromatique (rouge / cyan) */
    p.save();
    p.setCompositionMode(QPainter::CompositionMode_Plus);
    const double ab = (glitch ? 0.07 : 0.018) * h;
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 40, 120, 60));
    p.drawPath(tout.translated(-ab + tremble, 0));
    p.setBrush(QColor(34, 211, 238, 60));
    p.drawPath(tout.translated(ab + tremble, 0));
    p.restore();

    /* 4. lettres : remplissage sombre + stries, l'une vacille parfois */
    const int vacille = (std::fmod(t, 4.0) < 0.35) ? int(std::fmod(std::floor(t / 4.0) * 3.0, lettres.size())) : -1;
    for (int i = 0; i < lettres.size(); i++) {
        const QPainterPath &l = lettres[i];
        const double on = (i == vacille) ? (std::sin(t * 70.0) > 0 ? 0.25 : 1.0) : 1.0;
        p.save();
        p.setOpacity(p.opacity() * on);
        QLinearGradient remplir(QPointF(0, b0.top()), QPointF(0, b0.bottom()));
        remplir.setColorAt(0.0, QColor(150, 235, 255, 150));
        remplir.setColorAt(0.45, QColor(40, 90, 180, 90));
        remplir.setColorAt(1.0, QColor(20, 20, 70, 140));
        p.setPen(Qt::NoPen);
        p.setBrush(remplir);
        p.drawPath(l.translated(tremble, 0));
        /* stries horizontales à l'intérieur */
        p.setClipPath(l.translated(tremble, 0));
        p.setPen(QPen(QColor(200, 245, 255, 55), 1.0));
        for (double y = b0.top(); y < b0.bottom(); y += 4.0)
            p.drawLine(QPointF(b0.left(), y), QPointF(b0.right(), y));
        p.restore();
    }

    /* 5. contour net, avec une lumière qui le parcourt */
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QBrush(neon), qMax(1.2, h * 0.012)));
    p.drawPath(tout.translated(tremble, 0));
    {
        const double x = b0.left() - b0.width() * 0.3 + std::fmod(t / 3.5, 1.0) * b0.width() * 1.6;
        QLinearGradient eclat(QPointF(x - b0.width() * 0.12, 0), QPointF(x + b0.width() * 0.12, 0));
        eclat.setColorAt(0.0, QColor(255, 255, 255, 0));
        eclat.setColorAt(0.5, QColor(255, 255, 255, 240));
        eclat.setColorAt(1.0, QColor(255, 255, 255, 0));
        p.setPen(QPen(QBrush(eclat), qMax(1.6, h * 0.018)));
        p.drawPath(tout.translated(tremble, 0));
    }

    /* 6. tranche décalée pendant le glitch */
    if (glitch) {
        p.save();
        const double ty = b0.top() + h * (0.2 + 0.6 * std::fabs(std::sin(t * 23.0)));
        p.setClipRect(QRectF(b0.left() - h, ty, b0.width() + 2 * h, h * 0.12));
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(200, 250, 255, 200));
        p.drawPath(tout.translated(h * 0.12, 0));
        p.restore();
    }

    /* 7. crochets de visée et petites mentions */
    {
        const QRectF c = b0.adjusted(-h * 0.18, -h * 0.16, h * 0.18, h * 0.16);
        const double l = h * 0.16;
        p.setPen(QPen(QColor(34, 211, 238, 200), 1.6, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(c.topLeft(), c.topLeft() + QPointF(l, 0));
        p.drawLine(c.topLeft(), c.topLeft() + QPointF(0, l));
        p.setPen(QPen(QColor(139, 92, 246, 200), 1.6, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(c.bottomRight(), c.bottomRight() - QPointF(l, 0));
        p.drawLine(c.bottomRight(), c.bottomRight() - QPointF(0, l));
        QFont fp = f;
        fp.setPixelSize(qMax(9, int(h * 0.11)));
        fp.setWeight(QFont::Bold);
        fp.setLetterSpacing(QFont::AbsoluteSpacing, h * 0.025);
        p.setFont(fp);
        p.setPen(QColor(34, 211, 238, 190));
        p.drawText(QRectF(c.right() - h * 3, c.top() - h * 0.02, h * 3 - l - 8, h * 0.14),
                   Qt::AlignRight | Qt::AlignVCenter, QString("N°08 · EV"));
        p.setPen(QColor(139, 92, 246, 190));
        p.drawText(QRectF(c.left() + l + 8, c.bottom() - h * 0.12, h * 4, h * 0.14),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QString("SYS.%1 // HOLO-LINK").arg(int(std::fmod(t * 7.0, 1000.0)), 3, 10, QChar('0')));
    }
    p.restore();
}

} // namespace Style

#endif // STYLE_H
