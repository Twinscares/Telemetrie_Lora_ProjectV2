#ifndef SILHOUETTE_H
#define SILHOUETTE_H

#include <QPainter>
#include <QPixmap>
#include <QPointF>
#include <QRectF>
#include <QSizeF>

/* Bouzette en hologramme, rendue à partir du modèle 3D Meshy sous
 * NB_VUES angles (un tous les PAS_VUES degrés), sur fond noir.
 * Les images sont dans le programme (ressources.qrc, dossier vues/). */
const int    NB_VUES = 90;
const double PAS_VUES = 4.0;
const double LACET_VUE_0 = 250.0;   /* angle de la vue 0 (de face, 3/4) */

/* Vue numéro i (0 à NB_VUES-1), gardée en mémoire après le 1er chargement. */
QPixmap vueBouzette(int i);

/* Vue i déjà mise à la taille d'affichage (au plus 720 px de large).
 * Les 90 vues sont gardées à cette taille : pendant la rotation, plus de
 * décodage JPEG ni de mise à l'échelle à chaque image. La taille gardée
 * ne change que si l'affichage varie de plus de 15 %. */
QPixmap vueBouzetteAdaptee(int i, const QSizeF &voulue);

/* Prépare jusqu'à n vues manquantes à la taille courante ;
 * renvoie le nombre de vues qui restent à préparer. */
int prechargerVues(int n);

/* Vue de face (vue 0). */
const QPixmap &photoBouzette();

/* Hauteur / largeur des vues. */
double rapportBouzette();

/* Position, dans une vue affichée en taille « taille », d'un point du
 * modèle 3D (coordonnées normalisées : longueur -1..1, nez vers -x,
 * y vers le haut), pour un angle de caméra lacetDeg. */
QPointF projeterSurVue(double x, double y, double z, double lacetDeg, const QSizeF &taille);

/* Dessine la vue de face dans la boîte (lumière additive : le fond noir
 * disparaît), sans déformation, posée en bas au centre. */
void dessinerBouzette(QPainter &p, const QRectF &boite);

#endif // SILHOUETTE_H
