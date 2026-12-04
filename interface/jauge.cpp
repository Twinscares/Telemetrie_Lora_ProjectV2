#include "jauge.h"
#include "style.h"

#include <QPainter>
#include <QPaintEvent>
#include <QRadialGradient>
#include <QtMath>
#include <cmath>

/* L'arc va de 210° (en bas à gauche) à -30° (en bas à droite). */
static const double ANGLE_DEBUT = 210.0;
static const double ANGLE_COURSE = 240.0;

Jauge::Jauge(const QString &titre, const QString &unite, double min, double max,
             const QColor &debut, const QColor &fin, QWidget *parent)
    : QWidget(parent), titre(titre), unite(unite), vmin(min), vmax(max),
      origine(min), debut(debut), fin(fin), negative(fin)
{
}

void Jauge::setValeur(double valeur)
{
    valeurReelle = valeur;
    reelRecu = true;
    if (balayage != 0)         /* appliquée à la fin du balayage */
        return;
    cible = valeur;
    if (!recu) {               /* première valeur : on part de l'origine */
        affiche = origine;
        recu = true;
    }
}

void Jauge::reinitialiser()
{
    balayage = 0;
    recu = reelRecu = false;
    cible = affiche = valeurReelle = origine;
    secondaire.clear();
    actif = true;
    update();
}

void Jauge::balayer()
{
    balayage = 1;
    recu = true;
    affiche = origine;
    cible = vmax;
}

void Jauge::setOrigine(double o)
{
    origine = o;
}

void Jauge::setCouleurNegative(const QColor &c, const QString &libelle)
{
    negative = c;
    libelleNegatif = libelle;
    aNegative = true;
}

void Jauge::setPrincipale(bool oui)
{
    principale = oui;
    update();
}

void Jauge::setSections(int n)
{
    sections = qMax(1, n);
    update();
}

void Jauge::setTexteSecondaire(const QString &t)
{
    if (t != secondaire) {
        secondaire = t;
        update();
    }
}

void Jauge::setActif(bool a)
{
    if (a != actif) {
        actif = a;
        update();
    }
}

/* Rapproche la valeur affichée de la cible (effet d'aiguille fluide). */
bool Jauge::animer()
{
    /* Balayage de démarrage : monte au maximum, redescend, puis reprend
     * la vraie valeur (ou « -- » si rien n'a encore été reçu). */
    const double presque = (vmax - vmin) * 0.01;
    if (balayage == 1 && std::fabs(cible - affiche) < presque) {
        balayage = 2;
        cible = origine;
    } else if (balayage == 2 && std::fabs(cible - affiche) < presque) {
        balayage = 0;
        if (reelRecu) {
            cible = valeurReelle;
        } else {
            recu = false;
            affiche = cible = origine;
            update();
            return true;
        }
    }

    if (!recu || affiche == cible)
        return false;
    const double ecart = cible - affiche;
    if (std::fabs(ecart) < (vmax - vmin) * 0.0005)
        affiche = cible;
    else
        affiche += ecart * (balayage != 0 ? 0.08 : 0.18);
    update();
    return true;
}

double Jauge::fraction(double v) const
{
    return qBound(0.0, (v - vmin) / (vmax - vmin), 1.0);
}

QString Jauge::abrege(double v) const
{
    if (std::fabs(v) >= 1000.0)
        return QString::number(v / 1000.0, 'g', 2) + "k";
    return QString::number(qRound(v));
}

QColor Jauge::couleurA(double f, bool neg) const
{
    return neg ? negative : Style::melange(debut, fin, f);
}

void Jauge::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    dessiner(p, QRectF(rect()));
}

void Jauge::dessiner(QPainter &p, const QRectF &zone)
{
    const double op0 = p.opacity();
    Q_UNUSED(op0);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);

    const double cote = qMin(zone.width(), zone.height());
    const QPointF c(zone.center().x(), zone.top() + zone.height() * 0.50);
    const double R = cote * (principale ? 0.40 : 0.36);
    const double ep = R * (principale ? 0.075 : 0.07);
    const QRectF cercle(c.x() - R, c.y() - R, 2 * R, 2 * R);

    /* Fond : disque sombre et deux fins cercles */
    Style::disque(p, c, R * 1.25);
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(255, 255, 255, 18), 1.0));
    p.drawEllipse(c, R * 1.17, R * 1.17);
    p.setPen(QPen(QColor(255, 255, 255, 12), 1.0));
    p.drawEllipse(c, R * 0.70, R * 0.70);

    const double f0 = fraction(origine);
    const double f1 = fraction(affiche);
    const bool neg = aNegative && recu && affiche < origine;
    const double fBas = qMin(f0, f1), fHaut = qMax(f0, f1);

    /* Graduations : elles s'allument jusqu'à la valeur */
    const int n = sections * 10;
    for (int i = 0; i <= n; i++) {
        const double f = double(i) / n;
        const double a = ANGLE_DEBUT - ANGLE_COURSE * f;
        const bool majeure = (i % 10 == 0);
        const bool moyenne = (i % 5 == 0);
        const bool allumee = recu && actif && f >= fBas - 1e-9 && f <= fHaut + 1e-9
                             && fHaut > fBas;
        const double r1 = R + ep * 1.05;
        const double r2 = r1 + (majeure ? ep * 0.95 : moyenne ? ep * 0.7 : ep * 0.5);
        QColor col = allumee ? Style::alpha(couleurA(f, neg), 235)
                             : QColor(255, 255, 255, majeure ? 90 : 34);
        p.setPen(QPen(col, majeure ? 2.2 : 1.4, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(Style::surCercle(c, r1, a), Style::surCercle(c, r2, a));
    }

    /* Chiffres de l'échelle, à l'intérieur de l'arc */
    p.setFont(Style::police(font(), R * 0.105, QFont::Medium));
    p.setPen(Style::alpha(Style::texteDiscret, 215));
    for (int i = 0; i <= sections; i++) {
        const double f = double(i) / sections;
        Style::texteCentre(p, Style::surCercle(c, R - ep * 1.9, ANGLE_DEBUT - ANGLE_COURSE * f),
                           abrege(vmin + (vmax - vmin) * f));
    }

    /* Piste de fond */
    p.setPen(QPen(QColor(255, 255, 255, 16), ep, Qt::SolidLine, Qt::FlatCap));
    p.drawArc(cercle, int(ANGLE_DEBUT * 16), int(-ANGLE_COURSE * 16));

    /* Arc de valeur : halo, dégradé le long de l'arc, pointe lumineuse */
    if (recu && fHaut > fBas) {
        p.save();
        p.setOpacity(op0 * (actif ? 1.0 : 0.35));
        const double a0 = ANGLE_DEBUT - ANGLE_COURSE * f0;
        const double a1 = ANGLE_DEBUT - ANGLE_COURSE * f1;
        const QColor bout = couleurA(f1, neg);

        for (int k = 3; k >= 1; k--) {
            p.setPen(QPen(Style::alpha(bout, 24), ep + k * ep * 0.7,
                          Qt::SolidLine, Qt::RoundCap));
            p.drawArc(cercle, int(a0 * 16), int((a1 - a0) * 16));
        }

        const int nseg = qMax(1, int(std::fabs(f1 - f0) * 60.0) + 1);
        const int recouvre = (a1 < a0) ? -6 : 6;          /* 0,4° : pas de jointure visible */
        for (int i = 0; i < nseg; i++) {
            const double fa = f0 + (f1 - f0) * i / nseg;
            const double fb = f0 + (f1 - f0) * (i + 1) / nseg;
            const double aa = ANGLE_DEBUT - ANGLE_COURSE * fa;
            const double ab = ANGLE_DEBUT - ANGLE_COURSE * fb;
            p.setPen(QPen(couleurA((fa + fb) / 2.0, neg), ep, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(cercle, int(aa * 16), int((ab - aa) * 16) + recouvre);
        }
        /* Extrémités arrondies */
        p.setPen(Qt::NoPen);
        p.setBrush(couleurA(f0, neg));
        p.drawEllipse(Style::surCercle(c, R, a0), ep / 2, ep / 2);
        p.setBrush(bout);
        p.drawEllipse(Style::surCercle(c, R, a1), ep / 2, ep / 2);

        /* Petite aiguille qui part de la pointe vers le centre */
        const QPointF n1 = Style::surCercle(c, R - ep * 0.6, a1);
        const QPointF n2 = Style::surCercle(c, R * 0.74, a1);
        QLinearGradient ga(n1, n2);
        ga.setColorAt(0.0, Style::alpha(bout, 235));
        ga.setColorAt(1.0, Style::alpha(bout, 0));
        p.setPen(QPen(QBrush(ga), ep * 0.35, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(n1, n2);

        /* Pointe brillante */
        const QPointF pointe = Style::surCercle(c, R, a1);
        QRadialGradient halo(pointe, ep * 1.8);
        halo.setColorAt(0.0, QColor(255, 255, 255, 240));
        halo.setColorAt(0.35, bout);
        halo.setColorAt(1.0, Style::alpha(bout, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(pointe, ep * 1.8, ep * 1.8);
        p.restore();
    }

    /* Au-dessus du chiffre : pastille (tr/min) pour la jauge principale,
     * mention « récupération » si la puissance est négative. */
    if (principale) {
        if (!secondaire.isEmpty())
            Style::pastille(p, QPointF(c.x(), c.y() - R * 0.42), secondaire, fin, R * 0.085);
    } else if (neg && !libelleNegatif.isEmpty()) {
        p.setFont(Style::police(font(), R * 0.075, QFont::Bold, R * 0.02));
        p.setPen(negative);
        Style::texteCentre(p, QPointF(c.x(), c.y() - R * 0.34), libelleNegatif.toUpper());
    }

    /* Valeur */
    p.setFont(Style::police(font(), R * (principale ? 0.56 : 0.40),
                            principale ? QFont::Light : QFont::Normal));
    p.setPen(recu && actif ? Style::texte : Style::alpha(Style::texteDiscret, 160));
    Style::texteCentre(p, QPointF(c.x(), c.y() + R * 0.02),
                       recu ? QString::number(qRound(affiche)) : "--");

    /* Unité */
    if (!unite.isEmpty()) {
        p.setFont(Style::police(font(), R * 0.11, QFont::Medium, R * 0.02));
        p.setPen(Style::texteDiscret);
        Style::texteCentre(p, QPointF(c.x(), c.y() + R * (principale ? 0.36 : 0.30)), unite);
    }

    {
        /* Titre dans l'ouverture de la jauge */
        p.setFont(Style::police(font(), R * 0.085, QFont::Bold, R * 0.025));
        p.setPen(Style::texteDiscret);
        Style::texteCentre(p, QPointF(c.x(), c.y() + R * 0.78), titre.toUpper());
    }
}
