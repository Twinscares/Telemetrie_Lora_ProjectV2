#ifndef COURSE_H
#define COURSE_H

/* Revoir une course enregistrée (fichier CSV de l'Enregistreur).
 *
 * FenetreCourse : fenêtre « Courses » ouverte depuis le pied de page.
 *   - bilan : durée, distance, vitesses max et moyenne, régime max,
 *     puissance max, énergie consommée, batterie début → fin ;
 *   - courbes de toute la course (vitesse, régime, puissance, batterie)
 *     sur le même axe de temps, avec un curseur qui suit la souris.
 */

#include <QDialog>
#include <QVector>
#include <QWidget>

class QLabel;

struct Mesure {
    double t;              /* secondes depuis le début de la course */
    double regime;         /* tr/min   (NaN = inconnu) */
    double vitesse;        /* km/h */
    double puissance;      /* W */
    double batterie;       /* % */
};

class VueCourse : public QWidget
{
    Q_OBJECT
public:
    explicit VueCourse(QWidget *parent = nullptr);
    void setMesures(const QVector<Mesure> &m);

protected:
    void paintEvent(QPaintEvent *) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *) override;

private:
    struct Bilan {
        double duree = 0, distance = 0, vMax = 0, vMoy = 0, rMax = 0,
               pMax = 0, energie = 0, battDebut = -1, battFin = -1;
    };
    Bilan calculerBilan() const;
    QRectF zoneCourbes() const;
    double xDe(double t, const QRectF &z) const;

    QVector<Mesure> mesures;
    double sourisX = -1;
};

class FenetreCourse : public QDialog
{
    Q_OBJECT
public:
    explicit FenetreCourse(QWidget *parent = nullptr);
    bool charger(const QString &chemin);     /* false si illisible */
    bool chargerDerniere();                  /* course la plus récente */

private:
    void choisir();

    VueCourse *vue;
    QLabel *nomFichier;
};

#endif
