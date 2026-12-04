#include "graphique.h"
#include "style.h"

#include <QDateTime>
#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>

static const qint64 FENETRE_MS = 60000;   /* 1 minute affichée */

Graphique::Graphique(const QString &titre, const QString &unite,
                     const QColor &couleur, QWidget *parent)
    : QWidget(parent), titre(titre), unite(unite), couleur(couleur)
{
}

void Graphique::ajouter(double valeur)
{
    const qint64 maintenant = QDateTime::currentMSecsSinceEpoch();
    points.append(Point{maintenant, valeur});
    while (points.size() > 2 && points[1].t < maintenant - FENETRE_MS)
        points.removeFirst();
    update();
}

/* Arrondit une borne d'axe à une valeur « ronde ». */
static double arrondiHaut(double v)
{
    if (v <= 0.0)
        return 0.0;
    const double puissance = std::pow(10.0, std::floor(std::log10(v)));
    const double n = v / puissance;
    const double pas = n <= 1 ? 1 : n <= 2 ? 2 : n <= 5 ? 5 : 10;
    return pas * puissance;
}

void Graphique::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    dessiner(p, QRectF(rect()));
}

void Graphique::dessiner(QPainter &p, const QRectF &boite)
{
    const double op0 = p.opacity();
    Q_UNUSED(op0);
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF cadre = boite.adjusted(4, 4, -4, -4);
    Style::panneau(p, cadre);
    Style::titrePanneau(p, QRectF(cadre.left() + 18, cadre.top() + 10,
                                  cadre.width() - 36, 24), titre, 12);

    /* Dernière valeur, dans une pastille en haut à droite */
    if (!points.isEmpty()) {
        const QString t = QString("%1 %2").arg(points.last().v, 0, 'f', 0).arg(unite).trimmed();
        const QFont f = Style::police(font(), 13, QFont::Bold);
        const double l = QFontMetricsF(f).horizontalAdvance(t) + 26;
        Style::pastille(p, QPointF(cadre.right() - 18 - l / 2, cadre.top() + 22), t, couleur, 13);
    }

    const QRectF zone = cadre.adjusted(52, 46, -18, -28);
    const qint64 maintenant = QDateTime::currentMSecsSinceEpoch();

    /* Échelle verticale */
    double ymin = 0.0, ymax = 0.0;
    for (const Point &pt : points) {
        ymin = std::min(ymin, pt.v);
        ymax = std::max(ymax, pt.v);
    }
    ymax = std::max(10.0, arrondiHaut(ymax * 1.1));
    if (ymin < 0)
        ymin = -arrondiHaut(-ymin * 1.1);

    /* Grille discrète */
    QFont fg = font();
    fg.setPixelSize(11);
    p.setFont(fg);
    for (int i = 0; i <= 4; i++) {
        const double y = zone.top() + zone.height() * i / 4.0;
        p.setPen(QPen(QColor(255, 255, 255, i == 4 ? 45 : 14), 1, i == 4 ? Qt::SolidLine : Qt::DotLine));
        p.drawLine(QPointF(zone.left(), y), QPointF(zone.right(), y));
        const double val = ymax - (ymax - ymin) * i / 4.0;
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(cadre.left() + 4, y - 9, zone.left() - cadre.left() - 12, 18),
                   Qt::AlignRight | Qt::AlignVCenter, QString::number(val, 'f', 0));
    }
    p.setPen(Style::texteDiscret);
    p.drawText(QRectF(zone.left(), zone.bottom() + 6, 80, 16),
               Qt::AlignLeft | Qt::AlignVCenter, "-60 s");
    p.drawText(QRectF(zone.center().x() - 40, zone.bottom() + 6, 80, 16),
               Qt::AlignCenter, "-30 s");
    p.drawText(QRectF(zone.right() - 80, zone.bottom() + 6, 80, 16),
               Qt::AlignRight | Qt::AlignVCenter, "maintenant");

    if (points.isEmpty()) {
        p.drawText(zone, Qt::AlignCenter, "En attente de données…");
        return;
    }

    /* Points à l'écran */
    QVector<QPointF> ecran;
    for (const Point &pt : points) {
        const double x = zone.right() - double(maintenant - pt.t) / FENETRE_MS * zone.width();
        const double y = zone.bottom() - (pt.v - ymin) / (ymax - ymin) * zone.height();
        ecran.append(QPointF(x, y));
    }

    /* La dernière valeur est prolongée jusqu'à « maintenant » : la courbe
     * avance en continu au lieu de s'arrêter entre deux messages. */
    const int nReels = ecran.size();
    if (ecran.last().x() < zone.right() - 1.0)
        ecran.append(QPointF(zone.right(), ecran.last().y()));

    /* Courbe lissée (courbes de Bézier entre les points) */
    QPainterPath ligne;
    ligne.moveTo(ecran.first());
    for (int i = 1; i < ecran.size(); i++) {
        const QPointF &a = ecran[i - 1];
        const QPointF &b = ecran[i];
        const double mx = (a.x() + b.x()) / 2.0;
        ligne.cubicTo(QPointF(mx, a.y()), QPointF(mx, b.y()), b);
    }

    p.save();
    p.setClipRect(zone.adjusted(0, -6, 6, 0));

    /* Remplissage en dégradé sous la courbe */
    QPainterPath aire = ligne;
    aire.lineTo(ecran.last().x(), zone.bottom());
    aire.lineTo(ecran.first().x(), zone.bottom());
    aire.closeSubpath();
    QLinearGradient g(zone.topLeft(), zone.bottomLeft());
    g.setColorAt(0.0, Style::alpha(couleur, 110));
    g.setColorAt(1.0, Style::alpha(couleur, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawPath(aire);

    /* Ligne avec halo */
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Style::alpha(couleur, 50), 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(ligne);
    p.setPen(QPen(couleur, 2.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(ligne);

    /* Petits points sur les vraies mesures reçues */
    p.setPen(Qt::NoPen);
    for (int i = 0; i < nReels; i++) {
        p.setBrush(Style::alpha(couleur, 90));
        p.drawEllipse(ecran[i], 4.5, 4.5);
        p.setBrush(QColor(235, 250, 255));
        p.drawEllipse(ecran[i], 2.0, 2.0);
    }

    /* Tête lumineuse à « maintenant », qui pulse */
    const QPointF dernier = ecran.last();
    QRadialGradient halo(dernier, 10);
    halo.setColorAt(0.0, QColor(255, 255, 255, 230));
    halo.setColorAt(0.4, couleur);
    halo.setColorAt(1.0, Style::alpha(couleur, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(halo);
    p.drawEllipse(dernier, 10, 10);
    p.restore();

    /* Rythme réel des mesures (en bas à gauche du cadre) */
    if (points.size() >= 2) {
        const double ecartS = double(points.last().t - points.first().t) / (points.size() - 1) / 1000.0;
        QFont fr = font();
        fr.setPixelSize(11);
        p.setFont(fr);
        p.setPen(Style::alpha(couleur, 200));
        p.drawText(QRectF(zone.left() + 8, zone.top() + 4, zone.width() - 16, 16),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QString("● 1 mesure toutes les %1 s").arg(ecartS, 0, 'f', 1));
    }
}
