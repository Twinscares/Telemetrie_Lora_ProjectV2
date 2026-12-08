#include "course.h"
#include "enregistreur.h"
#include "style.h"

#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>
#include <limits>

static const double NA = std::numeric_limits<double>::quiet_NaN();
static const double TROU_S = 10.0;     /* au-delà : liaison coupée, pas de trait */

/* ------------------------------------------------------------------ */
/* Lecture du CSV                                                       */
/* ------------------------------------------------------------------ */

static double lireCase(const QList<QByteArray> &c, int i)
{
    if (i >= c.size() || c[i].trimmed().isEmpty())
        return NA;
    bool ok = false;
    const double v = c[i].trimmed().toDouble(&ok);
    return ok ? v : NA;
}

static QVector<Mesure> lireCsv(const QString &chemin, bool *ok)
{
    QVector<Mesure> res;
    QFile f(chemin);
    *ok = f.open(QIODevice::ReadOnly | QIODevice::Text);
    if (!*ok)
        return res;
    f.readLine();                                   /* en-tête */
    while (!f.atEnd()) {
        const QList<QByteArray> c = f.readLine().trimmed().split(';');
        if (c.size() < 6)
            continue;
        Mesure m;
        m.t = lireCase(c, 0);
        if (std::isnan(m.t))
            continue;
        m.regime = lireCase(c, 2);
        m.vitesse = lireCase(c, 3);
        m.puissance = lireCase(c, 4);
        m.batterie = lireCase(c, 5);
        res.append(m);
    }
    return res;
}

/* ------------------------------------------------------------------ */
/* Vue : bilan + courbes                                                */
/* ------------------------------------------------------------------ */

VueCourse::VueCourse(QWidget *parent) : QWidget(parent)
{
    setMouseTracking(true);
    setMinimumSize(900, 600);
}

void VueCourse::setMesures(const QVector<Mesure> &m)
{
    mesures = m;
    sourisX = -1;
    update();
}

VueCourse::Bilan VueCourse::calculerBilan() const
{
    Bilan b;
    if (mesures.isEmpty())
        return b;
    b.duree = mesures.last().t - mesures.first().t;
    double tempsRoule = 0;
    for (int i = 0; i < mesures.size(); i++) {
        const Mesure &m = mesures[i];
        if (!std::isnan(m.vitesse)) b.vMax = qMax(b.vMax, m.vitesse);
        if (!std::isnan(m.regime)) b.rMax = qMax(b.rMax, std::abs(m.regime));
        if (!std::isnan(m.puissance)) b.pMax = qMax(b.pMax, m.puissance);
        if (!std::isnan(m.batterie)) {
            if (b.battDebut < 0) b.battDebut = m.batterie;
            b.battFin = m.batterie;
        }
        if (i == 0)
            continue;
        const Mesure &a = mesures[i - 1];
        const double dt = m.t - a.t;
        if (dt <= 0 || dt > TROU_S)
            continue;                               /* trou de liaison ignoré */
        if (!std::isnan(m.vitesse) && !std::isnan(a.vitesse)) {
            b.distance += (a.vitesse + m.vitesse) / 2.0 * dt / 3600.0;   /* km */
            tempsRoule += dt;
        }
        if (!std::isnan(m.puissance) && !std::isnan(a.puissance))
            b.energie += (a.puissance + m.puissance) / 2.0 * dt / 3600.0; /* Wh */
    }
    b.vMoy = tempsRoule > 0 ? b.distance / (tempsRoule / 3600.0) : 0;
    return b;
}

static QString duree(double s)
{
    const int t = int(s + 0.5);
    return QString("%1:%2").arg(t / 60).arg(t % 60, 2, 10, QChar('0'));
}

QRectF VueCourse::zoneCourbes() const
{
    return QRectF(70, 150, width() - 100, height() - 190);
}

double VueCourse::xDe(double t, const QRectF &z) const
{
    const double t0 = mesures.first().t, t1 = qMax(mesures.last().t, t0 + 1.0);
    return z.left() + (t - t0) / (t1 - t0) * z.width();
}

void VueCourse::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    p.fillRect(rect(), QColor(7, 11, 20));

    if (mesures.size() < 2) {
        p.setPen(Style::texteDiscret);
        p.setFont(Style::police(font(), 16));
        p.drawText(rect(), Qt::AlignCenter,
                   "Aucune course enregistrée.\nLes courses sont enregistrées automatiquement "
                   "entre « Connecter » et « Déconnecter ».");
        return;
    }

    /* ---- Bilan : 8 tuiles ---- */
    const Bilan b = calculerBilan();
    struct Tuile { QString titre, valeur; QColor c; };
    const QString batt = b.battDebut < 0 ? QString("--")
                         : QString("%1 → %2 %").arg(b.battDebut, 0, 'f', 0).arg(b.battFin, 0, 'f', 0);
    const Tuile tuiles[8] = {
        {"DURÉE", duree(b.duree), Style::texte},
        {"DISTANCE", QString("%1 km").arg(b.distance, 0, 'f', 2), Style::cyan},
        {"VITESSE MAX", QString("%1 km/h").arg(b.vMax, 0, 'f', 1), Style::cyan},
        {"VITESSE MOYENNE", QString("%1 km/h").arg(b.vMoy, 0, 'f', 1), Style::cyan},
        {"RÉGIME MAX", QString("%1 tr/min").arg(b.rMax, 0, 'f', 0), Style::violet},
        {"PUISS. BATTERIE MAX", QString("%1 W").arg(b.pMax, 0, 'f', 0), Style::orange},
        {"ÉNERGIE CONSOMMÉE", QString("%1 Wh").arg(b.energie, 0, 'f', 1), Style::orange},
        {"BATTERIE", batt, Style::vert},
    };
    const double lt = (width() - 40 - 7 * 10) / 8.0;
    for (int i = 0; i < 8; i++) {
        const QRectF r(20 + i * (lt + 10), 20, lt, 100);
        Style::panneau(p, r, 12);
        p.setPen(Style::texteDiscret);
        p.setFont(Style::police(font(), 10.5, QFont::DemiBold));
        p.drawText(r.adjusted(12, 12, -8, 0), Qt::AlignLeft | Qt::AlignTop, tuiles[i].titre);
        p.setPen(tuiles[i].c);
        p.setFont(Style::police(font(), lt > 150 ? 22 : 17, QFont::Light));
        p.drawText(r.adjusted(12, 0, -8, -14), Qt::AlignLeft | Qt::AlignBottom, tuiles[i].valeur);
    }

    /* ---- Courbes : 4 bandes sur le même axe de temps ---- */
    const QRectF z = zoneCourbes();
    struct Bande { QString nom, unite; QColor c; double Mesure::*champ; };
    const Bande bandes[4] = {
        {"Vitesse", "km/h", Style::cyan, &Mesure::vitesse},
        {"Régime", "tr/min", Style::violet, &Mesure::regime},
        {"Puissance batterie", "W", Style::orange, &Mesure::puissance},
        {"Batterie", "%", Style::vert, &Mesure::batterie},
    };
    const double hb = z.height() / 4.0;

    /* repère de la souris */
    int iSouris = -1;
    if (sourisX >= z.left() && sourisX <= z.right()) {
        double meilleur = 1e18;
        for (int i = 0; i < mesures.size(); i++) {
            const double d = std::abs(xDe(mesures[i].t, z) - sourisX);
            if (d < meilleur) { meilleur = d; iSouris = i; }
        }
    }

    for (int k = 0; k < 4; k++) {
        const Bande &bd = bandes[k];
        const QRectF r(z.left(), z.top() + k * hb + 8, z.width(), hb - 22);

        double mn = 1e18, mx = -1e18;
        for (const Mesure &m : mesures) {
            const double v = m.*(bd.champ);
            if (std::isnan(v)) continue;
            mn = qMin(mn, v); mx = qMax(mx, v);
        }
        p.setPen(QPen(Style::alpha(Style::texte, 25), 1));
        p.drawLine(r.bottomLeft(), r.bottomRight());
        p.drawLine(r.topLeft(), r.topRight());
        p.setFont(Style::police(font(), 11.5, QFont::DemiBold));
        p.setPen(bd.c);
        p.drawText(QRectF(r.left(), r.top() - 2, 300, 18), Qt::AlignLeft | Qt::AlignTop,
                   QString("%1 (%2)").arg(bd.nom, bd.unite));
        if (mn > mx) {
            p.setPen(Style::texteDiscret);
            p.drawText(r, Qt::AlignCenter, "pas de donnée");
            continue;
        }
        if (mn > 0) mn = 0;                          /* échelle depuis zéro */
        if (mx - mn < 1e-9) mx = mn + 1;
        p.setPen(Style::texteDiscret);
        p.setFont(Style::police(font(), 10));
        p.drawText(QRectF(r.left() - 64, r.top() - 6, 58, 14), Qt::AlignRight, QString::number(mx, 'f', 0));
        p.drawText(QRectF(r.left() - 64, r.bottom() - 8, 58, 14), Qt::AlignRight, QString::number(mn, 'f', 0));

        auto yDe = [&](double v) { return r.bottom() - (v - mn) / (mx - mn) * r.height(); };

        /* tracé, coupé aux trous de liaison et aux valeurs inconnues */
        QPainterPath trait, aire;
        bool enCours = false;
        double xDebut = 0, xPrec = 0, tPrec = -1e9;
        auto fermer = [&]() {
            if (!enCours) return;
            aire.lineTo(xPrec, r.bottom());
            aire.lineTo(xDebut, r.bottom());
            aire.closeSubpath();
            enCours = false;
        };
        for (const Mesure &m : mesures) {
            const double v = m.*(bd.champ);
            if (std::isnan(v) || m.t - tPrec > TROU_S) fermer();
            if (std::isnan(v)) continue;
            const QPointF pt(xDe(m.t, z), yDe(v));
            if (!enCours) {
                trait.moveTo(pt);
                aire.moveTo(pt.x(), r.bottom());
                aire.lineTo(pt);
                xDebut = pt.x();
                enCours = true;
            } else {
                trait.lineTo(pt);
                aire.lineTo(pt);
            }
            xPrec = pt.x();
            tPrec = m.t;
        }
        fermer();
        QLinearGradient g(r.topLeft(), r.bottomLeft());
        g.setColorAt(0, Style::alpha(bd.c, 70));
        g.setColorAt(1, Style::alpha(bd.c, 0));
        p.fillPath(aire, g);
        p.setPen(QPen(bd.c, 1.8));
        p.setBrush(Qt::NoBrush);
        p.drawPath(trait);

        if (iSouris >= 0) {
            const double v = mesures[iSouris].*(bd.champ);
            if (!std::isnan(v)) {
                const QPointF pt(xDe(mesures[iSouris].t, z), yDe(v));
                p.setPen(Qt::NoPen);
                p.setBrush(bd.c);
                p.drawEllipse(pt, 4.5, 4.5);
                p.setPen(Style::texte);
                p.setFont(Style::police(font(), 12, QFont::DemiBold));
                const QString t = QString("%1 %2").arg(v, 0, 'f', bd.unite == "km/h" ? 1 : 0).arg(bd.unite);
                const bool aGauche = pt.x() > z.right() - 120;
                p.drawText(QRectF(aGauche ? pt.x() - 130 : pt.x() + 10, pt.y() - 22, 120, 18),
                           aGauche ? Qt::AlignRight : Qt::AlignLeft, t);
            }
        }
    }

    /* axe du temps */
    const double t0 = mesures.first().t, t1 = mesures.last().t;
    const double pas[] = {10, 30, 60, 120, 300, 600, 1200, 1800};
    double st = 3600;
    for (double s : pas) if ((t1 - t0) / s <= 10) { st = s; break; }
    p.setFont(Style::police(font(), 10));
    for (double t = std::ceil(t0 / st) * st; t <= t1; t += st) {
        const double x = xDe(t, z);
        p.setPen(QPen(Style::alpha(Style::texte, 18), 1, Qt::DashLine));
        p.drawLine(QPointF(x, z.top()), QPointF(x, z.bottom() - 14));
        p.setPen(Style::texteDiscret);
        p.drawText(QRectF(x - 30, z.bottom() - 10, 60, 14), Qt::AlignCenter, duree(t - t0));
    }

    /* curseur */
    if (iSouris >= 0) {
        const double x = xDe(mesures[iSouris].t, z);
        p.setPen(QPen(Style::alpha(Style::cyan, 150), 1));
        p.drawLine(QPointF(x, z.top()), QPointF(x, z.bottom() - 14));
        p.setPen(Style::cyan);
        p.setFont(Style::police(font(), 11, QFont::DemiBold));
        p.drawText(QRectF(x - 40, z.top() - 20, 80, 16), Qt::AlignCenter, duree(mesures[iSouris].t - t0));
    }
}

void VueCourse::mouseMoveEvent(QMouseEvent *e)
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    sourisX = e->position().x();
#else
    sourisX = e->x();
#endif
    update();
}

void VueCourse::leaveEvent(QEvent *)
{
    sourisX = -1;
    update();
}

/* ------------------------------------------------------------------ */
/* Fenêtre                                                              */
/* ------------------------------------------------------------------ */

FenetreCourse::FenetreCourse(QWidget *parent) : QDialog(parent)
{
    setWindowTitle("Courses enregistrées");
    resize(1280, 820);
    setStyleSheet(
        "QDialog { background: #070b14; }"
        "QLabel { color: #e2e8f0; }"
        "QPushButton { color: #e2e8f0; background: rgba(255,255,255,12); border: 1px solid rgba(34,211,238,90);"
        "  border-radius: 8px; padding: 7px 16px; }"
        "QPushButton:hover { background: rgba(34,211,238,40); }");

    auto *titre = new QLabel("COURSE ENREGISTRÉE");
    titre->setStyleSheet("color: #22d3ee; font-weight: bold; letter-spacing: 3px;");
    nomFichier = new QLabel("—");
    nomFichier->setStyleSheet("color: #94a3b8;");
    auto *ouvrir = new QPushButton("Ouvrir une course…");

    auto *haut = new QHBoxLayout;
    haut->addWidget(titre);
    haut->addSpacing(16);
    haut->addWidget(nomFichier, 1);
    haut->addWidget(ouvrir);

    vue = new VueCourse;
    auto *l = new QVBoxLayout(this);
    l->setContentsMargins(16, 14, 16, 16);
    l->addLayout(haut);
    l->addWidget(vue, 1);

    connect(ouvrir, &QPushButton::clicked, this, &FenetreCourse::choisir);
}

bool FenetreCourse::charger(const QString &chemin)
{
    bool ok = false;
    const QVector<Mesure> m = lireCsv(chemin, &ok);
    if (!ok)
        return false;
    vue->setMesures(m);
    nomFichier->setText(QString("%1  ·  %2 mesures").arg(QFileInfo(chemin).fileName()).arg(m.size()));
    return true;
}

bool FenetreCourse::chargerDerniere()
{
    const QFileInfoList l = QDir(Enregistreur::dossier())
                                .entryInfoList(QStringList("course_*.csv"), QDir::Files, QDir::Time);
    return !l.isEmpty() && charger(l.first().absoluteFilePath());
}

void FenetreCourse::choisir()
{
    const QString f = QFileDialog::getOpenFileName(this, "Ouvrir une course",
                                                   Enregistreur::dossier(), "Courses (*.csv)");
    if (!f.isEmpty())
        charger(f);
}
