/* Émetteur : lit les vraies valeurs du véhicule avec l'adaptateur
 * Waveshare USB-CAN-A (/dev/ttyUSB0) et les envoie par LoRa (/dev/ttyUSB1).
 *
 *   gcc -O2 -o emetteur emetteur.c llcc68.c -pthread
 *   sudo ./emetteur
 *
 * Les ports sont trouvés automatiquement (les numéros ttyUSB changent
 * quand on rebranche ou redémarre) : l'adaptateur CAN est celui d'où
 * arrivent des trames CAN, la carte LoRa est l'autre port série.
 *
 * Options :
 *   --port /dev/ttyUSB1      forcer le port de la carte LoRa
 *   --can  /dev/ttyUSB0      forcer le port de l'adaptateur USB-CAN-A
 *   --can-debit auto         débit du bus CAN : auto (par défaut), 500000,
 *                            250000, 125000, 1000000...
 *   --can  can0              lire le bus CAN par l'interface Linux can0
 *                            (module CAN sur la Raspberry). Choisi tout
 *                            seul si can0 existe et qu'aucun --can n'est
 *                            donné ; le débit est alors celui réglé par
 *                            « ip link » (--can-debit est ignoré).
 *   --trames                 affiche chaque trame CAN reçue (diagnostic)
 *   --ecoute-seule           ne jamais accuser réception (mode silent)
 *
 * L'adaptateur USB-CAN-A ne crée pas d'interface can0 : il communique en
 * série à 2 Mbit/s avec son propre format (doc Waveshare, protocole
 * « variable length ») :
 *   0xAA | type | ID (2 octets, ou 4 si étendu, poids faible d'abord) |
 *   données (0 à 8 octets) | 0x55
 *   type = 0xC0 | bit5 étendu | bit4 trame RTR | bits 0-3 longueur
 * Le débit est cherché en mode écoute seule (aucun risque pour le bus),
 * puis l'adaptateur passe en mode normal : il accuse réception des trames
 * (ACK) comme un nœud CAN ordinaire, comme le faisait le programme Qt.
 * Sans ACK, un nœud CANopen renvoie la même trame en boucle.
 * Option --ecoute-seule pour rester en mode écoute seule.
 *
 * Message LoRa envoyé : les 4 valeurs dans un seul message court,
 * envoyé en continu (lettre = valeur) :
 *   R1530;B99;C612;P122
 *   R = régime moteur (tr/min), B = batterie (%), C = couple, P = puissance (W)
 *   (la vitesse en km/h sera ajoutée plus tard)
 *
 * Contenu réel des trames du Sevcon (lu avec lire_pdo) :
 *   0x382 : Ud, Uq, modulation de tension, inductance  (pas de vitesse !)
 *   0x233 : diagnostic moteur (pas la batterie)
 *   0x209 : 5100h.3 tension condensateurs (V/16), 5100h.4 température
 *           radiateur, 5100h.2 courant batterie (A/16), 2020h.5 couple max
 * Le régime moteur n'est dans aucune trame : il est demandé au Sevcon
 * (lecture SDO de l'objet 606Ch « Velocity actual value », en tr/min)
 * 10 fois par seconde. Lecture seule, rien n'est modifié.
 *
 * Ancien décodage du programme Qt (gardé pour le couple) :
 *   0x382 (Variateur)     : régime moteur (tr/min) = octet3 << 8 | octet2 (signé)
 *                           octets 4-5 : ancienne « vitesse » du Qt (affichée au bilan)
 *   0x172 (CapteurCouple) : couple  = octet1 << 8 | octet0
 *   0x233 (Batterie)      : tension = -((o1 << 8 | o0) - 32212) * 0.001
 *                           courant = -((o5 << 8 | o4) - 1099)  * 0.1
 *                           puissance = tension * courant
 *                           charge = (5000 - énergie consommée) * 100 / 5000
 */
#define _DEFAULT_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <linux/can.h>
#include <linux/can/raw.h>

#include "llcc68.h"

#define CAPACITE_WH    5000.0  /* Batterie(this, 5000) dans le programme Qt */
#define U_FACTOR       0.001
#define I_FACTOR       0.1
#define PAUSE_MS       0       /* pause après chaque message radio (0 = en continu) */
#define BILAN_CAN_S    5       /* bilan CAN toutes les 5 secondes */

static atomic_int arret = 0;
static int can_linux = 0;      /* 1 = interface can0 (SocketCAN), 0 = adaptateur USB */
static int afficher_trames = 0;

/* Valeurs du véhicule, partagées entre la lecture CAN et l'envoi radio. */
static pthread_mutex_t verrou = PTHREAD_MUTEX_INITIALIZER;
static int    vitesse = 0;      /* octets 4-5 de 0x382 (ancienne valeur) */
static int    regime = 0;       /* tr/min moteur, demandé au Sevcon (SDO) */
static double tension_batt = 0.0, courant_batt = 0.0;   /* trame 0x209 */
static unsigned long nb_209 = 0, nb_sdo = 0;

/* Lecture du régime par SDO : objets essayés dans l'ordre */
static const struct { uint16_t index; uint8_t sous; const char *nom; } SOURCES_REGIME[] = {
    {0x606C, 0, "606Ch (Velocity actual value)"},
    {0x2020, 4, "2020h.4 (Velocity actual value - left motor)"},
    {0x2010, 1, "2010h.1 (Motor Speed)"},
};
#define NB_SOURCES (int)(sizeof SOURCES_REGIME / sizeof SOURCES_REGIME[0])
static int source_regime = 0;       /* source dont vient le régime envoyé */
static int prochaine_source = 0;    /* objet à demander au prochain tour */
static int valeur_source[NB_SOURCES];          /* dernière valeur lue par objet */
static unsigned long rep_source[NB_SOURCES];   /* réponses reçues (bilan 5 s) */
static int refus_source[NB_SOURCES];           /* 1 = objet refusé par le Sevcon */
static int noeud_sevcon = 1;        /* n° CANopen (trame de vie 0x700 + n) */
static int    couple = 0;
static double puissance = 0.0;
static double energie_wh = 0.0;

/* Compteurs pour le diagnostic */
static unsigned long nb_octets = 0, nb_trames = 0;
static unsigned long nb_382 = 0, nb_172 = 0, nb_233 = 0;

static void sur_signal(int sig)
{
    (void)sig;
    atomic_store(&arret, 1);
}

static double maintenant_s(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec * 1e-9;
}

/* ------------------------------------------------------------------ */
/* Décodage d'une trame CAN (comme traiterTrame() dans le Qt)         */
/* ------------------------------------------------------------------ */

/* Identifiants vus depuis le dernier bilan (pour le diagnostic) */
#define MAX_IDS 128
struct id_vu {
    uint32_t id;
    unsigned long nb;
    int dlc;
    uint8_t data[8];
};
static struct id_vu ids_vus[MAX_IDS];
static int nb_ids = 0;

static void noter_id(uint32_t id, int dlc, const uint8_t *d)
{
    int i;
    for (i = 0; i < nb_ids && ids_vus[i].id != id; i++)
        ;
    if (i == nb_ids) {
        if (nb_ids == MAX_IDS)
            return;
        nb_ids++;
        ids_vus[i].id = id;
        ids_vus[i].nb = 0;
    }
    ids_vus[i].nb++;
    ids_vus[i].dlc = dlc;
    memcpy(ids_vus[i].data, d, (size_t)dlc);
}

static void traiter_trame(uint32_t id, int dlc, const uint8_t *d)
{

    if (afficher_trames) {
        int i;
        printf("[trame] ID %03X [%d]", (unsigned)id, dlc);
        for (i = 0; i < dlc; i++)
            printf(" %02X", d[i]);
        printf("\n");
        fflush(stdout);
    }

    pthread_mutex_lock(&verrou);
    nb_trames++;
    noter_id(id, dlc, d);

    if (id == 0x382 && dlc >= 6) {                    /* Variateur */
        vitesse = (d[5] << 8) | d[4];                 /* en fait : modulation (%) */
        nb_382++;

    } else if (id == 0x209 && dlc >= 5) {             /* Batterie (Sevcon 5100h) */
        double ts = maintenant_s();
        static double ts_209 = 0.0;
        tension_batt = ((d[1] << 8) | d[0]) / 16.0;                 /* V */
        courant_batt = (int16_t)((d[4] << 8) | d[3]) / 16.0;        /* A */
        puissance = tension_batt * courant_batt;
        if (ts_209 != 0.0)                                         /* Wh */
            energie_wh += puissance * (ts - ts_209) / 3600.0;
        ts_209 = ts;
        nb_209++;


    } else if (id == (uint32_t)(0x580 + noeud_sevcon) && dlc == 8) {  /* réponse SDO */
        const int idx = d[1] | (d[2] << 8);
        int i, k, v;
        /* Les trois objets « régime » sont demandés à tour de rôle :
         * on range chaque réponse dans la case de son objet. */
        for (i = 0; i < NB_SOURCES; i++) {
            if (idx != SOURCES_REGIME[i].index || d[3] != SOURCES_REGIME[i].sous)
                continue;
            if (d[0] == 0x80) {                       /* objet refusé */
                refus_source[i] = 1;
                break;
            }
            if ((d[0] & 0x0C) == 0x0C)                /* 1 octet */
                v = (int8_t)d[4];
            else if ((d[0] & 0x0C) == 0x08)           /* 2 octets */
                v = (int16_t)((d[5] << 8) | d[4]);
            else                                      /* 4 octets */
                v = (int32_t)((uint32_t)d[4] | ((uint32_t)d[5] << 8)
                              | ((uint32_t)d[6] << 16) | ((uint32_t)d[7] << 24));
            valeur_source[i] = v;
            rep_source[i]++;
            nb_sdo++;
            /* Régime envoyé = premier objet (dans l'ordre de la liste)
             * qui donne une valeur non nulle : si 606Ch reste à 0 alors
             * que la roue tourne, on prend 2020h.4 ou 2010h.1. */
            regime = 0;
            source_regime = 0;
            for (k = 0; k < NB_SOURCES; k++) {
                if (!refus_source[k] && valeur_source[k] != 0) {
                    regime = valeur_source[k] < 0 ? -valeur_source[k] : valeur_source[k];
                    source_regime = k;
                    break;
                }
            }
            break;
        }

    } else if (id == 0x172 && dlc >= 2) {             /* Capteur de couple */
        couple = (d[1] << 8) | d[0];
        nb_172++;

    } else if (id == 0x233) {                         /* diagnostic moteur */
        nb_233++;
    }

    pthread_mutex_unlock(&verrou);
}

/* ------------------------------------------------------------------ */
/* Adaptateur Waveshare USB-CAN-A                                     */
/* ------------------------------------------------------------------ */

static uint8_t tampon_can[512];
static size_t  nb_tampon = 0;

static void retirer(size_t n)
{
    memmove(tampon_can, tampon_can + n, nb_tampon - n);
    nb_tampon -= n;
}

/* Découpe les octets reçus de l'adaptateur en trames CAN. */
static void analyser_octets(const uint8_t *octets, size_t n)
{
    size_t i;

    for (i = 0; i < n; i++) {
        if (nb_tampon == sizeof tampon_can)
            nb_tampon = 0;                     /* données incohérentes */
        tampon_can[nb_tampon++] = octets[i];
    }

    for (;;) {
        uint8_t type;
        size_t lg_id, total;
        int dlc;
        uint32_t id;

        /* Se caler sur l'en-tête 0xAA */
        while (nb_tampon > 0 && tampon_can[0] != 0xAA)
            retirer(1);
        if (nb_tampon < 2)
            return;

        type = tampon_can[1];
        if (type == 0x55) {                    /* réponse de 20 octets */
            if (nb_tampon < 20)
                return;
            retirer(20);
            continue;
        }
        if ((type & 0xC0) != 0xC0 || (type & 0x0F) > 8) {
            retirer(1);                        /* pas un en-tête valide */
            continue;
        }

        dlc = type & 0x0F;
        lg_id = (type & 0x20) ? 4 : 2;         /* étendu : 4 octets d'ID */
        total = 2 + lg_id + (size_t)dlc + 1;
        if (nb_tampon < total)
            return;                            /* trame pas encore complète */
        if (tampon_can[total - 1] != 0x55) {
            retirer(1);
            continue;
        }

        id = tampon_can[2] | (tampon_can[3] << 8);
        if (lg_id == 4)
            id |= ((uint32_t)tampon_can[4] << 16) | ((uint32_t)tampon_can[5] << 24);

        if (!(type & 0x10))                    /* trame de données */
            traiter_trame(id, dlc, tampon_can + 2 + lg_id);
        retirer(total);
    }
}

static int ouvrir_adaptateur(const char *port)
{
    struct termios tio;
    int fd = open(port, O_RDWR | O_NOCTTY | O_NONBLOCK);

    if (fd < 0) {
        fprintf(stderr, "Erreur adaptateur CAN (%s) : %s\n", port, strerror(errno));
        return -1;
    }
    if (tcgetattr(fd, &tio) != 0) {
        fprintf(stderr, "Erreur adaptateur CAN : tcgetattr : %s\n", strerror(errno));
        close(fd);
        return -1;
    }
    cfmakeraw(&tio);                           /* 8 bits, 1 stop, sans parité */
    tio.c_cflag |= CLOCAL | CREAD;
    tio.c_cflag &= ~(CSTOPB | PARENB);
#ifdef CRTSCTS
    tio.c_cflag &= ~CRTSCTS;
#endif
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    cfsetispeed(&tio, B2000000);               /* 2 Mbit/s (doc Waveshare) */
    cfsetospeed(&tio, B2000000);
    if (tcsetattr(fd, TCSANOW, &tio) != 0) {
        fprintf(stderr, "Erreur adaptateur CAN : tcsetattr : %s\n", strerror(errno));
        close(fd);
        return -1;
    }
    tcflush(fd, TCIOFLUSH);
    return fd;
}

/* Code du débit CAN pour l'adaptateur (0 si non supporté). */
static int code_debit(long debit)
{
    switch (debit) {
    case 1000000: return 0x01;
    case 800000:  return 0x02;
    case 500000:  return 0x03;
    case 400000:  return 0x04;
    case 250000:  return 0x05;
    case 200000:  return 0x06;
    case 125000:  return 0x07;
    case 100000:  return 0x08;
    case 50000:   return 0x09;
    case 20000:   return 0x0A;
    case 10000:   return 0x0B;
    case 5000:    return 0x0C;
    default:      return 0;
    }
}

#define MODE_NORMAL  0x00   /* accuse réception des trames (ACK) */
#define MODE_SILENT  0x02   /* écoute seule */

/* Envoie la commande de configuration (20 octets) à l'adaptateur :
 * protocole « variable length », débit, tout accepter, mode choisi. */
static int configurer_adaptateur(int fd, long debit, int mode)
{
    uint8_t cmd[20];
    int somme = 0, i;

    memset(cmd, 0, sizeof cmd);
    cmd[0] = 0xAA;
    cmd[1] = 0x55;
    cmd[2] = 0x12;                  /* configuration, protocole variable */
    cmd[3] = (uint8_t)code_debit(debit);
    cmd[4] = 0x01;                  /* trames standard */
    /* cmd[5..8] filtre = 0, cmd[9..12] masque = 0 : tout accepter */
    cmd[13] = (uint8_t)mode;        /* normal ou écoute seule */
    cmd[14] = 0x01;
    for (i = 2; i < 19; i++)
        somme += cmd[i];
    cmd[19] = (uint8_t)(somme & 0xFF);

    if (write(fd, cmd, sizeof cmd) != (ssize_t)sizeof cmd)
        return -1;
    tcdrain(fd);
    usleep(100000);
    tcflush(fd, TCIFLUSH);
    nb_tampon = 0;
    return 0;
}

/* Envoie une trame CAN standard par l'adaptateur. */
static void envoyer_trame_can(int fd, uint16_t id, const uint8_t *d, int dlc)
{
    uint8_t t[16];
    if (can_linux) {                           /* interface can0 */
        struct can_frame f;
        memset(&f, 0, sizeof f);
        f.can_id = id;
        f.can_dlc = (uint8_t)dlc;
        memcpy(f.data, d, (size_t)dlc);
        if (write(fd, &f, sizeof f) != (ssize_t)sizeof f) {
            /* rien : nouvel essai au prochain tour */
        }
        return;
    }
    int n = 0, i;
    t[n++] = 0xAA;
    t[n++] = (uint8_t)(0xC0 | dlc);
    t[n++] = id & 0xFF;
    t[n++] = (uint8_t)(id >> 8);
    for (i = 0; i < dlc; i++)
        t[n++] = d[i];
    t[n++] = 0x55;
    if (write(fd, t, (size_t)n) != n) {
        /* rien : nouvel essai au prochain tour */
    }
}

/* Demande le régime au Sevcon (lecture SDO, sans rien modifier). */
static void demander_regime(int fd)
{
    uint8_t d[8] = {0x40, 0, 0, 0, 0, 0, 0, 0};
    int noeud;

    pthread_mutex_lock(&verrou);
    {   /* objet suivant de la liste, en sautant ceux refusés */
        int essais = 0;
        while (refus_source[prochaine_source] && essais++ < NB_SOURCES)
            prochaine_source = (prochaine_source + 1) % NB_SOURCES;
        d[1] = SOURCES_REGIME[prochaine_source].index & 0xFF;
        d[2] = (uint8_t)(SOURCES_REGIME[prochaine_source].index >> 8);
        d[3] = SOURCES_REGIME[prochaine_source].sous;
        prochaine_source = (prochaine_source + 1) % NB_SOURCES;
    }
    noeud = noeud_sevcon;
    pthread_mutex_unlock(&verrou);
    envoyer_trame_can(fd, (uint16_t)(0x600 + noeud), d, 8);
}

/* Lit l'adaptateur pendant au plus attente_ms ; retourne -1 si erreur. */
static int lire_adaptateur(int fd, int attente_ms)
{
    struct pollfd pfd = {fd, POLLIN, 0};
    uint8_t octets[256];
    ssize_t r;
    int p = poll(&pfd, 1, attente_ms);

    if (p < 0)
        return errno == EINTR ? 0 : -1;
    if (p == 0)
        return 0;
    if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) {
        errno = EIO;
        return -1;
    }
    if (can_linux) {                           /* interface can0 : une trame */
        struct can_frame f;
        r = read(fd, &f, sizeof f);
        if (r < 0)
            return (errno == EAGAIN || errno == EINTR) ? 0 : -1;
        if (r != (ssize_t)sizeof f)
            return 0;
        pthread_mutex_lock(&verrou);
        nb_octets += (unsigned long)r;
        pthread_mutex_unlock(&verrou);
        if (!(f.can_id & (CAN_RTR_FLAG | CAN_ERR_FLAG)) && f.can_dlc <= 8)
            traiter_trame(f.can_id & (f.can_id & CAN_EFF_FLAG ? CAN_EFF_MASK : CAN_SFF_MASK),
                          f.can_dlc, f.data);
        return 0;
    }
    r = read(fd, octets, sizeof octets);
    if (r < 0)
        return (errno == EAGAIN || errno == EINTR) ? 0 : -1;
    if (r == 0) {
        errno = EIO;                           /* adaptateur débranché */
        return -1;
    }
    pthread_mutex_lock(&verrou);
    nb_octets += (unsigned long)r;
    pthread_mutex_unlock(&verrou);
    analyser_octets(octets, (size_t)r);
    return 0;
}

/* Essaie les débits courants et garde le premier où des trames arrivent. */
static long detecter_debit(int fd)
{
    static const long debits[] = {500000, 250000, 125000, 1000000,
                                  800000, 400000, 200000, 100000, 50000};
    size_t i;

    printf("Recherche du débit CAN (contact du véhicule mis ?)...\n");
    fflush(stdout);
    while (!atomic_load(&arret)) {
        for (i = 0; i < sizeof debits / sizeof debits[0] && !atomic_load(&arret); i++) {
            double fin;
            unsigned long trouvees;

            if (configurer_adaptateur(fd, debits[i], MODE_SILENT) != 0)
                return -1;
            pthread_mutex_lock(&verrou);
            nb_trames = 0;
            nb_ids = 0;
            pthread_mutex_unlock(&verrou);

            fin = maintenant_s() + 1.5;
            while (maintenant_s() < fin && !atomic_load(&arret))
                if (lire_adaptateur(fd, 100) != 0)
                    return -1;

            pthread_mutex_lock(&verrou);
            trouvees = nb_trames;
            pthread_mutex_unlock(&verrou);

            printf("  %7ld bit/s : %lu trame(s)\n", debits[i], trouvees);
            fflush(stdout);
            if (trouvees >= 2)
                return debits[i];
        }
        printf("Aucune trame à aucun débit : véhicule sous contact ? "
               "CAN_H / CAN_L bien branchés ? Nouvel essai...\n");
        fflush(stdout);
    }
    return 0;
}

/* Tri du plus fréquent au moins fréquent */
static int par_nombre(const void *a, const void *b)
{
    unsigned long na = ((const struct id_vu *)a)->nb;
    unsigned long nb = ((const struct id_vu *)b)->nb;
    return (na < nb) - (na > nb);
}

static void bilan_can(void)
{
    unsigned long o, t, a, b, c;
    int i, j, n;

    pthread_mutex_lock(&verrou);
    o = nb_octets; t = nb_trames; a = nb_382; b = nb_172; c = nb_233;

    if (o == 0)
        printf("[CAN] L'adaptateur n'envoie rien depuis %d s : véhicule sous "
               "contact ? CAN_H / CAN_L branchés ?\n", BILAN_CAN_S);
    else if (t == 0)
        printf("[CAN] %lu octets reçus mais aucune trame valide : mauvais débit "
               "CAN ? (essayez --can-debit auto)\n", o);
    else
        printf("[CAN] %lu trames reçues en %d s (0x382 : %lu, "
               "couple 0x172 : %lu, batterie 0x233 : %lu)\n"
               "      régime envoyé = %d tr/min (%lu réponses du Sevcon, objet %s)\n"
               "      batterie 0x209 : %.1f V  %.1f A  => %.0f W (%lu trames)\n",
               t, BILAN_CAN_S, a, b, c, regime, nb_sdo, SOURCES_REGIME[source_regime].nom,
               tension_batt, courant_batt, puissance, nb_209);
    for (i = 0; i < NB_SOURCES; i++) {         /* détail des 3 objets régime */
        if (refus_source[i])
            printf("      %-48s : refusé par le Sevcon\n", SOURCES_REGIME[i].nom);
        else
            printf("      %-48s : %6d  (%lu réponses)\n", SOURCES_REGIME[i].nom,
                   valeur_source[i], rep_source[i]);
        rep_source[i] = 0;
    }
    nb_sdo = 0;
    nb_209 = 0;

    /* Si des trames arrivent mais pas celles attendues, montrer les
     * identifiants réellement présents sur le bus. */
    if (t > 0 && (a == 0 || b == 0 || c == 0)) {
        qsort(ids_vus, (size_t)nb_ids, sizeof ids_vus[0], par_nombre);
        n = nb_ids < 15 ? nb_ids : 15;
        printf("[CAN] %d identifiant(s) différent(s) vu(s), les plus fréquents :\n",
               nb_ids);
        for (i = 0; i < n; i++) {
            printf("      ID %03X : %6lu trames  [%d]", (unsigned)ids_vus[i].id,
                   ids_vus[i].nb, ids_vus[i].dlc);
            for (j = 0; j < ids_vus[i].dlc; j++)
                printf(" %02X", ids_vus[i].data[j]);
            printf("\n");
        }
    }

    nb_octets = nb_trames = nb_382 = nb_172 = nb_233 = 0;
    nb_ids = 0;
    pthread_mutex_unlock(&verrou);
    fflush(stdout);
}

/* ------------------------------------------------------------------ */
/* Envoi radio                                                        */
/* ------------------------------------------------------------------ */

static void pause_ms(int ms)
{
    int i;
    for (i = 0; i < ms / 100 && !atomic_load(&arret); i++)
        usleep(100000);
}

/* Prépare le message avec les valeurs les plus récentes. */
static void construire_message(char *m, size_t taille)
{
    int v, c, p, b;
    double charge;

    pthread_mutex_lock(&verrou);
    v = regime;                                     /* envoyé comme R (tr/min) */
    c = couple;
    p = (int)(puissance >= 0 ? puissance + 0.5 : puissance - 0.5);
    charge = (CAPACITE_WH - energie_wh) * 100.0 / CAPACITE_WH;
    pthread_mutex_unlock(&verrou);

    if (charge > 100.0)
        charge = 100.0;
    if (charge < 0.0)
        charge = 0.0;
    b = (int)charge;

    snprintf(m, taille, "R%d;B%d;C%d;P%d", v, b, c, p);   /* R = tr/min */
}

/* Port de la carte LoRa et port CAN (pour ne pas les confondre lors
 * d'une reconnexion). La carte peut changer de numéro si elle se
 * reconnecte : après 5 échecs sur le même port, les autres ports série
 * sont essayés. */
static const char *port_lora_actuel = NULL;
static const char *port_can_actuel = NULL;
static llcc68_port *ser_lora = NULL;      /* fermé par main() à la fin */
static int lister_ports(void);
static char ports_trouves[16][300];

static llcc68_port *reconnecter_lora(void)
{
    static char nouveau[300];
    int essai = 0;

    while (!atomic_load(&arret)) {
        llcc68_port *ser;
        pause_ms(1000);
        essai++;
        ser = connexion(port_lora_actuel, 9600);
        if (ser != NULL)
            return ser;
        if (essai >= 5) {                     /* la carte a peut-être changé de nom */
            int n = lister_ports(), i;
            for (i = 0; i < n; i++) {
                if (port_can_actuel != NULL && strcmp(ports_trouves[i], port_can_actuel) == 0)
                    continue;
                ser = connexion(ports_trouves[i], 9600);
                if (ser != NULL) {
                    snprintf(nouveau, sizeof nouveau, "%s", ports_trouves[i]);
                    port_lora_actuel = nouveau;
                    return ser;
                }
            }
        }
        printf("Carte LoRa toujours absente (essai %d)...\n", essai);
        fflush(stdout);
    }
    return NULL;
}

static void *envoyer_en_boucle(void *arg)
{
    llcc68_port *ser = arg;

    while (!atomic_load(&arret)) {
        char message[32];
        int r;

        construire_message(message, sizeof message);
        r = envoyer_message(ser, message);
        if (r == LLCC68_ERR_MARQUEUR || r == LLCC68_ERR_UTF8) {
            pause_ms(100);                        /* message refusé : on passe au suivant */
            continue;
        }
        if (r != LLCC68_OK) {
            /* Carte LoRa perdue (câble, alimentation, coupure USB) : on la
             * reconnecte au lieu d'arrêter tout le programme. */
            fprintf(stderr, "Erreur d'envoi LoRa : %s -> reconnexion de la carte\n",
                    llcc68_erreur(r));
            deconnexion(ser);
            ser = ser_lora = NULL;
            ser = reconnecter_lora();
            ser_lora = ser;
            if (ser == NULL)
                break;                            /* arrêt demandé (Ctrl+C) */
            printf("Carte LoRa reconnectée : %s\n", port_lora_actuel);
            fflush(stdout);
            continue;
        }
        printf("Envoyé : %s\n", message);
        fflush(stdout);
        pause_ms(PAUSE_MS);
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Recherche automatique des ports                                    */
/* ------------------------------------------------------------------ */

#define MAX_PORTS 16
static char choix_can[300], choix_lora[300];

static int par_nom(const void *a, const void *b)
{
    return strcmp((const char *)a, (const char *)b);
}

/* Liste /dev/ttyUSB* et /dev/ttyACM*. */
static int lister_ports(void)
{
    DIR *d = opendir("/dev");
    struct dirent *e;
    int n = 0;

    if (d == NULL)
        return 0;
    while ((e = readdir(d)) != NULL && n < MAX_PORTS) {
        if (strncmp(e->d_name, "ttyUSB", 6) == 0 || strncmp(e->d_name, "ttyACM", 6) == 0)
            snprintf(ports_trouves[n++], sizeof ports_trouves[0], "/dev/%s", e->d_name);
    }
    closedir(d);
    qsort(ports_trouves, (size_t)n, sizeof ports_trouves[0], par_nom);
    return n;
}

/* Le port est-il l'adaptateur CAN ? (écoute seule : sans risque pour le bus) */
static int est_adaptateur_can(const char *port, long debit)
{
    static const long essais[] = {1000000, 500000, 250000, 125000};
    const long *liste = debit ? &debit : essais;
    int nb = debit ? 1 : 4, i;
    int fd = ouvrir_adaptateur(port);

    if (fd < 0)
        return 0;
    for (i = 0; i < nb && !atomic_load(&arret); i++) {
        double fin;
        unsigned long trouvees;
        if (configurer_adaptateur(fd, liste[i], MODE_SILENT) != 0)
            break;
        pthread_mutex_lock(&verrou);
        nb_trames = 0;
        pthread_mutex_unlock(&verrou);
        fin = maintenant_s() + 0.8;
        while (maintenant_s() < fin)
            if (lire_adaptateur(fd, 100) != 0)
                break;
        pthread_mutex_lock(&verrou);
        trouvees = nb_trames;
        nb_trames = 0;
        nb_ids = 0;
        pthread_mutex_unlock(&verrou);
        if (trouvees >= 2) {
            close(fd);
            return 1;
        }
    }
    close(fd);
    return 0;
}

/* Ouvre l'interface CAN Linux (can0...). Retourne le descripteur ou -1. */
static int ouvrir_can_linux(const char *nom)
{
    struct sockaddr_can adr;
    struct ifreq ifr;
    int s = socket(PF_CAN, SOCK_RAW, CAN_RAW);

    if (s < 0) {
        fprintf(stderr, "Erreur CAN (%s) : %s\n", nom, strerror(errno));
        return -1;
    }
    memset(&ifr, 0, sizeof ifr);
    snprintf(ifr.ifr_name, sizeof ifr.ifr_name, "%s", nom);
    if (ioctl(s, SIOCGIFINDEX, &ifr) < 0) {
        fprintf(stderr, "Interface %s introuvable : %s\n", nom, strerror(errno));
        close(s);
        return -1;
    }
    memset(&adr, 0, sizeof adr);
    adr.can_family = AF_CAN;
    adr.can_ifindex = ifr.ifr_ifindex;
    if (bind(s, (struct sockaddr *)&adr, sizeof adr) < 0) {
        fprintf(stderr, "Erreur CAN (%s) : %s\n", nom, strerror(errno));
        close(s);
        return -1;
    }
    return s;
}

/* Vrai si l'interface CAN Linux existe (ex. can0). */
static int interface_existe(const char *nom)
{
    char chemin[300];
    snprintf(chemin, sizeof chemin, "/sys/class/net/%s", nom);
    return access(chemin, F_OK) == 0;
}

/* Remplit port_can et/ou port_lora s'ils n'ont pas été donnés. */
static int choisir_ports(const char **port_can, const char **port_lora, long debit)
{
    int n, i, ican = -1;

    for (;;) {
        n = lister_ports();
        printf("Ports série trouvés :");
        for (i = 0; i < n; i++)
            printf(" %s", ports_trouves[i]);
        printf("%s\n", n ? "" : " aucun");
        fflush(stdout);

        if (*port_can == NULL) {
            for (i = 0; i < n && ican < 0; i++) {
                if (*port_lora && strcmp(ports_trouves[i], *port_lora) == 0)
                    continue;
                printf("  %s : adaptateur CAN ? ", ports_trouves[i]);
                fflush(stdout);
                if (est_adaptateur_can(ports_trouves[i], debit)) {
                    printf("oui\n");
                    ican = i;
                } else {
                    printf("non\n");
                }
            }
            if (ican >= 0) {
                snprintf(choix_can, sizeof choix_can, "%s", ports_trouves[ican]);
                *port_can = choix_can;
            }
        }
        if (*port_can != NULL && *port_lora == NULL) {
            for (i = 0; i < n; i++)
                if (strcmp(ports_trouves[i], *port_can) != 0) {
                    snprintf(choix_lora, sizeof choix_lora, "%s", ports_trouves[i]);
                    *port_lora = choix_lora;
                    break;
                }
        }
        if (*port_can != NULL && *port_lora != NULL)
            return 0;
        if (atomic_load(&arret))
            return -1;
        printf("%s introuvable (véhicule sous contact ? cartes branchées ?). "
               "Nouvel essai dans 2 s...\n",
               *port_can == NULL ? "Adaptateur CAN" : "Carte LoRa");
        fflush(stdout);
        sleep(2);
    }
}

/* ------------------------------------------------------------------ */

int main(int argc, char **argv)
{
    const char *port_lora = NULL;               /* NULL = recherche automatique */
    const char *port_can = NULL;
    long debit_can = 0;                         /* 0 = auto */
    int ecoute_seule = 0;
    struct sigaction sa;
    llcc68_port *ser;
    pthread_t envoi;
    double prochain_bilan;
    int can;
    int code = 0;
    int i;

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port_lora = argv[++i];
        } else if (strcmp(argv[i], "--can") == 0 && i + 1 < argc) {
            port_can = argv[++i];
        } else if (strcmp(argv[i], "--can-debit") == 0 && i + 1 < argc) {
            i++;
            debit_can = strcmp(argv[i], "auto") == 0 ? 0 : strtol(argv[i], NULL, 10);
            if (debit_can != 0 && code_debit(debit_can) == 0) {
                fprintf(stderr, "Débit CAN non supporté : %s\n", argv[i]);
                return 2;
            }
        } else if (strcmp(argv[i], "--trames") == 0) {
            afficher_trames = 1;
        } else if (strcmp(argv[i], "--ecoute-seule") == 0) {
            ecoute_seule = 1;
        } else {
            fprintf(stderr, "Usage : %s [--port PORT_LORA] [--can PORT_CAN]"
                            " [--can-debit auto|500000|250000...] [--trames] [--ecoute-seule]\n",
                    argv[0]);
            return 2;
        }
    }

    memset(&sa, 0, sizeof sa);
    sa.sa_handler = sur_signal;
    sigaction(SIGINT, &sa, NULL);
    sigaction(SIGTERM, &sa, NULL);

    /* can0 présent et aucun --can : on lit le bus par can0 */
    if (port_can == NULL && interface_existe("can0"))
        port_can = "can0";
    can_linux = port_can != NULL && port_can[0] != '/';

    if (can_linux && port_lora == NULL) {      /* LoRa = premier port série */
        int n;
        while ((n = lister_ports()) == 0 && !atomic_load(&arret)) {
            printf("Carte LoRa introuvable (aucun /dev/ttyUSB* ni /dev/ttyACM*). "
                   "Nouvel essai dans 2 s...\n");
            fflush(stdout);
            sleep(2);
        }
        if (n == 0)
            return 0;
        snprintf(choix_lora, sizeof choix_lora, "%s", ports_trouves[0]);
        port_lora = choix_lora;
        printf("=> bus CAN : %s   carte LoRa : %s\n", port_can, port_lora);
        fflush(stdout);
    }

    /* Ports : recherche automatique si non donnés */
    if (port_can == NULL || port_lora == NULL) {
        if (choisir_ports(&port_can, &port_lora, debit_can) != 0)
            return 0;
        printf("=> adaptateur CAN : %s   carte LoRa : %s\n", port_can, port_lora);
        fflush(stdout);
    }

    if (can_linux) {
        can = ouvrir_can_linux(port_can);
        if (can < 0)
            return 1;
        printf("Bus CAN lu par l'interface %s (débit réglé par ip link)\n", port_can);
        if (ecoute_seule)
            printf("(--ecoute-seule : le régime ne sera pas demandé au Sevcon)\n");
        fflush(stdout);
        goto carte_lora;
    }

    /* Adaptateur CAN */
    can = ouvrir_adaptateur(port_can);
    if (can < 0)
        return 1;
    printf("Adaptateur USB-CAN-A ouvert : %s\n", port_can);
    fflush(stdout);

    if (debit_can == 0) {
        debit_can = detecter_debit(can);
        if (debit_can <= 0) {
            if (debit_can < 0)
                fprintf(stderr, "Erreur adaptateur CAN : %s\n", strerror(errno));
            close(can);
            return debit_can < 0 ? 1 : 0;
        }
    }
    if (configurer_adaptateur(can, debit_can,
                              ecoute_seule ? MODE_SILENT : MODE_NORMAL) != 0) {
        fprintf(stderr, "Erreur : configuration de l'adaptateur CAN impossible\n");
        close(can);
        return 1;
    }
    printf("Bus CAN : %ld bit/s (%s)\n", debit_can,
           ecoute_seule ? "écoute seule" : "mode normal, avec accusé de réception");

    /* Carte LoRa */
carte_lora:
    ser = connexion(port_lora, 9600);
    port_lora_actuel = port_lora;
    port_can_actuel = can_linux ? NULL : port_can;
    ser_lora = ser;
    if (ser == NULL) {
        fprintf(stderr, "Erreur LoRa (%s) : %s\n", port_lora, strerror(errno));
        close(can);
        return 1;
    }
    printf("Port LoRa ouvert : %s:9600\n", port_lora);
    fflush(stdout);

    /* L'envoi radio tourne à part pour ne perdre aucune trame CAN. */
    if (pthread_create(&envoi, NULL, envoyer_en_boucle, ser) != 0) {
        fprintf(stderr, "Impossible de lancer le thread d'envoi\n");
        deconnexion(ser);
        close(can);
        return 1;
    }

    /* Lecture de l'adaptateur CAN */
    prochain_bilan = maintenant_s() + BILAN_CAN_S;
    if (ecoute_seule)
        printf("Mode écoute seule : le régime ne peut pas être demandé au Sevcon.\n");
    else
        printf("Régime moteur demandé au Sevcon : objet %s\n", SOURCES_REGIME[0].nom);
    {
    double prochaine_demande = 0.0;
    while (!atomic_load(&arret)) {
        if (!ecoute_seule && maintenant_s() >= prochaine_demande) {
            demander_regime(can);                /* 10 fois par seconde */
            prochaine_demande = maintenant_s() + 0.1;
        }
        if (lire_adaptateur(can, 20) != 0) {
            fprintf(stderr, "Erreur adaptateur CAN : %s\n", strerror(errno));
            code = 1;
            break;
        }
        if (maintenant_s() >= prochain_bilan) {
            bilan_can();
            prochain_bilan += BILAN_CAN_S;
        }
    }
    }

    atomic_store(&arret, 1);
    pthread_join(envoi, NULL);
    printf("\nArrêt.\n");
    if (ser_lora != NULL)
        deconnexion(ser_lora);
    close(can);
    return code;
}
