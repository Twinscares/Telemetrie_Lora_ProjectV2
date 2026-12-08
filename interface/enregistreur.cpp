#include "enregistreur.h"

#include <QDateTime>
#include <QDir>
#include <QStandardPaths>
#include <cmath>

QString Enregistreur::dossier()
{
    const QString d = QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                      + "/Bouzette_courses";
    QDir().mkpath(d);
    return d;
}

static QByteArray caseCsv(double v, int decimales)
{
    if (std::isnan(v))
        return QByteArray();
    return QByteArray::number(v, 'f', decimales);
}

void Enregistreur::ajouter(double regime, double vitesse, double puissance,
                           double batterie, double couple)
{
    if (!fichier.isOpen()) {
        const QString nom = QDateTime::currentDateTime().toString("'course_'yyyy-MM-dd_HH'h'mm'.csv'");
        fichier.setFileName(dossier() + "/" + nom);
        if (!fichier.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
            return;
        if (fichier.size() == 0)
            fichier.write("temps_s;heure;regime_trmin;vitesse_kmh;puissance_W;batterie_pct;couple\n");
        debut.start();
        nbLignes = 0;
    }

    QByteArray ligne;
    ligne += QByteArray::number(debut.elapsed() / 1000.0, 'f', 2) + ';';
    ligne += QDateTime::currentDateTime().toString("HH:mm:ss").toUtf8() + ';';
    ligne += caseCsv(regime, 0) + ';';
    ligne += caseCsv(vitesse, 1) + ';';
    ligne += caseCsv(puissance, 0) + ';';
    ligne += caseCsv(batterie, 0) + ';';
    ligne += caseCsv(couple, 0) + '\n';
    fichier.write(ligne);
    fichier.flush();
    nbLignes++;
}

void Enregistreur::arreter()
{
    if (fichier.isOpen())
        fichier.close();
}
