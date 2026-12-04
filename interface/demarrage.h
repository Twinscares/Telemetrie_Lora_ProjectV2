#ifndef DEMARRAGE_H
#define DEMARRAGE_H

#include <QElapsedTimer>
#include <QWidget>

class QTimer;

/* Écran de démarrage animé (≈ 4 s), affiché par-dessus le tableau de bord :
 * Bouzette se dessine, le nom apparaît, initialisation, puis fondu.
 * Un clic ou une touche le passe. */
class EcranDemarrage : public QWidget
{
    Q_OBJECT
public:
    explicit EcranDemarrage(QWidget *parent = nullptr);

signals:
    void termine();

protected:
    void paintEvent(QPaintEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;

private slots:
    void avancer();

private:
    void terminer();

    QElapsedTimer chrono;
    QTimer *minuterie;
    bool fini = false;
};

#endif // DEMARRAGE_H
