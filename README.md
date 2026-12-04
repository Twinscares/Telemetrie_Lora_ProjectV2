# Télémétrie LoRa — véhicule Bouzette

Les valeurs du véhicule (régime, batterie, couple, puissance) sont lues sur le bus CAN du
variateur Sevcon par une Raspberry Pi, envoyées par radio LoRa (868 MHz), puis affichées
sur le PC dans une interface Qt.

```
Sevcon (CAN) → Raspberry Pi (emetteur) → carte LoRa ))) radio ((( carte LoRa → PC (interface Qt)
```

## Contenu

| Dossier | Rôle | Où |
|---|---|---|
| `emetteur/` | Lit le bus CAN, demande le régime au Sevcon, envoie les valeurs par LoRa | Raspberry Pi |
| `interface/` | Reçoit les messages LoRa et les affiche (jauges, courbes, hologramme 3D) | PC (Linux) |

## Émetteur (Raspberry Pi)

```
cd emetteur
gcc -O2 -o emetteur emetteur.c llcc68.c -pthread
sudo ./emetteur
```

Le bus CAN est lu de deux façons, choisies automatiquement :

- **Interface `can0`** (module CAN branché sur la Raspberry) : utilisée si elle existe.
  Le débit doit être réglé sur 1 Mbit/s :
  ```
  sudo ip link set can0 down
  sudo ip link set can0 type can bitrate 1000000
  sudo ip link set can0 up
  ```
- **Adaptateur USB Waveshare USB-CAN-A** (`/dev/ttyUSB*`) : sinon. Ajouter `--can-debit 1000000`.

La carte LoRa est l'autre port série (`/dev/ttyUSB*` ou `/dev/ttyACM*`).

Options utiles :

| Option | Effet |
|---|---|
| `--can can0` ou `--can /dev/ttyUSB1` | forcer le bus CAN |
| `--port /dev/ttyUSB0` | forcer le port de la carte LoRa |
| `--can-debit 1000000` | débit du bus (adaptateur USB uniquement) |
| `--trames` | afficher chaque trame CAN reçue (diagnostic) |
| `--ecoute-seule` | ne rien envoyer sur le bus CAN (le régime n'est alors pas demandé) |

Un bilan s'affiche toutes les 5 secondes (régime, réponses du Sevcon, tension, courant, puissance).

### Données lues

| Donnée | Source |
|---|---|
| Régime moteur (tr/min) | demandé au Sevcon 10 fois/s (lecture SDO de l'objet 606Ch, nœud 1) |
| Tension et courant batterie | trame 0x209 (5100h.3 en V/16, 5100h.2 en A/16) |
| Puissance | tension × courant |
| Batterie (%) | estimée à partir de l'énergie consommée depuis le lancement |
| Couple | trame 0x172 |

### Message radio

Un message court, par exemple `R2164;B82;C1234;P2500` :
R = régime (tr/min), B = batterie (%), C = couple, P = puissance (W).
Il est envoyé par blocs de 5 octets entre `#DEB#` et `#FIN#` (environ 1,5 à 2 s par message).

## Interface (PC)

Ouvrir `interface/recepteur_gui.pro` dans Qt Creator (Qt 5 ou Qt 6) et compiler,
ou en ligne de commande :

```
cd interface
qmake recepteur_gui.pro && make
./recepteur_gui
```

Cliquer sur **Connecter** (port en mode « Automatique »). Si le port série est refusé :
`sudo usermod -aG dialout $USER` puis se reconnecter.

La vitesse en km/h est calculée par l'interface à partir du régime :
pignon 11 dents, couronne 74 dents, pneu 90/80-16
(1 tr/min moteur = 0,01542 km/h ; 2164 tr/min ≈ 33 km/h).
Ces valeurs sont en haut de `interface/fenetre.cpp`.
