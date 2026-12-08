#include "fenetre.h"
#include "course.h"
#include "demarrage.h"
#include "graphique.h"
#include "indicateurbatterie.h"
#include "jauge.h"
#include "lora_rx.h"
#include "silhouette.h"
#include "style.h"
#include "tuile.h"
#include "voyant.h"

#include <QComboBox>
#include <QImage>
#include <QFontMetricsF>
#include <QMouseEvent>
#include <QTransform>
#include <QWheelEvent>
#include <QDir>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QFile>
#include <QLocale>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPaintEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadialGradient>
#include <QResizeEvent>
#include <QShortcut>
#include <QStyle>
#include <QTimer>
#include <QProcess>
#include <QSettings>
#include <QCoreApplication>
#include <QVBoxLayout>

#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <initializer_list>
#include <cmath>
#include <cstring>

/* ------------------------------------------------------------------ */
/* Réglages d'affichage (à adapter si besoin)                          */
/* ------------------------------------------------------------------ */
/* Conversion régime moteur -> vitesse (mesures de Bouzette) :
 * pignon 11 dents, couronne 74 dents, pneu 90/80-16 (diamètre 550 mm). */
static const double DENTS_PIGNON    = 11.0;
static const double DENTS_COURONNE  = 74.0;
static const double DIAMETRE_ROUE_M = (16.0 * 25.4 + 2.0 * 90.0 * 0.80) / 1000.0;   /* 0,550 m */
static const double KMH_PAR_TRMIN   = DENTS_PIGNON / DENTS_COURONNE
                                      * 3.141592653589793 * DIAMETRE_ROUE_M * 60.0 / 1000.0;

static const double VITESSE_MAX    = 60;      /* échelle de la jauge vitesse (km/h) */
static const int    SECTIONS_VITESSE = 6;     /* chiffres tous les 10 km/h */
static const char  *UNITE_VITESSE  = "km/h";
static const double COUPLE_MAX     = 6000;    /* échelle du couple (à ajuster) */
static const double PUISSANCE_MIN  = -1000;   /* négatif = récupération */
static const double PUISSANCE_MAX  = 5000;
static const double SIGNAL_PERDU_S = 3.0;     /* sans message depuis… → grisé */

/* ================================================================== */
/* Thread de réception                                                */
/* ================================================================== */

ThreadReception::ThreadReception(const QString &port, QObject *parent)
    : QThread(parent), port(port), tampon(65537)
{
}

void ThreadReception::arreter()
{
    requestInterruption();
    lora_demander_arret();      /* recevoir_message rend la main en 0,2 s */
}

void ThreadReception::run()
{
    lora_reinitialiser_arret();

    /* Mode automatique : écouter chaque port série jusqu'à trouver celui
     * d'où arrivent des données LoRa (lignes « rssi: », #DEB#, #FIN#). */
    if (port.startsWith("Auto")) {
        QString trouve;
        int tour = 0;
        while (trouve.isEmpty() && !isInterruptionRequested()) {
            const QStringList ports = QDir("/dev").entryList(
                QStringList() << "ttyUSB*" << "ttyACM*", QDir::System, QDir::Name);
            if (ports.isEmpty())
                emit etat(QString("Aucune carte USB branchée"));
            QString refus;
            for (const QString &p : ports) {
                if (isInterruptionRequested())
                    break;
                const QString chemin = "/dev/" + p;
                emit etat(QString("Recherche de la radio : %1…").arg(chemin));
                const QByteArray c = chemin.toLocal8Bit();
                const int r = lora_sonder(c.constData(), 2500);
                if (r == 2) {
                    trouve = chemin;
                    break;
                }
                if (r < 0 && errno == EACCES)
                    refus = chemin;
            }
            if (!trouve.isEmpty() || isInterruptionRequested())
                break;
            tour++;
            if (!refus.isEmpty())
                emit etat(QString("Accès refusé à %1 (droits du port série)").arg(refus));
            else
                emit etat(QString("Aucune donnée radio (essai %1) : l'émetteur tourne-t-il ?").arg(tour));
            for (int i = 0; i < 10 && !isInterruptionRequested(); i++)
                msleep(100);
        }
        if (trouve.isEmpty())
            return;
        port = trouve;
        emit portTrouve(trouve);
    }

    const QByteArray nom = port.toLocal8Bit();
    void *ser = lora_ouvrir(nom.constData(), 9600);
    if (ser == nullptr) {
        emit erreur(QString("Impossible d'ouvrir %1 : %2")
                    .arg(port, QString::fromLocal8Bit(std::strerror(errno))));
        return;
    }
    emit connecte();

    while (!isInterruptionRequested()) {
        const int r = lora_recevoir(ser, tampon.data(), tampon.size());
        if (r == 1) {
            emit messageRecu(QString::fromUtf8(tampon.data()));
        } else if (r == -1) {
            /* Erreur du port série (carte débranchée, coupure USB) :
             * on ferme et on rouvre le même port jusqu'à ce qu'il revienne,
             * au lieu d'arrêter la réception. */
            emit info(QString("Carte LoRa perdue (%1) : reconnexion…")
                      .arg(QString::fromUtf8(lora_erreur(r))));
            lora_fermer(ser);
            ser = nullptr;
            while (ser == nullptr && !isInterruptionRequested()) {
                for (int i = 0; i < 10 && !isInterruptionRequested(); i++)
                    msleep(100);
                ser = lora_ouvrir(nom.constData(), 9600);
            }
            if (ser == nullptr)
                return;
            emit info(QString("Carte LoRa reconnectée sur %1").arg(port));
        } else if (r < 0) {
            /* Message abîmé par la radio (octet invalide, #FIN# perdu…) :
             * on l'ignore et on attend le suivant. */
            emit info(QString("Message radio ignoré : %1")
                      .arg(QString::fromUtf8(lora_erreur(r))));
        }
    }
    if (ser != nullptr)
        lora_fermer(ser);
}

/* ================================================================== */
/* Fenêtre                                                            */
/* ================================================================== */

/* ================================================================== */
/* Logo « BOUZETTE » de l'en-tête                                     */
/* ================================================================== */

/* ================================================================== */
/* Moniteur CPU / RAM du PC (lu dans /proc, Linux)                    */
/* ================================================================== */

class MoniteurSysteme : public QWidget
{
public:
    explicit MoniteurSysteme(QWidget *parent = nullptr) : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        mesurer();
    }
    QSize sizeHint() const override { return QSize(360, 20); }

    /* À appeler environ une fois par seconde. */
    void mesurer()
    {
        /* CPU : part du temps non inactif depuis la mesure précédente */
        QFile stat("/proc/stat");
        if (stat.open(QIODevice::ReadOnly)) {
            const QList<QByteArray> c = stat.readLine().simplified().split(' ');
            if (c.size() >= 5 && c[0] == "cpu") {
                quint64 total = 0;
                for (int i = 1; i < c.size(); i++)
                    total += c[i].toULongLong();
                const quint64 inactif = c[4].toULongLong() + (c.size() > 5 ? c[5].toULongLong() : 0);
                if (totalPrec > 0 && total > totalPrec)
                    cpu = 100.0 * (1.0 - double(inactif - inactifPrec) / double(total - totalPrec));
                totalPrec = total;
                inactifPrec = inactif;
            }
        }
        /* RAM : utilisée = totale - disponible */
        QFile mem("/proc/meminfo");
        if (mem.open(QIODevice::ReadOnly)) {
            double totale = 0, dispo = 0;
            /* readAll() et pas atEnd() : les fichiers de /proc annoncent
             * une taille de 0, atEnd() serait vrai tout de suite. */
            const QList<QByteArray> lignes = mem.readAll().split('\n');
            for (const QByteArray &ligne : lignes) {
                const QList<QByteArray> c = ligne.simplified().split(' ');
                if (c.size() < 2)
                    continue;
                if (c[0] == "MemTotal:")
                    totale = c[1].toDouble();
                else if (c[0] == "MemAvailable:")
                    dispo = c[1].toDouble();
            }
            if (totale > 0) {
                ramTotaleGo = totale / 1048576.0;
                ramUtiliseeGo = (totale - dispo) / 1048576.0;
            }
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        const double y = height() / 2.0;
        double x = 0;
        auto jauge = [&](const QString &nom, double pourcent, const QString &valeur, double lt) {
            p.setFont(Style::police(font(), 10, QFont::Bold, 1.5));
            p.setPen(Style::texteDiscret);
            p.drawText(QRectF(x, 0, 34, height()), Qt::AlignLeft | Qt::AlignVCenter, nom);
            x += 34;
            const double f = qBound(0.0, pourcent / 100.0, 1.0);
            const QColor c = pourcent > 90 ? Style::rouge : pourcent > 70 ? Style::orange : Style::cyan;
            const QRectF barre(x, y - 2.5, 56, 5);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(255, 255, 255, 25));
            p.drawRoundedRect(barre, 2.5, 2.5);
            if (f > 0) {
                p.setBrush(c);
                p.drawRoundedRect(QRectF(barre.left(), barre.top(), barre.width() * f, barre.height()), 2.5, 2.5);
            }
            x += 62;
            p.setFont(Style::police(font(), 11, QFont::Medium));
            p.setPen(Style::texte);
            p.drawText(QRectF(x, 0, lt, height()), Qt::AlignLeft | Qt::AlignVCenter, valeur);
            x += lt;
        };
        jauge("CPU", cpu, cpu < 0 ? QString("--") : QString("%1 %").arg(qRound(cpu)), 56);
        const double pr = ramTotaleGo > 0 ? 100.0 * ramUtiliseeGo / ramTotaleGo : 0.0;
        jauge("RAM", pr, ramTotaleGo > 0
                  ? QString("%1 / %2 Go").arg(ramUtiliseeGo, 0, 'f', 1).arg(ramTotaleGo, 0, 'f', 1)
                  : QString("--"), 120);
    }

private:
    double cpu = -1.0;
    double ramUtiliseeGo = 0.0, ramTotaleGo = 0.0;
    quint64 totalPrec = 0, inactifPrec = 0;
};

class Logo : public QWidget
{
public:
    explicit Logo(QWidget *parent = nullptr) : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    QSize sizeHint() const override { return QSize(370, 52); }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setRenderHint(QPainter::TextAntialiasing);
        const double y = height() / 2.0;

        /* Double chevron en dégradé cyan → violet */
        QLinearGradient g(QPointF(2, 0), QPointF(40, 0));
        g.setColorAt(0.0, Style::cyan);
        g.setColorAt(1.0, Style::violet);
        p.setPen(QPen(QBrush(g), 3.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        const QPointF a[3] = {QPointF(3, y + 8), QPointF(15, y - 8), QPointF(27, y + 8)};
        const QPointF b[3] = {QPointF(15, y + 8), QPointF(27, y - 8), QPointF(39, y + 8)};
        p.drawPolyline(a, 3);
        p.drawPolyline(b, 3);

        p.setPen(Style::texte);
        p.setFont(Style::police(font(), 22, QFont::ExtraBold, 5.0));
        p.drawText(QRectF(54, y - 22, width() - 54, 28), Qt::AlignLeft | Qt::AlignVCenter,
                   "BOUZETTE");
        p.setPen(Style::texteDiscret);
        p.setFont(Style::police(font(), 10.5, QFont::DemiBold, 2.5));
        p.drawText(QRectF(55, y + 4, width() - 55, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("TÉLÉMÉTRIE LORA · TEMPS RÉEL"));
    }
};

/* ================================================================== */
/* Fenêtre                                                            */
/* ================================================================== */

static const char *STYLE = R"(
    QLabel { color: #e2e8f0; background: transparent; }
    QLabel#horloge { font-size: 30px; font-weight: 300; }
    QLabel#date { color: #94a3b8; font-size: 11px; font-weight: bold; }
    QLabel#pied { color: #94a3b8; font-size: 12px; }
    QComboBox { color: #e2e8f0; background: rgba(255, 255, 255, 12);
                border: 1px solid rgba(255, 255, 255, 30); border-radius: 5px;
                padding: 8px 16px; min-width: 150px; }
    QComboBox QAbstractItemView { background: #111827; color: #e2e8f0;
                                  selection-background-color: #1e3a5f; }
    QPushButton { color: #e2e8f0; background: rgba(255, 255, 255, 12);
                  border: 1px solid rgba(255, 255, 255, 30); border-radius: 5px;
                  padding: 8px 14px; }
    QPushButton:hover { background: rgba(255, 255, 255, 26); }
    QPushButton#connexion { color: white; font-weight: bold; border: none;
        padding: 9px 26px;
        background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                                    stop:0 #06b6d4, stop:1 #8b5cf6); }
    QPushButton#connexion[actif="true"] {
        background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
                                    stop:0 #f43f5e, stop:1 #f97316); }
    QPushButton#lien { color: #94a3b8; background: transparent; border: none;
                       padding: 2px 6px; font-size: 12px; }
    QPushButton#lien:hover { color: #e2e8f0; }
    QPushButton#lien:checked { color: #22d3ee; }
    QPlainTextEdit { color: #94a3b8; background: rgba(0, 0, 0, 110);
                     border: 1px solid rgba(255, 255, 255, 20); border-radius: 12px;
                     font-family: monospace; font-size: 12px; padding: 6px; }
    QScrollBar:vertical { background: transparent; width: 8px; }
    QScrollBar::handle:vertical { background: rgba(255, 255, 255, 40);
                                  border-radius: 4px; min-height: 20px; }
    QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical { height: 0; }
)";

/* ================================================================== */
/* Réglages de la scène                                               */
/* ================================================================== */

static const int NB_SCENES = 2;
static const char *NOMS_SCENES[NB_SCENES] = {"En direct", "Analyse"};

/* Caméra pour chaque scène : recul, inclinaison, position du véhicule à
 * l'écran (fraction de la fenêtre), zoom, rotation, opacité du véhicule. */
struct ImageCle {
    double distance, tangage, cx, cy, focale, lacet, opacite;
};
static const ImageCle CAMERAS[NB_SCENES] = {
    {4.3, 0.20, 0.64, 0.70, 1.05, -1.9199, 1.00},   /* en direct : hologramme en grand */
    {7.0, 0.45, 0.50, 0.93, 0.95, -1.9199, 0.20},   /* analyse : en fond, sous les courbes */
};

/* Hologramme pour chaque scène : centre x, bas de la voiture, hauteur
 * (fractions de la fenêtre) et visibilité du socle projecteur. */
static const double HOLOS[NB_SCENES][4] = {
    {0.64, 0.74, 0.56, 1.0},
    {0.50, 0.99, 0.26, 0.0},
};


static const double DEUX_PI = 6.283185307179586;

static double lisse(double x)        /* accélération / décélération douce */
{
    x = qBound(0.0, x, 1.0);
    return x * x * (3.0 - 2.0 * x);
}

static QPointF positionSouris(QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->position();
#else
    return e->localPos();
#endif
}

Fenetre::Fenetre(bool intro, QWidget *parent) : QWidget(parent)
{
    setWindowTitle("Bouzette — Télémétrie LoRa");
    setStyleSheet(STYLE);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);

    /* ---- En-tête : logo | heure | connexion ---- */
    puceHeure = new QLabel("--:--");
    puceHeure->setObjectName("horloge");
    puceHeure->setAlignment(Qt::AlignCenter);
    labelDate = new QLabel;
    labelDate->setObjectName("date");
    labelDate->setAlignment(Qt::AlignCenter);
    auto *blocHeure = new QVBoxLayout;
    blocHeure->setSpacing(0);
    blocHeure->addWidget(puceHeure);
    blocHeure->addWidget(labelDate);

    voyant = new Voyant;
    choixPort = new QComboBox;
    choixPort->setEditable(true);
    boutonRafraichir = new QPushButton("↻");
    boutonRafraichir->setToolTip("Rechercher les ports série");
    boutonConnexion = new QPushButton("Connecter");
    boutonConnexion->setObjectName("connexion");
    boutonConnexion->setCursor(Qt::PointingHandCursor);

    auto *controles = new QHBoxLayout;
    controles->setSpacing(8);
    controles->addWidget(voyant);
    controles->addSpacing(4);
    controles->addWidget(choixPort);
    controles->addWidget(boutonRafraichir);
    controles->addWidget(boutonConnexion);

    auto *entete = new QGridLayout;
    entete->addWidget(new Logo, 0, 0, Qt::AlignLeft | Qt::AlignVCenter);
    entete->addLayout(blocHeure, 0, 1, Qt::AlignCenter);
    entete->addLayout(controles, 0, 2, Qt::AlignRight | Qt::AlignVCenter);
    entete->setColumnStretch(0, 1);
    entete->setColumnStretch(2, 1);
    entete->setHorizontalSpacing(16);

    /* ---- Zone des scènes (vide : tout y est dessiné) ---- */
    zoneScene = new QWidget;
    zoneScene->setAttribute(Qt::WA_TransparentForMouseEvents);

    /* ---- Instruments, dessinés par la scène ---- */
    jaugePuissance = new Jauge("Puissance batterie", "W", PUISSANCE_MIN, PUISSANCE_MAX,
                               Style::orange, Style::rouge, this);
    jaugePuissance->setOrigine(0);
    jaugePuissance->setCouleurNegative(Style::vert, "Récupération");
    jaugeVitesse = new Jauge("Vitesse", UNITE_VITESSE, 0, VITESSE_MAX,
                             Style::cyan, Style::violet, this);
    jaugeVitesse->setPrincipale(true);
    jaugeVitesse->setSections(SECTIONS_VITESSE);
    batterie = new IndicateurBatterie(this);
    tuileCouple = new Tuile("Couple", "", COUPLE_MAX, Style::vert, Style::cyan, this);
    graphVitesse = new Graphique("Régime moteur · 60 dernières secondes", "tr/min", Style::cyan, this);
    graphPuissance = new Graphique("Puissance batterie · 60 dernières secondes", "W", Style::orange, this);
    graphVitesse->setAxeDroit("km/h", KMH_PAR_TRMIN);         /* vitesse correspondante */
    graphPuissance->setZoneNegative("▼ récupération (recharge)");
    for (QWidget *w : std::initializer_list<QWidget *>{jaugePuissance, jaugeVitesse, batterie,
                                                       tuileCouple, graphVitesse, graphPuissance})
        w->hide();

    /* ---- Journal (masqué par défaut) ---- */
    journal = new QPlainTextEdit;
    journal->setReadOnly(true);
    journal->setMaximumBlockCount(500);
    journal->setFixedHeight(120);
    journal->setVisible(false);

    /* ---- Pied de page ---- */
    puceMessages = creerPuce("0 message");
    puceDebit = creerPuce("0 msg/min");
    puceDernier = creerPuce("Dernier : —");
    puceAide = creerPuce("Molette / flèches : en direct ↔ analyse  ·  Glisser : tourner autour  ·  Ctrl + / Ctrl − : taille  ·  F11 plein écran");
    boutonJournal = new QPushButton("Journal");
    boutonJournal->setObjectName("lien");
    boutonJournal->setCheckable(true);
    boutonJournal->setCursor(Qt::PointingHandCursor);
    boutonCourses = new QPushButton("Enregistrement courses");
    boutonCourses->setObjectName("lien");
    boutonCourses->setCursor(Qt::PointingHandCursor);
    boutonCourses->setToolTip("Revoir une course enregistrée");
    puceRec = creerPuce("● ENREGISTREMENT");
    puceRec->setStyleSheet("color: #f43f5e; font-weight: bold;");
    puceRec->setVisible(false);

    auto *pied = new QHBoxLayout;
    pied->setSpacing(28);
    /* Compteurs de messages : affichés dans la carte « Liaison radio » */
    puceMessages->setVisible(false);
    puceDebit->setVisible(false);
    puceDernier->setVisible(false);
    moniteur = new MoniteurSysteme;
    pied->addWidget(moniteur);
    pied->addStretch();
    pied->addWidget(puceRec);
    pied->addWidget(puceAide);
    boutonCourses->setVisible(false);     /* boutons dessinés sous la vitesse */
    boutonJournal->setVisible(false);

    auto *principal = new QVBoxLayout(this);
    principal->setContentsMargins(28, 18, 28, 10);
    principal->setSpacing(12);
    principal->addLayout(entete);
    principal->addWidget(zoneScene, 1);
    principal->addWidget(journal);
    principal->addLayout(pied);

    /* ---- Signaux ---- */
    connect(boutonConnexion, &QPushButton::clicked, this, &Fenetre::basculerConnexion);
    connect(boutonRafraichir, &QPushButton::clicked, this, &Fenetre::rafraichirPorts);
    connect(boutonJournal, &QPushButton::toggled, journal, &QWidget::setVisible);
    connect(boutonCourses, &QPushButton::clicked, this, [this]() {
        FenetreCourse f(this);
        f.chargerDerniere();
        f.exec();
    });

    /* Clavier : F11 plein écran, Échap fenêtre, flèches = scènes */
    auto *f11 = new QShortcut(QKeySequence(Qt::Key_F11), this);
    connect(f11, &QShortcut::activated, this, &Fenetre::basculerPleinEcran);
    auto *echap = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    connect(echap, &QShortcut::activated, this, [this]() {
        if (cibleLora > 0.5)                 /* d'abord fermer la vue LoRa */
            fermerLora();
        else if (!demarrage && isFullScreen())    /* pas pendant l'intro */
            showNormal();
    });
    for (const char *t : {"Ctrl++", "Ctrl+="}) {
        auto *s = new QShortcut(QKeySequence(QString(t)), this);
        connect(s, &QShortcut::activated, this, [this]() { changerTaille(+0.1); });
    }
    auto *moins = new QShortcut(QKeySequence(QString("Ctrl+-")), this);
    connect(moins, &QShortcut::activated, this, [this]() { changerTaille(-0.1); });
    auto *zero = new QShortcut(QKeySequence(QString("Ctrl+0")), this);
    connect(zero, &QShortcut::activated, this, [this]() { changerTaille(0.0); });
    for (int touche : {int(Qt::Key_Down), int(Qt::Key_PageDown), int(Qt::Key_Right)}) {
        auto *s = new QShortcut(QKeySequence(touche), this);
        connect(s, &QShortcut::activated, this, [this]() { allerScene(sceneCible + 1); });
    }
    for (int touche : {int(Qt::Key_Up), int(Qt::Key_PageUp), int(Qt::Key_Left)}) {
        auto *s = new QShortcut(QKeySequence(touche), this);
        connect(s, &QShortcut::activated, this, [this]() { allerScene(sceneCible - 1); });
    }

    horloge.start();
    delaiMolette.start();
    depuisGeste.start();

    animation = new QTimer(this);                 /* ~60 images/s */
    animation->setTimerType(Qt::PreciseTimer);
    connect(animation, &QTimer::timeout, this, &Fenetre::animer);
    animation->setTimerType(Qt::PreciseTimer);    /* cadence régulière */
    animation->start(16);

    secondes = new QTimer(this);
    connect(secondes, &QTimer::timeout, this, &Fenetre::majStatistiques);
    secondes->start(250);

    rafraichirPorts();
    voyant->setEtat("Déconnecté", Style::texteDiscret, false);
    majStatistiques();

    /* Écran de démarrage par-dessus tout, puis arrivée de la caméra
     * (sauté quand l'interface redémarre pour changer de taille) */
    if (intro) {
        demarrage = new EcranDemarrage(this);
        connect(demarrage, &EcranDemarrage::termine, this, &Fenetre::lancerAutoTest);
        demarrage->setGeometry(rect());
        demarrage->raise();
        demarrage->setFocus();
    } else {
        QTimer::singleShot(0, this, &Fenetre::lancerAutoTest);
    }
}

/* Ctrl + / Ctrl - / Ctrl 0 : agrandir, réduire, taille d'origine.
 * La taille est enregistrée, puis l'interface redémarre aussitôt (sans
 * l'intro) : Qt n'applique un facteur d'échelle qu'au lancement. */
void Fenetre::changerTaille(double pas)
{
    QSettings reglages("Bouzette", "Telemetrie");
    double zoom = reglages.value("zoom", 1.25).toDouble();
    zoom = pas == 0.0 ? 1.25 : qBound(0.75, zoom + pas, 2.5);
    reglages.setValue("zoom", zoom);
    reglages.sync();
    arreterReception();
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {"--sans-intro"});
    QCoreApplication::quit();
}

void Fenetre::resizeEvent(QResizeEvent *event)
{
    if (demarrage)
        demarrage->setGeometry(rect());
    construireFond();
    QWidget::resizeEvent(event);
}

/* Fin de l'intro : la caméra arrive en tournant, les aiguilles font
 * leur auto-test comme au démarrage d'un véhicule. */
void Fenetre::lancerAutoTest()
{
    debutIntro = horloge.elapsed();
    jaugeVitesse->balayer();
    jaugePuissance->balayer();
    batterie->balayer();
    tuileCouple->balayer();
    setFocus();
}

Fenetre::~Fenetre()
{
    arreterReception();
}

void Fenetre::allerScene(int n)
{
    sceneCible = qBound(0, n, NB_SCENES - 1);
}

/* ---- Souris : molette = scène suivante, glisser = tourner ---------- */

void Fenetre::wheelEvent(QWheelEvent *event)
{
    if (cibleLora > 0.5) {
        event->accept();
        return;
    }
    cumulMolette += event->angleDelta().y();
    if (delaiMolette.elapsed() > 450 && std::abs(cumulMolette) >= 60) {
        allerScene(sceneCible + (cumulMolette < 0 ? 1 : -1));
        cumulMolette = 0;
        delaiMolette.restart();
    } else if (delaiMolette.elapsed() <= 450) {
        cumulMolette = 0;               /* inertie du pavé tactile ignorée */
    }
    event->accept();
}

void Fenetre::mousePressEvent(QMouseEvent *event)
{
    const QPointF pos = positionSouris(event);
    if (cibleLora > 0.5) {                       /* vue LoRa ouverte */
        if (zoneRetourLora.contains(pos))
            fermerLora();
        return;
    }
    if (scene < 0.5 && zoneBoutonCourses.contains(pos)) {
        boutonCourses->click();
        return;
    }
    if (scene < 0.5 && zoneBoutonJournal.contains(pos)) {
        boutonJournal->toggle();
        return;
    }
    if (scene < 0.5 && zoneBouton360.contains(pos)) {
        rotationAuto = !rotationAuto;
        return;
    }
    for (int i = 0; i < zonesNavigation.size(); i++) {
        if (zonesNavigation[i].contains(pos)) {
            allerScene(i);
            return;
        }
    }
    if (event->button() == Qt::LeftButton) {
        glisse = true;
        dernierePosition = pos;
        positionAppui = pos;
        deplacementAppui = 0.0;
        setCursor(Qt::ClosedHandCursor);
    }
}

void Fenetre::mouseMoveEvent(QMouseEvent *event)
{
    const QPointF pos = positionSouris(event);
    if (width() > 0 && height() > 0) {
        cibleParallaxeX = pos.x() / width() * 2.0 - 1.0;
        cibleParallaxeY = pos.y() / height() * 2.0 - 1.0;
    }
    if (cibleLora > 0.5) {
        setCursor(zoneRetourLora.contains(pos) ? Qt::PointingHandCursor : Qt::ArrowCursor);
        return;
    }
    if (!glisse)                                 /* main au-dessus de la voiture */
        setCursor(scene < 0.5 && surVoiture(pos) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    if (glisse) {
        deplacementAppui += std::fabs(pos.x() - dernierePosition.x()) + std::fabs(pos.y() - dernierePosition.y());
        /* glisser : tourner autour de la voiture (et la voir de plus haut / bas) */
        lacetOrbite += (pos.x() - dernierePosition.x()) * 0.01;
        dernierePosition = pos;
        depuisGeste.restart();          /* la rotation reprend 1,5 s après le geste */
    }
}

void Fenetre::mouseReleaseEvent(QMouseEvent *event)
{
    if (glisse) {
        glisse = false;
        unsetCursor();
        /* simple clic (pas un glisser) sur la voiture : vue LoRa */
        const QPointF pos = positionSouris(event);
        if (deplacementAppui < 6.0 && scene < 0.5 && surVoiture(pos))
            ouvrirLora(pos);
    }
}

bool Fenetre::surVoiture(const QPointF &pos) const
{
    if (rectHolo.isEmpty())
        return false;
    const QRectF r = transHolo.mapRect(rectHolo);
    return r.adjusted(r.width() * 0.12, r.height() * 0.08, -r.width() * 0.12, -r.height() * 0.05).contains(pos);
}

void Fenetre::ouvrirLora(const QPointF &depuis)
{
    centreLora = depuis;
    cibleLora = 1.0;
    debutLora = horloge.elapsed() / 1000.0;
}

void Fenetre::fermerLora()
{
    cibleLora = 0.0;
    unsetCursor();
}

/* ---- Animation ---------------------------------------------------- */

void Fenetre::animer()
{
    const qint64 maintenant = horloge.elapsed();
    const double dt = qBound(0.0, (maintenant - dernierPas) / 1000.0, 0.1);
    dernierPas = maintenant;

    /* Prépare les vues du véhicule petit à petit (2 par image) pour que
     * la rotation ne marque jamais d'arrêt sur un chargement. */
    if (!vuesPretes)
        vuesPretes = prechargerVues(2) == 0;

    jaugeVitesse->animer();
    jaugePuissance->animer();
    batterie->animer();
    tuileCouple->animer();
    voyant->tick();

    ouvertureLora += (cibleLora - ouvertureLora) * qMin(1.0, dt * 3.2);
    if (std::fabs(cibleLora - ouvertureLora) < 0.001)
        ouvertureLora = cibleLora;

    if (demarrage)          /* l'écran d'intro recouvre tout : rien à redessiner */
        return;

    /* Roues et sol suivent la vitesse affichée */
    const double v = jaugeVitesse->aUneValeur() ? std::fabs(jaugeVitesse->valeurAffichee()) : 0.0;
    angleRoues += v * 0.15 * dt;
    defilementSol += v * 0.06 * dt;

    /* Défilement et parallaxe amortis */
    scene += (sceneCible - scene) * qMin(1.0, dt * 5.0);
    if (std::fabs(sceneCible - scene) < 0.001)
        scene = sceneCible;
    parallaxeX += (cibleParallaxeX - parallaxeX) * qMin(1.0, dt * 3.0);
    parallaxeY += (cibleParallaxeY - parallaxeY) * qMin(1.0, dt * 3.0);
    /* Rotation : permanente (sauf si arrêtée avec le bouton), en pause
     * pendant un glisser et 1,5 s après ; arrêtée, retour en douceur face
     * à l'image 2,5 s après le dernier geste. */
    if (rotationAuto) {
        if (!glisse && depuisGeste.elapsed() > 1500)
            lacetOrbite += dt * 0.6;
    } else if (!glisse && depuisGeste.elapsed() > 2500) {
        lacetOrbite = std::remainder(lacetOrbite, DEUX_PI);
        lacetOrbite *= (1.0 - qMin(1.0, dt * 1.8));
        tangageOrbite *= (1.0 - qMin(1.0, dt * 1.8));
    }

    update();
}

/* ---- Dessin ------------------------------------------------------- */

/* Fond : dégradé sombre et vignettage, dessiné une fois par taille. */
void Fenetre::construireFond()
{
    const qreal dpr = devicePixelRatioF();
    const double W = width(), H = height();
    if (W < 1 || H < 1)
        return;
    QPixmap pm(QSize(qMax(1, int(W * dpr)), qMax(1, int(H * dpr))));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::black);

    QPainter p(&pm);
    QLinearGradient fond(0, 0, 0, H);
    fond.setColorAt(0.0, QColor(10, 14, 28));
    fond.setColorAt(1.0, QColor(3, 4, 9));
    p.fillRect(QRectF(0, 0, W, H), fond);

    QRadialGradient halo(QPointF(W * 0.55, H * 0.55), W * 0.55);
    halo.setColorAt(0.0, QColor(34, 211, 238, 20));
    halo.setColorAt(1.0, QColor(34, 211, 238, 0));
    p.fillRect(QRectF(0, 0, W, H), halo);

    QRadialGradient vignette(QPointF(W / 2.0, H / 2.0), std::hypot(W, H) * 0.6);
    vignette.setColorAt(0.6, QColor(0, 0, 0, 0));
    vignette.setColorAt(1.0, QColor(0, 0, 0, 150));
    p.fillRect(QRectF(0, 0, W, H), vignette);
    p.end();
    fondCache = pm;
}

/* Caméra : interpolée entre les images clés des scènes, plus une lente
 * oscillation, la parallaxe de la souris et l'arrivée après l'intro. */
Camera Fenetre::camera(double t) const
{
    const int i = qBound(0, int(std::floor(scene)), NB_SCENES - 2);
    const double f = qBound(0.0, scene - i, 1.0);
    const ImageCle &a = CAMERAS[i];
    const ImageCle &b = CAMERAS[i + 1];
    auto mix = [f](double x, double y) { return x + (y - x) * f; };

    const double arrivee = progressionArrivee();

    Camera c;
    c.distance = mix(a.distance, b.distance) * (1.0 + 1.4 * (1.0 - arrivee));
    c.tangage = mix(a.tangage, b.tangage) + parallaxeY * 0.06 + tangageOrbite * 0.5;
    c.lacet = mix(a.lacet, b.lacet) + 0.08 * std::sin(t * 0.25) + lacetOrbite
              + parallaxeX * 0.10 + 1.2 * (1.0 - arrivee);
    c.hauteurCible = 0.6;
    c.centre = QPointF(width() * mix(a.cx, b.cx), height() * mix(a.cy, b.cy));
    c.focale = height() * mix(a.focale, b.focale);
    return c;
}

double Fenetre::progressionArrivee() const
{
    return debutIntro < 0 ? 0.0 : lisse((horloge.elapsed() - debutIntro) / 2200.0);
}

/* Socle projecteur d'hologramme, aux couleurs du thème (cyan / violet) :
 * faisceau en dégradé, anneaux d'énergie qui montent, particules,
 * anneau-boussole au sol qui tourne avec la voiture, socle lumineux. */
void Fenetre::dessinerProjecteur(QPainter &p, const QPointF &c, double rx, double hautFaisceau,
                                 double largeurHaut, double t, double opacite)
{
    if (opacite <= 0.01)
        return;
    const double ry = rx * 0.2;
    const double pulse = 0.85 + 0.15 * std::sin(t * 2.4);
    auto ellipse = [&](double k) { return QRectF(c.x() - rx * k, c.y() - ry * k, 2 * rx * k, 2 * ry * k); };
    p.save();
    p.setOpacity(p.opacity() * opacite);
    p.setRenderHint(QPainter::Antialiasing);

    /* Anneau-boussole au sol : graduations fixes par rapport à la voiture,
     * elles défilent quand on tourne autour ; repère sur l'angle de vue. */
    {
        const double kb = 2.05;
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(34, 211, 238, 60), 1.0));
        p.drawEllipse(ellipse(kb));
        p.drawEllipse(ellipse(kb * 1.08));
        const double decal = lacetVue - LACET_VUE_0;
        for (int i = 0; i < 72; i++) {
            const double deg = i * 5.0;
            const double a = qDegreesToRadians(deg - decal + 90.0);   /* 0° devant nous */
            const double cs = std::cos(a), sn = std::sin(a);
            const bool maj = (i % 6 == 0);
            const double k1 = kb, k2 = kb * (maj ? 1.08 : 1.04);
            const QPointF p1(c.x() + rx * k1 * cs, c.y() + ry * k1 * sn);
            const QPointF p2(c.x() + rx * k2 * cs, c.y() + ry * k2 * sn);
            const int al = int((sn > 0 ? 170 : 70) * (maj ? 1.0 : 0.6));   /* l'avant plus clair */
            p.setPen(QPen(maj ? QColor(139, 92, 246, al) : QColor(34, 211, 238, al), maj ? 1.8 : 1.0));
            p.drawLine(p1, p2);
        }
        /* repère de la caméra (devant, au centre) */
        const QPointF m(c.x(), c.y() + ry * kb * 1.14);
        const QPointF tri[3] = {m, m + QPointF(-7, 9), m + QPointF(7, 9)};
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(34, 211, 238, 230));
        p.drawPolygon(tri, 3);
        p.setFont(Style::police(font(), 10, QFont::Bold, 2.0));
        p.setPen(QColor(34, 211, 238, 200));
        const int az = qRound(std::fmod(decal + 360.0, 360.0));
        p.drawText(QRectF(m.x() - 80, m.y() + 10, 160, 16), Qt::AlignCenter,
                   QString("AZIMUT %1°").arg(az, 3, 10, QChar('0')));
    }

    /* Faisceau : dégradé cyan -> violet, bords lumineux */
    {
        QPainterPath faisceau;
        faisceau.moveTo(c.x() - rx * 0.62, c.y());
        faisceau.lineTo(c.x() - largeurHaut / 2, c.y() - hautFaisceau);
        faisceau.lineTo(c.x() + largeurHaut / 2, c.y() - hautFaisceau);
        faisceau.lineTo(c.x() + rx * 0.62, c.y());
        faisceau.closeSubpath();
        QLinearGradient g(QPointF(0, c.y()), QPointF(0, c.y() - hautFaisceau));
        g.setColorAt(0.0, QColor(34, 211, 238, int(115 * pulse)));
        g.setColorAt(0.55, QColor(90, 130, 245, 38));
        g.setColorAt(1.0, QColor(139, 92, 246, 8));
        p.setPen(Qt::NoPen);
        p.setBrush(g);
        p.drawPath(faisceau);

        p.setCompositionMode(QPainter::CompositionMode_Plus);
        for (int cote = -1; cote <= 1; cote += 2) {             /* arêtes du faisceau */
            const QPointF b(c.x() + cote * rx * 0.62, c.y());
            const QPointF h(c.x() + cote * largeurHaut / 2, c.y() - hautFaisceau);
            QLinearGradient ga(b, h);
            ga.setColorAt(0.0, QColor(160, 240, 255, 200));
            ga.setColorAt(1.0, QColor(139, 92, 246, 0));
            p.setPen(QPen(QBrush(ga), 1.6));
            p.drawLine(b, h);
        }
        /* anneaux d'énergie qui montent du socle vers la voiture */
        p.setBrush(Qt::NoBrush);
        for (int i = 0; i < 3; i++) {
            const double m = std::fmod(t * 0.45 + i / 3.0, 1.0);
            const double lx = (rx * 0.62 + (largeurHaut / 2 - rx * 0.62) * m);
            const QPointF cc(c.x(), c.y() - m * hautFaisceau);
            const QColor col = Style::melange(Style::cyan, Style::violet, m);
            p.setPen(QPen(Style::alpha(col, int(170 * std::sin(m * 3.14159))), 1.6));
            p.drawEllipse(cc, lx, lx * 0.18);
        }
        /* particules */
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 46; i++) {
            const double h1 = std::fabs(std::fmod(std::sin(i * 12.9898) * 43758.5453, 1.0));
            const double h2 = std::fabs(std::fmod(std::sin(i * 78.233) * 12345.678, 1.0));
            const double montee = std::fmod(t * (0.12 + 0.18 * h2) + h2, 1.0);
            const double xb = c.x() - rx * 0.62 + h1 * rx * 1.24;
            const double xh = c.x() - largeurHaut / 2 + h1 * largeurHaut;
            const QPointF pt(xb + (xh - xb) * montee, c.y() - montee * hautFaisceau);
            const double a = std::sin(montee * 3.14159) * (0.5 + 0.5 * std::fabs(h1 - h2));
            const double taille = 1.1 + 1.6 * h2;
            p.setBrush(Style::alpha(Style::melange(QColor(170, 240, 255), Style::violet, montee),
                                    int(210 * a * pulse)));
            p.drawEllipse(pt, taille, taille);
        }
        p.setCompositionMode(QPainter::CompositionMode_SourceOver);
    }

    /* Onde au sol */
    {
        const double phase = std::fmod(t / 2.5, 1.0);
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(34, 211, 238, int(150 * (1.0 - phase))), 1.5));
        p.drawEllipse(ellipse(1.0 + phase * 1.0));
    }

    /* Socle : cylindre sombre, bord cyan, anneau violet, motif rayonnant */
    const double ep = ry * 0.9;
    QLinearGradient cote(QPointF(c.x() - rx, 0), QPointF(c.x() + rx, 0));
    cote.setColorAt(0.0, QColor(8, 14, 32));
    cote.setColorAt(0.5, QColor(28, 40, 90));
    cote.setColorAt(1.0, QColor(8, 14, 32));
    p.setPen(Qt::NoPen);
    p.setBrush(cote);
    p.drawEllipse(QRectF(c.x() - rx, c.y() - ry + ep, 2 * rx, 2 * ry));
    p.drawRect(QRectF(c.x() - rx, c.y(), 2 * rx, ep));
    /* liseré lumineux sur la tranche */
    p.setPen(QPen(QColor(139, 92, 246, 150), 1.4));
    p.setBrush(Qt::NoBrush);
    p.drawArc(QRectF(c.x() - rx, c.y() - ry + ep * 0.55, 2 * rx, 2 * ry), 180 * 16, 180 * 16);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(6, 12, 28));
    p.drawEllipse(ellipse(1.0));
    /* motif rayonnant qui tourne */
    p.setPen(QPen(QColor(34, 211, 238, 55), 1.0));
    for (int i = 0; i < 24; i++) {
        const double a = qDegreesToRadians(i * 15.0 + t * 12.0);
        p.drawLine(QPointF(c.x() + rx * 0.3 * std::cos(a), c.y() + ry * 0.3 * std::sin(a)),
                   QPointF(c.x() + rx * 0.95 * std::cos(a), c.y() + ry * 0.95 * std::sin(a)));
    }
    p.setBrush(Qt::NoBrush);
    p.setPen(QPen(QColor(120, 230, 255, 235), 2.2));
    p.drawEllipse(ellipse(1.0));
    p.setPen(QPen(QColor(139, 92, 246, 180), 1.4));
    p.drawEllipse(ellipse(0.82));
    /* segments qui tournent sur le bord */
    for (int i = 0; i < 6; i++) {
        const int debut = int((t * 35.0 + i * 60.0) * 16) % (360 * 16);
        p.setPen(QPen(QColor(200, 245, 255, 230), 3.0, Qt::SolidLine, Qt::FlatCap));
        p.drawArc(ellipse(1.0), debut, 18 * 16);
    }

    /* Disque lumineux qui pulse */
    p.save();
    p.translate(c);
    p.scale(1.0, 0.2);
    QRadialGradient disque(QPointF(0, 0), rx * 0.78);
    disque.setColorAt(0.0, QColor(255, 255, 255, int(255 * pulse)));
    disque.setColorAt(0.25, QColor(140, 235, 255, int(220 * pulse)));
    disque.setColorAt(0.65, QColor(110, 110, 250, int(110 * pulse)));
    disque.setColorAt(1.0, QColor(139, 92, 246, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(disque);
    p.drawEllipse(QPointF(0, 0), rx * 0.78, rx * 0.78);
    p.restore();
    p.restore();
}

/* Bouzette en hologramme au-dessus du projecteur : flotte, scintille,
 * s'incline en 3D avec la souris, bande de balayage qui la parcourt. */
void Fenetre::dessinerHologramme(QPainter &p, double t, double opacite)
{
    const double arrivee = progressionArrivee();
    if (opacite * arrivee <= 0.01)
        return;

    const int i = qBound(0, int(std::floor(scene)), NB_SCENES - 2);
    const double f = qBound(0.0, scene - i, 1.0);
    auto mix = [&](int k) { return HOLOS[i][k] + (HOLOS[i + 1][k] - HOLOS[i][k]) * f; };
    const double W = width(), H = height();
    const double h = H * mix(2) * (0.85 + 0.15 * arrivee);
    const double w = h / rapportBouzette();
    const double basVoiture = H * mix(1);
    const double flottement = std::sin(t * 1.3) * H * 0.008;
    const QRectF r(W * mix(0) - w / 2.0, basVoiture - h + flottement, w, h);

    /* Socle et faisceau (taille d'après la hauteur : la largeur de l'image
     * varie peu avec l'angle) */
    const double rx = h * 0.42;
    const QPointF socle(r.center().x(), basVoiture + h * 0.10);
    dessinerProjecteur(p, socle, rx, socle.y() - (basVoiture - h * 0.16), h * 1.05, t,
                       mix(3) * arrivee * opacite);

    /* Coins de visée autour de la voiture (cadre de scan) */
    if (mix(3) > 0.01) {
        p.save();
        p.setOpacity(p.opacity() * mix(3) * arrivee * opacite);
        const QRectF cadre(r.center().x() - h * 0.82, r.top() - h * 0.02, h * 1.64, h * 0.98);
        const double l = h * 0.09;
        const QPointF coins[4] = {cadre.topLeft(), cadre.topRight(), cadre.bottomLeft(), cadre.bottomRight()};
        for (int n = 0; n < 4; n++) {
            const double sx = (n % 2 == 0) ? 1.0 : -1.0, sy = (n < 2) ? 1.0 : -1.0;
            p.setPen(QPen(n == 0 || n == 3 ? QColor(34, 211, 238, 200) : QColor(139, 92, 246, 190),
                          2.0, Qt::SolidLine, Qt::FlatCap));
            p.drawLine(coins[n], coins[n] + QPointF(sx * l, 0));
            p.drawLine(coins[n], coins[n] + QPointF(0, sy * l));
        }
        /* fines lignes pointillées entre les coins */
        QPen pt(QColor(34, 211, 238, 45), 1.0, Qt::CustomDashLine);
        pt.setDashPattern({2.0, 6.0});
        p.setPen(pt);
        p.drawLine(cadre.topLeft() + QPointF(l + 6, 0), cadre.topRight() - QPointF(l + 6, 0));
        p.drawLine(cadre.bottomLeft() + QPointF(l + 6, 0), cadre.bottomRight() - QPointF(l + 6, 0));
        /* mentions */
        p.setFont(Style::police(font(), 10, QFont::Bold, 2.5));
        p.setPen(QColor(34, 211, 238, 170));
        p.drawText(QRectF(cadre.left() + 4, cadre.top() - 20, 300, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("SCAN HOLOGRAPHIQUE · BOUZETTE N°8"));
        /* invitation à cliquer, qui pulse */
        {
            const double pl = 0.55 + 0.45 * std::sin(t * 3.0);
            p.setFont(Style::police(font(), 11, QFont::Bold, 3.0));
            p.setPen(QColor(200, 245, 255, int(230 * pl)));
            p.drawText(QRectF(cadre.left(), cadre.bottom() + 4, cadre.width(), 18), Qt::AlignCenter,
                       QString("▸  CLIQUEZ SUR LA VOITURE : COMMENT FONCTIONNE LA LIAISON LORA"));
            p.setFont(Style::police(font(), 10, QFont::Bold, 2.5));
        }
        p.setPen(QColor(139, 92, 246, 190));
        const double bal = std::fmod(t / 3.0, 1.0);
        p.drawText(QRectF(cadre.right() - 304, cadre.top() - 20, 300, 16), Qt::AlignRight | Qt::AlignVCenter,
                   QString("BALAYAGE %1 %").arg(qRound(bal * 100), 3, 10, QChar(' ')));
        p.restore();
    }

    /* Angle de vue : la vue 0 est l'image de face ; on passe d'une vue à
     * la suivante en les fondant l'une dans l'autre (rotation fluide). */
    double degres = std::fmod(qRadiansToDegrees(lacetOrbite), 360.0);
    if (degres < 0)
        degres += 360.0;
    lacetVue = std::fmod(LACET_VUE_0 + degres, 360.0);
    const double position = degres / PAS_VUES;
    const int v0 = int(std::floor(position)) % NB_VUES;
    const int v1 = (v0 + 1) % NB_VUES;
    const double melange = position - std::floor(position);

    /* Légère inclinaison avec la souris, au repos seulement */
    const double repos = 1.0 - lisse(std::fabs(std::remainder(lacetOrbite, DEUX_PI)) / 0.2);
    const double angle = qBound(-12.0, parallaxeX * 6.0, 12.0) * repos;
    QTransform tr;
    tr.translate(r.center().x(), r.center().y());
    tr.rotate(angle, Qt::YAxis);
    tr.translate(-r.center().x(), -r.center().y());
    rectHolo = r;
    transHolo = tr;

    /* Scintillement : rares petits décrochages horizontaux */
    const double bruit = std::sin(t * 13.0) * std::sin(t * 7.3);
    const double decalage = bruit > 0.97 ? (bruit - 0.97) * 100.0 : 0.0;
    const double vacille = 0.96 + 0.04 * std::sin(t * 31.0);

    p.save();
    p.setTransform(tr, true);
    p.translate(decalage, 0);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setCompositionMode(QPainter::CompositionMode_Plus);   /* le noir disparaît */
    const double op = p.opacity() * opacite * arrivee * vacille;

    /* Vues déjà à la bonne taille : si la transformation n'est qu'un
     * déplacement, simple copie de pixels (rapide, rotation fluide). */
    const QPixmap a = vueBouzetteAdaptee(v0, r.size());
    const QPixmap b = melange > 0.01 ? vueBouzetteAdaptee(v1, r.size()) : QPixmap();
    const bool direct = p.transform().type() <= QTransform::TxTranslate
                        && std::abs(a.width() - r.width()) < 1.5 && std::abs(a.height() - r.height()) < 1.5;
    auto poser = [&](const QPixmap &pm) {
        if (direct)
            p.drawPixmap(r.topLeft().toPoint(), pm);
        else
            p.drawPixmap(r, pm, QRectF(pm.rect()));
    };
    p.setOpacity(op * (1.0 - melange));
    poser(a);
    if (!b.isNull()) {
        p.setOpacity(op * melange);
        poser(b);
    }

    /* Bande de balayage : la vue est redessinée par-dessus, en plus
     * lumineux, dans une bande qui descend (le noir n'ajoute rien) */
    if (opacite > 0.5) {
        const QPixmap &vue = (melange < 0.5 || b.isNull()) ? a : b;
        const double y = r.top() - 0.2 * h + std::fmod(t / 3.0, 1.0) * 1.4 * h;
        const double demi[3] = {0.09, 0.05, 0.02};
        for (double e : demi) {
            p.save();
            p.setClipRect(QRectF(r.left(), y - h * e, r.width(), 2 * h * e));
            p.setOpacity(op * 0.16);
            poser(vue);
            p.restore();
        }
    }
    p.restore();
}

/* Un élément de scène : il apparaît quand d = 0 et s'incline en 3D en
 * s'éloignant quand on fait défiler (d = -1 avant, +1 après). */
template <typename Dessin>
static void element(QPainter &p, const QRectF &r, double d, int cote, double hauteur,
                    Dessin dessin)
{
    const double opacite = 1.0 - lisse(std::fabs(d) * 1.4);
    if (opacite <= 0.01)
        return;
    p.save();
    const QPointF c = r.center();
    QTransform t;
    t.translate(c.x(), c.y() - d * hauteur * 0.22);
    if (cote == 0)
        t.rotate(d * 38.0, Qt::XAxis);
    else
        t.rotate(cote * d * 42.0, Qt::YAxis);
    const double echelle = 1.0 - 0.12 * qMin(1.0, std::fabs(d));
    t.scale(echelle, echelle);
    t.translate(-c.x(), -c.y());
    p.setTransform(t, true);
    p.setOpacity(p.opacity() * opacite);
    dessin(p, r);
    p.restore();
}

void Fenetre::paintEvent(QPaintEvent *)
{
    if (fondCache.isNull())
        construireFond();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::TextAntialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawPixmap(0, 0, fondCache);
    if (demarrage)
        return;

    const double t = horloge.elapsed() / 1000.0;
    if (ouvertureLora >= 0.999) {               /* vue LoRa plein écran */
        dessinerExplicationLora(p, t);
        return;
    }
    const Camera cam = camera(t);
    const QRectF z = QRectF(zoneScene->geometry());
    const double H = height();

    /* Opacité du véhicule selon la scène */
    const int i = qBound(0, int(std::floor(scene)), NB_SCENES - 2);
    const double f = qBound(0.0, scene - i, 1.0);
    const double opVehicule = CAMERAS[i].opacite + (CAMERAS[i + 1].opacite - CAMERAS[i].opacite) * f;

    /* 0. Ambiance : poussière lumineuse, balayage de l'écran, ligne néon */
    {
        p.save();
        p.setCompositionMode(QPainter::CompositionMode_Plus);
        p.setPen(Qt::NoPen);
        for (int i = 0; i < 70; i++) {
            const double h1 = std::fabs(std::fmod(std::sin(i * 91.7) * 43758.55, 1.0));
            const double h2 = std::fabs(std::fmod(std::sin(i * 37.3) * 24634.63, 1.0));
            const double yy = std::fmod(h2 + t * (0.012 + 0.025 * h1), 1.0);   /* monte */
            const QPointF pt(width() * h1 + std::sin(t * 0.6 + i) * 12.0, height() * (1.0 - yy));
            const int a = int(25 + 60 * h2 * (0.6 + 0.4 * std::sin(t * 2.0 + i)));
            p.setBrush(QColor(120, 210, 255, a));
            p.drawEllipse(pt, 0.8 + 1.4 * h2, 0.8 + 1.4 * h2);
        }
        /* bande de balayage qui descend sur tout l'écran (toutes les 7 s) */
        const double yb = -150.0 + std::fmod(t / 7.0, 1.0) * (height() + 300.0);
        QLinearGradient bal(QPointF(0, yb - 120), QPointF(0, yb + 120));
        bal.setColorAt(0.0, QColor(34, 211, 238, 0));
        bal.setColorAt(0.5, QColor(34, 211, 238, 14));
        bal.setColorAt(1.0, QColor(34, 211, 238, 0));
        p.fillRect(QRectF(0, yb - 120, width(), 240), bal);
        p.restore();

        /* ligne néon sous l'en-tête, avec une impulsion qui la parcourt */
        const double yl = z.top() - 8.0;
        QLinearGradient base(QPointF(28, 0), QPointF(width() - 28, 0));
        base.setColorAt(0.0, QColor(34, 211, 238, 0));
        base.setColorAt(0.2, QColor(34, 211, 238, 60));
        base.setColorAt(0.8, QColor(139, 92, 246, 60));
        base.setColorAt(1.0, QColor(139, 92, 246, 0));
        p.setPen(QPen(QBrush(base), 1.0));
        p.drawLine(QPointF(28, yl), QPointF(width() - 28, yl));
        const double xi = 28 + std::fmod(t / 4.0, 1.0) * (width() - 56);
        QLinearGradient imp(QPointF(xi - 160, 0), QPointF(xi + 40, 0));
        imp.setColorAt(0.0, QColor(34, 211, 238, 0));
        imp.setColorAt(0.85, QColor(160, 240, 255, 230));
        imp.setColorAt(1.0, QColor(160, 240, 255, 0));
        p.setPen(QPen(QBrush(imp), 2.0));
        p.drawLine(QPointF(qMax(28.0, xi - 160), yl), QPointF(qMin(width() - 28.0, xi + 40), yl));
    }

    /* 1. Sol 3D qui défile avec la vitesse, puis Bouzette en hologramme */
    vehicule.dessinerSol(p, cam, defilementSol, opVehicule);
    dessinerHologramme(p, t, opVehicule * (signalOk ? 1.0 : 0.6));

    /* 2. Scène 0 : titre et étiquettes accrochées au véhicule */
    dessinerAccueil(p, cam, scene - 0.0, t);

    /* 3. Scène 1 (analyse) : historique, bilan de la session, liaison radio */
    {
        const double d = scene - 1.0;
        const double ecart = 16.0;
        const double hHaut = z.height() * 0.56;
        const double lDemi = (z.width() - ecart) / 2.0;
        const QRectF rG1(z.left(), z.top(), lDemi, hHaut);
        const QRectF rG2(z.left() + lDemi + ecart, z.top(), lDemi, hHaut);
        const double yBas = z.top() + hHaut + ecart;
        const double hBas = z.height() - hHaut - ecart;
        const QRectF rS(z.left(), yBas, z.width() * 0.56, hBas);
        const QRectF rL(z.left() + z.width() * 0.56 + ecart, yBas,
                        z.width() * 0.44 - ecart, hBas);
        element(p, rG1, d, -1, H, [this](QPainter &q, const QRectF &r) { graphVitesse->dessiner(q, r); });
        element(p, rG2, d, 1, H, [this](QPainter &q, const QRectF &r) { graphPuissance->dessiner(q, r); });
        element(p, rS, d, -1, H, [this](QPainter &q, const QRectF &r) { dessinerCarteSession(q, r); });
        element(p, rL, d, 1, H, [this](QPainter &q, const QRectF &r) { dessinerCarteLiaison(q, r); });
    }

    /* 4. Cadre HUD de la scène : coins de visée et petites mentions */
    {
        const QRectF c = z.adjusted(-6, -4, 6, 4);
        const double l = 26.0;
        p.setPen(QPen(QColor(34, 211, 238, 70), 1.4, Qt::SolidLine, Qt::FlatCap));
        const QPointF coins[4] = {c.topLeft(), c.topRight(), c.bottomLeft(), c.bottomRight()};
        for (int n = 0; n < 4; n++) {
            const double sx = (n % 2 == 0) ? 1.0 : -1.0, sy = (n < 2) ? 1.0 : -1.0;
            p.drawLine(coins[n], coins[n] + QPointF(sx * l, 0));
            p.drawLine(coins[n], coins[n] + QPointF(0, sy * l));
        }
        p.setFont(Style::police(font(), 10, QFont::Bold, 2.0));
        p.setPen(Style::alpha(Style::cyan, 120));
        const int ns = qBound(0, int(scene + 0.5), NB_SCENES - 1);
        p.drawText(QRectF(c.left() + l + 8, c.top() - 8, 400, 16), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("VUE %1/%2 · %3").arg(ns + 1).arg(NB_SCENES)
                       .arg(QString(NOMS_SCENES[ns]).toUpper()));
    }

    /* 5. Navigation à droite */
    dessinerNavigation(p);

    /* 6. Vue LoRa en train de s'ouvrir ou de se fermer */
    dessinerExplicationLora(p, t);
}

/* Scène d'accueil : grand titre à gauche, étiquettes reliées au véhicule. */
void Fenetre::dessinerAccueil(QPainter &p, const Camera &cam, double d, double t)
{
    const double op = 1.0 - lisse(std::fabs(d) * 1.4);
    zoneBouton360 = QRectF();
    zoneBoutonCourses = zoneBoutonJournal = QRectF();
    if (op <= 0.01)
        return;
    const double W = width(), H = height();
    const double k = H / 1080.0;
    const QRectF z = QRectF(zoneScene->geometry());

    p.save();
    p.setOpacity(op);

    /* Titre et instruments de gauche, qui remontent quand on fait défiler */
    p.save();
    p.translate(0, -d * H * 0.25);
    const double x0 = z.left() + W * 0.02;
    double y = z.top() + z.height() * 0.13;

    /* Sur-titre : petit trait + texte */
    p.setPen(Qt::NoPen);
    p.setBrush(Style::cyan);
    p.drawRect(QRectF(x0, y + 10 * k, 28 * k, 3 * k));
    p.setFont(Style::police(font(), 14 * k, QFont::Bold, 5 * k));
    p.setPen(Style::cyan);
    p.drawText(QRectF(x0 + 40 * k, y, W * 0.5, 24 * k), Qt::AlignLeft | Qt::AlignVCenter,
               QString("TÉLÉMÉTRIE EN DIRECT"));
    y += 30 * k;

    /* Titre BOUZETTE : néon holographique animé */
    Style::titreHolo(p, QRectF(x0 - 6 * k, y, W * 0.6, 150 * k), QString("BOUZETTE"),
                     Style::police(font(), 116 * k, QFont::Black, 8 * k), t, false);
    y += 190 * k;                   /* place pour le reflet du titre */
    p.setFont(Style::police(font(), 18 * k, QFont::Normal));
    p.setPen(Style::texteDiscret);
    p.drawText(QRectF(x0, y, W * 0.45, 60 * k), Qt::AlignLeft | Qt::AlignTop,
               QString("Le véhicule et ses données en temps réel,\n"
                       "par liaison radio LoRa."));
    y += 70 * k;

    /* Anneau-réacteur de la vitesse */
    const bool vOk = jaugeVitesse->aUneValeur();
    const double R = 118 * k;
    const QPointF cr(x0 + R * 1.2, y + R * 1.25);
    {
        const double fv = vOk ? qBound(0.0, jaugeVitesse->valeurAffichee() / VITESSE_MAX, 1.0) : 0.0;
        const double A0 = 225.0, AC = 270.0;                  /* arc de 270° */
        p.setBrush(Qt::NoBrush);

        /* disque sombre de fond */
        QRadialGradient fondR(cr, R * 1.2);
        fondR.setColorAt(0.0, QColor(6, 12, 26, 230));
        fondR.setColorAt(0.8, QColor(6, 12, 26, 160));
        fondR.setColorAt(1.0, QColor(6, 12, 26, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(fondR);
        p.drawEllipse(cr, R * 1.2, R * 1.2);
        p.setBrush(Qt::NoBrush);

        /* anneau extérieur en tirets, qui tourne lentement */
        {
            QPen pt(QColor(34, 211, 238, 90), 1.4, Qt::CustomDashLine, Qt::FlatCap);
            pt.setDashPattern({3.0, 5.0});
            pt.setDashOffset(-t * 6.0);
            p.setPen(pt);
            p.drawEllipse(cr, R * 1.14, R * 1.14);
        }
        /* quatre arcs intérieurs qui tournent en sens inverse */
        {
            const QRectF ri(cr.x() - R * 0.74, cr.y() - R * 0.74, R * 1.48, R * 1.48);
            p.setPen(QPen(QColor(139, 92, 246, 140), 2.0, Qt::SolidLine, Qt::FlatCap));
            for (int i = 0; i < 4; i++)
                p.drawArc(ri, int((-t * 40.0 + i * 90.0) * 16) % (360 * 16), 50 * 16);
        }
        /* graduations qui s'allument jusqu'à la vitesse */
        for (int i = 0; i <= 54; i++) {
            const double f = i / 54.0;
            const double a = qDegreesToRadians(A0 - AC * f);
            const bool maj = (i % 9 == 0);
            const double r1 = R * 0.86, r2 = R * (maj ? 1.02 : 0.97);
            const QPointF q1(cr.x() + r1 * std::cos(a), cr.y() - r1 * std::sin(a));
            const QPointF q2(cr.x() + r2 * std::cos(a), cr.y() - r2 * std::sin(a));
            const bool allume = vOk && signalOk && f <= fv + 1e-9 && fv > 0;
            const QColor c = Style::melange(Style::cyan, Style::violet, f);
            p.setPen(QPen(allume ? c : QColor(255, 255, 255, maj ? 70 : 30), maj ? 2.2 : 1.4,
                          Qt::SolidLine, Qt::FlatCap));
            p.drawLine(q1, q2);
        }
        /* arc de valeur avec halo et pointe */
        const QRectF ra(cr.x() - R * 1.07, cr.y() - R * 1.07, R * 2.14, R * 2.14);
        p.setPen(QPen(QColor(255, 255, 255, 18), 4 * k, Qt::SolidLine, Qt::FlatCap));
        p.drawArc(ra, int(A0 * 16), int(-AC * 16));
        if (vOk && fv > 0) {
            const QColor bout = Style::melange(Style::cyan, Style::violet, fv);
            p.setPen(QPen(Style::alpha(bout, 60), 12 * k, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(ra, int(A0 * 16), int(-AC * fv * 16));
            p.setPen(QPen(bout, 4 * k, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(ra, int(A0 * 16), int(-AC * fv * 16));
            const double a = qDegreesToRadians(A0 - AC * fv);
            const QPointF pointe(cr.x() + R * 1.07 * std::cos(a), cr.y() - R * 1.07 * std::sin(a));
            QRadialGradient hp(pointe, 14 * k);
            hp.setColorAt(0.0, QColor(255, 255, 255, 240));
            hp.setColorAt(0.4, bout);
            hp.setColorAt(1.0, Style::alpha(bout, 0));
            p.setPen(Qt::NoPen);
            p.setBrush(hp);
            p.drawEllipse(pointe, 14 * k, 14 * k);
        }
        /* chiffres */
        p.setFont(Style::police(font(), 82 * k, QFont::Light));
        p.setPen(signalOk ? Style::texte : Style::texteDiscret);
        Style::texteCentre(p, cr + QPointF(0, -6 * k),
                           vOk ? QString::number(qRound(jaugeVitesse->valeurAffichee())) : QString("--"));
        p.setFont(Style::police(font(), 13 * k, QFont::Bold, 4 * k));
        p.setPen(Style::cyan);
        Style::texteCentre(p, cr + QPointF(0, 46 * k), QString(UNITE_VITESSE).toUpper());
        p.setFont(Style::police(font(), 11 * k, QFont::Medium));
        p.setPen(Style::texteDiscret);
        Style::texteCentre(p, cr + QPointF(-R * 0.62, R * 0.86), "0");
        Style::texteCentre(p, cr + QPointF(R * 0.62, R * 0.86), QString::number(qRound(VITESSE_MAX)));
    }

    /* Sous la vitesse : « Enregistrement courses » et « Journal » */
    {
        const double yb = cr.y() + R * 1.32, hb = 40 * k;
        auto bouton = [&](const QRectF &b, const QString &texte, bool actif) {
            const QPainterPath f = Style::formeChanfrein(b, 10 * k);
            p.setBrush(Style::alpha(Style::cyan, actif ? 70 : 22));
            p.setPen(QPen(Style::alpha(Style::cyan, actif ? 230 : 140), 1.2));
            p.drawPath(f);
            p.setFont(Style::police(font(), 11 * k, QFont::Bold, 2 * k));
            p.setPen(Style::texte);
            p.drawText(b, Qt::AlignCenter, texte);
        };
        const QRectF bc(x0, yb, 250 * k, hb);
        const QRectF bj(bc.right() + 12 * k, yb, 130 * k, hb);
        bouton(bc, QString("ENREGISTREMENT COURSES"), false);
        bouton(bj, QString("JOURNAL"), boutonJournal->isChecked());
        zoneBoutonCourses = bc.translated(0, -d * H * 0.25);
        zoneBoutonJournal = bj.translated(0, -d * H * 0.25);
    }

    /* À droite de l'anneau : régime et bouton 360° */
    {
        const double xr = cr.x() + R * 1.45;
        p.setFont(Style::police(font(), 11 * k, QFont::Bold, 3 * k));
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(xr, cr.y() - 78 * k, 300 * k, 20 * k), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("RÉGIME MOTEUR"));
        p.setFont(Style::police(font(), 40 * k, QFont::Light));
        p.setPen(signalOk ? Style::texte : Style::texteDiscret);
        const QString rg = regime >= 0 ? QString::number(regime) : QString("--");
        const double lr = QFontMetricsF(p.font()).horizontalAdvance(rg);
        p.drawText(QRectF(xr, cr.y() - 60 * k, lr + 10, 50 * k), Qt::AlignLeft | Qt::AlignVCenter, rg);
        p.setFont(Style::police(font(), 14 * k, QFont::Medium, 1 * k));
        p.setPen(Style::violet);
        p.drawText(QRectF(xr + lr + 10 * k, cr.y() - 52 * k, 120 * k, 40 * k),
                   Qt::AlignLeft | Qt::AlignVCenter, QString("tr/min"));

        /* bouton à coins coupés */
        const QRectF b(xr, cr.y() + 12 * k, 240 * k, 46 * k);
        zoneBouton360 = b.translated(0, -d * H * 0.25);
        const QPainterPath fb = Style::formeChanfrein(b, 12 * k);
        if (rotationAuto) {
            QLinearGradient fondB(b.topLeft(), b.topRight());
            fondB.setColorAt(0.0, Style::alpha(Style::cyan, 110));
            fondB.setColorAt(1.0, Style::alpha(Style::violet, 110));
            p.setBrush(fondB);
        } else {
            p.setBrush(Style::alpha(Style::cyan, 26));
        }
        p.setPen(QPen(Style::alpha(Style::cyan, rotationAuto ? 240 : 160), 1.3));
        p.drawPath(fb);
        const QPointF ic(b.left() + 26 * k, b.center().y());
        const double ri = 9 * k;
        const int depart = int((rotationAuto ? t * 200.0 : 40.0) * 16) % (360 * 16);
        p.setPen(QPen(Style::texte, 2.0 * k, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(QRectF(ic.x() - ri, ic.y() - ri, 2 * ri, 2 * ri), depart, 280 * 16);
        const double af = qDegreesToRadians(depart / 16.0);
        const QPointF bt(ic.x() + ri * std::cos(af), ic.y() - ri * std::sin(af));
        p.drawLine(bt, bt + QPointF(5 * k, -1 * k));
        p.drawLine(bt, bt + QPointF(1 * k, 5 * k));
        p.setFont(Style::police(font(), 12 * k, QFont::Bold, 2 * k));
        p.drawText(b.adjusted(48 * k, 0, -8 * k, 0), Qt::AlignLeft | Qt::AlignVCenter,
                   rotationAuto ? QString("STOP ROTATION") : QString("TOURNER À 360°"));
        p.setFont(Style::police(font(), 12 * k, QFont::Normal));
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(xr, b.bottom() + 6 * k, 320 * k, 22 * k), Qt::AlignLeft | Qt::AlignVCenter,
                   QString("ou glissez sur la voiture"));
    }
    p.restore();

    /* Étiquettes reliées aux points du véhicule */
    struct Etiquette { int ancre; QString titre; QString valeur; QColor couleur; double niveau; };
    auto texteValeur = [](bool ok, double v, const QString &unite) {
        return ok ? QString("%1 %2").arg(qRound(v)).arg(unite).trimmed() : QString("--");
    };
    auto niveau = [](bool ok, double v, double max) { return ok ? qBound(0.0, v / max, 1.0) : 0.0; };
    const QVector<Etiquette> etiquettes = {
        {0, "VITESSE", texteValeur(jaugeVitesse->aUneValeur(), jaugeVitesse->valeurAffichee(), UNITE_VITESSE), Style::cyan,
         niveau(jaugeVitesse->aUneValeur(), jaugeVitesse->valeurAffichee(), VITESSE_MAX)},
        {1, "BATTERIE", texteValeur(batterie->aUneValeur(), batterie->valeurAffichee(), "%"), Style::vert,
         niveau(batterie->aUneValeur(), batterie->valeurAffichee(), 100.0)},
        {2, "PUISSANCE BATTERIE", texteValeur(jaugePuissance->aUneValeur(), jaugePuissance->valeurAffichee(), "W"), Style::orange,
         niveau(jaugePuissance->aUneValeur(), jaugePuissance->valeurAffichee(), PUISSANCE_MAX)},
        {3, "COUPLE", texteValeur(tuileCouple->aUneValeur(), tuileCouple->valeurAffichee(), ""), Style::violet,
         niveau(tuileCouple->aUneValeur(), tuileCouple->valeurAffichee(), COUPLE_MAX)},
    };
    Q_UNUSED(cam);
    /* Points sur l'hologramme (fractions de l'image) et position de la
     * carte par rapport au point (pixels pour un écran de 1080 de haut). */
    /* Points du modèle 3D (roue avant, toit, nez, roue arrière), du côté
     * de la voiture tourné vers la caméra. */
    static const double ANCRES[4][3] = {{-0.62, -0.20, 0.42}, {0.05, 0.36, 0.0},
                                        {-0.95, -0.02, 0.0}, {0.62, -0.20, 0.42}};
    const double cote = std::cos(qDegreesToRadians(lacetVue)) >= 0 ? 1.0 : -1.0;
    static const double CARTES[4][2] = {{200, 40}, {70, 0}, {150, -150}, {170, 60}};
    const double lc = 180 * k, hc = 72 * k;

    for (int n = 1; n < etiquettes.size(); n++) {     /* la vitesse est déjà à gauche */
        const Etiquette &e = etiquettes[n];
        const QPointF pv = projeterSurVue(ANCRES[n][0], ANCRES[n][1], ANCRES[n][2] * cote,
                                          lacetVue, rectHolo.size());
        const QPointF a = transHolo.map(rectHolo.topLeft() + pv);
        double dy = CARTES[n][1] * k;
        if (n == 1)                         /* batterie : carte au-dessus du véhicule */
            dy = transHolo.map(rectHolo.topLeft()).y() - a.y() - 45 * k;
        /* carte du côté opposé au centre de la voiture (batterie : à gauche) */
        const double sens = (n == 1) ? -1.0
                          : (a.x() >= transHolo.map(rectHolo.center()).x() ? 1.0 : -1.0);
        QPointF carte = a + QPointF(sens * CARTES[n][0] * k, dy);
        /* jamais par-dessus le titre ni hors de l'écran */
        carte.setX(qBound(W * 0.44 + lc / 2, carte.x(), W - 40 * k - lc / 2));
        const QRectF r(carte.x() - lc / 2, carte.y() - hc / 2, lc, hc);

        /* Trait de rappel en coude, en tirets qui défilent vers la carte */
        const QPointF bord(sens >= 0 ? r.left() : r.right(), r.center().y());
        const QPointF coude(a.x() + (bord.x() - a.x()) * 0.35, bord.y());
        const QPointF ligne[3] = {a, coude, bord};
        {
            QPen pl(Style::alpha(e.couleur, 200), 1.3, Qt::CustomDashLine, Qt::FlatCap);
            pl.setDashPattern({4.0, 3.0});
            pl.setDashOffset(-t * 12.0);
            p.setPen(pl);
            p.setBrush(Qt::NoBrush);
            p.drawPolyline(ligne, 3);
        }
        /* Point de visée : cercle, croix et onde qui s'élargit */
        {
            const double onde = std::fmod(t * 0.8 + n * 0.3, 1.0);
            p.setPen(QPen(Style::alpha(e.couleur, int(200 * (1.0 - onde))), 1.2));
            p.drawEllipse(a, (6 + 16 * onde) * k, (6 + 16 * onde) * k);
            p.setPen(QPen(e.couleur, 1.4));
            p.drawEllipse(a, 6 * k, 6 * k);
            p.drawLine(a + QPointF(-11 * k, 0), a + QPointF(-7 * k, 0));
            p.drawLine(a + QPointF(7 * k, 0), a + QPointF(11 * k, 0));
            p.drawLine(a + QPointF(0, -11 * k), a + QPointF(0, -7 * k));
            p.drawLine(a + QPointF(0, 7 * k), a + QPointF(0, 11 * k));
            p.setPen(Qt::NoPen);
            p.setBrush(Qt::white);
            p.drawEllipse(a, 2 * k, 2 * k);
        }

        /* Carte à coins coupés, barre de couleur, valeur et mini-jauge */
        Style::panneau(p, r, 12 * k);
        p.setPen(Qt::NoPen);
        p.setBrush(e.couleur);
        p.drawRect(QRectF(r.left() + 1, r.top() + 14 * k, 3 * k, r.height() - 28 * k));
        p.setFont(Style::police(font(), 10.5 * k, QFont::Bold, 2.5 * k));
        p.setPen(Style::alpha(e.couleur, 230));
        p.drawText(QRectF(r.left() + 16 * k, r.top() + 8 * k, lc - 28 * k, 18 * k),
                   Qt::AlignLeft | Qt::AlignVCenter, e.titre);
        p.setFont(Style::police(font(), 26 * k, QFont::Light));
        p.setPen(signalOk ? Style::texte : Style::texteDiscret);
        p.drawText(QRectF(r.left() + 16 * k, r.top() + 24 * k, lc - 28 * k, 34 * k),
                   Qt::AlignLeft | Qt::AlignVCenter, e.valeur);
        const QRectF mb(r.left() + 16 * k, r.bottom() - 13 * k, lc - 34 * k, 3.5 * k);
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(255, 255, 255, 25));
        p.drawRect(mb);
        if (e.niveau > 0) {
            p.setBrush(e.couleur);
            p.drawRect(QRectF(mb.left(), mb.top(), mb.width() * qMin(1.0, e.niveau), mb.height()));
        }
    }

    /* Invitation à défiler, avec un chevron qui rebondit */
    const double rebond = std::sin(t * 3.0) * 6 * k;
    const QPointF bas(W / 2.0, z.bottom() - 26 * k + rebond);
    p.setFont(Style::police(font(), 11 * k, QFont::Bold, 3 * k));
    p.setPen(Style::alpha(Style::texteDiscret, 200));
    Style::texteCentre(p, bas - QPointF(0, 22 * k), "DÉFILER");
    p.setPen(QPen(Style::cyan, 2.0, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    const QPointF chevron[3] = {bas + QPointF(-9 * k, -5 * k), bas + QPointF(0, 4 * k),
                                bas + QPointF(9 * k, -5 * k)};
    p.drawPolyline(chevron, 3);
    p.restore();
}

/* Carte « bilan de la session » de la vue Analyse : ce que l'on ne voit
 * pas en direct (maximums, moyenne, durée depuis le 1er message). */
void Fenetre::dessinerCarteSession(QPainter &p, const QRectF &zone)
{
    const QRectF r = zone.adjusted(4, 4, -4, -4);
    Style::panneau(p, r);
    const double h = r.height();
    const double pad = qMax(16.0, h * 0.08);
    Style::titrePanneau(p, QRectF(r.left() + pad, r.top() + pad * 0.6, r.width() - 2 * pad, 24),
                        "Bilan de la session", qMax(11, int(h * 0.055)));

    QString duree = QString("--");
    if (debutSession.isValid()) {
        const qint64 s = debutSession.secsTo(QDateTime::currentDateTime());
        duree = QString("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QChar('0'));
    }
    const BilanSession &b = bilan;
    auto n0 = [](double v) { return QString::number(qRound(v)); };
    auto moy = [](double somme, int n, const QString &u) {
        return n ? QString("moy. %1 %2").arg(qRound(somme / n)).arg(u) : QString();
    };
    const double tempsH = debutSession.isValid()
            ? debutSession.secsTo(QDateTime::currentDateTime()) / 3600.0 : 0.0;

    struct Case { QString titre, valeur, unite, detail; QColor c; };
    const Case cases[8] = {
        {"VITESSE MAX", b.rN ? QString::number(b.vMax, 'f', 1) : QString("--"), "km/h",
         b.rN && tempsH > 0 ? QString("moy. %1 km/h").arg(b.distanceKm / tempsH, 0, 'f', 1) : QString(),
         Style::cyan},
        {"RÉGIME MAX", b.rN ? n0(b.rMax) : QString("--"), "tr/min", moy(b.rSomme, b.rN, "tr/min"), Style::violet},
        {"PUISSANCE BATTERIE MAX", b.pN ? n0(b.pMax) : QString("--"), "W", moy(b.pSomme, b.pN, "W"), Style::orange},
        {"COUPLE MAX", b.cN ? n0(b.cMax) : QString("--"), "", QString(), Style::violet},
        {"DISTANCE", b.rN ? QString::number(b.distanceKm, 'f', 2) : QString("--"), "km", QString(), Style::cyan},
        {"ÉNERGIE", b.pN ? QString::number(b.energieWh, 'f', 1) : QString("--"), "Wh", QString(), Style::orange},
        {"BATTERIE", b.battDebut >= 0 ? n0(b.battFin) : QString("--"), "%",
         b.battDebut >= 0 ? QString("départ %1 %").arg(qRound(b.battDebut)) : QString(), Style::vert},
        {"DURÉE", duree, "min", QString("%1 messages").arg(nbMessages), Style::texte},
    };

    const QRectF g(r.left() + pad, r.top() + pad * 0.6 + 34, r.width() - 2 * pad,
                   r.bottom() - pad * 0.6 - (r.top() + pad * 0.6 + 34));
    const double lc = g.width() / 4.0, hc = g.height() / 2.0;
    for (int i = 0; i < 8; i++) {
        const QRectF c(g.left() + (i % 4) * lc, g.top() + (i / 4) * hc, lc, hc);
        /* séparateurs */
        p.setPen(QPen(QColor(255, 255, 255, 18), 1.0));
        if (i % 4)
            p.drawLine(QPointF(c.left() - 1, c.top() + hc * 0.12), QPointF(c.left() - 1, c.bottom() - hc * 0.12));
        if (i >= 4)
            p.drawLine(QPointF(c.left() + 8, c.top()), QPointF(c.right() - 8, c.top()));
        const QRectF ci = c.adjusted(i % 4 ? 12 : 0, hc * 0.10, -8, -hc * 0.08);
        /* titre */
        p.setFont(Style::police(font(), qBound(9.0, hc * 0.12, 13.0), QFont::Bold, 1.5));
        p.setPen(Style::alpha(cases[i].c, 220));
        p.drawText(QRectF(ci.left(), ci.top(), ci.width(), ci.height() * 0.24),
                   Qt::AlignLeft | Qt::AlignVCenter, cases[i].titre);
        /* valeur + unité */
        QFont fv = Style::police(font(), qBound(14.0, hc * 0.34, 40.0), QFont::Light);
        const double place = ci.width() - 50;
        const double lv0 = QFontMetricsF(fv).horizontalAdvance(cases[i].valeur);
        if (lv0 > place && lv0 > 0)
            fv.setPixelSize(qMax(10, int(fv.pixelSize() * place / lv0)));
        p.setFont(fv);
        p.setPen(signalOk || !b.rN ? Style::texte : Style::texteDiscret);
        const QRectF rv(ci.left(), ci.top() + ci.height() * 0.24, ci.width(), ci.height() * 0.48);
        p.drawText(rv, Qt::AlignLeft | Qt::AlignVCenter, cases[i].valeur);
        const double lv = QFontMetricsF(fv).horizontalAdvance(cases[i].valeur);
        p.setFont(Style::police(font(), qBound(9.0, hc * 0.12, 13.0), QFont::Medium));
        p.setPen(cases[i].c);
        p.drawText(QRectF(ci.left() + lv + 5, rv.top(), ci.width() - lv - 5, rv.height()),
                   Qt::AlignLeft | Qt::AlignVCenter, cases[i].unite);
        /* détail */
        if (!cases[i].detail.isEmpty()) {
            p.setPen(Style::texteDiscret);
            p.drawText(QRectF(ci.left(), ci.top() + ci.height() * 0.74, ci.width(), ci.height() * 0.26),
                       Qt::AlignLeft | Qt::AlignVCenter, cases[i].detail);
        }
    }
}

/* Carte « liaison radio » de la scène Analyse. */
void Fenetre::dessinerCarteLiaison(QPainter &p, const QRectF &zone)
{
    const QRectF r = zone.adjusted(4, 4, -4, -4);
    Style::panneau(p, r);
    const double h = r.height();
    const double pad = qMax(16.0, h * 0.09);
    Style::titrePanneau(p, QRectF(r.left() + pad, r.top() + pad * 0.6, r.width() - 2 * pad, 24),
                        "Liaison radio", qMax(11, int(h * 0.055)));

    const QDateTime maintenant = QDateTime::currentDateTime();
    const QString dernier = derniereReception.isValid()
            ? QString::number(derniereReception.msecsTo(maintenant) / 1000.0, 'f', 1) + " s"
            : QString("—");
    const bool enLigne = (reception != nullptr && reception->isRunning());
    const bool recu = derniereReception.isValid();
    const QString etat = !enLigne ? QString("Hors ligne") : !recu ? QString("Attente")
                       : signalOk ? QString("OK") : QString("Perdu");
    const QColor couleurEtat = !enLigne ? Style::texteDiscret : !recu ? Style::orange
                             : signalOk ? Style::vert : Style::rouge;

    const QString titres[4] = {"Messages reçus", "Messages / minute", "Dernier message", "Signal"};
    const QString valeurs[4] = {QString::number(nbMessages), QString::number(horodatages.size()),
                                dernier, etat};
    /* grille 2 x 2 */
    const double lcol = (r.width() - 2 * pad) / 2.0;
    const double hlig = (r.height() - h * 0.24 - pad * 0.5) / 2.0;
    for (int i = 0; i < 4; i++) {
        const double x = r.left() + pad + (i % 2) * lcol;
        const double y = r.top() + h * 0.24 + (i / 2) * hlig;
        p.setFont(Style::police(font(), hlig * 0.42, QFont::Light));
        p.setPen(i == 3 ? couleurEtat : Style::texte);
        p.drawText(QRectF(x, y, lcol - 16, hlig * 0.58), Qt::AlignLeft | Qt::AlignBottom, valeurs[i]);
        p.setFont(Style::police(font(), qMax(10.0, hlig * 0.15), QFont::Medium));
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(x, y + hlig * 0.6, lcol - 16, hlig * 0.3), Qt::AlignLeft | Qt::AlignTop, titres[i]);
    }
}

/* Points de navigation verticaux, à droite, comme sur les sites. */
void Fenetre::dessinerNavigation(QPainter &p)
{
    const QRectF z = QRectF(zoneScene->geometry());
    const double x = width() - 18.0;
    const double pas = 46.0;
    const double y0 = z.center().y() - pas * (NB_SCENES - 1) / 2.0;
    zonesNavigation.clear();

    p.save();
    /* rail vertical */
    p.setPen(QPen(QColor(34, 211, 238, 50), 1.0));
    p.drawLine(QPointF(x, y0 - 30), QPointF(x, y0 + pas * (NB_SCENES - 1) + 30));
    /* curseur lumineux qui glisse sur le rail */
    const double yc = y0 + scene * pas;
    QRadialGradient hc(QPointF(x, yc), 16);
    hc.setColorAt(0.0, QColor(34, 211, 238, 160));
    hc.setColorAt(1.0, QColor(34, 211, 238, 0));
    p.setPen(Qt::NoPen);
    p.setBrush(hc);
    p.drawEllipse(QPointF(x, yc), 16, 16);

    for (int i = 0; i < NB_SCENES; i++) {
        const double y = y0 + i * pas;
        const double proche = 1.0 - qMin(1.0, std::fabs(scene - i));   /* 1 = vue affichée */
        const double tl = 4.0 + 3.0 * proche;
        const QPointF losange[4] = {QPointF(x, y - tl), QPointF(x + tl, y), QPointF(x, y + tl),
                                    QPointF(x - tl, y)};
        p.setPen(QPen(Style::melange(QColor(90, 100, 120), Style::cyan, proche), 1.4));
        p.setBrush(proche > 0.5 ? QBrush(Style::cyan) : QBrush(QColor(10, 16, 30)));
        p.drawPolygon(losange, 4);

        p.setFont(Style::police(font(), 11, QFont::Bold, 2.0));
        p.setPen(Style::alpha(Style::texte, int(60 + 195 * proche)));
        p.drawText(QRectF(x - 230, y - 10, 212, 20), Qt::AlignRight | Qt::AlignVCenter,
                   QString("%1  %2").arg(i + 1, 2, 10, QChar('0')).arg(QString(NOMS_SCENES[i]).toUpper()));
        zonesNavigation.append(QRectF(x - 230, y - pas / 2, 248, pas));
    }
    p.restore();
}

/* Grise les valeurs quand plus rien n'arrive (signal perdu / déconnecté). */
void Fenetre::setSignal(bool ok)
{
    if (ok == signalOk)
        return;
    signalOk = ok;
    jaugeVitesse->setActif(ok);
    jaugePuissance->setActif(ok);
    batterie->setActif(ok);
    tuileCouple->setActif(ok);
}

QLabel *Fenetre::creerPuce(const QString &texte)
{
    auto *l = new QLabel(texte);
    l->setObjectName("pied");
    return l;
}

void Fenetre::journaliser(const QString &texte)
{
    journal->appendPlainText(QDateTime::currentDateTime().toString("HH:mm:ss.zzz  ") + texte);
}

void Fenetre::majBoutonConnexion(bool actif)
{
    boutonConnexion->setText(actif ? "Déconnecter" : "Connecter");
    boutonConnexion->setProperty("actif", actif);
    boutonConnexion->style()->unpolish(boutonConnexion);
    boutonConnexion->style()->polish(boutonConnexion);
    choixPort->setEnabled(!actif);
    boutonRafraichir->setEnabled(!actif);
}

/* ---- Connexion ---------------------------------------------------- */

void Fenetre::rafraichirPorts()
{
    const QString actuel = choixPort->currentText();
    const QStringList ports = QDir("/dev").entryList(
        QStringList() << "ttyUSB*" << "ttyACM*", QDir::System, QDir::Name);

    choixPort->clear();
    choixPort->addItem("Automatique");         /* cherche la bonne carte tout seul */
    for (const QString &p : ports)
        choixPort->addItem("/dev/" + p);

    const int i = choixPort->findText(actuel.isEmpty() ? "Automatique" : actuel);
    if (i >= 0)
        choixPort->setCurrentIndex(i);
}

void Fenetre::basculerConnexion()
{
    if (reception != nullptr) {
        arreterReception();
        remiseAZero();
        voyant->setEtat("Déconnecté", Style::texteDiscret, false);
        journaliser("Déconnecté.");
        majStatistiques();
        return;
    }

    const QString port = choixPort->currentText().trimmed();
    reception = new ThreadReception(port, this);
    connect(reception, &ThreadReception::connecte, this, &Fenetre::surConnexion);
    connect(reception, &ThreadReception::messageRecu, this, &Fenetre::traiterMessage);
    connect(reception, &ThreadReception::erreur, this, &Fenetre::surErreur);
    connect(reception, &ThreadReception::info, this, &Fenetre::journaliser);
    connect(reception, &ThreadReception::etat, this, [this](const QString &m) {
        voyant->setEtat(m, Style::orange, true);
        journaliser(m);
    });
    connect(reception, &ThreadReception::portTrouve, this, [this](const QString &p) {
        journaliser("Carte LoRa trouvée sur " + p);
    });

    majBoutonConnexion(true);
    voyant->setEtat("Connexion…", Style::orange, true);
    derniereReception = QDateTime();
    reception->start();
}

void Fenetre::arreterReception()
{
    if (reception == nullptr)
        return;
    reception->arreter();
    reception->wait();
    delete reception;
    reception = nullptr;
    if (enregistreur.actif()) {
        journaliser(QString("Course enregistrée : %1 (%2 mesures)")
                    .arg(enregistreur.chemin()).arg(enregistreur.lignes()));
        enregistreur.arreter();
    }
    puceRec->setVisible(false);
    majBoutonConnexion(false);
}

/* Efface tout ce qui vient de la session : valeurs, courbes, bilan,
 * compteurs, journal. L'écran revient tel qu'au lancement. */
void Fenetre::remiseAZero()
{
    jaugeVitesse->reinitialiser();
    jaugePuissance->reinitialiser();
    batterie->reinitialiser();
    tuileCouple->reinitialiser();
    graphVitesse->vider();
    graphPuissance->vider();

    regime = -1;
    dernierePuissance = derniereBatterie = dernierCouple = qQNaN();
    nbMessages = 0;
    horodatages.clear();
    derniereReception = QDateTime();
    dernierMessage.clear();

    debutSession = QDateTime();
    bilan = BilanSession();
    setSignal(true);

    journal->clear();
    fermerLora();
    rotationAuto = true;
    allerScene(0);
    update();
}

void Fenetre::surConnexion()
{
    voyant->setEtat("En attente du véhicule", Style::orange, true);
    journaliser("Port ouvert : " + reception->portUtilise());
}

void Fenetre::surErreur(const QString &message)
{
    journaliser(message);
    arreterReception();
    voyant->setEtat(message, Style::rouge, false);
    boutonJournal->setChecked(true);
}

/* ---- Messages reçus ----------------------------------------------- */

/* Accepte le message de l'émetteur « V25;R2524;B99;C3000;P2576 »
 * (V = km/h, R = tr/min moteur),
 * et aussi « Vitesse=122;Batterie=99;... » (anciens formats). */
void Fenetre::traiterMessage(const QString &texte)
{
    journaliser(texte);
    nbMessages++;
    dernierMessage = texte;
    derniereReception = QDateTime::currentDateTime();
    if (!debutSession.isValid())
        debutSession = derniereReception;
    horodatages.append(derniereReception.toMSecsSinceEpoch());
    voyant->flash();
    voyant->setEtat("Réception OK", Style::vert, true);
    setSignal(true);

    /* Les \r / \n éventuellement laissés par la carte radio comptent
     * comme des séparateurs. */
    QString nettoye = texte;
    nettoye.replace(QChar('\r'), QChar(';')).replace(QChar('\n'), QChar(';'));
    const QStringList parties = nettoye.split(QChar(';'), Qt::SkipEmptyParts);
    for (const QString &brut : parties) {
        const QString partie = brut.trimmed();
        QString nom, valeurTexte;
        const int egal = partie.indexOf(QChar('='));
        if (egal >= 0) {                       /* « Vitesse=122 » */
            nom = partie.left(egal).trimmed();
            valeurTexte = partie.mid(egal + 1).trimmed();
        } else if (!partie.isEmpty()) {         /* « V122 » */
            nom = partie.left(1);
            valeurTexte = partie.mid(1);
        }
        bool ok = false;
        const int valeur = valeurTexte.toInt(&ok);
        if (!ok)
            continue;

        if (nom == "Vitesse" || nom == "V") {
            jaugeVitesse->setValeur(valeur);          /* km/h (pas encore envoyé) */
        } else if (nom == "Regime" || nom == "R") {
            jaugeVitesse->setTexteSecondaire(QString("%1 tr/min").arg(valeur));
            regime = valeur;
            jaugeVitesse->setValeur(std::abs(valeur) * KMH_PAR_TRMIN);   /* km/h calculés */
            bilan.rMax = qMax(bilan.rMax, double(std::abs(valeur)));
            bilan.rSomme += std::abs(valeur);
            bilan.rN++;
            bilan.vMax = qMax(bilan.vMax, std::abs(valeur) * KMH_PAR_TRMIN);
            graphVitesse->ajouter(valeur);
        } else if (nom == "Couple" || nom == "C") {
            tuileCouple->setValeur(valeur);
            dernierCouple = valeur;
            bilan.cMax = qMax(bilan.cMax, double(std::abs(valeur)));
            bilan.cN++;
        } else if (nom == "Puissance" || nom == "P") {
            jaugePuissance->setValeur(valeur);
            dernierePuissance = valeur;
            bilan.pMax = bilan.pN == 0 ? valeur : qMax(bilan.pMax, double(valeur));
            bilan.pSomme += valeur;
            bilan.pN++;
            graphPuissance->ajouter(valeur);
        } else if (nom == "Batterie" || nom == "B") {
            batterie->setPourcent(valeur);
            derniereBatterie = valeur;
            if (bilan.battDebut < 0)
                bilan.battDebut = valeur;
            bilan.battFin = valeur;
        }
    }

    /* Distance et énergie : intégrées entre deux messages (trous > 10 s ignorés) */
    {
        const qint64 tMs = derniereReception.toMSecsSinceEpoch();
        const double dt = bilan.tPrecMs > 0 ? (tMs - bilan.tPrecMs) / 1000.0 : 0.0;
        const double vNow = regime >= 0 ? std::abs(regime) * KMH_PAR_TRMIN : -1;
        if (dt > 0 && dt <= 10.0) {
            if (vNow >= 0 && bilan.vPrec >= 0)
                bilan.distanceKm += (bilan.vPrec + vNow) / 2.0 * dt / 3600.0;
            if (!qIsNaN(dernierePuissance) && !qIsNaN(bilan.pPrec))
                bilan.energieWh += (bilan.pPrec + dernierePuissance) / 2.0 * dt / 3600.0;
        }
        bilan.tPrecMs = tMs;
        bilan.vPrec = vNow;
        bilan.pPrec = dernierePuissance;
    }

    /* Enregistrement de la course : une ligne par message */
    const double r = regime >= 0 ? double(regime) : qQNaN();
    enregistreur.ajouter(r, regime >= 0 ? std::abs(regime) * KMH_PAR_TRMIN : qQNaN(),
                         dernierePuissance, derniereBatterie, dernierCouple);
    if (enregistreur.lignes() == 1)
        journaliser("Enregistrement de la course : " + enregistreur.chemin());
    puceRec->setVisible(enregistreur.actif());
}

void Fenetre::majStatistiques()
{
    if (++toursStats % 4 == 0)       /* CPU / RAM : une fois par seconde */
        moniteur->mesurer();
    const QDateTime maintenant = QDateTime::currentDateTime();
    const qint64 ms = maintenant.toMSecsSinceEpoch();
    while (!horodatages.isEmpty() && horodatages.first() < ms - 60000)
        horodatages.removeFirst();

    puceHeure->setText(maintenant.toString("HH:mm"));
    labelDate->setText(QLocale(QLocale::French)
                       .toString(maintenant.date(), QString("dddd d MMMM")).toUpper());
    puceMessages->setText(QString("%1 message%2").arg(nbMessages)
                          .arg(nbMessages > 1 ? "s" : ""));
    puceDebit->setText(QString("%1 msg/min").arg(horodatages.size()));

    const bool enLigne = (reception != nullptr && reception->isRunning());
    if (!derniereReception.isValid()) {
        puceDernier->setText("Dernier : —");
        setSignal(true);            /* rien à griser : les jauges affichent « -- » */
        return;
    }
    const double s = derniereReception.msecsTo(maintenant) / 1000.0;
    puceDernier->setText(QString("Dernier : il y a %1 s").arg(s, 0, 'f', 1));
    setSignal(enLigne && s <= SIGNAL_PERDU_S);

    if (!enLigne)
        return;
    if (s > SIGNAL_PERDU_S)
        voyant->setEtat("Signal perdu", Style::rouge, true);
    else
        voyant->setEtat("Réception OK", Style::vert, true);
}

void Fenetre::basculerPleinEcran()
{
    if (isFullScreen())
        showNormal();
    else
        showFullScreen();
}
