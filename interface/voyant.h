#ifndef VOYANT_H
#define VOYANT_H

#include <QColor>
#include <QString>
#include <QWidget>

/* Pastille d'état avec un point lumineux qui pulse. */
class Voyant : public QWidget
{
    Q_OBJECT
public:
    explicit Voyant(QWidget *parent = nullptr);

    void setEtat(const QString &texte, const QColor &couleur, bool pulsation);
    void flash();          /* éclair bref à chaque message reçu */
    void tick();           /* une étape d'animation */

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    QString texte;
    QColor couleur;
    bool pulsation = false;
    double phase = 0.0;
    double eclat = 0.0;
};

#endif // VOYANT_H
