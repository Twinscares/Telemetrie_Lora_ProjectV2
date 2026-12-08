#include "silhouette.h"

#include <QCache>
#include <QVector>
#include <QString>
#include <QtMath>
#include <cmath>

/* Paramètres du rendu des vues (doivent correspondre au script de rendu) */
static const double RENDU_L = 1500.0, RENDU_H = 1020.0;     /* taille du rendu */
static const double CADRE_X = 145, CADRE_Y = 221;          /* recadrage */
static const double CADRE_L = 1209, CADRE_H = 713;
static const double TANGAGE = 12.0, DISTANCE = 3.7, CHAMP = 30.0;

QPixmap vueBouzette(int i)
{
    /* Au plus 40 vues en mémoire : le reste est rechargé à la demande. */
    static QCache<int, QPixmap> *cache = new QCache<int, QPixmap>(16);   /* intro seulement : la rotation utilise vueBouzetteAdaptee */
    i = ((i % NB_VUES) + NB_VUES) % NB_VUES;
    if (QPixmap *p = cache->object(i))
        return *p;
    QPixmap *p = new QPixmap(QString(":/vues/vue_%1.jpg").arg(i, 2, 10, QChar('0')));
    const QPixmap copie = *p;
    cache->insert(i, p);
    return copie;
}

static QVector<QPixmap> &vuesAdaptees()
{
    static QVector<QPixmap> *v = new QVector<QPixmap>(NB_VUES);   /* jamais libéré */
    return *v;
}
static QSize tailleAdaptee;

static QPixmap chargerAdaptee(int i)
{
    const QPixmap src(QString(":/vues/vue_%1.jpg").arg(i, 2, 10, QChar('0')));
    return src.scaled(tailleAdaptee, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
}

QPixmap vueBouzetteAdaptee(int i, const QSizeF &voulue)
{
    QSize t = voulue.toSize();
    if (t.width() > 720)                                  /* limite la mémoire (~110 Mo) */
        t = QSize(720, qRound(720.0 * voulue.height() / voulue.width()));
    if (t.width() < 8 || t.height() < 8)
        return vueBouzette(i);
    if (tailleAdaptee.isEmpty()
        || std::abs(t.width() - tailleAdaptee.width()) > tailleAdaptee.width() * 0.15) {
        tailleAdaptee = t;
        vuesAdaptees().fill(QPixmap());
    }
    i = ((i % NB_VUES) + NB_VUES) % NB_VUES;
    QPixmap &v = vuesAdaptees()[i];
    if (v.isNull())
        v = chargerAdaptee(i);
    return v;
}

int prechargerVues(int n)
{
    if (tailleAdaptee.isEmpty())
        return NB_VUES;
    int restant = 0;
    for (int i = 0; i < NB_VUES; i++) {
        QPixmap &v = vuesAdaptees()[i];
        if (!v.isNull())
            continue;
        if (n > 0) {
            v = chargerAdaptee(i);
            n--;
        } else {
            restant++;
        }
    }
    return restant;
}

const QPixmap &photoBouzette()
{
    /* Jamais libérée : évite un plantage à la fermeture du programme. */
    static const QPixmap *photo = new QPixmap(vueBouzette(0));
    return *photo;
}

double rapportBouzette()
{
    return CADRE_H / CADRE_L;
}

QPointF projeterSurVue(double x, double y, double z, double lacetDeg, const QSizeF &taille)
{
    const double L = qDegreesToRadians(lacetDeg), T = qDegreesToRadians(TANGAGE);
    /* œil de la caméra et repère de vue (comme le script de rendu) */
    const double ex = DISTANCE * std::cos(T) * std::sin(L);
    const double ey = DISTANCE * std::sin(T);
    const double ez = DISTANCE * std::cos(T) * std::cos(L);
    double zx = ex, zy = ey, zz = ez;
    const double nz = std::sqrt(zx * zx + zy * zy + zz * zz);
    zx /= nz; zy /= nz; zz /= nz;
    double xx = zz, xy = 0.0, xz = -zx;                 /* (0,1,0) ^ z */
    const double nx = std::sqrt(xx * xx + xz * xz);
    xx /= nx; xz /= nx;
    const double yx = zy * xz - zz * xy, yy = zz * xx - zx * xz, yz = zx * xy - zy * xx;
    const double px = x - ex, py = y - ey, pz = z - ez;
    const double vx = px * xx + py * xy + pz * xz;
    const double vy = px * yx + py * yy + pz * yz;
    const double vz = px * zx + py * zy + pz * zz;
    const double t = 1.0 / std::tan(qDegreesToRadians(CHAMP / 2.0));
    const double ndcX = (t / (RENDU_L / RENDU_H)) * vx / (-vz);
    const double ndcY = t * vy / (-vz);
    const double rx = (ndcX * 0.5 + 0.5) * RENDU_L;
    const double ry = (1.0 - (ndcY * 0.5 + 0.5)) * RENDU_H;
    return QPointF((rx - CADRE_X) / CADRE_L * taille.width(),
                   (ry - CADRE_Y) / CADRE_H * taille.height());
}

void dessinerBouzette(QPainter &p, const QRectF &b)
{
    const QPixmap &ph = photoBouzette();
    if (ph.isNull())
        return;
    const double rapport = rapportBouzette();
    double w = b.width(), h = w * rapport;
    if (h > b.height()) {
        h = b.height();
        w = h / rapport;
    }
    const QRectF r(b.center().x() - w / 2.0, b.bottom() - h, w, h);
    p.save();
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.setCompositionMode(QPainter::CompositionMode_Plus);
    p.drawPixmap(r, ph, QRectF(ph.rect()));
    p.restore();
}
