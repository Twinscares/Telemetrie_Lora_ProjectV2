/* Petite scène 3D dessinée avec QPainter (aucun module Qt en plus) :
 * Bouzette en hologramme filaire, roues qui tournent, sol en perspective
 * qui défile avec la vitesse, anneau de scan. */
#ifndef VEHICULE3D_H
#define VEHICULE3D_H

#include <QPainter>
#include <QPointF>
#include <QRectF>
#include <QVector>

struct V3 {
    double x, y, z;
};

/* Caméra en orbite autour du véhicule. */
struct Camera {
    double lacet = 0.6;      /* rotation autour du véhicule (radians) */
    double tangage = 0.25;   /* inclinaison vers le bas (radians) */
    double distance = 6.0;   /* recul */
    double hauteurCible = 0.6;
    QPointF centre;          /* point de l'écran où se trouve le véhicule */
    double focale = 1000.0;  /* zoom (pixels) */
};

class Vehicule3D
{
public:
    Vehicule3D();

    /* Projette un point 3D à l'écran ; profondeur > 0 devant la caméra. */
    static QPointF projeter(const Camera &cam, const V3 &v, double *profondeur = nullptr);

    /* Sol quadrillé ; decalage = défilement (suit la vitesse). */
    void dessinerSol(QPainter &p, const Camera &cam, double decalage, double opacite) const;

    /* Véhicule ; angleRoues en radians, scan entre 0 et 1. */
    void dessiner(QPainter &p, const Camera &cam, double angleRoues, double scan,
                  double opacite) const;

    /* Surfaces translucides de la caisse (effet hologramme plein), à
     * dessiner avant dessiner(). */
    void dessinerVolume(QPainter &p, const Camera &cam, double opacite) const;

    /* Position de la caméra dans le monde 3D. */
    static V3 positionCamera(const Camera &cam);

    /* Points d'accroche des étiquettes (0 roue avant, 1 cockpit, 2 moteur, 3 roue arrière). */
    V3 ancre(int i) const;

private:
    struct Station {
        double u;               /* position le long du véhicule (0 = nez, 1 = arrière) */
        QVector<V3> anneau;     /* section transversale */
    };
    void trait(QPainter &p, const Camera &cam, const QVector<V3> &pts,
               const QColor &c, double epaisseur, double alpha) const;
    /* Trait coloré par zone : caisse, vitrage, panneau blanc ; caché dans
     * les passages de roue. */
    void traitZones(QPainter &p, const Camera &cam, const QVector<V3> &pts,
                    const QVector<double> &us, double epaisseur, double alpha) const;
    void roue(QPainter &p, const Camera &cam, double x, double z, double angle,
              double opacite) const;

    QVector<Station> stations;
};

#endif // VEHICULE3D_H
