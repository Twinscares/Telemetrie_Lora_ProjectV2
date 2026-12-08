QT       += core gui widgets
CONFIG   += c++17

TARGET = recepteur_gui

SOURCES += \
    main.cpp \
    enregistreur.cpp \
    course.cpp \
    fenetre.cpp \
    jauge.cpp \
    indicateurbatterie.cpp \
    graphique.cpp \
    voyant.cpp \
    silhouette.cpp \
    demarrage.cpp \
    tuile.cpp \
    vehicule3d.cpp \
    explication_lora.cpp \
    lora_rx.c \
    llcc68.c

HEADERS += \
    fenetre.h \
    enregistreur.h \
    course.h \
    jauge.h \
    indicateurbatterie.h \
    graphique.h \
    voyant.h \
    silhouette.h \
    demarrage.h \
    tuile.h \
    vehicule3d.h \
    profil_bouzette.h \
    style.h \
    lora_rx.h \
    llcc68.h

RESOURCES += ressources.qrc

LIBS += -lpthread
