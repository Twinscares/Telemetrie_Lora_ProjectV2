#ifndef JAUGE_H
#define JAUGE_H

#include <QColor>
#include <QString>
#include <QPainter>
#include <QRectF>
#include <QWidget>

/* Jauge circulaire (240°) façon combiné d'instruments : graduations
 * lumineuses, arc en dégradé, pointe brillante, chiffres au centre.
 * En mode « principal » (vitesse) : plus grande, avec Bouzette en bas. */
class Jauge : public QWidget
{
    Q_OBJECT
public:
    Jauge(const QString &titre, const QString &unite, double min, double max,
          const QColor &debut, const QColor &fin, QWidget *parent = nullptr);

    void setValeur(double valeur);               /* nouvelle valeur cible */
    void setOrigine(double origine);             /* point de départ de l'arc */
    void setCouleurNegative(const QColor &c, const QString &libelle = QString());
    void setPrincipale(bool oui);                /* jauge centrale (vitesse) */
    void setSections(int n);                     /* nombre d'intervalles chiffrés */
    void setTexteSecondaire(const QString &t);   /* pastille (ex. tr/min) */
    void setActif(bool actif);                   /* false = signal perdu, grisé */
    bool animer();
    double valeurAffichee() const { return affiche; }
    bool aUneValeur() const { return recu; }                               /* une étape d'animation */
    void balayer();                              /* auto-test : max puis retour */
    void reinitialiser();        /* état du lancement (affiche « -- ») */

    QSize sizeHint() const override { return QSize(320, 320); }
    QSize minimumSizeHint() const override { return QSize(180, 180); }

    void dessiner(QPainter &p, const QRectF &zone);   /* aussi utilisé par la scène 3D */

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    double fraction(double v) const;
    QString abrege(double v) const;
    QColor couleurA(double f, bool neg) const;

    QString titre;
    QString unite;
    QString secondaire;
    QString libelleNegatif;
    double vmin;
    double vmax;
    double origine;
    QColor debut;
    QColor fin;
    QColor negative;
    bool aNegative = false;
    bool principale = false;
    bool actif = true;
    int sections = 4;
    double cible = 0.0;
    double affiche = 0.0;
    bool recu = false;
    int balayage = 0;            /* 0 = normal, 1 = montée, 2 = descente */
    double valeurReelle = 0.0;   /* donnée reçue pendant le balayage */
    bool reelRecu = false;
};

#endif // JAUGE_H
