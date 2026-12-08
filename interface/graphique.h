#ifndef GRAPHIQUE_H
#define GRAPHIQUE_H

#include <QColor>
#include <QString>
#include <QVector>
#include <QPainter>
#include <QRectF>
#include <QWidget>

/* Courbe lissée de la dernière minute, avec remplissage en dégradé. */
class Graphique : public QWidget
{
    Q_OBJECT
public:
    Graphique(const QString &titre, const QString &unite, const QColor &couleur,
              QWidget *parent = nullptr);
    void ajouter(double valeur);
    void vider() { points.clear(); update(); }
    /* Deuxième échelle à droite : valeur × facteur, dans une autre unité
     * (ex. régime en tr/min à gauche, vitesse en km/h à droite). */
    void setAxeDroit(const QString &unite2, double facteur) { uniteDroite = unite2; facteurDroit = facteur; }
    /* Légende de la zone sous zéro (ex. « récupération » pour la puissance). */
    void setZoneNegative(const QString &nom) { nomNegatif = nom; }

    QSize sizeHint() const override { return QSize(420, 220); }
    QSize minimumSizeHint() const override { return QSize(240, 150); }

    void dessiner(QPainter &p, const QRectF &zone);   /* aussi utilisé par la scène 3D */

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    struct Point {
        qint64 t;      /* ms depuis 1970 */
        double v;
    };
    QString titre;
    QString unite;
    QColor couleur;
    QVector<Point> points;
    QString uniteDroite;
    double facteurDroit = 0.0;
    QString nomNegatif;
};

#endif // GRAPHIQUE_H
