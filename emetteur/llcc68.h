/* Liaison série LLCC68 : blocs de 5 octets, #DEB# / #FIN#.
 * Traduction en C (Linux) de llcc68.py.
 */
#ifndef LLCC68_H
#define LLCC68_H

#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define LLCC68_TAILLE_BLOC 5
#define LLCC68_DELAI_MS    250     /* DELAI = 0.25 */
#define LLCC68_MAX_OCTETS  65536   /* max_octets par défaut */

/* Codes de retour (négatifs = erreur). */
enum {
    LLCC68_OK = 0,
    LLCC68_MESSAGE = 1,                 /* recevoir_message : message reçu */
    LLCC68_ERR_SERIE = -1,              /* erreur du port (voir errno)     */
    LLCC68_ERR_TIMEOUT_ECRITURE = -2,   /* écriture série incomplète       */
    LLCC68_ERR_MARQUEUR = -3,           /* bloc identique à #DEB# ou #FIN# */
    LLCC68_ERR_LIGNE_TROP_LONGUE = -4,
    LLCC68_ERR_MESSAGE_TROP_LONG = -5,
    LLCC68_ERR_UTF8 = -6,
    LLCC68_ERR_PARAM = -7,
    LLCC68_ERR_MEMOIRE = -8
};

typedef struct {
    int fd;
    pthread_mutex_t verrou_tx;   /* équivalent de _llcc68_tx_lock */
    uint8_t tampon[256];         /* octets lus pas encore traités */
    size_t pos, nb;
} llcc68_port;

/* Ouvre le port (8N1, lecture bornée à 0,2 s, écriture à 2 s).
 * Retourne NULL en cas d'erreur (errno indique la cause). */
llcc68_port *connexion(const char *port, long baudrate);

/* À appeler après avoir arrêté et rejoint le thread de réception. */
void deconnexion(llcc68_port *ser);

/* Envoie un texte UTF-8 terminé par '\0'. Le verrou couvre le message
 * entier : deux threads émetteurs ne peuvent pas entrelacer leurs trames.
 * Retourne LLCC68_OK ou un code d'erreur. */
int envoyer_message(llcc68_port *ser, const char *message);

/* Extrait le payload d'une ligne « numéro:payload », « RX : numéro:payload »
 * ou « STM32 : numéro:payload », sans supprimer ses espaces.
 * Retourne 1 et remplit payload/lg si trouvé, 0 sinon. */
int extraire_message(const uint8_t *ligne, size_t n,
                     const uint8_t **payload, size_t *lg);

/* Attend un message complet et le copie dans texte (terminé par '\0').
 * taille = taille du tampon texte ; message maximal = taille - 1 octets
 * (prendre LLCC68_MAX_OCTETS + 1 pour imiter Python).
 * arret peut être NULL ; sinon la fonction rend la main au plus 0,2 s
 * après que *arret passe à 1.
 * Retourne LLCC68_MESSAGE, 0 en cas d'arrêt, ou un code d'erreur.
 * Un seul thread doit lire le port. */
int recevoir_message(llcc68_port *ser, const atomic_int *arret,
                     char *texte, size_t taille, size_t *lg);

/* Mettre à 1 pour afficher chaque ligne reçue (diagnostic). */
extern int llcc68_trace;

/* Délai entre deux trames envoyées, en ms (LLCC68_DELAI_MS par défaut).
 * Plus court = plus rapide, mais la carte radio doit avoir le temps
 * d'émettre chaque trame. */
extern int llcc68_delai_ms;

/* Texte de l'erreur correspondant à un code de retour. */
const char *llcc68_erreur(int code);

#endif
