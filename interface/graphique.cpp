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

/* Pas de graduation « rond » (1, 2, 2,5 ou 5 × 10^n) pour environ n intervalles. */
static double pasRond(double etendue, int n)
{
    if (etendue <= 0)
        return 1.0;
    const double brut = etendue / n;
    const double p10 = std::pow(10.0, std::floor(std::log10(brut)));
    const double r = brut / p10;
    const double m = r <= 1 ? 1 : r <= 2 ? 2 : r <= 2.5 ? 2.5 : r <= 5 ? 5 : 10;
    return m * p10;
}

/* « 2 500 » : espace des milliers, décimales seulement si utiles. */
static QString nombre(double v, int decimales = 0)
{
    QString s = QString::number(std::abs(v), 'f', decimales);
    const int point = s.indexOf(QChar('.'));
    int fin = point < 0 ? s.size() : point;
    for (int k = fin - 3; k > 0; k -= 3)
        s.insert(k, QChar(0x202F));                 /* espace fine insécable */
    s.replace(QChar('.'), QChar(','));
    return (v < 0 ? QString("−") : QString()) + s;
}

void Graphique::dessiner(QPainter &p, const QRectF &boite)
{
    p.setRenderHint(QPainter::Antialiasing);

    const QRectF cadre = boite.adjusted(4, 4, -4, -4);
    Style::panneau(p, cadre);
    Style::titrePanneau(p, QRectF(cadre.left() + 18, cadre.top() + 10,
                                  cadre.width() - 36, 24), titre, 12);

    /* Dernière valeur, dans une pastille en haut à droite (+ 2e unité) */
    if (!points.isEmpty()) {
        QString t = QString("%1 %2").arg(nombre(points.last().v)).arg(unite).trimmed();
        if (facteurDroit != 0.0)
            t += QString("  ·  %1 %2").arg(nombre(std::abs(points.last().v) * facteurDroit, 1)).arg(uniteDroite);
        const QFont f = Style::police(font(), 13, QFont::Bold);
        const double l = QFontMetricsF(f).horizontalAdvance(t) + 26;
        Style::pastille(p, QPointF(cadre.right() - 18 - l / 2, cadre.top() + 22), t, couleur, 13);
    }

    const double margeDroite = facteurDroit != 0.0 ? 58 : 18;
    const QRectF zone = cadre.adjusted(62, 86, -margeDroite, -40);
    const qint64 maintenant = QDateTime::currentMSecsSinceEpoch();

    /* Échelle verticale : bornes et pas « ronds » */
    double vmin = 0.0, vmax = 0.0, somme = 0.0;
    for (const Point &pt : points) {
        vmin = std::min(vmin, pt.v);
        vmax = std::max(vmax, pt.v);
        somme += pt.v;
    }
    const double pas = pasRond(std::max(vmax * 1.08, 10.0) - std::min(vmin * 1.08, 0.0), 4);
    const double ymax = std::max(pas, std::ceil(vmax * 1.08 / pas) * pas);
    const double ymin = vmin < 0 ? std::floor(vmin * 1.08 / pas) * pas : 0.0;
    auto yDe = [&](double v) { return zone.bottom() - (v - ymin) / (ymax - ymin) * zone.height(); };

    QFont fg = font();
    fg.setPixelSize(11);
    p.setFont(fg);

    /* Zone négative (ex. récupération) teintée */
    if (ymin < 0) {
        const QRectF neg(zone.left(), yDe(0), zone.width(), zone.bottom() - yDe(0));
        p.fillRect(neg, QColor(52, 211, 153, 18));
        if (!nomNegatif.isEmpty()) {
            p.setPen(QColor(52, 211, 153, 190));
            p.drawText(neg.adjusted(8, 0, -8, -2), Qt::AlignLeft | Qt::AlignBottom, nomNegatif);
        }
    }

    /* Grille horizontale + valeurs à gauche (et à droite dans la 2e unité) */
    for (double v = ymin; v <= ymax + pas * 0.01; v += pas) {
        const double y = yDe(v);
        const bool zero = std::abs(v) < pas * 0.01;
        p.setPen(QPen(QColor(255, 255, 255, zero ? 60 : 16), 1, zero ? Qt::SolidLine : Qt::DotLine));
        p.drawLine(QPointF(zone.left(), y), QPointF(zone.right(), y));
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(cadre.left() + 4, y - 9, zone.left() - cadre.left() - 10, 18),
                   Qt::AlignRight | Qt::AlignVCenter, nombre(v));
        if (facteurDroit != 0.0 && v >= 0) {
            p.setPen(Style::alpha(Style::cyan, 200));
            p.drawText(QRectF(zone.right() + 6, y - 9, margeDroite - 10, 18),
                       Qt::AlignLeft | Qt::AlignVCenter, nombre(v * facteurDroit, 0));
        }
    }
    /* Unités en tête des axes */
    p.setFont(Style::police(font(), 11, QFont::Bold));
    p.setPen(couleur);
    p.drawText(QRectF(cadre.left() + 4, zone.top() - 22, zone.left() - cadre.left() + 60, 16),
               Qt::AlignLeft | Qt::AlignVCenter, unite);
    if (facteurDroit != 0.0) {
        p.setPen(Style::cyan);
        p.drawText(QRectF(zone.right() - 40, zone.top() - 22, margeDroite + 36, 16),
                   Qt::AlignRight | Qt::AlignVCenter, uniteDroite);
    }

    /* Axe du temps : un repère toutes les 10 s */
    p.setFont(fg);
    for (int s = 60; s >= 0; s -= 10) {
        const double x = zone.right() - s / 60.0 * zone.width();
        p.setPen(QPen(QColor(255, 255, 255, s == 0 ? 40 : 12), 1, Qt::DotLine));
        p.drawLine(QPointF(x, zone.top()), QPointF(x, zone.bottom()));
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(x - 40, zone.bottom() + 4, 80, 14), Qt::AlignCenter,
                   s == 0 ? QString("0") : QString("−%1").arg(s));
    }
    p.drawText(QRectF(zone.left(), zone.bottom() + 20, zone.width(), 14), Qt::AlignCenter,
               QString("temps (s) · 0 = maintenant"));

    if (points.isEmpty()) {
        p.drawText(zone, Qt::AlignCenter, "En attente de données…");
        return;
    }

    /* Min / moyenne / max sur la fenêtre affichée */
    {
        double mn = points.first().v, mx = points.first().v;
        for (const Point &pt : points) {
            mn = std::min(mn, pt.v);
            mx = std::max(mx, pt.v);
        }
        const QString st = QString("min %1   ·   moy. %2   ·   max %3   %4")
                .arg(nombre(mn)).arg(nombre(somme / points.size())).arg(nombre(mx)).arg(unite);
        p.setFont(Style::police(font(), 11.5, QFont::Medium));
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(cadre.left() + 18, cadre.top() + 38, cadre.width() - 36, 18),
                   Qt::AlignLeft | Qt::AlignVCenter, st);
    }

    /* Points à l'écran */
    QVector<QPointF> ecran;
    for (const Point &pt : points) {
        const double x = zone.right() - double(maintenant - pt.t) / FENETRE_MS * zone.width();
        ecran.append(QPointF(x, yDe(pt.v)));
    }

    /* La dernière valeur est prolongée jusqu'à « maintenant » : la courbe
     * avance en continu au lieu de s'arrêter entre deux messages. */
    const int nReels = ecran.size();
    if (ecran.last().x() < zone.right() - 1.0)
        ecran.append(QPointF(zone.right(), ecran.last().y()));

    /* Segments droits entre les mesures : la courbe passe exactement par
     * les valeurs reçues (pas de bosses inventées par un lissage). */
    QPainterPath ligne;
    ligne.moveTo(ecran.first());
    for (int i = 1; i < ecran.size(); i++)
        ligne.lineTo(ecran[i]);

    p.save();
    p.setClipRect(zone.adjusted(0, -6, 6, 0));

    QPainterPath aire = ligne;
    aire.lineTo(ecran.last().x(), yDe(std::max(ymin, 0.0)));
    aire.lineTo(ecran.first().x(), yDe(std::max(ymin, 0.0)));
    aire.closeSubpath();
    QLinearGradient g(zone.topLeft(), zone.bottomLeft());
    g.setColorAt(0.0, Style::alpha(couleur, 100));
    g.setColorAt(1.0, Style::alpha(couleur, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawPath(aire);

    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Style::alpha(couleur, 50), 6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(ligne);
    p.setPen(QPen(couleur, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(ligne);

    p.setPen(Qt::NoPen);
    for (int i = 0; i < nReels; i++) {
        p.setBrush(Style::alpha(couleur, 90));
        p.drawEllipse(ecran[i], 4.5, 4.5);
        p.setBrush(QColor(235, 250, 255));
        p.drawEllipse(ecran[i], 2.0, 2.0);
    }

    const QPointF dernier = ecran.last();
    QRadialGradient halo(dernier, 10);
    halo.setColorAt(0.0, QColor(255, 255, 255, 230));
    halo.setColorAt(0.4, couleur);
    halo.setColorAt(1.0, Style::alpha(couleur, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(halo);
    p.drawEllipse(dernier, 10, 10);
    p.restore();

    /* Rythme réel des mesures */
    if (points.size() >= 2) {
        const double ecartS = double(points.last().t - points.first().t) / (points.size() - 1) / 1000.0;
        p.setFont(fg);
        p.setPen(Style::alpha(couleur, 200));
        p.drawText(QRectF(zone.left() + 8, zone.top() + 4, zone.width() - 16, 16),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QString("● 1 mesure toutes les %1 s").arg(ecartS, 0, 'f', 1));
    }
}
