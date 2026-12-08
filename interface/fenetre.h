#ifndef FENETRE_H
#define FENETRE_H

#include "vehicule3d.h"
#include "enregistreur.h"
#include <QtNumeric>

#include <QDateTime>
#include <QElapsedTimer>
#include <QPixmap>
#include <QPointer>
#include <QThread>
#include <QTransform>
#include <QVector>
#include <QWidget>
#include <vector>

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;
class QTimer;
class EcranDemarrage;
class Graphique;
class IndicateurBatterie;
class Jauge;
class Tuile;
class Voyant;
class MoniteurSysteme;

/* Thread qui attend les messages LoRa (llcc68.c) sans bloquer la fenêtre. */
class ThreadReception : public QThread
{
    Q_OBJECT
public:
    explicit ThreadReception(const QString &port, QObject *parent = nullptr);
    void arreter();
    QString portUtilise() const { return port; }

signals:
    void connecte();
    void messageRecu(const QString &texte);
    void erreur(const QString &message);
    void etat(const QString &message);          /* recherche automatique en cours */
    void info(const QString &message);          /* note pour le journal, sans changer l'état */
    void portTrouve(const QString &port);

protected:
    void run() override;

private:
    QString port;
    std::vector<char> tampon;
};

/* Tableau de bord en trois scènes que l'on fait défiler (molette, flèches,
 * points à droite) : 0 = véhicule 3D, 1 = tableau de bord, 2 = analyse. */
class Fenetre : public QWidget
{
    Q_OBJECT
public:
    explicit Fenetre(bool intro = true, QWidget *parent = nullptr);
    ~Fenetre() override;

protected:
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void mousePressEvent(QMouseEvent *event) override;
    void mouseMoveEvent(QMouseEvent *event) override;
    void mouseReleaseEvent(QMouseEvent *event) override;

private slots:
    void basculerConnexion();
    void rafraichirPorts();
    void surConnexion();
    void traiterMessage(const QString &texte);
    void surErreur(const QString &message);
    void animer();
    void majStatistiques();
    void basculerPleinEcran();
    void lancerAutoTest();
    void changerTaille(double pas);   /* Ctrl + / - / 0 */

private:
    QLabel *creerPuce(const QString &texte);
    void arreterReception();
    void remiseAZero();             /* comme au lancement de l'interface */
    void journaliser(const QString &texte);
    void majBoutonConnexion(bool actif);
    void construireFond();
    void setSignal(bool ok);
    void allerScene(int n);

    Camera camera(double t) const;
    void dessinerAccueil(QPainter &p, const Camera &cam, double d, double t);
    void dessinerCarteLiaison(QPainter &p, const QRectF &r);
    void dessinerCarteSession(QPainter &p, const QRectF &r);
    void dessinerNavigation(QPainter &p);
    double progressionArrivee() const;
    void dessinerExplicationLora(QPainter &p, double t);   /* explication_lora.cpp */
    bool surVoiture(const QPointF &pos) const;
    void ouvrirLora(const QPointF &depuis);
    void fermerLora();
    void dessinerHologramme(QPainter &p, double t, double opacite);
    void dessinerProjecteur(QPainter &p, const QPointF &centre, double rayon, double hautFaisceau,
                            double largeurHaut, double t, double opacite);

    /* En-tête et pied de page */
    QComboBox *choixPort;
    QPushButton *boutonConnexion;
    QPushButton *boutonRafraichir;
    QPushButton *boutonJournal;
    QPushButton *boutonCourses;   /* revoir une course enregistrée */
    QLabel *puceRec;              /* « ● ENREGISTREMENT » pendant la course */
    Voyant *voyant;
    QLabel *puceMessages;
    QLabel *puceDebit;
    QLabel *puceDernier;
    QLabel *puceHeure;
    QLabel *labelDate;
    QLabel *puceAide;
    QPlainTextEdit *journal;
    MoniteurSysteme *moniteur;      /* CPU / RAM du PC, en bas à gauche */
    int toursStats = 0;
    QWidget *zoneScene;             /* emplacement réservé aux scènes */

    /* Instruments (dessinés dans la scène, jamais affichés seuls) */
    Jauge *jaugeVitesse;
    Jauge *jaugePuissance;
    IndicateurBatterie *batterie;
    Tuile *tuileCouple;
    Graphique *graphVitesse;
    Graphique *graphPuissance;

    QTimer *animation;
    QTimer *secondes;
    QPointer<EcranDemarrage> demarrage;
    QPixmap fondCache;

    /* Scène 3D et défilement */
    Vehicule3D vehicule;
    QElapsedTimer horloge;
    qint64 dernierPas = 0;
    qint64 debutIntro = -1;
    double scene = 0.0;             /* position affichée (lissée) */
    int sceneCible = 0;
    int cumulMolette = 0;
    QElapsedTimer delaiMolette;
    double angleRoues = 0.0;
    double defilementSol = 0.0;
    double lacetOrbite = 0.0;       /* rotation autour de la voiture */
    double tangageOrbite = 0.0;     /* vue de plus haut / plus bas */
    double lacetVue = 250.0;        /* angle de la vue affichée (degrés) */
    bool vuesPretes = false;        /* 90 vues du véhicule préparées */
    bool rotationAuto = true;       /* la voiture tourne en permanence (bouton 360° pour arrêter) */
    QElapsedTimer depuisGeste;
    QRectF zoneBouton360;
    QRectF zoneBoutonCourses, zoneBoutonJournal;   /* sous la vitesse */
    double parallaxeX = 0.0, parallaxeY = 0.0;
    double cibleParallaxeX = 0.0, cibleParallaxeY = 0.0;
    bool glisse = false;
    QPointF dernierePosition;
    QVector<QRectF> zonesNavigation;

    /* Vue « liaison LoRa » (clic sur la voiture) */
    double ouvertureLora = 0.0, cibleLora = 0.0, debutLora = 0.0;
    QPointF centreLora;
    QRectF zoneRetourLora;
    QPointF positionAppui;
    double deplacementAppui = 0.0;
    QString dernierMessage;
    QRectF rectHolo;                /* place de l'hologramme à l'écran */
    QTransform transHolo;           /* son inclinaison 3D */

    /* Réception */
    ThreadReception *reception = nullptr;
    QDateTime derniereReception;
    QVector<qint64> horodatages;    /* réceptions de la dernière minute */
    int nbMessages = 0;
    int regime = -1;                /* tr/min reçus (-1 = pas encore) */
    double dernierePuissance = qQNaN(), derniereBatterie = qQNaN(), dernierCouple = qQNaN();
    Enregistreur enregistreur;      /* course en cours, dans ~/Bouzette_courses */

    /* Bilan de la session (vue Analyse) */
    QDateTime debutSession;
    /* Bilan de la session (remis à zéro à la déconnexion) */
    struct BilanSession {
        double rMax = 0, rSomme = 0; int rN = 0;          /* régime, tr/min */
        double vMax = 0;                                    /* vitesse, km/h */
        double pMax = 0, pSomme = 0; int pN = 0;          /* puissance, W */
        double cMax = 0; int cN = 0;                       /* couple */
        double distanceKm = 0, energieWh = 0;              /* intégrés message après message */
        double battDebut = -1, battFin = -1;               /* % */
        qint64 tPrecMs = 0;
        double vPrec = -1, pPrec = qQNaN();
    } bilan;
    bool signalOk = true;
};

#endif // FENETRE_H
