#ifndef TUILE_H
#define TUILE_H

#include <QColor>
#include <QString>
#include <QPainter>
#include <QRectF>
#include <QWidget>

/* Tuile « valeur + barre segmentée » (utilisée pour le couple). */
class Tuile : public QWidget
{
    Q_OBJECT
public:
    Tuile(const QString &titre, const QString &unite, double max,
          const QColor &debut, const QColor &fin, QWidget *parent = nullptr);

    void setValeur(double valeur);
    void setActif(bool actif);   /* false = signal perdu, grisé */
    bool animer();
    double valeurAffichee() const { return affiche; }
    bool aUneValeur() const { return recu; }
    void balayer();              /* auto-test : se remplit puis se vide */
    void reinitialiser();        /* état du lancement (affiche « -- ») */

    QSize sizeHint() const override { return QSize(300, 220); }
    QSize minimumSizeHint() const override { return QSize(200, 150); }

    void dessiner(QPainter &p, const QRectF &zone);   /* aussi utilisé par la scène 3D */

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString titre;
    QString unite;
    double vmax;
    QColor debut;
    QColor fin;
    double cible = 0.0;
    double affiche = 0.0;
    bool recu = false;
    bool actif = true;
    int balayage = 0;
    double valeurReelle = 0.0;
    bool reelRecu = false;
};

#endif // TUILE_H
