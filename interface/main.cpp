#include "fenetre.h"

#include <QApplication>
#include <QSettings>
#include <cstring>
#include <cstdlib>
#include <QFont>
#include <QFontInfo>

/* Choisit la plus moderne des polices installées. */
static void choisirPolice(QApplication &app)
{
    const char *polices[] = {"Inter", "SF Pro Display", "Roboto", "Ubuntu",
                             "Noto Sans", "Cantarell", "DejaVu Sans"};
    for (const char *nom : polices) {
        QFont f(nom);
        if (QFontInfo(f).family().compare(QString(nom), Qt::CaseInsensitive) == 0) {
            f.setHintingPreference(QFont::PreferNoHinting);
            app.setFont(f);
            return;
        }
    }
}

int main(int argc, char *argv[])
{
    /* Taille de toute l'interface (texte, boutons, dessins) : réglée avec
     * Ctrl + / Ctrl - / Ctrl 0 et gardée d'une fois sur l'autre.
     * Doit être fixée avant la création de QApplication. */
    bool intro = true;
    double zoom;
    {
        QSettings reglages("Bouzette", "Telemetrie");
        zoom = reglages.value("zoom", 1.25).toDouble();
    }
    for (int i = 1; i < argc; i++) {
        if (std::strcmp(argv[i], "--sans-intro") == 0)
            intro = false;
        else if (std::strcmp(argv[i], "--zoom") == 0 && i + 1 < argc)
            zoom = std::atof(argv[++i]);
    }
    if (zoom < 0.5 || zoom > 3.0)
        zoom = 1.25;
    qputenv("QT_SCALE_FACTOR", QByteArray::number(zoom, 'f', 2));

    QApplication app(argc, argv);
    choisirPolice(app);

    Fenetre fenetre(intro);
    fenetre.resize(1280, 800);      /* taille utilisée en sortie du plein écran */
    fenetre.showFullScreen();       /* démarrage directement en plein écran */
    return app.exec();
}
