#include "lora_rx.h"
#include "llcc68.h"

static atomic_int arret = 0;

void *lora_ouvrir(const char *port, long baudrate)
{
    return connexion(port, baudrate);
}

void lora_fermer(void *port)
{
    deconnexion((llcc68_port *)port);
}

int lora_recevoir(void *port, char *texte, size_t taille)
{
    size_t lg;
    int r = recevoir_message((llcc68_port *)port, &arret, texte, taille, &lg);
    return r == LLCC68_MESSAGE ? 1 : r;
}

void lora_demander_arret(void)
{
    atomic_store(&arret, 1);
}

void lora_reinitialiser_arret(void)
{
    atomic_store(&arret, 0);
}

const char *lora_erreur(int code)
{
    return llcc68_erreur(code);
}

/* ------------------------------------------------------------------ */
/* Recherche automatique de la carte LoRa                             */
/* ------------------------------------------------------------------ */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static long ms_depuis(const struct timespec *debut)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - debut->tv_sec) * 1000L + (t.tv_nsec - debut->tv_nsec) / 1000000L;
}

int lora_sonder(const char *port, int duree_ms)
{
    struct termios tio;
    struct timespec debut;
    char vu[512];
    size_t nvu = 0;
    long total = 0;
    int fd = open(port, O_RDONLY | O_NOCTTY | O_NONBLOCK);   /* lecture seule : rien n'est envoyé */

    if (fd < 0)
        return -1;
    if (tcgetattr(fd, &tio) == 0) {
        cfmakeraw(&tio);
        tio.c_cflag |= CLOCAL | CREAD;
        tio.c_cflag &= ~(CSTOPB | PARENB);
        cfsetispeed(&tio, B9600);
        cfsetospeed(&tio, B9600);
        tcsetattr(fd, TCSANOW, &tio);
    }
    clock_gettime(CLOCK_MONOTONIC, &debut);
    while (ms_depuis(&debut) < duree_ms && !atomic_load(&arret)) {
        struct pollfd pfd = {fd, POLLIN, 0};
        char octets[128];
        ssize_t r;
        if (poll(&pfd, 1, 100) <= 0)
            continue;
        r = read(fd, octets, sizeof octets);
        if (r <= 0)
            continue;
        total += r;
        for (ssize_t i = 0; i < r; i++) {
            if (nvu == sizeof vu - 1) {          /* garder la fin seulement */
                memmove(vu, vu + 256, nvu - 256);
                nvu -= 256;
            }
            vu[nvu++] = octets[i];
        }
        vu[nvu] = '\0';
        if (strstr(vu, "rssi:") != NULL || strstr(vu, "#DEB#") != NULL || strstr(vu, "#FIN#") != NULL) {
            close(fd);
            return 2;                            /* c'est bien la carte LoRa */
        }
    }
    close(fd);
    return total > 0 ? 1 : 0;
}
