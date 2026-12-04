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
};

#endif // GRAPHIQUE_H
