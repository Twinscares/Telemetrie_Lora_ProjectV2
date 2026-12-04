#include "fenetre.h"

#include <QApplication>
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
    QApplication app(argc, argv);
    choisirPolice(app);

    Fenetre fenetre;
    fenetre.resize(1280, 800);      /* taille utilisée en sortie du plein écran */
    fenetre.showFullScreen();       /* démarrage directement en plein écran */
    return app.exec();
}
