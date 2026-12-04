/* Forme de Bouzette (relevée sur les photos), utilisée par la scène 3D.
 * Unités ≈ mètres. X : de -1,3 (nez) à +1,3 (arrière), Y : hauteur
 * au-dessus du sol, Z : largeur. */
#ifndef PROFIL_BOUZETTE_H
#define PROFIL_BOUZETTE_H

#include <algorithm>
#include <cmath>

namespace Profil {

const double LONGUEUR = 2.6;

/* Caisse, à 9 positions régulières du nez (0) à l'arrière (1) :
 * nez bas et arrondi, long pare-brise qui monte jusqu'au point haut
 * vers l'arrière, puis arrière en pente. */
const double HAUT[9]  = {0.53, 0.81, 0.96, 1.08, 1.18, 1.26, 1.24, 0.88, 0.58};
const double BAS[9]   = {0.38, 0.12, 0.09, 0.09, 0.09, 0.09, 0.09, 0.10, 0.12};
const double LARGE[9] = {0.36, 0.55, 0.58, 0.56, 0.52, 0.48, 0.45, 0.42, 0.38};

/* Roues (4 roues à 5 branches) */
const double RAYON_ROUE = 0.28;
const double ROUE_AV_X = (0.145 - 0.5) * LONGUEUR, ROUE_AV_Z = 0.50;
const double ROUE_AR_X = (0.840 - 0.5) * LONGUEUR, ROUE_AR_Z = 0.40;

/* Vitrage (pare-brise + vitres latérales) et panneau blanc arrière */
const double LIGNE_VITRES = 0.84;            /* hauteur du bas des vitres */
const double VITRES_DEBUT = 0.15, VITRES_FIN = 0.71;

/* Interpolation lisse (Catmull-Rom) dans un des tableaux ci-dessus. */
inline double lire(const double t[9], double u)
{
    u = std::max(0.0, std::min(1.0, u)) * 8.0;
    const int i = std::min(7, int(u));
    const double f = u - i;
    const double p0 = t[std::max(0, i - 1)], p1 = t[i], p2 = t[i + 1], p3 = t[std::min(8, i + 2)];
    return 0.5 * ((2 * p1) + (-p0 + p2) * f + (2 * p0 - 5 * p1 + 4 * p2 - p3) * f * f
                  + (-p0 + 3 * p1 - 3 * p2 + p3) * f * f * f);
}

inline double haut(double u) { return lire(HAUT, u); }
inline double bas(double u) { return lire(BAS, u); }
inline double demiLargeur(double u) { return lire(LARGE, u); }
inline double xDe(double u) { return (u - 0.5) * LONGUEUR; }
inline double uDe(double x) { return x / LONGUEUR + 0.5; }

} // namespace Profil

#endif // PROFIL_BOUZETTE_H
