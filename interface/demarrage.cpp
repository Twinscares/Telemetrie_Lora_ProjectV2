#include "demarrage.h"
#include "silhouette.h"
#include "style.h"

#include <QKeyEvent>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPaintEvent>
#include <QRadialGradient>
#include <QTimer>
#include <algorithm>
#include <cmath>

/* Chronologie (en secondes) */
static const double ALLUMAGE_FIN   = 0.7;   /* point -> ligne de balayage */
static const double CADRE_DEBUT    = 0.4;   /* coins HUD qui se tracent */
static const double CADRE_FIN      = 1.3;
static const double VOITURE_DEBUT  = 0.9;   /* la voiture se matérialise en tournant */
static const double VOITURE_FIN    = 3.4;
static const double TITRE_DEBUT    = 2.0;   /* décodage de « BOUZETTE » */
static const double TITRE_FIN      = 3.1;
static const double SOUS_DEBUT     = 2.7;   /* sous-titre tapé */
static const double SOUS_FIN       = 3.5;
static const double FLASH          = 4.05;  /* flash cyan */
static const double FONDU_DEBUT    = 4.25;  /* fondu vers le tableau de bord */
static const double FIN            = 4.9;

/* Progression 0..1 d'une étape, avec accélération / décélération douce */
static double etape(double t, double debut, double fin)
{
    double x = qBound(0.0, (t - debut) / (fin - debut), 1.0);
    return x * x * (3.0 - 2.0 * x);
}

/* Nombre pseudo-aléatoire stable (0..1) */
static double hasard(double a, double b)
{
    const double v = std::sin(a * 12.9898 + b * 78.233) * 43758.5453;
    return v - std::floor(v);
}

EcranDemarrage::EcranDemarrage(QWidget *parent) : QWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setCursor(Qt::BlankCursor);
    minuterie = new QTimer(this);
    connect(minuterie, &QTimer::timeout, this, &EcranDemarrage::avancer);
    chrono.start();
    minuterie->start(16);
}

void EcranDemarrage::avancer()
{
    if (chrono.elapsed() / 1000.0 >= FIN)
        terminer();
    else
        update();
}

void EcranDemarrage::terminer()
{
    if (fini)
        return;
    fini = true;
    minuterie->stop();
    hide();
    emit termine();
    deleteLater();
}

void EcranDemarrage::mousePressEvent(QMouseEvent *)
{
    terminer();
}

void EcranDemarrage::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_F11) {      /* laisser passer le plein écran */
        event->ignore();
        return;
    }
    terminer();
}

void EcranDemarrage::paintEvent(QPaintEvent *)
{
    const double t = chrono.elapsed() / 1000.0;
    const double W = width(), H = height();
    const double k = H / 1080.0;
    const QPointF centre(W / 2.0, H * 0.42);

    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);

    /* Fond : bleu nuit, halo central qui s'allume */
    QLinearGradient fond(0, 0, 0, H);
    fond.setColorAt(0.0, QColor(6, 9, 20));
    fond.setColorAt(1.0, QColor(2, 3, 8));
    p.fillRect(rect(), fond);
    const double allume = etape(t, 0.0, ALLUMAGE_FIN);
    QRadialGradient halo(centre, W * 0.45);
    halo.setColorAt(0.0, QColor(34, 211, 238, int(40 * allume)));
    halo.setColorAt(0.6, QColor(139, 92, 246, int(14 * allume)));
    halo.setColorAt(1.0, QColor(0, 0, 0, 0));
    p.fillRect(rect(), halo);

    /* Grille de fond très discrète */
    p.setPen(QPen(QColor(34, 211, 238, int(14 * allume)), 1.0));
    for (double x = std::fmod(W / 2.0, 48.0); x < W; x += 48.0)
        p.drawLine(QPointF(x, 0), QPointF(x, H));
    for (double y = std::fmod(H / 2.0, 48.0); y < H; y += 48.0)
        p.drawLine(QPointF(0, y), QPointF(W, y));

    /* 1. Allumage : un point qui s'étire en ligne de balayage horizontale */
    {
        const double e = etape(t, 0.05, ALLUMAGE_FIN);
        const double eteint = 1.0 - etape(t, ALLUMAGE_FIN + 0.2, ALLUMAGE_FIN + 0.8);
        if (eteint > 0.01) {
            p.save();
            p.setCompositionMode(QPainter::CompositionMode_Plus);
            const double lg = W * 0.36 * e;
            QLinearGradient ligne(QPointF(centre.x() - lg, 0), QPointF(centre.x() + lg, 0));
            ligne.setColorAt(0.0, QColor(34, 211, 238, 0));
            ligne.setColorAt(0.5, QColor(220, 250, 255, int(255 * eteint)));
            ligne.setColorAt(1.0, QColor(139, 92, 246, 0));
            p.setPen(QPen(QBrush(ligne), 2.0));
            p.drawLine(QPointF(centre.x() - lg, centre.y()), QPointF(centre.x() + lg, centre.y()));
            QRadialGradient eclat(centre, 60 * k);
            eclat.setColorAt(0.0, QColor(255, 255, 255, int(230 * eteint)));
            eclat.setColorAt(0.3, QColor(34, 211, 238, int(120 * eteint)));
            eclat.setColorAt(1.0, QColor(34, 211, 238, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(eclat);
            p.drawEllipse(centre, 60 * k, 60 * k);
            p.restore();
        }
    }

    /* 2. Cadre HUD : quatre coins qui partent du centre vers leur place */
    {
        const double e = etape(t, CADRE_DEBUT, CADRE_FIN);
        if (e > 0.0) {
            const QRectF cible(W * 0.06, H * 0.07, W * 0.88, H * 0.86);
            const QRectF r(centre.x() + (cible.left() - centre.x()) * e,
                           centre.y() + (cible.top() - centre.y()) * e,
                           cible.width() * e, cible.height() * e);
            const double l = 40 * k * e;
            const QPointF coins[4] = {r.topLeft(), r.topRight(), r.bottomLeft(), r.bottomRight()};
            for (int n = 0; n < 4; n++) {
                const double sx = (n % 2 == 0) ? 1.0 : -1.0, sy = (n < 2) ? 1.0 : -1.0;
                p.setPen(QPen(n == 0 || n == 3 ? QColor(34, 211, 238, 200) : QColor(139, 92, 246, 190),
                              2.0, Qt::SolidLine, Qt::FlatCap));
                p.drawLine(coins[n], coins[n] + QPointF(sx * l, 0));
                p.drawLine(coins[n], coins[n] + QPointF(0, sy * l));
            }
            p.setFont(Style::police(font(), 11 * k, QFont::Bold, 3 * k));
            const double et2 = etape(e, 0.6, 1.0);
            p.setPen(QColor(34, 211, 238, int(170 * et2)));
            p.drawText(QRectF(r.left() + l + 10, r.top() - 8 * k, 500 * k, 16 * k),
                       Qt::AlignLeft | Qt::AlignVCenter, QString("BOUZETTE OS · v2.0"));
            p.setPen(QColor(139, 92, 246, int(170 * et2)));
            p.drawText(QRectF(r.right() - l - 510 * k, r.bottom() - 8 * k, 500 * k, 16 * k),
                       Qt::AlignRight | Qt::AlignVCenter, QString("TÉLÉMÉTRIE LORA"));
        }
    }

    /* 3. La voiture se matérialise en faisant un tour complet */
    const double hv = H * 0.40;
    const double lv = hv / rapportBouzette();
    const QRectF rv(centre.x() - lv / 2, centre.y() - hv * 0.55, lv, hv);
    {
        const double e = qBound(0.0, (t - VOITURE_DEBUT) / (VOITURE_FIN - VOITURE_DEBUT), 1.0);
        if (e > 0.0) {
            /* rotation : ralentit et s'arrête pile sur la vue de face */
            const double tour = 1.0 - std::pow(1.0 - e, 2.2);
            const double pos = std::fmod(tour * NB_VUES, NB_VUES);
            const int v0 = int(std::floor(pos)) % NB_VUES;
            const QPixmap vue = vueBouzette(e >= 1.0 ? 0 : v0);
            /* révélation de haut en bas derrière une ligne de scan */
            const double rev = etape(t, VOITURE_DEBUT, VOITURE_DEBUT + 1.3);
            const double yScan = rv.top() + rv.height() * rev;
            const double vacille = (t - VOITURE_DEBUT < 0.5) ? (hasard(std::floor(t * 30), 3) > 0.35 ? 1.0 : 0.3)
                                                             : 1.0;
            p.save();
            p.setCompositionMode(QPainter::CompositionMode_Plus);
            p.setClipRect(QRectF(0, 0, W, yScan));
            p.setOpacity(vacille);
            p.drawPixmap(rv, vue, QRectF(vue.rect()));
            p.restore();
            if (rev < 1.0) {
                p.save();
                p.setCompositionMode(QPainter::CompositionMode_Plus);
                QLinearGradient sc(QPointF(rv.left() - 60, 0), QPointF(rv.right() + 60, 0));
                sc.setColorAt(0.0, QColor(34, 211, 238, 0));
                sc.setColorAt(0.5, QColor(220, 250, 255, 255));
                sc.setColorAt(1.0, QColor(139, 92, 246, 0));
                p.setPen(QPen(QBrush(sc), 2.5));
                p.drawLine(QPointF(rv.left() - 60, yScan), QPointF(rv.right() + 60, yScan));
                QLinearGradient lueur(QPointF(0, yScan - 50 * k), QPointF(0, yScan));
                lueur.setColorAt(0.0, QColor(34, 211, 238, 0));
                lueur.setColorAt(1.0, QColor(34, 211, 238, 60));
                p.fillRect(QRectF(rv.left() - 60, yScan - 50 * k, rv.width() + 120, 50 * k), lueur);
                p.restore();
            }
        }
    }

    /* Socle et chargement en % autour */
    {
        const double e = etape(t, VOITURE_DEBUT, VOITURE_DEBUT + 0.6);
        if (e > 0.0) {
            const QPointF c(centre.x(), rv.bottom() + hv * 0.06);
            const double rx = hv * 0.55, ry = rx * 0.2;
            p.save();
            p.setOpacity(e);
            QRadialGradient disque(QPointF(0, 0), rx);
            disque.setColorAt(0.0, QColor(255, 255, 255, 220));
            disque.setColorAt(0.3, QColor(34, 211, 238, 140));
            disque.setColorAt(1.0, QColor(139, 92, 246, 0));
            p.save();
            p.translate(c);
            p.scale(1.0, 0.2);
            p.setPen(Qt::NoPen);
            p.setBrush(disque);
            p.drawEllipse(QPointF(0, 0), rx, rx);
            p.restore();
            const double charge = etape(t, VOITURE_DEBUT, FLASH - 0.2);
            const QRectF re(c.x() - rx * 1.3, c.y() - ry * 1.3, rx * 2.6, ry * 2.6);
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(QColor(255, 255, 255, 30), 2.0));
            p.drawEllipse(re);
            p.setPen(QPen(Style::cyan, 2.5, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(re, 90 * 16, int(-360 * 16 * charge));
            p.setFont(Style::police(font(), 13 * k, QFont::Bold, 3 * k));
            p.setPen(Style::cyan);
            p.drawText(QRectF(re.right() + 14 * k, c.y() - 10 * k, 120 * k, 20 * k),
                       Qt::AlignLeft | Qt::AlignVCenter, QString("%1 %").arg(qRound(charge * 100)));
            p.restore();
        }
    }

    /* 4. Titre décodé lettre par lettre, avec décalage rouge / cyan */
    {
        const QString nom = "BOUZETTE";
        const QString glyphes = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789#%&@$";
        const double e = qBound(0.0, (t - TITRE_DEBUT) / (TITRE_FIN - TITRE_DEBUT), 1.0);
        if (t >= TITRE_DEBUT) {
            QString texte;
            for (int i = 0; i < nom.size(); i++) {
                const double fixe = (i + 1.0) / nom.size();       /* moment où la lettre se fixe */
                if (e >= fixe)
                    texte += nom[i];
                else
                    texte += glyphes[int(hasard(i, std::floor(t * 28.0)) * glyphes.size()) % glyphes.size()];
            }
            const QFont f = Style::police(font(), 92 * k, QFont::Black, 16 * k);
            const QRectF rt(0, rv.bottom() + hv * 0.24, W, 120 * k);
            if (e < 1.0) {                      /* décodage : texte simple qui change */
                p.setFont(f);
                p.setPen(QColor(165, 243, 252, 220));
                p.drawText(rt, Qt::AlignCenter, texte);
            } else {                            /* puis le titre néon s'allume */
                Style::titreHolo(p, rt, nom, f, t, true, etape(t, TITRE_FIN, TITRE_FIN + 0.25));
            }
        }
        /* sous-titre tapé */
        const QString sous = "SYSTÈME DE TÉLÉMÉTRIE EN TEMPS RÉEL";
        const int n = int(etape(t, SOUS_DEBUT, SOUS_FIN) * sous.size());
        if (n > 0) {
            p.setFont(Style::police(font(), 15 * k, QFont::Medium, 6 * k));
            p.setPen(Style::texteDiscret);
            const bool curseur = n < sous.size() && std::fmod(t * 6.0, 1.0) < 0.5;
            p.drawText(QRectF(0, rv.bottom() + hv * 0.24 + 150 * k, W, 26 * k), Qt::AlignCenter,
                       sous.left(n) + (curseur ? QString("_") : QString()));
        }
    }

    /* 5. Journal de démarrage, en bas à gauche */
    {
        struct Ligne { double t; const char *texte; const char *etat; };
        static const Ligne lignes[] = {
            {0.6, "Initialisation de l'interface", "OK"},
            {1.2, "Chargement du modèle 3D", "90 VUES"},
            {1.8, "Projecteur holographique", "OK"},
            {2.5, "Liaison radio LoRa", "EN ATTENTE"},
            {3.3, "Système prêt", ""},
        };
        p.setFont(Style::police(font(), 12 * k, QFont::Medium, 1 * k));
        double y = H * 0.80;
        for (const Ligne &l : lignes) {
            if (t < l.t)
                break;
            const QString base = QString("> %1").arg(QString::fromUtf8(l.texte));
            const int n = qMin(base.size(), int((t - l.t) * 90.0));
            p.setPen(QColor(148, 163, 184, 200));
            p.drawText(QRectF(W * 0.08, y, W * 0.4, 18 * k), Qt::AlignLeft | Qt::AlignVCenter, base.left(n));
            if (n >= base.size() && *l.etat) {
                p.setPen(QString(l.etat) == "OK" ? Style::vert
                         : QString(l.etat) == "EN ATTENTE" ? Style::orange : Style::cyan);
                p.drawText(QRectF(W * 0.08 + 330 * k, y, 200 * k, 18 * k), Qt::AlignLeft | Qt::AlignVCenter,
                           QString("[ %1 ]").arg(QString::fromUtf8(l.etat)));
            }
            y += 20 * k;
        }
    }

    /* 6. Flash cyan puis fondu vers le tableau de bord */
    {
        const double flash = std::max(0.0, 1.0 - std::fabs(t - FLASH) / 0.18);
        if (flash > 0.0)
            p.fillRect(rect(), QColor(170, 240, 255, int(150 * flash)));
        const double fondu = etape(t, FONDU_DEBUT, FIN);
        if (fondu > 0.0)
            p.fillRect(rect(), QColor(4, 6, 14, int(255 * fondu)));
    }
}
