#include "vehicule3d.h"
#include "profil_bouzette.h"
#include "style.h"

#include <QPainterPath>
#include <QRadialGradient>
#include <algorithm>
#include <cmath>

using namespace Profil;

static const int    NB_STATIONS = 34;
static const int    NB_COTES    = 18;               /* points par section */
static const double PI = 3.14159265358979323846;

static const QColor COULEUR_ROUE(170, 140, 255);
static const QColor COULEUR_VERRE(150, 240, 255);
static const QColor COULEUR_BLANC(225, 235, 255);
static const QColor COULEUR_NUMERO(250, 204, 21);

/* Puissance qui garde le signe : sections aux angles arrondis. */
static double arrondi(double v, double e)
{
    return (v < 0 ? -1.0 : 1.0) * std::pow(std::fabs(v), e);
}

/* Point de la caisse à la position u (0..1) et à l'angle a autour de l'axe. */
static V3 pointCaisse(double u, double a)
{
    const double yh = haut(u), yb = bas(u);
    const double yc = (yh + yb) / 2.0, hh = (yh - yb) / 2.0;
    const double y = yc + hh * arrondi(std::sin(a), 0.45);
    const double fr = std::max(0.0, std::min(1.0, (y - yb) / (yh - yb)));
    const double z = demiLargeur(u) * (1.0 - 0.30 * fr * fr) * arrondi(std::cos(a), 0.4);
    return V3{xDe(u), y, z};
}

/* Zone d'un point : 0 = caché (passage de roue), 1 = caisse bleue,
 * 2 = vitrage, 3 = panneau blanc arrière. */
static int zone(const V3 &v, double u)
{
    for (double x : {ROUE_AV_X, ROUE_AR_X})
        if (std::fabs(v.z) > 0.18 && std::hypot(v.x - x, v.y - RAYON_ROUE) < RAYON_ROUE + 0.06)
            return 0;
    if (v.y > LIGNE_VITRES && u > VITRES_DEBUT && u < VITRES_FIN)
        return 2;
    if (v.y > LIGNE_VITRES - 0.04 && u >= VITRES_FIN)
        return 3;
    return 1;
}

Vehicule3D::Vehicule3D()
{
    for (int i = 0; i < NB_STATIONS; i++) {
        const double t = double(i) / (NB_STATIONS - 1);
        Station s;
        s.u = 0.5 - 0.5 * std::cos(PI * t);       /* plus serré aux extrémités */
        for (int k = 0; k < NB_COTES; k++)
            s.anneau.append(pointCaisse(s.u, 2.0 * PI * k / NB_COTES));
        stations.append(s);
    }
}

QPointF Vehicule3D::projeter(const Camera &cam, const V3 &v, double *profondeur)
{
    const double qx = v.x, qy = v.y - cam.hauteurCible, qz = v.z;
    const double cl = std::cos(cam.lacet), sl = std::sin(cam.lacet);
    const double x1 = qx * cl - qz * sl;
    const double z1 = qx * sl + qz * cl;
    const double ct = std::cos(cam.tangage), st = std::sin(cam.tangage);
    const double y2 = qy * ct - z1 * st;
    const double z2 = qy * st + z1 * ct;
    const double d = std::max(0.05, cam.distance - z2);
    if (profondeur)
        *profondeur = cam.distance - z2;
    return QPointF(cam.centre.x() + cam.focale * x1 / d,
                   cam.centre.y() - cam.focale * y2 / d);
}

void Vehicule3D::trait(QPainter &p, const Camera &cam, const QVector<V3> &pts,
                       const QColor &c, double epaisseur, double alpha) const
{
    if (pts.size() < 2 || alpha <= 0.0)
        return;
    QPainterPath chemin;
    chemin.moveTo(projeter(cam, pts[0]));
    for (int i = 1; i < pts.size(); i++)
        chemin.lineTo(projeter(cam, pts[i]));
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(Style::alpha(c, int(255 * alpha * 0.28)), epaisseur * 3.5,
                  Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(chemin);
    p.setPen(QPen(Style::alpha(c, int(255 * std::min(1.0, alpha))), epaisseur,
                  Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p.drawPath(chemin);
}

void Vehicule3D::traitZones(QPainter &p, const Camera &cam, const QVector<V3> &pts,
                            const QVector<double> &us, double epaisseur, double alpha) const
{
    auto dessinerMorceau = [&](const QVector<V3> &morceau, int z) {
        if (z == 1)
            trait(p, cam, morceau, Style::cyan, epaisseur, 0.5 * alpha);
        else if (z == 2)
            trait(p, cam, morceau, COULEUR_VERRE, epaisseur, 0.75 * alpha);
        else if (z == 3)
            trait(p, cam, morceau, COULEUR_BLANC, epaisseur, 0.6 * alpha);
    };
    QVector<V3> morceau;
    int courante = -1;
    for (int i = 0; i < pts.size(); i++) {
        const int z = zone(pts[i], us[i]);
        if (z != courante) {
            const bool relier = !morceau.isEmpty() && courante > 0 && z > 0;
            const V3 dernier = morceau.isEmpty() ? pts[i] : morceau.last();
            dessinerMorceau(morceau, courante);
            morceau.clear();
            if (relier)
                morceau.append(dernier);       /* pas de trou entre deux zones */
            courante = z;
        }
        morceau.append(pts[i]);
    }
    dessinerMorceau(morceau, courante);
}

void Vehicule3D::dessinerSol(QPainter &p, const Camera &cam, double decalage,
                             double opacite) const
{
    const double pas = 0.6, etendue = 4.8;
    const double off = std::fmod(decalage, pas);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);

    /* Lueur sous le véhicule */
    const QPointF c0 = projeter(cam, V3{0, 0, 0});
    const QPointF cx = projeter(cam, V3{1.8, 0, 0});
    const QPointF cz = projeter(cam, V3{0, 0, 1.0});
    const double rx = std::max(std::hypot(cx.x() - c0.x(), cx.y() - c0.y()),
                               std::hypot(cz.x() - c0.x(), cz.y() - c0.y()));
    const double ry = std::max(8.0, std::max(std::fabs(cz.y() - c0.y()), std::fabs(cx.y() - c0.y())));
    if (rx > 1.0) {
        p.save();
        p.translate(c0);
        p.scale(1.0, ry / rx);
        QRadialGradient lueur(QPointF(0, 0), rx);
        lueur.setColorAt(0.0, Style::alpha(Style::cyan, int(70 * opacite)));
        lueur.setColorAt(1.0, Style::alpha(Style::cyan, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(lueur);
        p.drawEllipse(QPointF(0, 0), rx, rx);
        p.restore();
    }

    /* Quadrillage qui s'estompe avec la distance */
    for (double a = -etendue; a <= etendue + 1e-6; a += pas) {
        for (double b = -etendue; b < etendue - 1e-6; b += pas) {
            for (int sens = 0; sens < 2; sens++) {
                V3 v1, v2;
                if (sens == 0) {        /* lignes transversales, qui défilent */
                    const double x = a + off;
                    v1 = V3{x, 0, b};
                    v2 = V3{x, 0, b + pas};
                } else {                /* lignes longitudinales */
                    v1 = V3{b + off, 0, a};
                    v2 = V3{b + pas + off, 0, a};
                }
                const double mx = (v1.x + v2.x) / 2.0, mz = (v1.z + v2.z) / 2.0;
                const double al = (1.0 - std::hypot(mx, mz) / etendue) * 0.38 * opacite;
                if (al <= 0.0)
                    continue;
                double d1, d2;
                const QPointF p1 = projeter(cam, v1, &d1);
                const QPointF p2 = projeter(cam, v2, &d2);
                if (d1 < 0.3 || d2 < 0.3)
                    continue;
                p.setPen(QPen(Style::alpha(Style::cyan, int(255 * al)), 1.0));
                p.drawLine(p1, p2);
            }
        }
    }
    p.restore();
}

/* Roue à 5 branches (comme sur la vraie voiture), qui tourne. */
void Vehicule3D::roue(QPainter &p, const Camera &cam, double x, double z, double angle,
                      double opacite) const
{
    const double R = RAYON_ROUE;
    auto cercle = [&](double r, double dz, int n) {
        QVector<V3> pts;
        for (int i = 0; i <= n; i++) {
            const double a = 2.0 * PI * i / n;
            pts.append(V3{x + r * std::cos(a), R + r * std::sin(a), z + dz});
        }
        return pts;
    };
    trait(p, cam, cercle(R, -0.04, 28), COULEUR_ROUE, 1.5, 0.95 * opacite);   /* pneu */
    trait(p, cam, cercle(R, 0.04, 28), COULEUR_ROUE, 1.5, 0.95 * opacite);
    trait(p, cam, cercle(R * 0.72, 0.0, 20), COULEUR_ROUE, 1.1, 0.6 * opacite); /* jante */
    for (int s = 0; s < 5; s++) {
        const double a = -angle + s * 2.0 * PI / 5.0;
        trait(p, cam, {V3{x + R * 0.12 * std::cos(a), R + R * 0.12 * std::sin(a), z},
                       V3{x + R * 0.72 * std::cos(a), R + R * 0.72 * std::sin(a), z}},
              COULEUR_ROUE, 1.6, 0.8 * opacite);
    }
}

void Vehicule3D::dessiner(QPainter &p, const Camera &cam, double angleRoues, double scan,
                          double opacite) const
{
    if (stations.isEmpty() || opacite <= 0.0)
        return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setCompositionMode(QPainter::CompositionMode_Plus);   /* effet hologramme */

    /* Roues */
    roue(p, cam, ROUE_AV_X, ROUE_AV_Z, angleRoues, opacite);
    roue(p, cam, ROUE_AV_X, -ROUE_AV_Z, angleRoues, opacite);
    roue(p, cam, ROUE_AR_X, ROUE_AR_Z, angleRoues, opacite);
    roue(p, cam, ROUE_AR_X, -ROUE_AR_Z, angleRoues, opacite);

    /* Caisse : sections transversales (une sur deux) */
    for (int i = 0; i < stations.size(); i += 2) {
        QVector<V3> pts = stations[i].anneau;
        pts.append(pts.first());
        QVector<double> us(pts.size(), stations[i].u);
        traitZones(p, cam, pts, us, 1.1, 0.6 * opacite);
    }

    /* Caisse : lignes de l'avant vers l'arrière */
    QVector<double> us;
    for (const Station &s : stations)
        us.append(s.u);
    for (int k = 0; k < NB_COTES; k++) {
        QVector<V3> pts;
        for (const Station &s : stations)
            pts.append(s.anneau[k]);
        traitZones(p, cam, pts, us, 1.2, opacite);
    }

    /* Contour des passages de roue, des deux côtés */
    for (double x : {ROUE_AV_X, ROUE_AR_X}) {
        const double zc = demiLargeur(uDe(x)) * 0.97;
        for (double cote : {1.0, -1.0}) {
            QVector<V3> arc;
            for (int i = 0; i <= 20; i++) {
                const double a = PI * i / 20;
                arc.append(V3{x + (RAYON_ROUE + 0.06) * std::cos(a),
                              RAYON_ROUE + (RAYON_ROUE + 0.06) * std::sin(a), cote * zc});
            }
            trait(p, cam, arc, Style::cyan, 1.6, 0.9 * opacite);
        }
    }

    /* Plaques « 8 » jaunes sur les portières */
    const double uN = 0.57, xN = xDe(uN);
    for (double cote : {1.0, -1.0}) {
        const double zN = cote * demiLargeur(uN) * 0.99;
        const QPointF plaque[4] = {projeter(cam, V3{xN - 0.12, 0.35, zN}), projeter(cam, V3{xN + 0.12, 0.35, zN}),
                                   projeter(cam, V3{xN + 0.12, 0.62, zN}), projeter(cam, V3{xN - 0.12, 0.62, zN})};
        p.setPen(Qt::NoPen);
        p.setBrush(Style::alpha(COULEUR_NUMERO, int(140 * opacite)));
        p.drawPolygon(plaque, 4);
        trait(p, cam, {V3{xN - 0.12, 0.35, zN}, V3{xN + 0.12, 0.35, zN}, V3{xN + 0.12, 0.62, zN},
                       V3{xN - 0.12, 0.62, zN}, V3{xN - 0.12, 0.35, zN}},
              COULEUR_NUMERO, 1.6, 0.95 * opacite);
    }

    /* Phares à l'avant */
    const double xP = xDe(0.045);
    for (double cote : {1.0, -1.0})
        trait(p, cam, {V3{xP, 0.50, cote * 0.20}, V3{xP, 0.50, cote * 0.38}},
              Qt::white, 2.6, 0.95 * opacite);

    /* Anneau de scan qui parcourt la caisse */
    const int i = qBound(0, int(scan * (stations.size() - 1) + 0.5), stations.size() - 1);
    QVector<V3> pts = stations[i].anneau;
    pts.append(pts.first());
    trait(p, cam, pts, Qt::white, 1.8, 0.95 * opacite);

    p.restore();
}

static V3 moins(const V3 &a, const V3 &b) { return V3{a.x - b.x, a.y - b.y, a.z - b.z}; }
static double scalaire(const V3 &a, const V3 &b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 vectoriel(const V3 &a, const V3 &b)
{
    return V3{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
static V3 unitaire(const V3 &a)
{
    const double l = std::sqrt(scalaire(a, a));
    return l > 1e-9 ? V3{a.x / l, a.y / l, a.z / l} : a;
}

V3 Vehicule3D::positionCamera(const Camera &cam)
{
    const double ct = std::cos(cam.tangage), st = std::sin(cam.tangage);
    const double cl = std::cos(cam.lacet), sl = std::sin(cam.lacet);
    return V3{cam.distance * ct * sl, cam.distance * st + cam.hauteurCible, cam.distance * ct * cl};
}

/* Facettes translucides, plus lumineuses sur les bords (effet de
 * contour d'hologramme), atténuées quand elles sont de dos. */
void Vehicule3D::dessinerVolume(QPainter &p, const Camera &cam, double opacite) const
{
    if (stations.size() < 2 || opacite <= 0.0)
        return;
    const V3 oeil = positionCamera(cam);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setCompositionMode(QPainter::CompositionMode_Plus);
    p.setPen(Qt::NoPen);

    for (int i = 0; i + 1 < stations.size(); i++) {
        const double u = (stations[i].u + stations[i + 1].u) / 2.0;
        const double axeY = (haut(u) + bas(u)) / 2.0;
        for (int k = 0; k < NB_COTES; k++) {
            const V3 &a = stations[i].anneau[k];
            const V3 &b = stations[i + 1].anneau[k];
            const V3 &c = stations[i + 1].anneau[(k + 1) % NB_COTES];
            const V3 &d = stations[i].anneau[(k + 1) % NB_COTES];
            const V3 centre{(a.x + b.x + c.x + d.x) / 4, (a.y + b.y + c.y + d.y) / 4,
                            (a.z + b.z + c.z + d.z) / 4};
            const int z = zone(centre, u);
            if (z == 0)
                continue;
            V3 n = unitaire(vectoriel(moins(b, a), moins(d, a)));
            if (scalaire(n, moins(centre, V3{centre.x, axeY, 0})) < 0)   /* normale vers l'extérieur */
                n = V3{-n.x, -n.y, -n.z};
            const double nv = scalaire(n, unitaire(moins(oeil, centre)));
            const double bord = 1.0 - std::fabs(nv);
            const double base = (z == 1) ? 0.20 : (z == 2) ? 0.09 : 0.18;
            const double alpha = base * (0.35 + 1.6 * bord * bord) * (nv > 0 ? 1.0 : 0.25) * opacite;
            const QColor coul = (z == 1) ? QColor(40, 130, 255)
                              : (z == 2) ? QColor(120, 220, 255) : QColor(180, 215, 255);
            const QPointF quad[4] = {projeter(cam, a), projeter(cam, b), projeter(cam, c), projeter(cam, d)};
            p.setBrush(Style::alpha(coul, int(255 * std::min(1.0, alpha))));
            p.drawPolygon(quad, 4);
        }
    }
    p.restore();
}

V3 Vehicule3D::ancre(int i) const
{
    switch (i) {
    case 0:  return V3{ROUE_AV_X, RAYON_ROUE, ROUE_AV_Z + 0.1};
    case 1:  return V3{xDe(0.45), haut(0.45) - 0.05, 0.0};
    case 2:  return V3{xDe(0.85), 0.75, 0.0};
    default: return V3{ROUE_AR_X, RAYON_ROUE, ROUE_AR_Z + 0.1};
    }
}
