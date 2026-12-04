/* Réception LoRa, utilisable depuis du C++ (Qt).
 * Enveloppe simple autour de llcc68.c, qui reste en C. */
#ifndef LORA_RX_H
#define LORA_RX_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Ouvre le port série de la carte LoRa. NULL si erreur (errno indique la cause). */
void *lora_ouvrir(const char *port, long baudrate);

/* Ferme le port. */
void lora_fermer(void *port);

/* Attend un message complet.
 * Retourne 1 si un message est dans texte, 0 si l'arrêt a été demandé,
 * ou un code d'erreur négatif. */
int lora_recevoir(void *port, char *texte, size_t taille);

/* Demande à lora_recevoir de rendre la main (en 0,2 s au plus). */
void lora_demander_arret(void);

/* À appeler avant une nouvelle connexion. */
void lora_reinitialiser_arret(void);

/* Écoute un port pendant duree_ms (sans rien envoyer) : 2 = données de la
 * carte LoRa reconnues, 1 = des octets mais pas de la LoRa, 0 = rien,
 * -1 = ouverture impossible (errno). */
int lora_sonder(const char *port, int duree_ms);

/* Texte d'une erreur. */
const char *lora_erreur(int code);

#ifdef __cplusplus
}
#endif

#endif
