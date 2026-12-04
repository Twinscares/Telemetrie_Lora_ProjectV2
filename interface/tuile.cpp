#include "tuile.h"
#include "style.h"

#include <QPainter>
#include <QPaintEvent>
#include <cmath>

static const int SEGMENTS = 24;

Tuile::Tuile(const QString &titre, const QString &unite, double max,
             const QColor &debut, const QColor &fin, QWidget *parent)
    : QWidget(parent), titre(titre), unite(unite), vmax(max), debut(debut), fin(fin)
{
}

void Tuile::setValeur(double valeur)
{
    valeurReelle = valeur;
    reelRecu = true;
    if (balayage != 0)
        return;
    cible = valeur;
    if (!recu) {
        affiche = 0.0;
        recu = true;
    }
}

void Tuile::reinitialiser()
{
    balayage = 0;
    recu = reelRecu = false;
    cible = affiche = valeurReelle = 0.0;
    actif = true;
    update();
}

void Tuile::setActif(bool a)
{
    if (a != actif) {
        actif = a;
        update();
    }
}

void Tuile::balayer()
{
    balayage = 1;
    recu = true;
    affiche = 0.0;
    cible = vmax;
}

bool Tuile::animer()
{
    const double presque = vmax * 0.01;
    if (balayage == 1 && cible - affiche < presque) {
        balayage = 2;
        cible = 0.0;
    } else if (balayage == 2 && affiche < presque) {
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
    if (std::fabs(ecart) < vmax * 0.0005)
        affiche = cible;
    else
        affiche += ecart * (balayage != 0 ? 0.08 : 0.18);
    update();
    return true;
}

void Tuile::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    dessiner(p, QRectF(rect()));
}

void Tuile::dessiner(QPainter &p, const QRectF &zone)
{
    const double op0 = p.opacity();
    Q_UNUSED(op0);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);

    const QRectF cadre = zone.adjusted(4, 4, -4, -4);
    Style::panneau(p, cadre);
    const double h = cadre.height();
    const double pad = qMax(16.0, qMin(cadre.width(), h) * 0.09);

    Style::titrePanneau(p, QRectF(cadre.left() + pad, cadre.top() + pad * 0.6,
                                  cadre.width() - 2 * pad, 24), titre, qMax(11, int(h * 0.055)));

    /* Grande valeur */
    p.setFont(Style::police(font(), h * 0.26, QFont::Light));
    p.setPen(recu && actif ? Style::texte : Style::alpha(Style::texteDiscret, 160));
    const QRectF ligneValeur(cadre.left() + pad, cadre.top() + h * 0.24,
                             cadre.width() - 2 * pad, h * 0.32);
    p.drawText(ligneValeur, Qt::AlignLeft | Qt::AlignVCenter,
               recu ? QString::number(qRound(affiche)) : "--");

    p.setFont(Style::police(font(), qMax(11.0, h * 0.06), QFont::Medium));
    p.setPen(Style::texteDiscret);
    const QString legende = unite.isEmpty()
            ? QString("sur %1").arg(vmax, 0, 'f', 0)
            : QString("%1 · max %2").arg(unite).arg(vmax, 0, 'f', 0);
    p.drawText(ligneValeur.adjusted(0, h * 0.06, 0, h * 0.06),
               Qt::AlignRight | Qt::AlignVCenter, legende);

    /* Barre segmentée en dégradé */
    const double ecart = qMax(2.0, cadre.width() * 0.008);
    const double ls = (cadre.width() - 2 * pad - ecart * (SEGMENTS - 1)) / SEGMENTS;
    const double by = cadre.top() + h * 0.64;
    const double bh = h * 0.13;
    const double f = recu ? qBound(0.0, affiche / vmax, 1.0) : 0.0;
    const int allumes = int(std::ceil(f * SEGMENTS - 1e-6));
    p.setOpacity(op0 * (actif ? 1.0 : 0.35));
    for (int i = 0; i < SEGMENTS; i++) {
        const QRectF seg(cadre.left() + pad + i * (ls + ecart), by, ls, bh);
        const QColor col = Style::melange(debut, fin, double(i) / (SEGMENTS - 1));
        p.setPen(Qt::NoPen);
        if (i < allumes) {
            p.setBrush(Style::alpha(col, 55));
            p.drawRoundedRect(seg.adjusted(-1.5, -2, 1.5, 2), 3, 3);
            p.setBrush(col);
        } else {
            p.setBrush(QColor(255, 255, 255, 18));
        }
        p.drawRoundedRect(seg, 2, 2);
    }
    p.setOpacity(op0 * (1.0));

    p.setFont(Style::police(font(), qMax(10.0, h * 0.05), QFont::Medium));
    p.setPen(Style::texteDiscret);
    const QRectF echelle(cadre.left() + pad, by + bh + h * 0.03,
                         cadre.width() - 2 * pad, h * 0.08);
    p.drawText(echelle, Qt::AlignLeft | Qt::AlignVCenter, "0");
    p.drawText(echelle, Qt::AlignRight | Qt::AlignVCenter, QString::number(vmax, 'f', 0));
}
