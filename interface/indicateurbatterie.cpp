#include "indicateurbatterie.h"
#include "style.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPaintEvent>
#include <cmath>

static const double ANGLE_DEBUT = 210.0;
static const double ANGLE_COURSE = 240.0;
static const int    SEGMENTS = 24;
static const double ECART_DEG = 2.2;     /* espace entre deux segments */

IndicateurBatterie::IndicateurBatterie(QWidget *parent) : QWidget(parent)
{
}

void IndicateurBatterie::setPourcent(int pourcent)
{
    valeurReelle = qBound(0, pourcent, 100);
    reelRecu = true;
    if (balayage != 0)
        return;
    cible = valeurReelle;
    if (!recu) {
        affiche = 0.0;
        recu = true;
    }
}

void IndicateurBatterie::reinitialiser()
{
    balayage = 0;
    recu = reelRecu = false;
    cible = affiche = valeurReelle = 0.0;
    actif = true;
    update();
}

void IndicateurBatterie::setActif(bool a)
{
    if (a != actif) {
        actif = a;
        update();
    }
}

void IndicateurBatterie::balayer()
{
    balayage = 1;
    recu = true;
    affiche = 0.0;
    cible = 100.0;
}

bool IndicateurBatterie::animer()
{
    if (balayage == 1 && cible - affiche < 1.0) {
        balayage = 2;
        cible = 0.0;
    } else if (balayage == 2 && affiche < 1.0) {
        balayage = 0;
        if (reelRecu) {
            cible = valeurReelle;
        } else {
            recu = false;
            affiche = cible = 0.0;
            update();
            return true;
        }
    }

    if (!recu || affiche == cible)
        return false;
    const double ecart = cible - affiche;
    if (std::fabs(ecart) < 0.05)
        affiche = cible;
    else
        affiche += ecart * (balayage != 0 ? 0.08 : 0.14);
    update();
    return true;
}

void IndicateurBatterie::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    dessiner(p, QRectF(rect()));
}

void IndicateurBatterie::dessiner(QPainter &p, const QRectF &zone)
{
    const double op0 = p.opacity();
    Q_UNUSED(op0);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);

    const double cote = qMin(zone.width(), zone.height());
    const QPointF c(zone.center().x(), zone.top() + zone.height() * 0.50);
    const double R = cote * 0.36;
    const double ep = R * 0.07;
    const QRectF cercle(c.x() - R, c.y() - R, 2 * R, 2 * R);

    Style::disque(p, c, R * 1.25);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 18), 1.0));
    p.drawEllipse(c, R * 1.17, R * 1.17);

    const QColor couleur = affiche > 50 ? Style::vert
                         : affiche > 20 ? Style::orange : Style::rouge;

    /* Anneau de segments */
    const double seg = (ANGLE_COURSE - ECART_DEG * (SEGMENTS - 1)) / SEGMENTS;
    const int allumes = recu ? int(std::ceil(affiche / 100.0 * SEGMENTS - 1e-6)) : 0;
    for (int i = 0; i < SEGMENTS; i++) {
        const double a0 = ANGLE_DEBUT - i * (seg + ECART_DEG);
        const bool on = i < allumes;
        if (on) {
            p.setOpacity(op0 * (actif ? 1.0 : 0.35));
            p.setPen(QPen(Style::alpha(couleur, 40), ep * 2.2, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(cercle, int(a0 * 16), int(-seg * 16));
            p.setPen(QPen(Style::melange(couleur, Qt::white, 0.15 * (1.0 - double(i) / SEGMENTS)),
                          ep, Qt::SolidLine, Qt::FlatCap));
        } else {
            p.setOpacity(op0 * (1.0));
            p.setPen(QPen(QColor(255, 255, 255, 20), ep, Qt::SolidLine, Qt::FlatCap));
        }
        p.drawArc(cercle, int(a0 * 16), int(-seg * 16));
    }
    p.setOpacity(op0 * (1.0));

    /* Pourcentage */
    const QString nombre = recu ? QString::number(qRound(affiche)) : "--";
    const QFont fNombre = Style::police(font(), R * 0.40, QFont::Normal);
    const double largeur = QFontMetricsF(fNombre).horizontalAdvance(nombre);
    const QPointF centreNombre(c.x() - R * 0.06, c.y() + R * 0.02);
    p.setFont(fNombre);
    p.setPen(recu && actif ? Style::texte : Style::alpha(Style::texteDiscret, 160));
    Style::texteCentre(p, centreNombre, nombre);
    p.setFont(Style::police(font(), R * 0.16, QFont::Normal));
    p.setPen(Style::texteDiscret);
    p.drawText(QRectF(centreNombre.x() + largeur / 2 + R * 0.03, centreNombre.y() - R * 0.20,
                      R * 0.4, R * 0.24), Qt::AlignLeft | Qt::AlignVCenter, "%");

    /* Petite pile */
    const double bw = R * 0.42, bh = R * 0.17;
    const QRectF pile(c.x() - bw / 2, c.y() + R * 0.25, bw, bh);
    p.setPen(QPen(QColor(255, 255, 255, 115), 1.4));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(pile, bh * 0.25, bh * 0.25);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(255, 255, 255, 115));
    p.drawRoundedRect(QRectF(pile.right() + 2, pile.top() + bh * 0.3, R * 0.03, bh * 0.4), 1.5, 1.5);
    if (recu && affiche > 0.0) {
        p.setBrush(actif ? couleur : Style::alpha(couleur, 90));
        p.drawRoundedRect(QRectF(pile.left() + 3, pile.top() + 3,
                                 (bw - 6) * affiche / 100.0, bh - 6), bh * 0.15, bh * 0.15);
    }

    p.setFont(Style::police(font(), R * 0.075, QFont::Medium));
    p.setPen(Style::texteDiscret);
    Style::texteCentre(p, QPointF(c.x(), c.y() + R * 0.55),
                       recu ? "Charge estimée" : "En attente…");

    p.setFont(Style::police(font(), R * 0.085, QFont::Bold, R * 0.025));
    Style::texteCentre(p, QPointF(c.x(), c.y() + R * 0.78), "BATTERIE");
}
