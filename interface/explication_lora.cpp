/* Vue « comment fonctionne la liaison LoRa », ouverte en cliquant sur la
 * voiture. Toute la chaîne est animée : bus CAN -> CAN HAT (can0) ->
 * Raspberry Pi -> module LoRa -> ondes radio -> module LoRa -> PC ->
 * interface. Le message affiché en bas est le dernier vraiment reçu. */
#include "fenetre.h"
#include "style.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QStringList>
#include <QtMath>
#include <cmath>

namespace {

struct Etape {
    const char *titre;
    const char *texte;
    const char *technique;
};

/* À bord de Bouzette */
const Etape BORD[4] = {
    {"CONTRÔLEUR MOTEUR SEVCON",
     "Diffuse tension et courant batterie, et répond quand on lui demande le régime.",
     "CANopen · 1 Mbit/s · U/I : trame 0x209 · régime : objet 606Ch"},
    {"CAN HAT · can0",
     "Carte CAN enfichée sur la Raspberry : lit tout le bus et pose les questions au Sevcon.",
     "SocketCAN · 1 Mbit/s · adaptateur USB gardé en secours"},
    {"RASPBERRY PI · emetteur.c",
     "Demande le régime 10 fois/s, calcule la puissance batterie et la charge, compose le message.",
     "SDO 0x601 → 0x581 · message R…;B…;C…;P…"},
    {"MODULE LORA ÉMETTEUR",
     "STM32 + LLCC68 : envoie le message par radio, découpé en blocs de 5 octets.",
     "#DEB# · blocs de 5 octets · #FIN# · 0,25 s entre blocs"},
};

/* Au stand */
const Etape STAND[3] = {
    {"MODULE LORA RÉCEPTEUR",
     "Capte les blocs radio et les renvoie au PC par le câble USB.",
     "Port trouvé automatiquement · ligne « N:bloc rssi:… snr:… »"},
    {"PC · lora_rx + llcc68.c",
     "Un fil d'exécution à part rassemble les blocs entre #DEB# et #FIN# et reconstitue le message.",
     "QThread · message abîmé ignoré · reconnexion auto"},
    {"INTERFACE BOUZETTE",
     "Découpe le message (R, B, C, P), calcule les km/h, affiche et enregistre la course.",
     "km/h = tr/min × 11/74 × π × 0,55 × 60/1000 · coupure après 3 s"},
};

double lisseL(double x)
{
    x = qBound(0.0, x, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

/* Position le long d'une polyligne (u entre 0 et 1) */
QPointF surChemin(const QVector<QPointF> &pts, double u, int *segment = nullptr)
{
    double total = 0;
    for (int i = 1; i < pts.size(); i++)
        total += std::hypot(pts[i].x() - pts[i - 1].x(), pts[i].y() - pts[i - 1].y());
    double reste = qBound(0.0, u, 1.0) * total;
    for (int i = 1; i < pts.size(); i++) {
        const double l = std::hypot(pts[i].x() - pts[i - 1].x(), pts[i].y() - pts[i - 1].y());
        if (reste <= l || i == pts.size() - 1) {
            if (segment)
                *segment = i - 1;
            const double f = l > 0 ? qBound(0.0, reste / l, 1.0) : 0.0;
            return pts[i - 1] + (pts[i] - pts[i - 1]) * f;
        }
        reste -= l;
    }
    return pts.last();
}

/* Pastille hexagonale numérotée */
void badge(QPainter &p, const QPointF &c, double r, int numero, bool actif, double k, const QFont &base)
{
    QPainterPath hexa;
    for (int i = 0; i < 6; i++) {
        const double a = qDegreesToRadians(60.0 * i + 30.0);
        const QPointF pt(c.x() + r * std::cos(a), c.y() + r * std::sin(a));
        if (i == 0)
            hexa.moveTo(pt);
        else
            hexa.lineTo(pt);
    }
    hexa.closeSubpath();
    if (actif) {
        QRadialGradient halo(c, r * 2.4);
        halo.setColorAt(0.0, QColor(34, 211, 238, 120));
        halo.setColorAt(1.0, QColor(34, 211, 238, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(halo);
        p.drawEllipse(c, r * 2.4, r * 2.4);
    }
    p.setBrush(actif ? QColor(34, 211, 238, 210) : QColor(8, 16, 34));
    p.setPen(QPen(actif ? QColor(200, 250, 255) : QColor(34, 211, 238, 170), 1.6));
    p.drawPath(hexa);
    p.setFont(Style::police(base, 13 * k, QFont::Bold));
    p.setPen(actif ? QColor(4, 10, 24) : Style::cyan);
    Style::texteCentre(p, c, QString("%1").arg(numero, 2, 10, QChar('0')));
}

/* Carte d'une étape */
void carte(QPainter &p, const QRectF &r, const Etape &e, int numero, double actif, double apparition,
           double k, const QFont &base)
{
    if (apparition <= 0.01)
        return;
    p.save();
    p.setOpacity(p.opacity() * apparition);
    p.translate(0, (1.0 - apparition) * 30 * k);
    Style::panneau(p, r, 14 * k);
    if (actif > 0.01) {                         /* surbrillance quand le paquet passe */
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(34, 211, 238, int(220 * actif)), 2.0));
        p.drawPath(Style::formeChanfrein(r.adjusted(-3, -3, 3, 3), 16 * k));
    }
    badge(p, QPointF(r.left() + 34 * k, r.top() + r.height() / 2), 18 * k, numero, actif > 0.5, k, base);
    const double x = r.left() + 66 * k, l = r.width() - 80 * k;
    p.setFont(Style::police(base, 14 * k, QFont::Bold, 2 * k));
    p.setPen(actif > 0.5 ? QColor(200, 250, 255) : Style::texte);
    p.drawText(QRectF(x, r.top() + 10 * k, l, 22 * k), Qt::AlignLeft | Qt::AlignVCenter,
               QString::fromUtf8(e.titre));
    p.setFont(Style::police(base, 12.5 * k, QFont::Normal));
    p.setPen(Style::texteDiscret);
    p.drawText(QRectF(x, r.top() + 34 * k, l, r.height() - 60 * k),
               Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, QString::fromUtf8(e.texte));
    p.setFont(Style::police(base, 11 * k, QFont::Medium, 0.5 * k));
    p.setPen(QColor(139, 92, 246, 230));
    p.drawText(QRectF(x, r.bottom() - 24 * k, l, 18 * k), Qt::AlignLeft | Qt::AlignVCenter,
               QString::fromUtf8(e.technique));
    p.restore();
}

/* Antenne stylisée */
void antenne(QPainter &p, const QPointF &c, double k, double pulse)
{
    p.setPen(QPen(QColor(200, 245, 255), 2.0 * k, Qt::SolidLine, Qt::RoundCap));
    p.drawLine(c + QPointF(0, 26 * k), c);
    p.drawLine(c + QPointF(0, 26 * k), c + QPointF(-10 * k, 40 * k));
    p.drawLine(c + QPointF(0, 26 * k), c + QPointF(10 * k, 40 * k));
    QRadialGradient g(c, 16 * k);
    g.setColorAt(0.0, QColor(255, 255, 255, int(255 * pulse)));
    g.setColorAt(0.4, QColor(34, 211, 238, int(200 * pulse)));
    g.setColorAt(1.0, QColor(34, 211, 238, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(g);
    p.drawEllipse(c, 16 * k, 16 * k);
}

} // namespace

void Fenetre::dessinerExplicationLora(QPainter &p, double t)
{
    const double ouv = lisseL(ouvertureLora);
    if (ouv <= 0.001)
        return;
    const double W = width(), H = height();
    const double k = H / 1080.0;
    const QRectF z = QRectF(zoneScene->geometry());
    const double ta = horloge.elapsed() / 1000.0 - debutLora;      /* temps depuis l'ouverture */

    p.save();
    /* Ouverture : cercle qui s'agrandit depuis le point cliqué */
    {
        const double rmax = std::hypot(W, H);
        QPainterPath cercle;
        cercle.addEllipse(centreLora, rmax * ouv, rmax * ouv);
        p.setClipPath(cercle);
    }
    p.fillRect(rect(), QColor(3, 6, 15, 248));
    /* grille et lueur */
    p.setPen(QPen(QColor(34, 211, 238, 12), 1.0));
    for (double x = 0; x < W; x += 40)
        p.drawLine(QPointF(x, 0), QPointF(x, H));
    for (double y = 0; y < H; y += 40)
        p.drawLine(QPointF(0, y), QPointF(W, y));
    QRadialGradient lueur(QPointF(W / 2, H * 0.48), W * 0.45);
    lueur.setColorAt(0.0, QColor(34, 211, 238, 26));
    lueur.setColorAt(0.6, QColor(139, 92, 246, 12));
    lueur.setColorAt(1.0, QColor(0, 0, 0, 0));
    p.fillRect(rect(), lueur);
    /* bord lumineux du cercle pendant l'ouverture */
    if (ouv < 1.0) {
        p.setPen(QPen(QColor(120, 230, 255, int(220 * (1.0 - ouv))), 3.0));
        p.setBrush(Qt::NoBrush);
        const double rr = std::hypot(W, H) * ouv;
        p.drawEllipse(centreLora, rr, rr);
    }

    auto app = [&](double debut) { return lisseL((ta - debut) / 0.5) * ouv; };

    /* ---- Titre ---- */
    const double x0 = z.left() + W * 0.02;
    {
        p.save();
        p.setOpacity(p.opacity() * app(0.1));
        p.setFont(Style::police(font(), 13 * k, QFont::Bold, 5 * k));
        p.setPen(Style::cyan);
        p.setBrush(Style::cyan);
        p.drawRect(QRectF(x0, z.top() + 14 * k, 28 * k, 3 * k));
        p.drawText(QRectF(x0 + 40 * k, z.top() + 4 * k, W * 0.5, 24 * k), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("COMMENT ÇA MARCHE"));
        p.restore();
        Style::titreHolo(p, QRectF(x0, z.top() + 30 * k, W * 0.5, 90 * k), QString("LIAISON LORA"),
                         Style::police(font(), 68 * k, QFont::Black, 6 * k), t, false, app(0.2));
        p.save();
        p.setOpacity(p.opacity() * app(0.35));
        p.setFont(Style::police(font(), 16 * k, QFont::Normal));
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(x0, z.top() + 140 * k, W * 0.6, 24 * k), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("Le trajet d'une donnée, du moteur de Bouzette jusqu'à cet écran, en temps réel."));
        p.restore();
    }

    /* ---- Bouton retour ---- */
    {
        const QRectF b(z.right() - 380 * k, z.top() + 20 * k, 350 * k, 46 * k);
        zoneRetourLora = b;
        p.save();
        p.setOpacity(p.opacity() * app(0.3));
        p.setBrush(Style::alpha(Style::cyan, 26));
        p.setPen(QPen(Style::alpha(Style::cyan, 170), 1.3));
        p.drawPath(Style::formeChanfrein(b, 12 * k));
        p.setFont(Style::police(font(), 12 * k, QFont::Bold, 2 * k));
        p.setPen(Style::texte);
        p.drawText(b, Qt::AlignCenter, QString("←  RETOUR AU VÉHICULE   [ÉCHAP]"));
        p.restore();
    }

    /* ---- Disposition : à bord (gauche) / ondes (centre) / stand (droite) ---- */
    const double haut = z.top() + 200 * k;
    const double bas = z.bottom() - 200 * k;
    const double lcol = W * 0.30;
    const double xg = x0, xd = z.right() - lcol - 10 * k;
    const double ecart = 12 * k;
    const double hg = ((bas - haut) - 28 * k - 3 * ecart) / 4.0;
    const double hd = ((bas - haut) - 28 * k - 2 * ecart) / 3.0;

    QVector<QRectF> cartes;
    for (int i = 0; i < 4; i++)
        cartes.append(QRectF(xg, haut + 28 * k + i * (hg + ecart), lcol, hg));
    for (int i = 0; i < 3; i++)
        cartes.append(QRectF(xd, haut + 28 * k + i * (hd + ecart), lcol, hd));

    /* antennes, au milieu de la hauteur */
    const double ym = (haut + bas) / 2.0 + 14 * k;
    const QPointF antTx(xg + lcol + 70 * k, ym - 30 * k);
    const QPointF antRx(xd - 70 * k, ym - 30 * k);

    /* chemin du paquet : pastilles à gauche -> antenne émettrice ->
     * antenne réceptrice -> pastilles à droite */
    QVector<QPointF> chemin;
    for (int i = 0; i < 4; i++)
        chemin.append(QPointF(cartes[i].left() + 34 * k, cartes[i].center().y()));
    chemin.append(QPointF(cartes[3].right(), cartes[3].center().y()));
    chemin.append(antTx);
    chemin.append(antRx);
    chemin.append(QPointF(cartes[4].left(), cartes[4].center().y()));
    for (int i = 4; i < 7; i++)
        chemin.append(QPointF(cartes[i].left() + 34 * k, cartes[i].center().y()));
    /* correspondance segment -> carte active */
    auto carteDuSegment = [](int s) {
        if (s <= 2) return s + 1;      /* entre pastilles 0..3 */
        if (s <= 5) return 3;          /* départ radio : module émetteur */
        if (s == 6) return 4;          /* arrivée : module récepteur */
        return qMin(6, s - 3);         /* 4 -> 5 -> 6 */
    };

    /* En-têtes de colonnes */
    {
        p.save();
        p.setOpacity(p.opacity() * app(0.4));
        p.setFont(Style::police(font(), 12 * k, QFont::Bold, 4 * k));
        p.setPen(Style::cyan);
        p.drawText(QRectF(xg, haut, lcol, 20 * k), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("▣  À BORD DE BOUZETTE"));
        p.setPen(Style::violet);
        p.drawText(QRectF(xd, haut, lcol, 20 * k), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("▣  AU STAND"));
        p.restore();
    }

    /* Câbles entre les étapes */
    {
        p.save();
        p.setOpacity(p.opacity() * app(0.6));
        QPen cable(QColor(34, 211, 238, 70), 2.0);
        p.setPen(cable);
        for (int i = 0; i + 1 < chemin.size(); i++) {
            if (i == 5)                     /* pas de câble : c'est la radio */
                continue;
            p.drawLine(chemin[i], chemin[i + 1]);
        }
        p.restore();
    }

    /* ---- Paquet qui parcourt la chaîne (cycle de 7 s) ---- */
    const double cycle = 7.0;
    const double u = std::fmod(ta, cycle) / cycle;
    int segment = 0;
    const QPointF paquet = surChemin(chemin, u, &segment);
    const int active = carteDuSegment(segment);
    const bool enRadio = (segment == 5);

    /* ---- Ondes radio entre les antennes ---- */
    {
        p.save();
        p.setOpacity(p.opacity() * app(0.8));
        const double pulse = 0.7 + 0.3 * std::sin(t * 6.0);
        antenne(p, antTx, k, enRadio ? 1.0 : pulse * 0.6);
        antenne(p, antRx, k, enRadio ? pulse : 0.4);
        /* arcs qui partent de l'émetteur vers le récepteur */
        const double d = antRx.x() - antTx.x();
        p.setBrush(Qt::NoBrush);
        for (int i = 0; i < 6; i++) {
            const double f = std::fmod(t * 0.55 + i / 6.0, 1.0);
            const double r = 20 * k + f * d;
            const int al = int(200 * (1.0 - f) * (enRadio ? 1.0 : 0.45));
            p.setPen(QPen(Style::alpha(Style::melange(Style::cyan, Style::violet, f), al), 2.0));
            const QRectF rc(antTx.x() - r, antTx.y() - r, 2 * r, 2 * r);
            p.drawArc(rc, -22 * 16, 44 * 16);
        }
        /* faisceau pointillé */
        QPen pt(QColor(139, 92, 246, 90), 1.2, Qt::CustomDashLine);
        pt.setDashPattern({3.0, 6.0});
        pt.setDashOffset(-t * 20.0);
        p.setPen(pt);
        p.drawLine(antTx, antRx);
        /* textes au centre */
        const QPointF mil((antTx.x() + antRx.x()) / 2.0, ym);
        p.setFont(Style::police(font(), 30 * k, QFont::Light, 2 * k));
        p.setPen(Style::texte);
        Style::texteCentre(p, mil + QPointF(0, -110 * k), QString("868 MHz"));
        p.setFont(Style::police(font(), 11 * k, QFont::Bold, 4 * k));
        p.setPen(Style::cyan);
        Style::texteCentre(p, mil + QPointF(0, -80 * k), QString("ONDES RADIO LORA"));
        const QString faits[3] = {"Longue portée, très faible consommation",
                                  "Débit faible : messages courts et compacts",
                                  QString("%1 messages reçus / minute").arg(horodatages.size())};
        p.setFont(Style::police(font(), 13 * k, QFont::Normal));
        for (int i = 0; i < 3; i++) {
            p.setPen(i == 2 ? Style::vert : Style::texteDiscret);
            Style::texteCentre(p, mil + QPointF(0, (40 + 24 * i) * k), faits[i]);
        }
        p.restore();
    }

    /* ---- Cartes ---- */
    for (int i = 0; i < 7; i++) {
        const Etape &e = i < 4 ? BORD[i] : STAND[i - 4];
        const double act = (i == active) ? 1.0 : 0.0;
        carte(p, cartes[i], e, i + 1, act * ouv, app(0.45 + 0.08 * i), k, font());
    }

    /* ---- Le paquet (point lumineux + traînée) ---- */
    if (app(1.0) > 0.01) {
        p.save();
        p.setOpacity(p.opacity() * app(1.0));
        p.setCompositionMode(QPainter::CompositionMode_Plus);
        p.setPen(Qt::NoPen);
        for (int j = 12; j >= 0; j--) {
            const double uj = u - j * 0.004;
            if (uj < 0)
                continue;
            const QPointF q = surChemin(chemin, uj);
            const double a = 1.0 - j / 13.0;
            p.setBrush(QColor(150, 235, 255, int(160 * a)));
            p.drawEllipse(q, (2.0 + 4.0 * a) * k, (2.0 + 4.0 * a) * k);
        }
        QRadialGradient g(paquet, 22 * k);
        g.setColorAt(0.0, QColor(255, 255, 255, 255));
        g.setColorAt(0.3, QColor(34, 211, 238, 220));
        g.setColorAt(1.0, QColor(139, 92, 246, 0));
        p.setBrush(g);
        p.drawEllipse(paquet, 22 * k, 22 * k);
        p.restore();
    }

    /* ---- Bande du bas : la trame radio, bloc par bloc ---- */
    {
        const QString message = dernierMessage.isEmpty() ? QString("R2164;B82;C1234;P2500")
                                                         : dernierMessage.trimmed();
        QStringList blocs;
        blocs << "#DEB#";
        for (int i = 0; i < message.size(); i += 5)
            blocs << message.mid(i, 5);
        blocs << "#FIN#";

        const QRectF bande(z.left() + W * 0.02, bas + 28 * k, z.width() - W * 0.04, 150 * k);
        p.save();
        p.setOpacity(p.opacity() * app(1.1));
        Style::panneau(p, bande, 14 * k);
        p.setFont(Style::police(font(), 11 * k, QFont::Bold, 3 * k));
        p.setPen(Style::cyan);
        p.drawText(QRectF(bande.left() + 20 * k, bande.top() + 10 * k, 700 * k, 18 * k),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   dernierMessage.isEmpty() ? QString("TRAME RADIO · EXEMPLE (aucun message reçu)")
                                            : QString("TRAME RADIO · DERNIER MESSAGE REÇU"));

        /* blocs envoyés un par un */
        const int courant = int(std::floor(t / 0.35)) % blocs.size();
        const double lb = 96 * k, hb = 40 * k, eb = 12 * k;
        const double xb0 = bande.left() + 20 * k;
        const double yb = bande.top() + 38 * k;
        for (int i = 0; i < blocs.size(); i++) {
            const QRectF r(xb0 + i * (lb + eb), yb, lb, hb);
            if (r.right() > bande.right() - 360 * k)
                break;
            const bool cadre = (i == 0 || i == blocs.size() - 1);
            const bool on = (i == courant);
            const bool fait = (i < courant);
            const QColor c = cadre ? Style::violet : Style::cyan;
            p.setBrush(on ? Style::alpha(c, 150) : fait ? Style::alpha(c, 45) : QColor(255, 255, 255, 10));
            p.setPen(QPen(Style::alpha(c, on ? 255 : 120), on ? 2.0 : 1.0));
            p.drawPath(Style::formeChanfrein(r, 8 * k));
            p.setFont(Style::police(font(), 16 * k, QFont::Medium));
            p.setPen(on ? QColor(255, 255, 255) : Style::texte);
            p.drawText(r, Qt::AlignCenter, QString(blocs[i]).replace(QChar(' '), QChar(0x00B7)));
            if (i + 1 < blocs.size()) {
                p.setPen(QPen(QColor(34, 211, 238, 60), 1.0));
                p.drawLine(QPointF(r.right() + 2, r.center().y()), QPointF(r.right() + eb - 2, r.center().y()));
            }
        }
        p.setFont(Style::police(font(), 11 * k, QFont::Medium));
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(xb0, yb + hb + 6 * k, 900 * k, 18 * k), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("Chaque case = 1 bloc radio de 5 octets · un bloc toutes les 0,25 s · "
                           "#DEB# et #FIN# encadrent le message"));

        /* légende : décodage des lettres avec les vraies valeurs */
        struct Cle { QChar lettre; const char *nom; const char *unite; QColor couleur; };
        /* 'v' : vitesse calculée à partir du régime (pas envoyée par radio) */
        const Cle cles[5] = {{'v', "Vitesse (calculée)", "km/h", Style::cyan}, {'R', "Régime", "tr/min", Style::violet},
                             {'B', "Batterie", "%", Style::vert}, {'C', "Couple", "", Style::violet},
                             {'P', "Puissance batterie", "W", Style::orange}};
        const QStringList parties = message.split(QChar(';'));
        double xl = bande.right() - 340 * k;
        double yl = bande.top() + 12 * k;
        for (const Cle &c : cles) {
            QString val = "--";
            for (const QString &pt : parties)
                if (!pt.isEmpty() && pt[0] == c.lettre)
                    val = pt.mid(1);
            if (c.lettre == QChar('v')) {
                for (const QString &pt : parties)
                    if (!pt.isEmpty() && pt[0] == QChar('R')) {
                        bool ok = false;
                        const int tr = pt.mid(1).toInt(&ok);
                        if (ok)
                            val = QString::number(std::abs(tr) * 11.0 / 74.0 * M_PI * 0.5504 * 60.0 / 1000.0, 'f', 1);
                    }
            }
            p.setFont(Style::police(font(), 13 * k, QFont::Bold));
            p.setPen(c.couleur);
            p.drawText(QRectF(xl, yl, 24 * k, 24 * k), Qt::AlignCenter,
                       c.lettre == QChar('v') ? QString("→") : QString(c.lettre));
            p.setFont(Style::police(font(), 12.5 * k, QFont::Normal));
            p.setPen(Style::texteDiscret);
            p.drawText(QRectF(xl + 30 * k, yl, 140 * k, 24 * k), Qt::AlignLeft | Qt::AlignVCenter,
                       QString::fromUtf8(c.nom));
            p.setPen(Style::texte);
            p.drawText(QRectF(xl + 150 * k, yl, 170 * k, 24 * k), Qt::AlignLeft | Qt::AlignVCenter,
                       QString("%1 %2").arg(val).arg(QString::fromUtf8(c.unite)).trimmed());
            yl += 26 * k;
        }
        p.restore();
    }
    p.restore();
}
