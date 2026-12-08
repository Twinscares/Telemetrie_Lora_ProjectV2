#ifndef ENREGISTREUR_H
#define ENREGISTREUR_H

/* Enregistrement d'une course dans un fichier CSV.
 *
 * Une ligne par message reçu, du « Connecter » au « Déconnecter » :
 *   temps_s;heure;regime_trmin;vitesse_kmh;puissance_W;batterie_pct;couple
 * Le fichier est créé au premier message (pas de fichier vide) dans
 * ~/Bouzette_courses/course_AAAA-MM-JJ_HHhMM.csv et écrit au fil de l'eau :
 * une coupure de courant ne fait perdre que la dernière ligne.
 */

#include <QElapsedTimer>
#include <QFile>
#include <QString>

class Enregistreur
{
public:
    static QString dossier();            /* ~/Bouzette_courses (créé si besoin) */

    /* Ajoute une mesure ; une valeur NaN (inconnue) laisse la case vide. */
    void ajouter(double regime, double vitesse, double puissance,
                 double batterie, double couple);
    void arreter();                       /* ferme le fichier en cours */

    bool actif() const { return fichier.isOpen(); }
    QString chemin() const { return fichier.fileName(); }
    int lignes() const { return nbLignes; }

private:
    QFile fichier;
    QElapsedTimer debut;
    int nbLignes = 0;
};

#endif
