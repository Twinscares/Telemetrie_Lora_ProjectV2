#define _DEFAULT_SOURCE
#include "llcc68.h"

#include <errno.h>
#include <stdio.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

static const uint8_t DEBUT[LLCC68_TAILLE_BLOC] = {'#', 'D', 'E', 'B', '#'};
static const uint8_t FIN[LLCC68_TAILLE_BLOC]   = {'#', 'F', 'I', 'N', '#'};

int llcc68_trace = 0;
int llcc68_delai_ms = LLCC68_DELAI_MS;

#define TIMEOUT_LECTURE_MS  200    /* timeout=0.2       */
#define TIMEOUT_ECRITURE_MS 2000   /* write_timeout=2   */

/* ------------------------------------------------------------------ */
/* Outils                                                             */
/* ------------------------------------------------------------------ */

static int est_espace(uint8_t c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' ||
           c == '\f' || c == '\v';
}

static uint8_t minuscule(uint8_t c)
{
    return (c >= 'A' && c <= 'Z') ? (uint8_t)(c - 'A' + 'a') : c;
}

/* Comparaison insensible à la casse (ASCII). */
static int commence_par(const uint8_t *p, size_t n, const char *mot)
{
    size_t i, lg = strlen(mot);
    if (n < lg)
        return 0;
    for (i = 0; i < lg; i++)
        if (minuscule(p[i]) != minuscule((uint8_t)mot[i]))
            return 0;
    return 1;
}

static int est_marqueur(const uint8_t *bloc, size_t lg, const uint8_t *m)
{
    return lg == LLCC68_TAILLE_BLOC && memcmp(bloc, m, LLCC68_TAILLE_BLOC) == 0;
}

/* Validation UTF-8 stricte (comme decode("utf-8", "strict")). */
static int utf8_valide(const uint8_t *s, size_t n)
{
    size_t i = 0;
    while (i < n) {
        uint8_t c = s[i];
        size_t suite, j;
        uint32_t cp;

        if (c < 0x80) {
            i++;
            continue;
        } else if (c >= 0xC2 && c <= 0xDF) {
            suite = 1; cp = c & 0x1F;
        } else if (c >= 0xE0 && c <= 0xEF) {
            suite = 2; cp = c & 0x0F;
        } else if (c >= 0xF0 && c <= 0xF4) {
            suite = 3; cp = c & 0x07;
        } else {
            return 0;
        }
        if (n - i <= suite)                       /* séquence tronquée */
            return 0;
        for (j = 1; j <= suite; j++) {
            if ((s[i + j] & 0xC0) != 0x80)
                return 0;
            cp = (cp << 6) | (s[i + j] & 0x3F);
        }
        if ((suite == 2 && cp < 0x800) || (suite == 3 && cp < 0x10000) ||
            cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return 0;
        i += suite + 1;
    }
    return 1;
}

static long ms_depuis(const struct timespec *debut)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (t.tv_sec - debut->tv_sec) * 1000L +
           (t.tv_nsec - debut->tv_nsec) / 1000000L;
}

static void dormir_ms(long ms)
{
    struct timespec t = {ms / 1000, (ms % 1000) * 1000000L};
    while (nanosleep(&t, &t) != 0 && errno == EINTR)
        ;
}

static speed_t vitesse(long baud)
{
    switch (baud) {
    case 1200:   return B1200;
    case 2400:   return B2400;
    case 4800:   return B4800;
    case 9600:   return B9600;
    case 19200:  return B19200;
    case 38400:  return B38400;
    case 57600:  return B57600;
    case 115200: return B115200;
#ifdef B230400
    case 230400: return B230400;
#endif
#ifdef B460800
    case 460800: return B460800;
#endif
#ifdef B921600
    case 921600: return B921600;
#endif
    default:     return B0;
    }
}

/* ------------------------------------------------------------------ */
/* connexion / deconnexion                                            */
/* ------------------------------------------------------------------ */

llcc68_port *connexion(const char *port, long baudrate)
{
    struct termios tio;
    speed_t v = vitesse(baudrate);
    llcc68_port *ser;
    int e;

    if (port == NULL || v == B0) {
        errno = EINVAL;
        return NULL;
    }
    ser = calloc(1, sizeof *ser);
    if (ser == NULL)
        return NULL;

    ser->fd = open(port, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (ser->fd < 0)
        goto echec;
    if (tcgetattr(ser->fd, &tio) != 0)
        goto echec;
    cfmakeraw(&tio);                        /* binaire, sans écho */
    tio.c_cflag |= CLOCAL | CREAD;
    tio.c_cflag &= ~(CSTOPB | PARENB);     /* 8N1 */
#ifdef CRTSCTS
    tio.c_cflag &= ~CRTSCTS;               /* pas de contrôle de flux */
#endif
    tio.c_iflag &= ~(IXON | IXOFF | IXANY);
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    cfsetispeed(&tio, v);
    cfsetospeed(&tio, v);
    if (tcsetattr(ser->fd, TCSANOW, &tio) != 0)
        goto echec;
    if ((e = pthread_mutex_init(&ser->verrou_tx, NULL)) != 0) {
        errno = e;
        goto echec;
    }
    return ser;

echec:
    e = errno;
    if (ser->fd >= 0)
        close(ser->fd);
    free(ser);
    errno = e;
    return NULL;
}

void deconnexion(llcc68_port *ser)
{
    if (ser == NULL)
        return;
    close(ser->fd);
    pthread_mutex_destroy(&ser->verrou_tx);
    free(ser);
}

/* ------------------------------------------------------------------ */
/* Émission                                                           */
/* ------------------------------------------------------------------ */

/* Écrit tout, en 2 s au plus. */
static int ecrire_tout(int fd, const uint8_t *d, size_t n)
{
    struct timespec debut;
    clock_gettime(CLOCK_MONOTONIC, &debut);

    while (n > 0) {
        ssize_t w = write(fd, d, n);
        long reste;
        struct pollfd pfd;

        if (w > 0) {
            d += w;
            n -= (size_t)w;
            continue;
        }
        if (w < 0 && errno != EAGAIN && errno != EINTR)
            return LLCC68_ERR_SERIE;
        reste = TIMEOUT_ECRITURE_MS - ms_depuis(&debut);
        if (reste <= 0)
            return LLCC68_ERR_TIMEOUT_ECRITURE;
        pfd.fd = fd;
        pfd.events = POLLOUT;
        if (poll(&pfd, 1, (int)reste) < 0 && errno != EINTR)
            return LLCC68_ERR_SERIE;
    }
    return LLCC68_OK;
}

/* Envoie trame + "\r\n", attend la fin d'émission puis DELAI. */
static int envoyer_trame(llcc68_port *ser, const uint8_t *trame, size_t n)
{
    uint8_t buf[LLCC68_TAILLE_BLOC + 2];
    int code;

    memcpy(buf, trame, n);
    buf[n] = '\r';
    buf[n + 1] = '\n';
    code = ecrire_tout(ser->fd, buf, n + 2);
    if (code != LLCC68_OK)
        return code;
    while (tcdrain(ser->fd) != 0) {          /* ser.flush() */
        if (errno != EINTR)
            return LLCC68_ERR_SERIE;
    }
    /* Également après #FIN#, avant un nouvel envoi ou la fermeture. */
    dormir_ms(llcc68_delai_ms);
    return LLCC68_OK;
}

int envoyer_message(llcc68_port *ser, const char *message)
{
    const uint8_t *donnees = (const uint8_t *)message;
    size_t n, i;
    int code;

    if (ser == NULL || message == NULL)
        return LLCC68_ERR_PARAM;
    n = strlen(message);
    if (!utf8_valide(donnees, n))
        return LLCC68_ERR_UTF8;

    /* Le protocole historique ne dispose pas d'échappement. */
    for (i = 0; i < n; i += LLCC68_TAILLE_BLOC) {
        size_t lg = n - i < LLCC68_TAILLE_BLOC ? n - i : LLCC68_TAILLE_BLOC;
        if (est_marqueur(donnees + i, lg, DEBUT) ||
            est_marqueur(donnees + i, lg, FIN))
            return LLCC68_ERR_MARQUEUR;
    }

    pthread_mutex_lock(&ser->verrou_tx);
    code = envoyer_trame(ser, DEBUT, LLCC68_TAILLE_BLOC);
    for (i = 0; code == LLCC68_OK && i < n; i += LLCC68_TAILLE_BLOC) {
        size_t lg = n - i < LLCC68_TAILLE_BLOC ? n - i : LLCC68_TAILLE_BLOC;
        code = envoyer_trame(ser, donnees + i, lg);
    }
    if (code == LLCC68_OK)
        code = envoyer_trame(ser, FIN, LLCC68_TAILLE_BLOC);
    pthread_mutex_unlock(&ser->verrou_tx);
    return code;
}

/* ------------------------------------------------------------------ */
/* Réception                                                          */
/* ------------------------------------------------------------------ */

int extraire_message(const uint8_t *ligne, size_t n,
                     const uint8_t **payload, size_t *lg)
{
    size_t i = 0, k, debut;

    if (n > 0 && ligne[n - 1] == '\n')
        n--;
    if (n > 0 && ligne[n - 1] == '\r')
        n--;

    while (i < n && est_espace(ligne[i]))
        i++;

    /* Préfixe optionnel « RX : » ou « STM32 : ». */
    k = i;
    if (commence_par(ligne + k, n - k, "STM32"))
        k += 5;
    else if (commence_par(ligne + k, n - k, "RX"))
        k += 2;
    if (k != i) {
        while (k < n && est_espace(ligne[k]))
            k++;
        if (k >= n || ligne[k] != ':')
            return 0;
        k++;
        while (k < n && est_espace(ligne[k]))
            k++;
        i = k;
    }

    /* numéro: */
    debut = i;
    while (i < n && ligne[i] >= '0' && ligne[i] <= '9')
        i++;
    if (i == debut || i >= n || ligne[i] != ':')
        return 0;
    i++;

    /* Retire un seul espace séparateur avant « rssi: » :
     * les autres appartiennent au texte. */
    for (k = i; k + 6 <= n; k++) {
        if (ligne[k] == ' ' && commence_par(ligne + k + 1, n - k - 1, "rssi:")) {
            n = k;
            break;
        }
    }

    *payload = ligne + i;
    *lg = n - i;
    return 1;
}

/* 1 = octet lu, 0 = délai de 0,2 s écoulé, -1 = erreur série. */
static int lire_octet(llcc68_port *ser, uint8_t *o)
{
    if (ser->pos == ser->nb) {
        struct pollfd pfd;
        ssize_t r;
        int p;

        pfd.fd = ser->fd;
        pfd.events = POLLIN;
        pfd.revents = 0;
        p = poll(&pfd, 1, TIMEOUT_LECTURE_MS);
        if (p < 0)
            return errno == EINTR ? 0 : -1;
        if (p == 0)
            return 0;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
            errno = EIO;
            return -1;
        }
        r = read(ser->fd, ser->tampon, sizeof ser->tampon);
        if (r < 0)
            return (errno == EINTR || errno == EAGAIN) ? 0 : -1;
        if (r == 0) {          /* prêt mais vide : périphérique disparu */
            errno = EIO;
            return -1;
        }
        ser->pos = 0;
        ser->nb = (size_t)r;
    }
    *o = ser->tampon[ser->pos++];
    return 1;
}

int recevoir_message(llcc68_port *ser, const atomic_int *arret,
                     char *texte, size_t taille, size_t *lg)
{
    size_t max_octets, max_ligne, lg_ligne = 0, lg_msg = 0;
    uint8_t *ligne;
    int en_cours = 0;
    int code = 0;
    int e;

    if (ser == NULL || texte == NULL || taille < 1)
        return LLCC68_ERR_PARAM;
    max_octets = taille - 1;
    max_ligne = max_octets + 1024;
    ligne = malloc(max_ligne);
    if (ligne == NULL)
        return LLCC68_ERR_MEMOIRE;

    while (arret == NULL || !atomic_load(arret)) {
        const uint8_t *bloc;
        size_t lb;
        uint8_t o;
        int r = lire_octet(ser, &o);

        if (r < 0) {
            code = LLCC68_ERR_SERIE;
            break;
        }
        if (r == 0)
            continue;
        if (lg_ligne >= max_ligne) {
            code = LLCC68_ERR_LIGNE_TROP_LONGUE;
            break;
        }
        ligne[lg_ligne++] = o;
        if (o != '\n')
            continue;              /* ligne pas encore complète */

        if (llcc68_trace) {
            fprintf(stderr, "[ligne reçue] %.*s\n", (int)(lg_ligne > 2 ?
                    lg_ligne - (ligne[lg_ligne - 2] == '\r' ? 2 : 1) : lg_ligne - 1),
                    (const char *)ligne);
        }
        r = extraire_message(ligne, lg_ligne, &bloc, &lb);
        lg_ligne = 0;
        if (!r)
            continue;

        if (est_marqueur(bloc, lb, DEBUT)) {
            lg_msg = 0;            /* un nouveau DEB abandonne l'ancien */
            en_cours = 1;
        } else if (est_marqueur(bloc, lb, FIN)) {
            if (en_cours) {
                texte[lg_msg] = '\0';
                code = utf8_valide((uint8_t *)texte, lg_msg)
                           ? LLCC68_MESSAGE : LLCC68_ERR_UTF8;
                break;
            }
        } else if (en_cours) {
            if (lg_msg + lb > max_octets) {
                code = LLCC68_ERR_MESSAGE_TROP_LONG;
                break;
            }
            memcpy(texte + lg_msg, bloc, lb);
            lg_msg += lb;
        }
    }

    e = errno;
    free(ligne);
    errno = e;
    if (code == LLCC68_MESSAGE && lg != NULL)
        *lg = lg_msg;
    return code;
}

const char *llcc68_erreur(int code)
{
    switch (code) {
    case LLCC68_OK:                    return "Succès";
    case LLCC68_MESSAGE:               return "Message reçu";
    case LLCC68_ERR_SERIE:             return strerror(errno);
    case LLCC68_ERR_TIMEOUT_ECRITURE:  return "Écriture série incomplète";
    case LLCC68_ERR_MARQUEUR:          return "Un bloc du texte est identique à un marqueur réservé";
    case LLCC68_ERR_LIGNE_TROP_LONGUE: return "Ligne STM32 trop longue ou sans fin de ligne";
    case LLCC68_ERR_MESSAGE_TROP_LONG: return "Message reçu trop long ou #FIN# absent";
    case LLCC68_ERR_UTF8:              return "Texte non valide en UTF-8";
    case LLCC68_ERR_PARAM:             return "Paramètre invalide";
    case LLCC68_ERR_MEMOIRE:           return "Mémoire insuffisante";
    default:                           return "Erreur inconnue";
    }
}
