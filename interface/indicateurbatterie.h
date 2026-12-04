#ifndef INDICATEURBATTERIE_H
#define INDICATEURBATTERIE_H

#include <QPainter>
#include <QRectF>
#include <QWidget>

/* Batterie en anneau segmenté (même forme que les jauges), couleur selon
 * le niveau, pourcentage et petite icône de pile au centre. */
class IndicateurBatterie : public QWidget
{
    Q_OBJECT
public:
    explicit IndicateurBatterie(QWidget *parent = nullptr);

    void setPourcent(int pourcent);
    void setActif(bool actif);   /* false = signal perdu, grisé */
    bool animer();
    double valeurAffichee() const { return affiche; }
    bool aUneValeur() const { return recu; }
    void balayer();              /* auto-test : se remplit puis se vide */
    void reinitialiser();        /* état du lancement (affiche « -- ») */

    QSize sizeHint() const override { return QSize(320, 320); }
    QSize minimumSizeHint() const override { return QSize(180, 180); }

    void dessiner(QPainter &p, const QRectF &zone);   /* aussi utilisé par la scène 3D */

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    double cible = 0.0;
    double affiche = 0.0;
    bool recu = false;
    bool actif = true;
    int balayage = 0;
    double valeurReelle = 0.0;
    bool reelRecu = false;
};

#endif // INDICATEURBATTERIE_H
