# Guide de l'utilisateur de Modbus Control

Lire en ligne : [https://francisboudreau7.github.io/modbus-control/fr/guide/](https://francisboudreau7.github.io/modbus-control/fr/guide/)

English version: [User Guide](../USER_GUIDE.md) · Démarrage rapide : [Guide de démarrage rapide](GUIDE_DEMARRAGE_RAPIDE.md)

Ce guide décrit le logiciel tel qu'il est construit à partir de ce dépôt. Pour la compilation,
consultez le [README](../../README.md). Pour le serveur de test, consultez
[TEST_SERVER.md](../TEST_SERVER.md) (en anglais). Pour une boucle de niveau simulée sur laquelle
faire des essais à l'échelon, consultez le [Simulateur de boucle](SIMULATEUR_DE_BOUCLE.md).

## Disposition de la fenêtre

- **Connection bar** (en haut) : les champs host, port, unit, timeout et period, un voyant d'état, et le bouton Connect / Disconnect.
- **Trend** (au centre) : le graphique en direct, avec ses commandes au-dessus.
- **Tags** (panneau du bas) : le tableau des étiquettes, avec les boutons Add, Duplicate, Remove et Write selected.
- **Cursors** (panneau de droite) : les temps des curseurs et le tableau de lecture de la Trend.
- **Quick write** (panneau de droite, regroupé en onglets avec Cursors et Analysis) : un bouton par valeur prédéfinie des
  étiquettes accessibles en écriture (voir [Écritures rapides](#écritures-rapides)).
- **Analysis** (panneau de droite, regroupé en onglets avec Cursors et Quick write) : l'analyse de la réponse à l'échelon de la
  Trend (voir [Analyse](#analyse-réponse-à-léchelon)).
- **Setpoints** (panneau de droite, onglet placé après Analysis) : les courbes qui affichent des repères, les
  pourcentages des repères, les références, le lissage et le tableau des repères (voir
  [Repères et options](#repères-et-options)).
- **Write log** (panneau du bas, en onglets avec Tags) : chaque écriture envoyée à l'appareil pendant la session (voir
  [Write log](#write-log)).
- **Menus** : Fichier, Exporter, Affichage, Simulation, Options et Aide (File, Export, View, Simulation,
  Options et Help dans l'interface anglaise). Options contient **Verrouiller la configuration des
  étiquettes** (voir [Verrou de l'enseignant](#verrou-de-lenseignant)) et **Langue** (voir
  [Langue](#langue)). **Aide > Démarrage rapide** et **Aide > Guide de l'utilisateur**
  ouvrent ces guides en ligne (dans la langue de l'interface), ou la copie installée
  avec le logiciel quand le navigateur ne peut pas être ouvert.
- **Barre d'état** : de courts messages (à gauche), l'étiquette **Tags locked** lorsque la configuration des étiquettes est verrouillée,
  et l'état de la connexion (à droite).

Les panneaux peuvent être fermés et rouverts à partir du menu View. La taille de la fenêtre et la disposition des panneaux sont mémorisées.

## Langue

L'interface existe en anglais et en français. Choisissez-la dans **Options > Langue** :

| Choix | Signification |
|---|---|
| **Langue du système** | Suit la langue d'affichage de Windows : le français si Windows est en français, sinon l'anglais. C'est le réglage par défaut. |
| **English** | Toujours en anglais. |
| **Français** | Toujours en français. |

Le choix est enregistré et appliqué au prochain démarrage de Modbus Control. Un message l'indique lorsque
vous choisissez une langue différente de la langue actuelle. Le Simulateur de boucle suit le même réglage
lorsqu'il démarre. **Aide > Démarrage rapide** et **Aide > Guide de l'utilisateur** ouvrent les guides
dans la langue de l'interface.

Seule l'interface change. Le serveur de test et l'aide de la ligne de commande restent en anglais. Les
fichiers ne dépendent pas de la langue : les projets, les exportations CSV, le journal des écritures et les
autres fichiers sont écrits en anglais, et les nombres gardent le point comme séparateur décimal quelle
que soit la langue (une virgule décimale reste acceptée à la saisie). Seule exception : le texte d'erreur
d'une écriture qui échoue, dans le journal des écritures, suit la langue de l'interface. Ce guide cite surtout les libellés
anglais ; les libellés français sont ceux de l'interface en français.

## Version portable

Une version portable, `ModbusControl-<version>-portable.zip`, est aussi offerte avec chaque version. Elle contient
le même dossier de programmes que le programme d'installation, sans installation : extrayez-la où vous voulez, puis lancez
`bin\modbus_control.exe`. Débloquez d'abord le fichier zip avant de l'extraire : clic droit, **Propriétés**,
cochez **Débloquer**, puis cliquez sur **OK**.

Les réglages sont enregistrés dans le dossier `settings` situé dans `bin` (`bin\settings`), à côté des programmes,
au lieu du registre Windows. Cela se produit parce que le fichier `bin\portable.txt` est présent. Le Simulateur de
boucle fait de même. Le dossier doit être accessible en écriture : s'il est en lecture seule, les programmes
utilisent le registre. Pour revenir au registre, supprimez `bin\portable.txt` ; les réglages enregistrés dans
`bin\settings` sont alors ignorés.

La version portable n'associe pas les fichiers `.mbproj`, n'ajoute pas d'entrées au menu Démarrer et n'a pas de
désinstallateur : supprimez le dossier pour l'enlever.

## Connexion

Remplissez les champs, puis cliquez sur **Connect** (ou appuyez sur Entrée dans le champ Host). Cliquez sur **Disconnect**
pour arrêter. Pendant la connexion et lorsque vous êtes connecté, les champs sont en lecture seule.

| Champ | Plage | Remarques |
|---|---|---|
| Host | Adresse IPv4, ou `localhost` | Les noms d'hôte autres que `localhost` sont refusés, et Connect reste désactivé. Utilisez `localhost` en minuscules. |
| Port | 1..65535 | 1502 par défaut. |
| Unit | 0..247 | Numéro d'unité Modbus. |
| Timeout | 100..60000 ms | Durée d'attente de chaque réponse. |
| Period | 100..60000 ms | Temps écoulé entre le début d'un cycle de scrutation et le début du suivant. Un cycle plus long que la période fait démarrer le suivant immédiatement. |

Les dernières valeurs avec lesquelles vous vous êtes connecté sont mémorisées et réutilisées au prochain démarrage du logiciel.

La flèche du champ Hôte (Host) donne la liste des 10 derniers serveurs auxquels vous vous êtes connecté, avec
leur port et leur unité. Choisissez-en un pour remplir les trois champs. `localhost` et `127.x.x.x` n'y figurent
pas. **Vider la liste** efface son contenu.

### Voyant d'état

| Couleur | État | Signification |
|---|---|---|
| Gris | Disconnected | Non connecté. Les champs sont modifiables. |
| Jaune | Connecting | Première tentative de connexion en cours. |
| Vert | Connected | Scrutation du serveur en cours. |
| Orange | Reconnecting | La connexion a été perdue, ou la tentative de connexion a échoué. Le logiciel réessaie. |

Placez le pointeur sur le voyant pour voir la raison du dernier échec et le temps restant avant la prochaine tentative.

Lorsque la connexion est perdue ou qu'une tentative de connexion échoue, l'état devient **Reconnecting**.
Les tentatives suivent un délai croissant de 0.5 s, 1 s, 2 s, 4 s et 8 s, puis une tentative toutes les 10 s. Chaque tentative échouée
est signalée dans la barre d'état. Appuyez sur **Disconnect** pour cesser les tentatives. Les étiquettes affichent la qualité
*Disconnected* tant que la connexion est interrompue, et la tendance montre une coupure.

## Étiquettes

Chaque ligne correspond à une valeur de registre, ou à une bobine ou une entrée discrète, que le logiciel lit. Colonnes :

| Colonne | Signification |
|---|---|
| Name | Nom affiché dans le tableau, dans la légende de la tendance et dans le panneau des curseurs. Ne peut pas être vide. |
| Area | Une de quatre zones, présentées avec leurs codes de fonction : `Registre de maintien (FC03/FC06/FC16)`, `Registre d'entrée (FC04)`, `Bobine (FC01/FC05/FC15)` ou `Entrée discrète (FC02)`. La cellule du tableau affiche le nom court (`Maintien`, `Entrée`, `Bobine`, `Discrète`). Voir [Bobines et entrées discrètes](#bobines-et-entrées-discrètes). |
| Address | Adresse Modbus à partir de zéro, 0..65535 (HR 100 correspond à l'adresse 100). Avec Options > Use 1-based register numbers, la colonne est intitulée **Register** et affiche et accepte le numéro tel qu'il est imprimé dans les manuels des appareils (1..65536 ; 1..65535 pour les étiquettes 32 bits). Voir Numéros de registre à partir de 1. |
| Type | `int16` (signé) ou `uint16` (non signé), un registre. `int32` (signé), `uint32` (non signé) et `float32` (virgule flottante simple précision IEEE-754), deux registres consécutifs. Voir Valeurs 32 bits. Les bobines et les entrées discrètes sont toujours `bool`. |
| Byte order | `ABCD`, `CDAB`, `BADC` ou `DCBA` : la façon dont les deux registres d'une valeur 32 bits sont arrangés. Affiche `—` pour les types 16 bits et pour les bobines et les entrées discrètes, où elle n'a aucun effet. Voir Valeurs 32 bits. |
| Gain | Multiplicateur appliqué à la valeur brute. Ne peut pas être 0. Affiche `—` pour les bobines et les entrées discrètes. |
| Offset | Ajouté après le gain. Affiche `—` pour les bobines et les entrées discrètes. |
| Unit | Affichée après le nom dans la légende et dans l'en-tête du CSV. Facultative. |
| Writable | Permet les écritures à partir de la colonne Value. Registres de maintien (de n'importe quel type) et bobines. La case est désactivée pour les registres d'entrée et les entrées discrètes, et le passage de Area à l'une de ces zones la décoche. |
| Plot | Affiche l'étiquette dans la tendance. Les étiquettes non cochées sont quand même scrutées et enregistrées. |
| Axis | `Left` ou `Right` : l'axe Y utilisé par la courbe de l'étiquette dans la Trend. Voir [Tendance](#tendance). |
| Color | Couleur dans la tendance. Double-cliquez sur la cellule, ou appuyez sur F2 ou Entrée, pour ouvrir le sélecteur de couleur. |
| Raw | La valeur du registre telle qu'elle a été lue. Les types 16 bits affichent l'hexadécimal et le décimal (`0x00AB (171)`) ; les types 32 bits affichent la valeur 32 bits en hexadécimal (`0x42F6E979`) ; les bobines et les entrées discrètes affichent `1` ou `0`. Lecture seule. |
| Value | Valeur mise à l'échelle : `raw * gain + offset`, avec 6 chiffres significatifs (7 pour `float32`). Les bobines et les entrées discrètes affichent `ON` ou `OFF`. Lecture seule, sauf pour les étiquettes accessibles en écriture (voir Écrire des valeurs). |
| Min, Max | Limites d'écriture, en unités mises à l'échelle : la valeur la plus basse et la plus haute qui peuvent être écrites. Vide signifie aucune limite. Modifiables seulement pour les étiquettes accessibles en écriture ; Min ne peut pas être supérieur à Max. Toute écriture, y compris les écritures rapides, est refusée hors des limites. Les bobines n'ont pas de limites (les cellules affichent `—`). Voir [Sécurité des écritures](#sécurité-des-écritures). |
| Quick A, Quick B | Valeurs prédéfinies pour le panneau Quick write, en unités mises à l'échelle. Vide signifie aucun bouton. Seules les étiquettes accessibles en écriture peuvent en avoir, et une valeur prédéfinie doit respecter les limites Min et Max. Pour une bobine, la valeur prédéfinie est `ON` ou `OFF`. Voir [Écritures rapides](#écritures-rapides). |
| Quality | État de la dernière lecture. Lecture seule. |

Valeurs de qualité :

| Quality | Signification |
|---|---|
| Unknown | Pas encore lue, ou la connexion a été fermée. |
| Good | La dernière lecture a réussi. |
| Timeout | Aucune réponse dans le délai d'attente du réglage Timeout. |
| Exception | Le serveur a renvoyé une exception Modbus, par exemple adresse de données illégale. |
| Disconnected | Aucune connexion au serveur. |
| Error | Toute autre défaillance. |

Placez le pointeur sur une cellule Quality pour voir la dernière écriture échouée de cette étiquette. L'infobulle est effacée par la
prochaine écriture réussie. Les erreurs de lecture sont signalées seulement dans la barre d'état.

### Afficher et masquer des colonnes

Faites un clic droit sur n'importe quel en-tête de colonne du tableau des étiquettes pour choisir les colonnes à afficher : cochez ou décochez une
colonne dans le menu. **Name** est toujours affichée. **Show all columns** affiche de nouveau toutes les colonnes, et
**Compact view** masque les colonnes qui ne sont nécessaires que pendant la configuration des étiquettes : Raw, Gain, Offset,
Byte order, Axis, Color, Min, Max, Quick A et Quick B. Les colonnes masquées conservent leurs valeurs et continuent de
s'appliquer (par exemple, les limites d'écriture protègent toujours les écritures lorsque Min et Max sont masquées).

Ce choix est enregistré dans le projet. Un nouveau projet, ainsi qu'un projet enregistré par une version plus ancienne, s'ouvre
en vue compacte. Les projets d'exemple gardent visibles les colonnes dont ils dépendent : Quick A/B dans la
démo, Byte order, Min et Max dans l'exemple du CM50.

### Valeurs 32 bits

Les étiquettes `int32`, `uint32` et `float32` lisent deux registres consécutifs, à partir de **Address**. Le
deuxième registre est Address + 1, donc une étiquette 32 bits à l'adresse 65535 aurait besoin d'un registre au-delà de la fin
de l'espace d'adressage et est refusée. Utilisez 65534 ou moins.

Les deux registres sont combinés selon **Byte order**. A, B, C et D sont les quatre octets de la
valeur, du plus significatif au moins significatif. Le tableau montre le contenu de chaque registre pour la valeur
`0x42F6E979` (`float32` 123.456) :

| Byte order | Registre à Address (n) | Registre à Address + 1 | Usage typique |
|---|---|---|---|
| `ABCD` | `0x42F6` (A B) | `0xE979` (C D) | Gros-boutiste (big endian). Valeur par défaut de Modbus. |
| `CDAB` | `0xE979` (C D) | `0x42F6` (A B) | Inversion des mots. Courant dans les automates programmables et les compteurs. |
| `BADC` | `0xF642` (B A) | `0x79E9` (D C) | Inversion des octets dans chaque registre. |
| `DCBA` | `0x79E9` (D C) | `0xF642` (B A) | Petit-boutiste (little endian). |

Si une valeur 32 bits semble incorrecte (un nombre à virgule flottante beaucoup trop grand ou trop petit, ou un entier qui saute
dans tous les sens), l'ordre des octets est généralement mauvais. Essayez `CDAB` en premier, puis les autres.

La colonne Raw affiche la valeur 32 bits une fois l'ordre des octets appliqué, sous la forme ABCD. Si l'ordre des octets
correspond à celui du serveur, Raw affiche la valeur voulue par le serveur, et Value est le résultat mis à l'échelle.

Les étiquettes 32 bits de type holding peuvent être écrites comme celles de 16 bits (voir Écrire des valeurs). Leurs cellules Raw et Value
sont mises à jour par la scrutation comme celles de toute autre étiquette.

### Numéros de registre à partir de 1

Modbus numérote lui-même les registres à partir de 0, mais de nombreux manuels d'appareils les numérotent à partir de 1 (le premier
registre de maintien est « 40001 » ou « registre 1 »). Cochez **Options > Use 1-based register numbers** pour
saisir et lire les numéros tels que le manuel les imprime. L'en-tête de la colonne Address devient **Register**,
et ses cellules, les confirmations d'écriture (« Write ... to HR 6639-6640 ») et la boîte de dialogue Write selected
utilisent tous les numéros à partir de 1. Rien d'autre ne change : les étiquettes sont stockées avec des adresses de protocole
à partir de zéro, de sorte que le registre 5009 est stocké et envoyé comme l'adresse 5008.

Ce réglage est enregistré dans le fichier du projet (`addressBase`) et rétabli à l'ouverture du projet.
Le basculer marque le projet comme modifié. File > New revient à la numérotation à partir de 0. Les messages
d'état sur les lectures échouées affichent toujours les adresses de protocole (à partir de zéro).

### Vérification de décalage d'un registre à la connexion

Un numéro recopié d'un manuel peut désigner un registre de trop ou de trop peu : l'appareil refuse le registre
saisi, et le suivant répond. Après la connexion, l'application vérifie ce cas. Pour chaque étiquette que
l'appareil refuse avec « illegal data address », elle lit la même zone et le même nombre de registres,
décalés d'un registre dans le sens de l'erreur habituelle : adresse − 1 lorsque la numérotation part de 0,
et adresse + 1 lorsqu'elle part de 1. La sonde ne fait que lire. Elle est faite une fois par étiquette et par
connexion. Pour une étiquette 16 bits, elle n'est faite qu'après que la vérification d'une paire de registres
32 bits (voir [Une étiquette 16 bits sur la moitié d'une valeur 32 bits](#une-étiquette-16-bits-sur-la-moitié-dune-valeur-32-bits))
a constaté qu'aucune paire ne répond. Une sonde qui sortirait de la plage d'adresses 0..65535, ou qui chevaucherait
une autre étiquette, est ignorée.

Lorsqu'une ou plusieurs sondes répondent, un seul message pose la question pour toutes ces étiquettes :

- Titre : « Some registers may be numbered from 1. » (numérotation à partir de 0) ou « Some registers may be
  numbered from 0. » (numérotation à partir de 1).
- Une ligne par étiquette, par exemple `'Setpoint': HR 5009-5010 is refused, but HR 5008-5009 answers.`
- « Device manuals often count registers from 1 (or from 0): a number copied from the manual then points one
  register off. »

Les boutons :

| Bouton | Ce qu'il fait |
|---|---|
| **Use 1-based numbers** (ou **Use 0-based numbers**) | Décale chaque étiquette d'un registre, de sorte que les numéros affichés restent ceux que vous avez saisis, et change la numérotation (voir [Numéros de registre à partir de 1](#numéros-de-registre-à-partir-de-1)). Offert seulement si aucune étiquette n'a lu Good sur cette connexion. Il n'est pas offert si une étiquette sortirait de la plage d'adresses. Les étiquettes Writable perdent Writable, comme pour tout changement de registre (voir [Writable désactivé lorsqu'un registre change](#writable-désactivé-lorsquun-registre-change)). |
| **Move these tags** | Ne décale que les étiquettes listées, d'un registre. La numérotation ne change pas. |
| **Keep** | Par défaut (aussi Échap). Rien ne change, et la question est reposée à la connexion suivante. |

Lorsque la configuration des étiquettes est verrouillée (voir [Verrou de l'enseignant](#verrou-de-lenseignant)),
le message est remplacé par « <n> tags may be numbered one register off; the tag configuration is locked
(Options > Lock tag configuration). ». Rien ne bouge.

### Bobines et entrées discrètes

En plus des registres, le logiciel lit des bits. Une **bobine** est un bit en lecture et en écriture ; une
**entrée discrète** est un bit en lecture seule. Les régulateurs et les automates s'en servent souvent pour
des états d'alarme, des commandes de marche et d'arrêt et des modes automatique/manuel. Les quatre zones
figurent dans la liste **Zone** du tableau et de la boîte de dialogue Ajouter une étiquette, avec leurs codes de fonction :

| Zone | Codes de fonction | Inscriptible | Texte du registre |
|---|---|---|---|
| Registre de maintien (FC03/FC06/FC16) | lecture FC03, écriture FC06 et FC16 | oui | `HR 100` |
| Registre d'entrée (FC04) | lecture FC04 | non | `IR 3` |
| Bobine (FC01/FC05/FC15) | lecture FC01, écriture FC05 (une bobine) et FC15 (plusieurs) | oui | `CO 12` |
| Entrée discrète (FC02) | lecture FC02 | non | `DI 5` |

En quoi une étiquette de bobine ou d'entrée discrète diffère d'une étiquette de registre :

- Le **type** est `bool` et ne peut être autre chose, et une zone de registres ne peut pas prendre `bool`.
  Quand vous changez la zone entre une zone de registres et une zone de bobines ou d'entrées discrètes, le
  type suit (`bool`, ou `int16` en revenant aux registres) et Gain, Décalage, Ordre des octets, Min, Max,
  Rapide A et Rapide B reprennent leurs valeurs par défaut.
- La **valeur** affiche `ON` ou `OFF` (Brut affiche `1` ou `0`). Il n'y a ni gain, ni décalage, ni ordre des
  octets : ces cellules affichent `—`. Il n'y a pas non plus de vérification du codage (ni détection 32 bits,
  ni icône d'avertissement), parce qu'un bit n'a pas de codage.
- Le texte du registre dans les messages, le journal des écritures et le tableau suit **Options >
  Numéroter les registres à partir de 1**, comme pour les registres : `CO 12` est la bobine numéro 12 dans la
  numérotation en vigueur. L'adresse de protocole est stockée à partir de zéro, comme pour les registres.
- La [vérification de décalage d'un registre à la connexion](#vérification-de-décalage-dun-registre-à-la-connexion)
  s'applique aux étiquettes de bits : une bobine ou une entrée discrète que l'appareil refuse avec « adresse
  de données illégale » est sondée une adresse plus loin.
- Dans la tendance, la courbe d'une étiquette de bit est une **courbe en escalier** : elle reste plate et
  saute au changement du bit, au lieu de pencher entre les échantillons. Les [curseurs](#curseurs) lisent
  `ON` ou `OFF`.
- Les étiquettes de bits ne peuvent pas être choisies comme variable mesurée (PV) ni comme sortie du
  régulateur (CO) dans l'[analyse](#analyse-réponse-à-léchelon), ni comme étiquette de consigne.

L'écriture d'une bobine suit les mêmes règles de classe que celle d'un registre de maintien (voir
[Écrire une bobine](#écrire-une-bobine) et [Sécurité en classe](#sécurité-en-classe)) : cocher
**Inscriptible** demande une confirmation, les réglages de registre sont verrouillés pendant la connexion, le
verrou de l'enseignant s'applique et chaque écriture va dans le journal des écritures. Une entrée discrète
ne peut jamais être écrite.

### Modifier le tableau

- Modifiez une cellule en double-cliquant dessus ou en appuyant sur F2.
- **Add** ouvre la boîte de dialogue Add tag (voir ci-dessous). Rien n'est deviné : vous choisissez vous-même la zone et
  l'adresse.
- **Duplicate** copie chaque ligne sélectionnée. Le nom de la copie reçoit « (copy) ».
- **Remove**, ou la touche Suppr, supprime les lignes sélectionnées. Une confirmation vous est demandée lorsque plus
  d'une ligne est sélectionnée.
- **Write selected...** est activé lorsque deux lignes ou plus sont sélectionnées et que toutes sont des
  registres de maintien accessibles en écriture, ou toutes des bobines accessibles en écriture. Voir Écrire
  des valeurs.

Les modifications des étiquettes marquent le projet comme modifié. Les valeurs en direct ne le font pas.

Les nombres peuvent être saisis avec un point ou une virgule décimale : `72.3` et `72,3` sont tous deux
acceptés, dans le tableau, dans les boîtes de dialogue et dans chaque champ numérique. Les nombres sont
toujours affichés avec un point. Un séparateur de milliers n'est pas accepté : une seule virgule ou un seul
point est le séparateur décimal, de sorte que `1,234.5` est refusé.

### Boîte de dialogue Add tag

Choisissez l'**Area** (registre de maintien, registre d'entrée, bobine ou entrée discrète) et saisissez l'**Address**, dans la numérotation
qu'affiche le menu Options. La zone est vide et l'adresse est en blanc à l'ouverture de la boîte de dialogue. Le bouton **Add**
reste désactivé tant que les deux ne sont pas valides et que l'étiquette ne partage pas un registre avec une étiquette existante.
Une ligne rouge indique l'étiquette avec laquelle il y a chevauchement. Le nom, le type, l'ordre des octets, l'unité et Writable sont facultatifs.
Pour une bobine ou une entrée discrète, le type est fixé à `bool` et il n'y a pas d'ordre des octets.
Un nom laissé en blanc devient `Tag <id>`.

Lorsque vous êtes connecté, la boîte de dialogue lit le registre pour vous :

- **Read** affiche le registre brut et ses voisins (en hexadécimal), ainsi que leur signification comme valeur 16 bits
  et comme `float32` dans les deux sens. Elle s'exécute aussi d'elle-même peu après que vous avez changé la
  zone ou l'adresse, ou lorsque vous vous connectez. Les voisins qui appartiennent à une autre étiquette ne sont pas lus.
- Pour une bobine ou une entrée discrète, **Read** affiche l'état sous la forme `ON` ou `OFF`, et **Detect
  encoding** est désactivé : un bit n'a pas de codage à détecter.
- **Detect encoding** tranche entre une valeur 16 bits et un `float32`, à l'adresse indiquée ou un registre
  plus tôt. S'il s'agit probablement d'un `float32`, la boîte de dialogue d'encodage s'ouvre (voir Détection de l'encodage). Lorsque vous
  l'appliquez, la boîte de dialogue définit le type, l'ordre des octets et, au besoin, l'adresse un registre
  plus tôt. Certains appareils refusent de lire un seul registre d'une valeur 32 bits. Detect lit alors
  la paire à la place et l'indique. Un registre qui vaut 0 ne permet pas de trancher : réessayez lorsque la valeur
  n'est pas 0. Si un voisin ne peut pas être lu, Detect ne peut pas exclure un `float32` et le dit : choisissez
  le type vous-même.
- Une étiquette ajoutée avec la réponse de Detect est confirmée, pourvu que vous n'ayez pas modifié ensuite la zone, l'adresse, le
  type ou l'ordre des octets. La boîte de dialogue d'encodage ne s'affiche pas une deuxième fois. Autrement, l'étiquette
  est vérifiée comme toute autre nouvelle étiquette.

Lorsque vous n'êtes pas connecté, la boîte de dialogue ne peut rien lire : elle ajoute l'étiquette telle que vous l'avez définie. L'étiquette
est vérifiée à la connexion, comme toute autre nouvelle étiquette. Cancel n'ajoute rien. La nouvelle ligne est sélectionnée.

## Écrire des valeurs

Les écritures sont envoyées au serveur entre les cycles de scrutation. Seules les étiquettes de registre de maintien et de bobine dont **Writable** est coché
peuvent être écrites. Les registres de maintien peuvent être de n'importe quel type (16 bits ou 32 bits) ; les
bobines sont décrites dans [Écrire une bobine](#écrire-une-bobine).

### Un registre

1. Connectez-vous d'abord. Sans connexion, la barre d'état affiche « Not connected » et rien n'est envoyé.
2. Double-cliquez sur la cellule **Value** d'une étiquette accessible en écriture et saisissez une valeur en unités mises à l'échelle (et non le
   nombre brut).
3. Répondez à la question de confirmation. Son titre est « Write to 'Setpoint'? » et elle indique la **Current value**
   (ou « unknown »), la **New value** en gras et, lorsque l'étiquette a des limites, les **Limits**. Une petite
   note au bas donne le registre, le type et la valeur brute, par exemple « HR 100 · int16 ·
   raw 125 ». L'unité est aussi affichée, lorsque l'étiquette en a une.

La valeur est convertie en entier brut par l'inverse du gain et du décalage, puis arrondie à l'entier
le plus proche. Si la valeur brute est hors de la plage du type (-32768..32767 pour `int16`,
0..65535 pour `uint16` ; la plage finie de `float32`, et les plages de `int32` et `uint32`, pour les types
32 bits), un avertissement s'affiche et rien n'est envoyé. L'écriture d'un seul registre 16 bits utilise FC06 (Write Single Register).

Pour une étiquette 32 bits, la valeur est encodée dans deux registres selon l'ordre des octets de l'étiquette, et la
confirmation nomme les registres, le type et l'ordre des octets dans sa note, par exemple « HR 6639-6640 ·
float32 ABCD · raw 0x42480000 ». Les deux registres sont envoyés dans une seule requête FC16
(Write Multiple Registers), de sorte que le régulateur ne voit jamais une demi-valeur. Tout ce qui dépasse
un registre de 16 bits (toute valeur 32 bits, et Write selected avec plusieurs registres) est envoyé
de cette façon. Si un appareil rejette la requête avec l'exception Modbus 1 (« Illegal function »), c'est qu'il n'accepte
pas FC16. Le logiciel affiche alors un avertissement, « The device rejected the write of ... », qui le précise et indique
que rien n'a été écrit. Un tel appareil ne peut pas être utilisé pour les valeurs 32 bits ni pour les écritures de plusieurs registres.

La barre d'état affiche « Writing ... », puis « Write OK: <name> » ou « Write failed: <reason> ». Un échec
définit aussi la raison comme infobulle de la cellule Quality de l'étiquette. La colonne Value continue d'afficher la
valeur scrutée, de sorte qu'elle ne change que lorsque la prochaine lecture renvoie la nouvelle valeur.

### Plusieurs registres

1. Sélectionnez deux lignes ou plus. Utilisez Ctrl ou Maj pour sélectionner des lignes.
2. Cliquez sur **Write selected...**. Les lignes doivent toutes être des registres de maintien accessibles en écriture, d'adresses
   consécutives et sans doublons. Au plus 123 registres peuvent être écrits à la fois.
3. Modifiez la valeur de chaque registre. Chaque champ commence par la valeur actuelle. `72.3` et `72,3`
   sont tous deux acceptés.
4. Confirmez « Write N tags? ». Un tableau montre chaque étiquette avec sa valeur actuelle et sa nouvelle valeur, et une note donne
   les registres (par exemple « HR 100-103 · FC16 »). Tout le groupe est envoyé dans une seule requête FC16.
   Les étiquettes 16 bits et 32 bits peuvent être mélangées ; la limite de 123 registres compte des registres, pas des étiquettes.

### Écrire une bobine

Une bobine s'écrit comme un registre, mais sa valeur est `ON` ou `OFF` :

1. Cochez **Inscriptible** sur l'étiquette de la bobine (la question est la même que pour un registre de
   maintien, voir [Rendre une étiquette accessible en écriture](#rendre-une-étiquette-accessible-en-écriture)).
   Une bobine qui n'a pas de valeurs prédéfinies reçoit alors **Rapide A** = `ON` et **Rapide B** = `OFF`, que
   vous pouvez modifier ou vider.
2. Connectez-vous. Double-cliquez sur la cellule **Valeur** et choisissez `ON` ou `OFF`. La cellule accepte
   aussi `1` et `0`, ainsi que `true` et `false`.
3. Confirmez la question, par exemple « Basculer « Pompe » à ON ? ». Elle indique l'**État actuel** (ou
   « inconnu ») et le **Nouvel état**, et sa note donne la bobine, par exemple « CO 12 · FC05 ».

L'écriture d'une bobine utilise FC05 (Write Single Coil). Les mêmes vérifications que pour un registre
s'appliquent : une connexion, et une bonne lecture depuis que l'étiquette a été rendue inscriptible (la
première écriture est refusée d'ici là). Une bobine n'a ni limites Min/Max ni vérification du codage.

**Écrire la sélection...** fonctionne aussi pour deux bobines inscriptibles ou plus, d'adresses consécutives
(jusqu'à 1968 à la fois). Les registres et les bobines ne peuvent pas être mélangés dans une même sélection.
Chaque bobine reçoit un choix `ON`/`OFF`, et tout le groupe est envoyé dans une seule requête FC15 (Write
Multiple Coils). Si un appareil n'accepte pas FC15, le logiciel l'indique.

Le journal des écritures affiche `FC05` ou `FC15` pour les écritures de bobines, l'ancien et le nouvel état
sous la forme `ON`/`OFF`, et `1` ou `0` pour chaque bobine dans la colonne Raw.

### Écritures rapides

Les écritures rapides sont des écritures en un clic de valeurs prédéfinies, pour les consignes que vous changez souvent (par exemple
une valeur « marche » et une valeur « arrêt »).

1. Définissez les valeurs prédéfinies dans le tableau des étiquettes : saisissez une valeur dans la cellule **Quick A** et/ou **Quick B** d'une
   étiquette accessible en écriture, en unités mises à l'échelle. Videz la cellule pour supprimer la valeur prédéfinie. Quick A et Quick B sont
   en lecture seule pour les étiquettes qui ne sont pas accessibles en écriture. Une valeur prédéfinie hors des limites **Min**/**Max** de l'étiquette est
   refusée au moment où vous la saisissez.
2. Ouvrez le panneau **Quick write** (à droite, regroupé en onglets avec Cursors et Analysis ; rouvrez-le à partir du menu View).
   Il liste chaque étiquette accessible en écriture qui a une valeur prédéfinie, avec son nom, sa valeur en direct et un bouton par
   valeur prédéfinie : **A: <value>** et **B: <value>** (**A: ON** et **B: OFF** pour une bobine). Les boutons sont désactivés lorsque vous n'êtes pas connecté.
3. Cliquez sur un bouton. Une question demande confirmation, par exemple « Write 1000 to HR 100
   'Setpoint'? ». L'écriture est ensuite envoyée comme l'écriture d'une seule étiquette (vérification de la plage ; une étiquette 32 bits est envoyée dans
   une seule requête FC16).

Pour les étiquettes 16 bits, la confirmation comporte une case à cocher **Don't ask again this session**. La cocher et
confirmer envoie l'écriture, et les écritures rapides suivantes vers des étiquettes 16 bits se font sans question jusqu'au
redémarrage du logiciel. Pour que la question soit posée de nouveau, cochez **Options > Confirm quick writes**, qui est cochée au démarrage
du logiciel. Décocher cette option envoie les écritures rapides 16 bits sans demander.

Les écritures rapides vers des étiquettes **32 bits** (`int32`, `uint32`, `float32`) demandent toujours une confirmation, quel que soit
le réglage de Options ; la case à cocher n'est pas affichée pour elles.

Les écritures à partir de la colonne Value et de **Write selected...** demandent toujours une confirmation. La case à cocher
**Don't ask again** n'a aucun effet sur elles.

### Sécurité des écritures

Avant l'envoi d'une écriture, le logiciel effectue les vérifications suivantes, dans cet ordre. Une vérification échouée affiche un
avertissement et rien n'est envoyé :

1. **Connecté.** Sans connexion, rien n'est envoyé.
2. **Limites.** Si l'étiquette a une limite **Min** et/ou **Max**, la valeur doit s'y trouver. L'avertissement
   nomme la valeur, l'étiquette et ses limites, par exemple « 150 °C is outside the limits of 'Setpoint'. »
   suivi de « 'Setpoint' accepts 0 to 100 °C. Nothing was written. »
3. **Lecture valide (étiquettes 32 bits seulement).** Une écriture 32 bits exige une lecture actuelle valide (Good) de cette étiquette. Si
   la dernière lecture n'était pas Good, ou s'il n'y en a pas encore, l'écriture est refusée (« No valid reading of
   'Setpoint' yet. »). L'avertissement liste ce qu'il faut vérifier : la connexion, le numéro de registre, ainsi que le
   type et l'ordre des octets. Un mauvais réglage fait généralement échouer les lectures ou les rend aberrantes.
4. **Plage.** La valeur doit tenir dans le type de l'étiquette (par exemple -32768..32767 pour `int16`).
5. **Plausibilité (`float32` seulement).** Si la valeur actuelle d'une étiquette `float32` est invraisemblable (pas un
   nombre fini, d'une grandeur supérieure à 1e9, ou inférieure à 1e-6 sans être nulle), un avertissement supplémentaire
   s'affiche. Il explique que l'ordre des octets ou le numéro de registre est probablement mauvais, et l'écriture
   n'a lieu que si vous cliquez sur **Write anyway**. Cancel est le bouton par défaut. Un mauvais ordre des octets
   ou un mauvais registre rend la lecture absurde, de sorte que cet avertissement permet souvent de repérer l'erreur avant
   une écriture.

Ensuite, la confirmation affiche la **Current value** (la dernière bonne lecture, ou « unknown ») et la
**New value**. Lorsque l'étiquette a des limites, elle affiche aussi les **Limits**, par exemple « 0 to 2000 ». Lisez la valeur actuelle avant de confirmer : si elle n'est pas celle que vous attendez, cliquez sur **No**.

**Vérifier les écritures avant d'utiliser un appareil réel.** Démarrez le serveur de test avec `--log-writes` (voir
le guide du serveur de test) : il affiche chaque écriture reçue, avec les registres en hexadécimal et la
valeur décodée dans chaque ordre des octets. Ajoutez une étiquette `float32` de type holding accessible en écriture à l'adresse 110, avec l'ordre des octets
que vous prévoyez d'utiliser, écrivez une valeur, et vérifiez que le journal montre cette valeur sous le même ordre
des octets, et que les écritures refusées (hors des limites, sans lecture) ne produisent aucune ligne.

Les limites sont un filet de sécurité, et non un substitut à la vérification des plages propres au régulateur. Réglez-les sur les
plages que votre régulateur accepte pour ce paramètre (voir la section sur le CM50 ci-dessous).

Les réglages qui évitent qu'une installation partagée soit modifiée par erreur (réglages de registre verrouillés, verrou
de l'enseignant, avertissements sur les étiquettes accessibles en écriture et journal des écritures) sont décrits dans
[Sécurité en classe](#sécurité-en-classe).

## Sécurité en classe

Ces réglages préviennent les accidents sur une installation partagée, par exemple un élève qui modifie le registre
d'une étiquette, ou qui rend accessible en écriture un registre d'entrée, sans le vouloir. Ils n'empêchent pas une
modification délibérée par quelqu'un qui connaît le logiciel.

### Réglages de registre verrouillés pendant la connexion

Pendant la connexion, les réglages de registre d'une étiquette existante ne peuvent pas être modifiés : **Area**,
**Address**, **Type**, **Byte order** et **Writable**. Leurs cellules sont grisées, et le survol de l'une d'elles affiche
« Disconnect to change the register settings ». Déconnectez-vous pour les modifier.

Modifier le registre d'une étiquette pendant qu'elle est lue et écrite change ce qu'affiche la tendance et l'endroit où
vont les écritures. La modification se fait donc lorsque la connexion est coupée.

Les opérations suivantes restent possibles pendant la connexion :

- **Add** : ajouter une étiquette. La boîte de dialogue Add tag fonctionne comme d'habitude, et la nouvelle étiquette
  est vérifiée comme les autres.
- **Detect encoding...** sur une étiquette 32 bits. Appliquer sa réponse peut modifier les réglages de registre. Si
  l'étiquette était accessible en écriture, **Writable** est alors décoché (voir
  [Writable désactivé lorsqu'un registre change](#writable-désactivé-lorsquun-registre-change)).
- **Name**, **Unit**, **Gain**, **Offset**, **Plot**, **Axis**, **Color**, **Min**, **Max**, **Quick A** et **Quick B**.

L'option **Options > Use 1-based register numbers** est désactivée pendant la connexion. Modifiez-la après vous être déconnecté.

### Verrou de l'enseignant

L'enseignant peut verrouiller la configuration des étiquettes, afin que les registres et les réglages d'écriture ne puissent
pas être modifiés depuis le logiciel.

1. Choisissez **Options > Lock tag configuration**. L'option est cochée, et la barre d'état affiche l'étiquette
   **Tags locked** tant que le verrou est actif.
2. Enregistrez le projet (**File > Save**). Le verrou est conservé dans le fichier du projet, sous la forme
   `"locked": true`, et il est appliqué à l'ouverture du projet. Un verrou non enregistré n'est pas dans le fichier :
   **enregistrez le projet après l'avoir verrouillé**.

Lorsque la configuration des étiquettes est verrouillée :

- **Area**, **Address**, **Type**, **Byte order**, **Gain**, **Offset**, **Writable**, **Min**, **Max**, **Quick A**
  et **Quick B** ne peuvent pas être modifiés. Leur info-bulle affiche « The tag configuration is locked
  (Options > Lock tag configuration) ».
- **Add**, **Duplicate** et **Remove** sont désactivés, et la boîte de dialogue Add tag ne s'ouvre pas.
- L'application d'une réponse de **Detect encoding...** est refusée. Vous pouvez tout de même ouvrir la boîte de
  dialogue pour lire l'encodage.
- **Options > Use 1-based register numbers** est désactivé.

Restent possibles : les écritures vers les étiquettes accessibles en écriture, dans leurs limites **Min** et **Max**,
**Name**, **Unit**, **Plot**, **Axis** et **Color**, le masquage des colonnes, les curseurs et l'analyse.

Pour déverrouiller, décochez **Options > Lock tag configuration**. La question « Unlock the tag configuration?
Students can then change registers and make tags writable. » demande une confirmation. Cliquez sur **Unlock** pour
déverrouiller, ou sur **Cancel** (le bouton par défaut) pour conserver le verrou.

Le verrou prévient les accidents. Il n'empêche pas une modification délibérée : un fichier de projet `.mbproj` est un
simple texte JSON, et quiconque peut l'ouvrir dans un éditeur de texte et modifier `"locked"`. Ne considérez pas le verrou
comme une mesure de sécurité.

### Writable désactivé lorsqu'un registre change

Si l'**Area**, l'**Address**, le **Type** ou le **Byte order** d'une étiquette accessible en écriture change, l'étiquette
n'est plus accessible en écriture. **Writable** est décoché en même temps, et une boîte de message affiche l'ancien et le
nouveau registre :

> 'Setpoint' is no longer writable.
> Was: HR 6639-6640 · float32 ABCD
> Now: HR 5009-5010 · float32 ABCD
> Tick Writable again to write to the new register.

Ainsi, une étiquette accessible en écriture ne peut pas écrire silencieusement dans un autre registre après avoir été déplacée.
L'avertissement apparaît lorsque vous modifiez le tableau et lorsque vous appliquez **Detect encoding...**.

### Rendre une étiquette accessible en écriture

Cocher **Writable** demande d'abord une confirmation. La question est « Make 'Setpoint' writable? » et indique le
registre, par exemple « HR 5009-5010 · float32 ABCD », en rappelant que les valeurs saisies dans sa cellule Value sont
alors écrites dans l'appareil. Cliquez sur **Make writable** pour continuer. **Cancel** est le bouton par défaut.
Ajouter une étiquette avec **Writable** coché dans la boîte Add tag pose la même question.

Si l'étiquette était un registre d'entrée plus tôt dans la même session (ou, dans la boîte Add tag, si une étiquette
d'entrée utilise déjà ce numéro), la question précise aussi : « This tag was an
input register (IR 5009-5010). The holding register with the same number can be a different value in the device. »
Vérifiez la valeur affichée sur le régulateur avant d'écrire.

Une étiquette accessible en écriture a aussi besoin d'une lecture valide avant sa première écriture, y compris les étiquettes
16 bits. Après avoir coché **Writable** sur une étiquette, la première écriture est refusée tant que l'étiquette n'a pas eu
une lecture Good à son registre actuel : « No valid reading of 'Setpoint' since it was made writable. » Le message indique
qu'aucune écriture n'a été faite et énumère ce qu'il faut vérifier : le numéro de registre, la zone (Area) et le type. Connectez-vous,
attendez une lecture Good, puis écrivez. Il en va de même pour toutes les étiquettes accessibles en écriture après chaque
nouvelle connexion, puisqu'elle peut joindre un autre appareil : les écritures attendent la première lecture Good
(habituellement en moins d'une période de lecture).

### Write log

**View > Write log** affiche le panneau Write log en bas, en onglets avec Tags. Il liste chaque écriture envoyée à
l'appareil pendant la session. L'écriture la plus récente est en bas, et le tableau défile jusqu'à elle, sauf si vous
êtes remonté pour lire des lignes plus anciennes.

| Colonne | Signification |
|---|---|
| Time | Moment de l'envoi de la requête (heures, minutes, secondes et millisecondes). |
| Tag | Le nom de l'étiquette. |
| Register | Les numéros de registre, selon la numérotation de **Options** (par exemple `HR 5009-5010`). |
| FC | `FC06` (un registre) ou `FC16` ; `FC05` (une bobine) ou `FC15` pour les bobines. |
| Old → New | La valeur avant l'écriture et la valeur écrite, avec l'unité ; `ON` ou `OFF` pour une bobine. |
| Raw | Les registres envoyés, en hexadécimal ; `1` ou `0` pour chaque bobine. |
| Result | `OK`, ou l'erreur, par exemple « Exception 2: Illegal data address » ou « Timeout ». Les échecs sont affichés en rouge. |

Pointez une ligne pour voir sa date, sa source (modification du tableau, sélection ou écriture rapide) et le serveur.

Seules les écritures réellement envoyées sont journalisées. Une écriture refusée (hors des limites, sans lecture, ou une
confirmation annulée) n'est pas journalisée. Une écriture restée sans réponse parce que la connexion a été perdue est
journalisée avec le résultat « No reply (disconnected) ».

Chaque écriture est aussi ajoutée immédiatement à un fichier du jour, dans
`Documents\Modbus Control\Write logs\writes-YYYY-MM-DD.csv` (par exemple `writes-2026-10-31.csv`). Le fichier est en UTF-8
avec une marque d'ordre des octets, utilise des virgules et commence par une seule ligne d'en-tête. Il peut être ouvert dans
Excel. Ses colonnes, dans l'ordre, sont :

`time`, `tag`, `tag_id`, `registers`, `function_code`, `old_value`, `new_value`, `raw`, `source`, `result`, `server`.

- **Open folder** ouvre le dossier `Write logs`.
- **Clear list** vide le tableau du panneau. Les fichiers ne sont pas touchés, et le panneau n'affiche que les écritures de
  cette session. Les écritures de chaque jour restent dans les fichiers.

Si un fichier ne peut pas être écrit, la barre d'état affiche une fois « Write log not saved » durant la session, et le
panneau affiche l'erreur en rouge. Une erreur de journalisation ne bloque pas les écritures.

### Un PV qui affiche -25 %

Sur une entrée 4-20 mA, 4 mA correspond à 0 % et 20 mA à 100 %. Un courant de 0 mA (par exemple un fil brisé, ou un
transmetteur non alimenté) donne donc exactement -25 % de l'étendue. C'est la cause typique d'une PV qui affiche soudainement
-25 %, et ce n'est pas une écriture.

Le fait que le régulateur signale le problème dépend de ses réglages. Sur un ABB CM50, vérifiez le niveau **Fault Detect** de
l'entrée analogique (une tolérance, en % de l'étendue d'ingénierie) et son réglage **Broken Sensor** (**None**, **Automatic**,
**Upscale** ou **Downscale**). Avec **Broken Sensor** à **None**, ou avec un niveau **Fault Detect** de 25 % ou plus, le
régulateur peut ne pas signaler de défaut pour 0 mA, et la PV affiche simplement -25 %. Lorsqu'il en signale un, le régulateur
affiche le diagnostic **PV 1 Failed**.

Pour savoir si l'application a écrit quoi que ce soit, ouvrez le Write log et regardez l'heure de la lecture. Une écriture vers
le régulateur y figure. S'il n'y a aucune écriture vers cette étiquette, cette application n'a pas écrit la valeur.

## Détection de l'encodage

Une valeur 32 bits peut être lue de 12 façons : `int32`, `uint32` ou `float32`, chacun avec l'un des
quatre ordres des octets. Si le type ou l'ordre des octets est incorrect, la valeur n'a aucun sens.
Un nombre à virgule flottante lu comme un entier donne un grand nombre aléatoire, et un nombre à
virgule flottante dont les mots sont inversés a généralement une grandeur erronée.

Une écriture pose le même problème en sens inverse. Une valeur écrite avec le mauvais encodage
arrive à l'appareil comme un autre nombre, et l'appareil l'accepte. La détection de l'encodage
compare les lectures de l'appareil avec les 12 encodages et détermine lequel convient. Elle décide
d'elle-même dans les cas clairs et vous pose la question quand la réponse n'est pas claire. Elle
vérifie aussi les étiquettes 16 bits qui pourraient être la moitié d'une valeur 32 bits (voir
[Une étiquette 16 bits sur la moitié d'une valeur 32 bits](#une-étiquette-16-bits-sur-la-moitié-dune-valeur-32-bits)).

La boîte de dialogue Add tag possède son propre bouton **Detect encoding**. Elle décide avant que
l'étiquette n'existe, de sorte que la nouvelle étiquette commence confirmée (voir Boîte de dialogue
Add tag).

### Détection automatique

Quand vous ajoutez une étiquette 32 bits, que vous faites passer une étiquette à 32 bits ou que vous
changez le numéro de registre d'une étiquette 32 bits, l'étiquette est **non confirmée** jusqu'à ce
que la détection donne un résultat : sa cellule Name affiche une icône d'avertissement, et les
écritures vers cette étiquette demandent d'abord une confirmation (voir Écritures vers une étiquette
non confirmée). Lorsque l'application est connectée, elle attend trois bonnes lectures de l'étiquette
puis classe les 12 encodages. Le résultat est l'un des suivants :

- **Clair, et c'est l'encodage que l'étiquette a déjà.** Les lectures le confirment : l'icône
  d'avertissement disparaît.
- **Clair, et un autre encodage convient alors que l'encodage propre à l'étiquette donne une valeur
  absurde.** L'étiquette est changée pour l'encodage qui convient, par exemple `float32 CDAB`, et la
  barre d'état l'indique. Le changement est appliqué, mais l'étiquette reste **non confirmée**.
  Vérifiez la valeur sur l'appareil avant d'écrire.
- **Clair, mais l'encodage propre à l'étiquette donne aussi une valeur plausible**, ou **ambigu.** La
  boîte de dialogue Detect encoding s'ouvre, et c'est vous qui décidez (voir ci-dessous). Par
  exemple, `int32` 17000 correspond aussi à `float32` 58.0 dans un autre ordre des octets : vous
  seul savez lequel l'appareil envoie.
- **Indéterminable.** L'application conserve les trois dernières lectures et attend un résultat clair
  ou ambigu. Entre-temps, l'étiquette reste non confirmée.

Changer seulement le type, ou seulement l'ordre des octets, d'une étiquette 32 bits ne déclenche pas
la détection. Choisir vous-même un autre ordre des octets confirme l'encodage ; changer le type
laisse la confirmation de l'étiquette telle qu'elle était.

### La boîte de dialogue Detect encoding

Faites un clic droit sur l'étiquette dans le tableau des étiquettes et choisissez **Detect
encoding...**. Cet élément est offert pour toutes les étiquettes. Pour une étiquette 32 bits, il
ouvre cette boîte de dialogue. Pour une étiquette 16 bits, il lance la vérification de la moitié
d'une valeur 32 bits (voir
[Une étiquette 16 bits sur la moitié d'une valeur 32 bits](#une-étiquette-16-bits-sur-la-moitié-dune-valeur-32-bits)),
ou, lorsque l'appareil refuse de lire le registre seul, la vérification décrite dans
[Un appareil qui refuse de lire la moitié d'une valeur 32 bits](#un-appareil-qui-refuse-de-lire-la-moitié-dune-valeur-32-bits).
La boîte de dialogue comprend les parties suivantes :

- **Les derniers registres**, en hexadécimal et avec leurs numéros de registre, par exemple
  `HR 110-111: 0x3333 0x4251`.
- **Value shown on the device (optional).** Saisissez le nombre affiché sur l'écran de l'appareil,
  par exemple `52.3`. Une unité après le nombre (`52.3 °C`), des espaces et un séparateur de milliers
  (`1,013.25`) sont acceptés. La boîte de dialogue marque alors les encodages qui donnent cette
  valeur. Une correspondance tolère le dernier chiffre saisi, ou 0.5 % de la valeur, selon la plus
  grande de ces deux marges. Saisir la valeur affichée est le moyen le plus sûr de décider. Si le
  texte n'est pas un nombre, la boîte de dialogue l'indique.
- **Le verdict**, une phrase, par exemple « float32 CDAB fits best. » ou « Several encodings are
  possible: type the value shown on the device to decide. »
- **Le tableau.** Une ligne par groupe d'encodages qui donnent les mêmes valeurs, du meilleur au
  moins bon. Les colonnes sont **Encoding** (l'encodage à utiliser ; l'infobulle énumère les autres
  qui donnent les mêmes valeurs), **Value** (la dernière lecture), **Plausibility** (Good, Possible,
  Unlikely ou Implausible) et **Match** (une coche ou No, une fois que vous avez saisi une valeur
  affichée).

Sélectionnez une ligne et cliquez sur **Apply**. Apply règle le type et l'ordre des octets de
l'étiquette et confirme l'encodage. Si vous avez saisi une valeur affichée, seule une ligne qui y
correspond peut être appliquée. Si d'autres étiquettes 32 bits ne sont pas encore confirmées et
utilisent un ordre des octets différent, la boîte de dialogue offre aussi **Also use <order> for the
other unconfirmed 32-bit tags**, qui est cochée par défaut. Cette case à cocher change seulement
leur ordre des octets, et non leur type, et ces étiquettes restent non confirmées. Les étiquettes
que vous avez réglées ou confirmées ne sont jamais modifiées par cette option.

### Quand le résultat ne peut pas être déterminé

Certaines lectures ne permettent pas de départager les encodages :

- **Registres à 0.** Tous les encodages lisent 0. Attendez une valeur, ou saisissez la valeur
  affichée sur l'appareil.
- **Petits entiers.** Les deux mêmes registres peuvent représenter deux nombres différents. Par
  exemple, le serveur de test contient `int32` 100 aux registres HR 120-121 dans l'ordre `ABCD`
  (registres `0x0000`, `0x0064`). Lus dans l'ordre `BADC`, les mêmes registres donnent 25600. Si
  l'application ne peut pas dire lequel est le bon, la boîte de dialogue énumère les deux et demande
  la valeur affichée. Saisissez 100 : seule la ligne `int32 ABCD` correspond (`uint32 ABCD` donne
  la même valeur et est énumérée avec elle).

### La vérification à la connexion

À la connexion, l'application vérifie les étiquettes 32 bits qui ont assez de bonnes lectures. Si
l'encodage actuel d'une étiquette donne des valeurs invraisemblables et qu'un autre encodage
convient beaucoup mieux, l'étiquette est marquée **non confirmée**. Un message énumère ces
étiquettes, avec deux boutons : **Review...** ouvre la boîte de dialogue pour chaque étiquette
énumérée, tour à tour, et **Close** les laisse telles quelles. Les étiquettes qui n'ont jamais eu de
bonne lecture sont ignorées.

### Une étiquette 16 bits sur la moitié d'une valeur 32 bits

Une étiquette 16 bits peut se trouver sur la moitié d'une valeur 32 bits, et elle lit alors des
nombres d'apparence ordinaire. Le serveur de test contient `float32` 52.3 dans l'ordre `CDAB` aux
registres HR 110-111 : le registre HR 110 vaut `0x3333` et HR 111 vaut `0x4251`. Une étiquette
laissée en `int16` sur HR 110 lit 13107, et une sur HR 111 lit 16977. Aucune des deux ne semble
erronée.

Une écriture vers une telle étiquette est le vrai problème. Une écriture 16 bits remplace la moitié
du nombre à virgule flottante, et l'appareil contient alors un autre nombre. Par exemple, écrire 50
dans HR 111 laisse `0x3333` dans HR 110 et `0x0032` dans HR 111. L'appareil lit ces deux registres
dans l'ordre `CDAB` comme un `float32` de 4.6e-39, ce qui est pratiquement zéro.

L'application vérifie une étiquette 16 bits dans les cas suivants :

- quand vous l'ajoutez, ou que vous changez son numéro de registre, à sa première bonne lecture
  pendant que l'application est connectée ;
- une fois pour chaque étiquette 16 bits à la connexion. Ce passage a lieu une seule fois par
  étiquette tant que la liste des étiquettes reste la même (jusqu'à ce que vous ouvriez ou démarriez
  un autre projet) : se reconnecter ne revérifie pas les mêmes étiquettes.

Chaque vérification lit une fois le registre situé en dessous et le registre situé au-dessus de
l'étiquette. Elle ne se répète pas à chaque cycle de scrutation. Un registre voisin qu'une autre
étiquette du projet utilise est ignoré : il est associé à autre chose, et une modification à cet
endroit ferait en sorte qu'une étiquette écrase une autre. Une étiquette dont le propre registre
lit 0 n'est jamais signalée. Si l'appareil ne répond pas à l'une de ces lectures (délai d'attente
dépassé, ou connexion perdue), l'application cesse de vérifier les étiquettes 16 bits jusqu'à ce que
vous ouvriez ou démarriez un autre projet, et elle l'indique dans la barre d'état. Certains appareils
coupent la connexion lors de lectures hors de leur carte de registres.

La vérification cherche un `float32` « propre » : deux registres voisins qui se lisent, dans l'ordre
`ABCD` ou `CDAB`, comme un nombre à virgule flottante de grandeur raisonnable, avec au plus 5 chiffres
significatifs, ou 6 avec au plus 2 décimales, comme 52.3, 0.5, 100 ou 1013.25.

Quand la vérification en trouve un, l'étiquette est signalée. Sa cellule Name affiche l'icône
d'avertissement, et son infobulle nomme la lecture 32 bits, par exemple « HR 110-111 read as float32
CDAB give 52.3 ». L'application demande alors quoi faire :

- **Change to float32 CDAB at HR 110** déplace l'étiquette vers HR 110 et en fait un `float32` dans
  l'ordre `CDAB`, en une seule étape. Le changement est confirmé. Le gain et le décalage reviennent à
  1 et à 0 et les valeurs rapides sont effacées, parce qu'ils étaient prévus pour la lecture 16 bits ;
  les limites d'écriture sont conservées. Le message l'indique quand l'étiquette a un gain, un
  décalage ou des valeurs rapides.
- **Keep int16** confirme que l'étiquette est bien 16 bits et retire le signalement. L'application
  retient la réponse dans le projet : l'étiquette n'est plus vérifiée automatiquement, à moins que
  vous ne changiez son numéro de registre, sa zone ou son type. **Detect encoding...** la vérifie
  quand même.
- **Decide later** laisse l'étiquette signalée.

À la connexion, les étiquettes 16 bits signalées sont énumérées dans un seul message, avec
**Review...** et **Close**. **Review...** ouvre le message pour chaque étiquette énumérée, tour à
tour. Si un autre message ou une boîte de dialogue Detect encoding est ouvert à ce moment, le
message attend et apparaît quand l'autre se ferme.

Les écritures vers une étiquette 16 bits signalée demandent d'abord une confirmation, comme celles
vers une étiquette 32 bits non confirmée (voir Écritures vers une étiquette non confirmée). Dans ce
message, **Confirm and continue** signifie que l'étiquette est bien 16 bits.

Pour revérifier une étiquette signalée, faites un clic droit sur elle et choisissez **Detect
encoding...**. Cela ne fonctionne que lorsque l'application est connectée. Si la nouvelle
vérification ne trouve aucun `float32`, l'étiquette reste signalée et un message l'indique, avec
**Keep int16** et **Decide later** : choisissez **Keep int16** lorsque l'étiquette est 16 bits. Une
vérification qui se lance d'elle-même (à la connexion, ou après le déplacement de l'étiquette) et ne
trouve rien retire un signalement qui n'a plus de lecture 32 bits pour l'appuyer, par exemple sur
une étiquette que vous avez éloignée de la paire.

La vérification a des limites :

- Deux registres 16 bits distincts peuvent former un nombre à virgule flottante propre par hasard.
  Par exemple, 16384 et 0 se lisent comme `float32` 2.0. Le point faible est une valeur placée à côté
  d'un registre vide : une valeur comprise approximativement entre 15000 et 20000 (ou un mot d'état
  comme `0x4000`) se lit souvent comme un nombre à virgule flottante propre, car 17000 à côté de 0
  se lit comme 58.0. Sur l'ensemble des valeurs 16 bits placées à côté d'un registre vide, environ
  7 % se lisent comme un nombre à virgule flottante propre (mesure faite sur les données de test).
  Les petites valeurs ordinaires et les valeurs brutes analogiques typiques ne sont presque jamais
  signalées (environ 0.5 % pour les valeurs brutes de 0 à 27648). Si cela se produit, choisissez
  **Keep int16** une fois : l'application s'en souvient dans le projet.
- Un nombre à virgule flottante qui est une mesure à pleine précision, comme 23.456789, n'est pas
  propre et n'est donc pas détecté.
- Les moitiés d'une valeur `int32` ne peuvent pas être distinguées de deux registres 16 bits
  distincts et ne sont donc pas détectées.
- Seuls les ordres de mots `ABCD` et `CDAB` sont vérifiés. Avec les ordres à octets inversés
  (`BADC`, `DCBA`), de petits nombres ordinaires à côté d'un registre vide se liraient comme des
  nombres à virgule flottante propres (63 et 0 se lisent comme 0.5), de sorte qu'un appareil qui
  inverse les octets de ses nombres à virgule flottante n'est pas vérifié.

Les étiquettes qui n'ont jamais été vérifiées s'écrivent normalement.

Pour l'essayer avec le serveur de test :

1. Démarrez le serveur de test et connectez l'application à celui-ci.
2. Ajoutez une étiquette **Holding** à l'adresse 110 avec le type `int16`. L'application la
   signale : la cellule Name affiche l'icône d'avertissement, et l'infobulle indique « HR 110-111
   read as float32 CDAB give 52.3 ». Un message s'ouvre.
3. Choisissez **Change to float32 CDAB at HR 110**. L'étiquette devient `float32` `CDAB` à HR 110 et
   lit 52.3.
4. Pour voir le déplacement, supprimez cette étiquette (sinon, ses registres HR 110-111 seraient
   utilisés par elle), puis ajoutez une étiquette `int16` à l'adresse 111, ou faites-le dans un
   nouveau projet. Choisissez **Change to float32 CDAB at HR 110** dans son message. L'étiquette est
   déplacée vers HR 110.

### Un appareil qui refuse de lire la moitié d'une valeur 32 bits

Certains régulateurs, comme l'ABB CM50, refusent de lire un seul registre d'une valeur 32 bits. Ils
répondent « Illegal data address » à une lecture de ce registre seul. Une étiquette 16 bits placée
sur un `float32` ne lit alors jamais rien, de sorte que la vérification ci-dessus ne peut pas voir
sa valeur. L'application essaie alors de lire le registre comme première et comme seconde moitié
d'une valeur 32 bits : pour une étiquette à HR 110, elle lit HR 110-111, puis HR 109-110.
Auparavant, elle lit encore une fois le registre de l'étiquette seul et ne continue que si l'appareil
répond « Illegal data address ». Quand une étiquette est refusée, les étiquettes voisines continuent
d'être lues : la scrutation se rabat sur la lecture une à une des étiquettes d'un groupe en échec.

- Si l'une de ces lectures fonctionne, l'étiquette est signalée (sa cellule Name affiche l'icône
  d'avertissement). La boîte de dialogue Detect encoding s'ouvre, avec une ligne qui explique
  pourquoi : « 'Setpoint' (HR 110, int16) can't be read alone. » et la réponse « Illegal data
  address » de l'appareil. Saisissez la valeur affichée sur l'appareil dans **Value shown on the
  device (optional)** pour choisir l'encodage, puis cliquez sur **Apply**. L'étiquette est déplacée
  au début de la valeur 32 bits, son type est changé et l'encodage est confirmé. Le gain, le
  décalage et les valeurs rapides sont réinitialisés, comme dans la section précédente.
- **Cancel** laisse l'étiquette signalée. Les écritures vers celle-ci demandent d'abord une
  confirmation.
- Si aucune des deux lectures ne fonctionne, le registre n'existe probablement pas. Rien ne change.
  Detect encoding... indique alors que le registre ne peut pas être lu seul ni comme partie d'une
  valeur 32 bits, et vous demande de vérifier le numéro de registre.

La vérification s'exécute quand vous ajoutez ou déplacez une étiquette 16 bits, une fois par session
à la connexion, et quand vous choisissez **Detect encoding...** dans le menu du clic droit, ce qui
fonctionne pour toutes les étiquettes.

Pour l'essayer avec le serveur de test, démarrez-le avec `--strict-32bit`, par exemple
`build\msvc-debug\bin\modbus_test_server.exe --port 1502 --strict-32bit`,
et connectez l'application à celui-ci. Ajoutez une étiquette **Holding** à l'adresse 110 avec le
type `int16`. La lecture de HR 110 seul est refusée, la lecture de HR 110-111 fonctionne, et la
boîte de dialogue Detect encoding s'ouvre avec l'explication. Saisissez `52.3` dans **Value shown on
the device**, sélectionnez la ligne `float32 CDAB` et cliquez sur **Apply**. L'étiquette devient
`float32` `CDAB` à HR 110 et lit 52.3.

### Écritures vers une étiquette non confirmée

Avant une écriture vers une étiquette 32 bits dont l'encodage n'est pas confirmé, l'application
demande d'abord une confirmation. Le message indique, par exemple, « The encoding of 'Setpoint' is
not confirmed. » et montre ce que l'étiquette lit (52.3 °C) et l'encodage avec lequel elle le lit
(float32 CDAB, HR 110-111), puis avertit qu'une écriture enverrait une valeur erronée si l'encodage
est incorrect. Il comporte trois boutons :

- **Confirm and continue** confirme l'encodage et poursuit avec les autres vérifications d'écriture
  et la confirmation habituelle.
- **Detect encoding...** ouvre la boîte de dialogue. Rien n'est écrit.
- **Cancel** est le choix par défaut. Rien n'est écrit.

Si vous écrivez plusieurs étiquettes à la fois et que certaines ne sont pas confirmées, un seul
message les énumère toutes, et **Confirm and continue** les confirme toutes.

### Ce qui confirme un encodage

Un encodage est confirmé lorsque :

- vous cliquez sur **Apply** dans la boîte de dialogue Detect encoding ;
- vous cliquez sur **Confirm and continue** dans le message d'écriture ;
- vous choisissez vous-même un autre **Byte order** pour l'étiquette ;
- la détection automatique constate que les lectures correspondent à l'encodage que l'étiquette a
  déjà ;
- pour une étiquette 16 bits signalée, vous cliquez sur **Change to float32 CDAB at HR 110** ou sur
  **Keep int16** dans son message (**Keep int16** est aussi enregistré dans le projet).

Une étiquette que la détection automatique a changée reste non confirmée, avec son icône
d'avertissement, jusqu'à ce que l'un de ces événements se produise.

### Essai avec le serveur de test

1. Démarrez le serveur de test et connectez l'application à celui-ci.
2. Ajoutez une étiquette **Holding** à l'adresse 110 avec le type `float32` et l'ordre des octets
   `ABCD`. Le serveur de test contient `float32` 52.3 dans l'ordre `CDAB` aux registres HR 110-111.
3. Après trois lectures, l'application détecte `float32 CDAB`, y change l'étiquette et affiche
   l'icône d'avertissement sur la cellule Name.
4. Faites un clic droit sur l'étiquette, choisissez **Detect encoding...**, saisissez `52.3` dans
   **Value shown on the device** et cliquez sur **Apply**. La ligne float32 CDAB correspond, et
   l'icône d'avertissement disparaît.

Si vous choisissez plutôt `CDAB` vous-même, votre choix confirme l'encodage et la détection s'arrête
pour cette étiquette. La boîte de dialogue reste accessible depuis le menu du clic droit, et saisir
52.3 montre la même correspondance.

## Tendance

La tendance montre chaque étiquette tracée sous forme d'une courbe, de la couleur de l'étiquette.
L'axe X représente le temps en secondes, depuis la première connexion de cette exécution (voir
Enregistrement des données). L'axe Y de gauche montre la valeur mise à l'échelle des étiquettes dont
**Axis** est réglé à `Left`.

### Axe Y de droite

Les étiquettes dont **Axis** est réglé à `Right` (tableau des étiquettes) sont tracées par rapport à
un second axe Y, à droite du graphique. Utilisez-le pour une étiquette dont l'unité ou la plage
diffère de celles des autres, par exemple une température à côté d'une position de vanne.

- Les deux axes Y sont mis à l'échelle séparément. Chacun s'ajuste seulement à ses propres courbes,
  de sorte qu'une étiquette à droite ne change pas l'axe de gauche, et inversement.
- Le titre de chaque axe énumère les unités de ses étiquettes. L'axe de droite n'est affiché que
  lorsqu'au moins une étiquette tracée l'utilise.
- **Fit Y** ajuste chaque axe à ses propres étiquettes.

Vous pouvez aussi fixer la plage de chaque axe : voir [Plages des axes Y](#plages-des-axes-y).

Commandes au-dessus du graphique :

- **Window** : 60 s (par défaut), 5 min, 30 min ou All. Dans une fenêtre de temps, l'affichage suit
  les données les plus récentes. All montre tout ce qui est en mémoire.
- **Pause** / **Run** : Pause fige l'affichage pendant que l'enregistrement des données se poursuit.
  Run revient aux données les plus récentes. Un axe Y dont la plage est fixée la conserve ; un axe
  Auto continue de se mettre à l'échelle automatiquement.
- **Place cursors**, **Clear cursors** : voir Curseurs.
- **Y axes** : un menu pour régler la plage de l'axe Y de gauche ou de droite (voir
  [Plages des axes Y](#plages-des-axes-y)).
- **Fit Y** : ajuste les deux axes Y aux données visibles et remet les deux en Auto, de sorte qu'ils
  continuent de s'ajuster tant que l'affichage suit les données.
- **Clear data** : efface toutes les données enregistrées (après une confirmation s'il y en a),
  efface les curseurs et ramène l'axe du temps à 0. La connexion reste telle quelle.

Souris :

| Action | Effet |
|---|---|
| Molette de la souris | Zoom sur l'axe du temps (X). |
| Molette de la souris sur un axe Y | Zoom sur cet axe seulement, autour de la valeur sous le pointeur, et fixe sa plage. |
| Shift + molette de la souris | Zoom sur les deux axes Y et les fixe. Seul l'axe de gauche change quand aucune étiquette tracée n'utilise l'axe de droite. |
| Glisser avec le bouton droit | Déplace la vue. Une plage Y fixée est déplacée aussi. |
| Clic droit sur un axe Y | Ouvre le menu de l'axe (voir [Plages des axes Y](#plages-des-axes-y)). |

Le zoom et le déplacement de la vue mettent la tendance en pause. Appuyez sur Fit Y pour remettre les
axes Y à l'échelle automatique.

Cliquez sur le nom d'une étiquette dans la légende sous le graphique pour masquer ou afficher sa
courbe. La légende affiche les noms sous la forme `name [unit]`.

Quand des données manquent (déconnexion, lecture échouée ou mauvaise qualité), la ligne est
interrompue.

### Plages des axes Y

Chaque axe Y est soit **Auto**, soit **fixé**. Un axe Auto s'ajuste aux données visibles et les suit
quand elles bougent. Un axe fixé garde la plage que vous lui avez donnée, quoi que fassent les
données : un niveau qui varie entre 40 et 60 % reste dans un cadre stable (par exemple 0 à 100 %).
Seul l'axe du temps défile.

Pour régler une plage :

- Faites un clic droit sur un axe Y, ou ouvrez le bouton **Y axes** au-dessus du graphique et choisissez
  **Left** ou **Right**. Les deux sous-menus ont les mêmes éléments. **Right** est désactivé tant
  qu'aucune étiquette tracée n'utilise l'axe de droite.
- **Set range...** demande un minimum et un maximum, remplis avec la plage actuellement visible. OK
  n'est accepté que si le minimum est inférieur au maximum.
- **0 to 100** fixe l'axe de 0 à 100, pour une valeur en pourcentage.
- **Auto** remet l'axe à l'échelle automatique.

La souris fonctionne aussi. La molette sur un axe Y fait un zoom sur cet axe, autour de la valeur sous
le pointeur, et le fixe à la nouvelle plage. Shift + molette sur le graphique fait de même pour les deux
axes Y. Le glissement avec le bouton droit déplace aussi une plage fixée. La molette seule sur le
graphique fait toujours un zoom sur l'axe du temps.

**Fit Y** ajuste les deux axes aux données visibles et remet les deux en Auto. **Run** conserve les
plages fixées. Un changement d'étiquettes ne les modifie pas non plus.

Les plages sont enregistrées dans le projet (voir [Projets](#projets)) : elles reviennent à la prochaine
ouverture.

## Curseurs

Jusqu'à six curseurs verticaux, **C1** (rouge) à **C6**, marquent des instants sur la tendance. **C1** et
**C2** gardent leur rôle : le panneau [Analysis](#analyse-réponse-à-léchelon) les utilise, et le panneau
Cursors compare C1 à C2 par défaut. **C3** à **C6** sont des curseurs supplémentaires pour lire d'autres
instants. Leurs couleurs sont le vert (C3), le violet (C4), l'orange (C5) et le brun (C6).

- **Place cursors** (bascule sur la tendance) : chaque clic place le prochain curseur libre à cet instant.
  Sans curseur, ou avec seulement C1 ou C2, les clics placent C1 puis C2, et le placement s'arrête.
  Avec C1 et C2 placés, un clic ajoute le prochain curseur libre (C3, puis C4, jusqu'à C6) et le
  placement s'arrête. Appuyez sur Échap, ou cliquez de nouveau sur **Place cursors**, pour arrêter le
  placement. Quand les six sont placés, le placement ne fait rien.
- **Déplacer un curseur** : appuyez sur le bouton gauche à moins de 5 pixels de la ligne d'un curseur
  et faites glisser. Cela fonctionne pendant un zoom ou une pause. Quand deux lignes sont à moins de
  5 pixels, c'est celle au numéro le plus élevé qui bouge.
- **Retirer un curseur** : utilisez le bouton de retrait de ce curseur dans le [panneau Cursors](#panneau-cursors).
- **Clear cursors** : supprime tous les curseurs.

Placer ou déplacer un curseur met la tendance en pause, de sorte que le curseur reste là où vous
l'avez mis.

### Panneau Cursors

- Une ligne par curseur, par exemple `C1  12.300 s`, avec le nom dans la couleur du curseur. Chaque
  ligne a un bouton de retrait (info-bulle « Remove C1 », etc.) qui supprime ce curseur.
- La paire comparée : deux listes déroulantes, le premier et le deuxième curseur, avec C1 et C2 par
  défaut. Si un curseur choisi est retiré, la paire revient aux deux plus petits curseurs existants.
  Sous elles, `Δt = 3.500 s` est l'instant du deuxième curseur moins celui du premier, et
  `1/Δt = 0.2857 Hz`. Δt est négatif quand le deuxième curseur est plus tôt, et 1/Δt est affiché comme
  une fréquence positive. Un tiret (—) signifie que la paire est incomplète, ou que Δt vaut 0 pour 1/Δt.
- Sans curseur, le panneau affiche « No cursors. Use Place cursors on the Trend to place them. »
- Tableau : une ligne par étiquette tracée, avec une colonne `Y@Cn` pour chaque curseur (dans la couleur
  du curseur), puis `ΔY C1→C2` pour la paire comparée (la colonne est omise quand la paire est
  incomplète). Chaque valeur Y est le dernier échantillon enregistré à l'instant du curseur ou avant. Un
  tiret signifie qu'il n'y a pas d'échantillon de ce genre, ou que l'échantillon était manquant.
- Le texte de lecture (utilisé par l'image du graphique) donne les mêmes valeurs.

## Exportation

### Image du graphique

Export > Graph image... (Ctrl+E).

- **File** : saisissez un nom se terminant par `.png`, `.svg` ou `.pdf`. Browse... ajoute
  l'extension pour vous. Les autres extensions sont refusées.
- **Width** et **Height** : 16..20000 px. La valeur par défaut est la taille actuelle du graphique.
- **Resolution** : 36..1200 dpi, 96 par défaut. Elle détermine les métadonnées du PNG et la
  résolution du SVG, et la taille de page du PDF est la taille en pixels divisée par la résolution.
- **Title** : texte en gras, dessiné au-dessus du graphique. Vide (par défaut) signifie pas de titre.
- **Include legend** : cochée par défaut. Décochée, la légende est omise de l'image.
- **Include cursors** : offerte lorsqu'un curseur est placé. Décochée, elle masque les lignes des
  curseurs. L'image dessine tous les curseurs placés (jusqu'à C6).
- **Include cursor readout** : offerte lorsqu'un curseur est placé. Dessine le texte du panneau
  Cursors dans un encadré. Cochée par défaut.
- **Include Analysis results** : offerte lorsque le panneau Analysis a un résultat valide. Dessine le
  résumé de l'analyse (K, L, T et l'erreur d'ajustement, ou Kv et L pour un procédé intégrateur, ou les nombres en boucle fermée quand la zone Closed loop est affichée, ou Ku et Pu quand la zone Ultimate test est affichée ; voir [Analysis](#analyse-réponse-à-léchelon))
  dans le même encadré, après le texte des curseurs, séparé par une ligne vide. Cochée par défaut.
- **Readout position** : l'emplacement de l'encadré. **Below the graph** est la valeur par défaut : l'image
  grandit de la hauteur de l'encadré, de sorte que rien ne couvre les courbes. Les autres choix sont
  **Top left**, **Top right**, **Bottom left** et **Bottom right**, qui dessinent l'encadré à l'intérieur du
  graphique, dans ce coin. L'encadré est désactivé quand aucun des deux textes n'est inclus.

Les choix (sauf le nom du fichier et la taille) sont mémorisés pour l'exportation suivante.

L'image montre le graphique tel qu'il est à l'écran, y compris le zoom et le déplacement de la vue
actuels.

### Données (CSV)

Export > Data (CSV)... (Ctrl+Shift+E).

- **Scope** : All recorded data (par défaut), ou Between cursors. Between cursors est offert lorsque
  les deux curseurs sont placés. Cette option inclut les lignes dont l'instant se situe entre les
  deux instants des curseurs, bornes comprises.
- **Delimiter** : virgule ou point-virgule. La valeur par défaut est le point-virgule lorsque le
  séparateur décimal de Windows est la virgule, et la virgule dans le cas contraire. Votre choix est
  mémorisé.
- **File** : `trend.csv` par défaut, dans votre dossier Documents. `.csv` est ajouté s'il manque.

Le fichier comporte une colonne par étiquette qui a des données enregistrées, y compris les
étiquettes dont Plot est décochée. L'en-tête est `timestamp,elapsed_s,<name> [<unit>],...` (la
partie de l'unité est omise lorsqu'elle est vide).

- Encodage UTF-8, fins de ligne CRLF.
- `timestamp` est l'heure locale avec les millisecondes et le décalage UTC, par exemple
  `2026-10-09T14:03:12.250-04:00`.
- `elapsed_s` est le nombre de secondes depuis le début de la base de temps, avec 3 décimales.
- Les valeurs sont les valeurs mises à l'échelle, avec `.` comme séparateur décimal. Un échantillon
  manquant est une cellule vide.

### Rapport de laboratoire (PDF)

Export > Lab report (PDF)... produit un PDF d'un seul fichier qu'un étudiant peut remettre. Cet élément
est toujours activé. Il rend compte de la zone d'Analysis affichée (Open loop, Closed loop ou Ultimate
test) : choisissez donc la zone et placez les curseurs d'abord. Une boîte de dialogue demande ce qu'il
faut y mettre :

- **Students** (un ou plusieurs noms), **Group**, **Title** (« Lab report » par défaut) et **Comments**
  (texte libre ; une ligne vide commence un nouveau paragraphe).
- Les sections à inclure. Une section que la zone affichée n'a pas est désactivée, et son infobulle
  dit pourquoi.
- Le format de page, **Letter** ou **A4**.

Cliquez sur OK (**Export PDF...**), puis donnez un nom de fichier. Le nom par défaut est le nom du
projet suivi de « lab report.pdf », dans le dossier de votre dernier rapport de laboratoire (Documents la
première fois). Les choix sont mémorisés pour le rapport suivant, sauf les commentaires. Si le graphique
ne peut pas être dessiné, le rapport l'indique à sa place.

Le rapport contient, dans cet ordre :

- Un en-tête avec le titre, les étudiants, le groupe, la date, le nom du projet, le serveur (hôte,
  port et unité de la barre de connexion), la version de Modbus Control et la zone d'Analysis.
- Les commentaires.
- Le **graphique** : Trend tel que l'exportation de l'image du graphique le dessine, avec les curseurs,
  les superpositions de l'analyse et l'encadré de lecture.
- Les sections de la zone affichée : **Settings** (signaux, curseurs, réglages de la méthode ou de
  l'essai), **Results** (le tableau des résultats), **Checks** (les avertissements, ou « No problems found. »),
  **Tuning** (le tableau de réglage, dans la forme choisie dans le groupe Controller), et **Performance**
  (le tableau mesuré et prédit, zone Closed loop seulement) ou **Kept results** (les échelons conservés,
  zone Open loop seulement).
- Le **journal des écritures** : les écritures envoyées à l'appareil entre C1 et C2, avec l'heure,
  l'étiquette, la valeur et le résultat. Sans les deux curseurs, il énumère toutes les écritures de la
  session. Il montre ce que l'étudiant a fait pendant l'essai.

La page est en portrait, avec des marges de 15 mm, et les textes sont dans la langue de l'interface.
Une boîte de message affiche une erreur, par exemple quand le fichier ne peut pas être écrit. En cas de
succès, la barre d'état affiche « Lab report saved: » suivi du chemin.

## Analyse (réponse à l'échelon)

Le panneau Analysis mesure une réponse sur le graphique Trend, entre les deux curseurs C1 et C2. Il a
trois zones. Deux d'entre elles suivent le cycle en trois étapes que forme habituellement le réglage
d'une boucle :

1. **Identifier.** Le régulateur étant en manuel, faites un échelon de la sortie du régulateur et
   mesurez le procédé : son gain K, son temps mort L et sa constante de temps T. C'est un essai en
   *boucle ouverte*.
2. **Régler.** Transformez K, L et T en réglages PID avec une règle de réglage.
3. **Évaluer.** Mettez le régulateur en Auto avec ces réglages, changez la consigne (ou perturbez le
   procédé) et mesurez le comportement de la boucle : dépassement, temps de stabilisation, erreur.
   C'est un essai en *boucle fermée*. Le panneau peut aussi prédire cette réponse à partir du modèle,
   ce qui permet de comparer la prédiction avec ce que la boucle a vraiment fait.

La zone **Open loop** (boucle ouverte) couvre les étapes 1 et 2. La zone **Closed loop** (boucle
fermée) couvre l'étape 3. La troisième zone, **Ultimate test** (essai ultime), est une autre façon de
faire les étapes 1 et 2 : au lieu d'un échelon en manuel, vous amenez la boucle à une oscillation
entretenue (ou vous laissez un relais le faire) et vous réglez à partir du gain ultime et de la période
ultime. Voir [Essai ultime](#essai-ultime). Passez d'une zone à l'autre avec les boutons **Open loop**,
**Closed loop** et **Ultimate test**, sous le groupe Controller. Le panneau garde tous ses paramètres et
tous ses résultats quand vous changez de zone, et les superpositions sur Trend suivent la zone
affichée.

Ouvrez le panneau avec **View > Analysis**. C'est le panneau **Analysis**, du côté droit, regroupé en
onglets avec **Cursors** et **Quick write**. Ses commandes sont réparties en groupes numérotés, un
pour chaque étape. Trois groupes sont communs aux deux zones et se trouvent en haut :

1. **Signals** : la variable de procédé, la sortie du régulateur, la consigne et les plages facultatives.
2. **Cursors** : l'emplacement de C1 et de C2, et **Find step**.
3. **Controller** : la forme des réglages PID (il n'a pas de numéro).

En dessous, la zone choisie affiche ses propres groupes :

- **Open loop** : 3. **Model** (la méthode, les résultats, la courbe du modèle et les vérifications) et
  4. **Tuning** (les réglages PID).
- **Closed loop** : 3. **Test** (le type d'essai), 4. **Performance** (les nombres mesurés et leurs
  vérifications) et 5. **Prediction** (la réponse prédite à partir du modèle).
- **Ultimate test** : 3. **Test** (oscillation entretenue ou relais), 4. **Results** (Ku, Pu et leurs
  vérifications) et 5. **Tuning** (les réglages PID).

Les options des repères et le tableau des repères se trouvent dans leur propre onglet **Setpoints**, à
côté d'Analysis (voir [Repères et options](#repères-et-options)). Placez le curseur de la souris sur
une valeur pour voir comment elle a été calculée (voir [Infobulles](#infobulles)).

Les superpositions sont dessinées sur le graphique Trend, et l'exportation de l'image du graphique les
inclut. Les marqueurs de repères et les lignes de repère sont affichés dans les deux zones. La courbe
du modèle, la tangente et les courbes des modèles comparés sont affichées dans la zone Open loop. La
bande de stabilisation, le marqueur de dépassement et les courbes prédites sont affichés dans la zone
Closed loop. Les marqueurs sur les crêtes et la ligne de la période sont affichés dans la zone Ultimate
test.

### 1. Signaux

- **Process value (PV)** : le signal mesuré qui réagit à l'échelon, par exemple une température.
  Choisissez-le dans la liste. Il affiche **Choose...** tant que vous n'avez pas choisi une étiquette.
  Le choix d'une PV affiche aussi ses repères (voir [Repères et options](#repères-et-options)).
- **Controller output (CO)** : le signal qui a subi l'échelon, par exemple une consigne ou la position
  d'une vanne. Sa variation entre les curseurs est **ΔCO**. Choisissez l'étiquette de la CO dans la
  liste. Pour saisir vous-même l'échelon, choisissez **Typed ΔCO** et entrez l'échelon, dans les
  unités de la sortie, dans la case à côté. Un ΔCO saisi n'a pas d'unité dans les résultats.
- **Setpoint (SP)** : la consigne de la boucle de régulation. Seule la zone Closed loop l'utilise.
  Choisissez l'étiquette de la SP dans la liste, ou choisissez **Typed** pour saisir les consignes dans
  la zone Closed loop. La PV n'est pas offerte dans cette liste.

Sans ΔCO, le panneau ne peut pas calculer K. L et T sont tout de même calculés.

**Plages pour les gains en %/%** (facultatif). Saisissez les valeurs **PV min** et **PV max** de la
variable de procédé, ainsi que **CO min** et **CO max** de la sortie du régulateur (0 et 100 par
défaut). Le panneau affiche alors aussi les gains en pourcentage des plages, **K (%/%)** et
**Kp (%/%)**, et il peut afficher le gain sous forme de bande proportionnelle (voir
[Régulateur](#régulateur)) :

- K (%/%) = K × étendue de la CO / étendue de la PV, où l'étendue est max − min.
- La plage de la PV n'est utilisée que si les deux cases de la PV sont remplies. Une case vide signifie
  qu'il n'y a pas de plage.
- Une étendue de 0 équivaut à l'absence de plage. Cela inclut une plage dont le min et le max sont
  égaux : elle est ignorée, et un projet enregistré avec une telle plage s'ouvre quand même.

Les étiquettes de type bobine ou entrée discrète ne sont pas offertes dans ces listes.

### 2. Curseurs

C1 et C2 sont les deux premiers curseurs de Trend (voir [Curseurs](#curseurs)). La ligne **C1 = …, C2 = …** de
ce groupe indique leurs temps. Un tiret (—) signifie que ce curseur n'est pas placé. Les curseurs C3 à C6
ne participent pas à l'analyse.

- **C1** se place juste avant l'échelon, pendant que la PV a encore sa valeur de départ.
- **C2** se place après la stabilisation de la PV.

La ligne d'aide sous les boutons vous indique ce qui manque encore :

- « Choose the process value (PV) in step 1. » La PV n'est pas encore choisie.
- « Place C1 just before the step and C2 after the PV has settled, or click Find step. » Il manque un
  curseur.
- Sinon, la raison pour laquelle il n'y a pas de résultat, s'il y en a une (par exemple « No change
  between C1 and C2 »).

**Essai à l'échelon...** (Step test...) vous guide pendant un nouvel essai. Voir
[Essai à l'échelon guidé](#essai-à-léchelon-guidé).

**Find step** place C1 et C2 à votre place dans un enregistrement qui contient déjà un échelon. Il a besoin d'une PV et d'une CO à l'étape 1. Quand il est
désactivé, son infobulle indique ce qui manque. Il examine la plage de temps visible de Trend (tout
l'enregistrement si rien n'est visible) : agrandissez ou faites défiler l'affichage jusqu'à l'échelon
d'abord. Il procède ensuite ainsi :

- il trouve la plus grande variation de la sortie du régulateur dans cette plage. Cette variation est
  l'échelon ;
- il place C1 5 s avant l'échelon, ou à mi-chemin du changement précédent de la sortie quand celui-ci
  est plus proche. C1 n'est jamais après le dernier échantillon enregistré de la sortie avant
  l'échelon : avec une période de scrutation lente, ΔCO entre les curseurs correspond donc à
  l'échelon complet ;
- il place C2 après la stabilisation de la PV : au temps de stabilisation plus 20 % de la durée de
  cette stabilisation. Si la PV ne se stabilise pas avant la fin de la plage (par exemple à cause du
  bruit), C2 est placé à la fin de la plage, et la vérification **The PV is still moving at C2**
  apparaît. Elle disparaît quand vous déplacez vous-même un curseur ou que vous changez la PV ou la CO.

Si aucun échelon n'est trouvé, la ligne d'aide affiche « No step found in the controller output in
the visible range. » Find step est un point de départ. Vérifiez ensuite les curseurs sur Trend. Find
step cherche un saut de la sortie du régulateur : il convient donc à la zone Open loop. Pour un essai en
boucle fermée, placez les curseurs vous-même (voir [4. Performance](#4-performance)). Dans la zone
Ultimate test, Find step est désactivé et la ligne d'aide affiche « Place C1 and C2 around at least
three full oscillations. »

#### Essai à l'échelon guidé

**Essai à l'échelon...** (zone Boucle ouverte) ouvre une bande qui suit l'essai avec vous. Il faut une
connexion, une PV et une CO. La bande dit ce qu'elle observe, mais c'est vous qui décidez : elle n'écrit
jamais sans la confirmation habituelle et ne place jamais C2 d'elle-même.

1. **Préparer.** La bande indique si la PV est stable. Si elle bouge encore, attendez : le résultat sera
   meilleur. Tapez la **Nouvelle sortie** et cliquez sur **Écrire l'échelon...** Si la CO n'est pas
   inscriptible, changez plutôt la sortie sur le régulateur : la bande voit le changement.
2. **Observer.** C1 se place juste avant l'échelon. La bande affiche depuis combien de temps la PV réagit.
   Après 60 s sans aucun mouvement, elle suggère de vérifier la boucle et l'amplitude de l'échelon.
3. **Placer C2.** Quand la PV semble stabilisée, la bande l'indique. Vérifiez la courbe, puis cliquez sur
   **Placer C2 ici**. Vous pouvez aussi cliquer plus tôt. Avec un
   [procédé intégrateur](#procédé-intégrateur), la PV ne se stabilise jamais : la bande indique quand la
   rampe est assez longue.
4. **Terminer.** Lisez les résultats en dessous. **Réécrire la sortie précédente...** ramène la sortie à sa
   valeur d'avant l'essai, et **Nouvel essai** en commence un autre.

**Arrêter** termine l'essai à tout moment et laisse la sortie où elle est. L'essai se termine aussi si la
connexion est perdue, ou si vous changez la PV ou la CO. Une PV qui dérivait déjà avant l'échelon peut
empêcher la bande d'indiquer qu'elle semble stabilisée. Fiez-vous alors à votre jugement et placez C2
vous-même.

### Régulateur

Ce groupe indique la forme que votre régulateur utilise pour écrire ses réglages PID. Il a trois
listes :

- **Form** : **Ideal (ISA)**, **Series (interacting)** ou **Parallel**.
- **Gain** : **Kp** ou **PB (%)**, la bande proportionnelle.
- **Integral** : **Time** (Ti en s ou en min) ou **Repeats/min** (répétitions par minute). Cette liste
  est désactivée pour Parallel, qui affiche toujours Ki.

Le panneau calcule toujours avec la forme idéale (ISA), u = Kp (e + 1/Ti ∫e dt + Td de/dt), avec Ti et
Td en secondes. Ce groupe ne change que la façon dont les réglages sont affichés (le tableau de
réglage de la zone Open loop, et les réglages du régulateur de la prédiction dans la zone Closed loop).
Choisissez ce qu'affiche la face avant de votre régulateur : vous pourrez saisir dans celui-ci les
valeurs de l'écran telles quelles. Avec r = 1 − 4 Td / Ti :

| Choix | Affiché | Conversion à partir de la forme idéale |
|---|---|---|
| Ideal (ISA) | Kp, Ti, Td | aucune |
| Series (interacting) | Kc', Ti', Td' | Kc' = Kp (1 + √r) / 2, Ti' = Ti (1 + √r) / 2, Td' = Ti (1 − √r) / 2 |
| Parallel | Kp, Ki, Kd | Ki = Kp / Ti, Kd = Kp · Td |
| **PB (%)** | le gain sous forme de bande proportionnelle | PB = 100 / Kp(%/%), où Kp(%/%) = Kp × étendue de la PV / étendue de la CO |
| **Repeats/min** | l'action intégrale sous forme de taux | répétitions par minute = 60 / Ti, avec Ti en s |

- Sans action intégrale (ou sans action dérivée), Series est identique à Ideal. Series n'a pas
  d'équivalent quand Ti est inférieur à 4 Td : la ligne affiche alors « No series equivalent: Ti is less
  than 4 Td. »
- PB a besoin des deux plages (voir [1. Signaux](#1-signaux)). Une PB négative signifie un régulateur à
  action directe.
- Avec Parallel, Ki et Kd sont calculés avec le gain en pourcentage quand vous choisissez PB.

Chaque valeur du tableau de réglage a une infobulle qui montre la conversion avec les nombres. Les
choix sont enregistrés dans le projet.

### Boucle ouverte

Utilisez cette zone pour un essai à l'échelon avec le régulateur en manuel : vous faites un échelon de
la sortie du régulateur, et la PV réagit seule. Placez C1 juste avant l'échelon et C2 après la
stabilisation de la PV. La zone trouve K, L et T d'un modèle du premier ordre avec temps mort, et les
transforme en réglages PID. Elle donne par exemple les valeurs du réglage en boucle ouverte de
Ziegler-Nichols. Pour un procédé dont la PV continue de monter en rampe après l'échelon, comme le niveau
d'un réservoir à sortie par pompe, choisissez **Integrating** dans **Process type** : voir
[Procédé intégrateur](#procédé-intégrateur). Plusieurs échelons peuvent être conservés et comparés : voir
[Résultats conservés](#résultats-conservés).

#### 3. Modèle

**Process type** est la première liste du groupe :

- **Self-regulating** (valeur par défaut) : la PV se stabilise à un nouveau niveau après un échelon de
  la sortie du régulateur. Le modèle est un retard du premier ordre avec temps mort (gain K, constante
  de temps T, temps mort L). Tout ce qui suit, jusqu'aux règles de réglage, décrit ce type.
- **Integrating** : la PV continue de monter en rampe après l'échelon. Le modèle est une rampe avec temps
  mort. Il a ses propres résultats, vérifications et règles : voir [Procédé intégrateur](#procédé-intégrateur).

Le choix est enregistré dans le projet. Avec Integrating, **Method**, **From %**, **To %** et **Compare
with:** sont masqués, parce qu'il n'y a pas deux points à trouver.

**Method** choisit les deux points de la réponse qui donnent L et T. Soit ta et tb les temps auxquels
la PV atteint les deux points a et b (en fractions). Tous les temps sont mesurés à partir du temps de
l'échelon t_step, qui est le temps de l'échelon de la sortie du régulateur.

| Méthode | Points (a / b) | T (constante de temps) | L (temps mort) |
|---|---|---|---|
| 0 % / 63.2 % (two points) | 0 % / 63.2 % | T = t63.2 − t0 | L = t0 |
| Smith, par défaut | 28.3 % / 63.2 % | T = 1.5 (t63.2 − t28.3) | L = t63.2 − T |
| Sundaresan-Krishnaswamy | 35.3 % / 85.3 % | T = 0.67 (t85.3 − t35.3) | L = 1.3 t35.3 − 0.29 t85.3 |
| Tangent (steepest slope), la tangente | le point le plus raide de la réponse | T = ΔPV / pente | L = le temps où la tangente coupe y0, moins t_step |
| Custom | **From %** (a) et **To %** (b) | voir ci-dessous | voir ci-dessous |

Pour **Custom** :

- T = (tb − ta) / (ln(1 − a) − ln(1 − b))
- L = ta + T · ln(1 − a)

**From %** et **To %** ne sont utilisés que pour Custom. Ils doivent respecter a < b, et les deux
doivent être inférieurs à 100. Les deux points n'ont pas à figurer dans la liste Setpoints : le
panneau en cherche les temps de toute façon.

**Tangent (steepest slope)**, la méthode de la tangente, est la construction classique de la courbe de
réaction, celle pour laquelle les règles de Ziegler-Nichols ont été conçues. Le panneau trouve le point
où la réponse monte le plus vite et trace la tangente à la courbe en ce point. L est le temps où la
tangente coupe le niveau de départ y0, compté à partir de l'échelon. T est le temps dont la tangente
a besoin pour aller de y0 à y100, soit ΔPV divisé par la pente. La tangente est tracée sur Trend sous
la forme d'une ligne en tirets de y0 à y100, avec un petit marqueur là où elle touche la réponse. Elle
est affichée tant que la PV est tracée.

- La pente est mesurée sur le signal lissé, par une droite des moindres carrés sur une fenêtre de la
  largeur de **Smoothing** S (au moins 5 échantillons). Avec la méthode Tangent, **From %** et
  **To %** affichent 0 % et 100 % et sont désactivés.
- **T from the 63.2 % point** (affiché seulement avec la méthode Tangent) prend T à partir du temps que
  la PV met à atteindre 63.2 % : T = t63.2 − t_step − L. La pente d'une courbe bruitée est incertaine,
  et cette variante n'utilise pas la pente pour T. L reste le même.
- Avec des données bruitées, le point le plus raide est un pic de bruit, et la tangente est trop raide.
  S'il n'y a pas de lissage et que le bruit avant C1 dépasse 2 % de ΔPV, une vérification le signale
  (voir **Checks** plus bas).

**Quelle méthode ?** La méthode par défaut est Smith. Quand le point inférieur du modèle est à 0 %, L est le moment où
la PV quitte sa valeur de départ pour la première fois. Un petit retard après le vrai temps mort,
comme l'amortissement du transmetteur ou la course de la vanne, courbe le début de la courbe sans
retarder son premier mouvement. Il se retrouve dans T, et L sort trop court. Le premier mouvement est
aussi cherché dans le bruit de mesure : L change donc selon l'endroit où C1 est placé. Les règles qui
divisent par L (Ziegler-Nichols, Cohen-Coon) donnent alors un Kp qui peut dépasser la limite de
stabilité de la boucle. Smith utilise deux points sur la partie montante de la courbe : il n'est pas
touché. Ziegler-Nichols a été conçu autour du temps mort de la tangente, qui comprend ces retards.

Utilisez 0 % / 63.2 % quand la réponse est propre, avec peu de bruit, et que le procédé est un vrai
premier ordre avec temps mort, sans autre retard. Quand le point inférieur du modèle est à 0 %
(0 % / 63.2 %, ou Custom qui commence à 0 %) et que la règle est Ziegler-Nichols ou Cohen-Coon, le
panneau ajoute une vérification (voir **Checks** plus bas). Utilisez Tangent pour suivre la
construction du manuel, avec une réponse propre ou un peu de lissage.

**Results** (le tableau de ce groupe) :

| Ligne | Signification |
|---|---|
| y0 | Le niveau de la PV à C1 (0 %). |
| y100 | Le niveau de la PV à C2 (100 %). |
| ΔPV | y100 − y0 : de combien la PV a bougé. |
| ΔCO | La variation de la sortie du régulateur entre les curseurs, ou la valeur saisie. |
| K | Le gain du procédé, K = ΔPV / ΔCO, en unité de la PV par unité de la CO, par exemple `°C/%`. |
| K (%/%) | Le gain en pourcentage des plages. Affiché seulement quand les deux plages sont définies. |
| L (s) | Le temps mort : le délai avant que la PV commence à réagir. |
| T (s) | La constante de temps : la rapidité avec laquelle la PV suit après le temps mort. |
| L/T | Le rapport de contrôlabilité. Sous 0.3, le procédé est facile à régler. Au-dessus de 1, le temps mort domine. |
| Fit error | L'écart entre le modèle et la PV mesurée, sous forme de valeur RMS dans l'unité de la PV et en pourcentage de ΔPV, accompagné d'un mot : **Good**, **Acceptable** ou **Poor**. |

L'erreur d'ajustement est Good sous 3 %, Acceptable sous 8 %, et Poor autrement. Une petite erreur
d'ajustement signifie que le modèle du premier ordre avec temps mort décrit bien la réponse.

Une valeur qui ne peut pas être calculée affiche « — ».

**Show model curve** (décochée par défaut) dessine le modèle ajusté par-dessus la réponse : une ligne en
tirets, de C1 à C2. Elle reste au niveau 0 % jusqu'au temps de l'échelon plus L, puis monte vers 100 %
avec la constante de temps T. Comparez-la avec la courbe mesurée. Si les deux se superposent, le modèle
décrit bien le procédé. Sa couleur est le noir par défaut. Cliquez sur le bouton de couleur à côté de
l'option pour choisir une autre couleur. L'option et la couleur sont enregistrées dans le projet.

**Compare with:** montre ce que les autres méthodes donneraient avec les mêmes curseurs, pour voir à
quel point L et T dépendent de la méthode. Cochez **0 % / 63.2 %**, **Smith**, **Sundaresan** ou
**Tangent** (la case de la méthode choisie est masquée : elle n'est jamais comparée à elle-même). Un
tableau **Compare** apparaît sous les résultats, avec une ligne par méthode : **L (s)**, **T (s)** et
**Fit error**. La méthode choisie vient en premier, marquée « (used for tuning) ». Placez le curseur
de la souris sur une valeur pour voir comment cette méthode l'a obtenue. Chaque méthode comparée trace
aussi sa courbe de modèle sur Trend, avec un style de tirets différent (pointillé, tirets-points, etc.),
de la même couleur que la courbe du modèle. Seule la méthode choisie détermine le réglage. **Copy
results** inclut le tableau tant qu'il est affiché.

**Checks.** Sous les résultats, le panneau énumère les vérifications qui s'appliquent, chacune avec
une icône d'avertissement. La liste est masquée quand il n'y a aucune vérification. Voici chaque
message et ce qu'il faut faire :

| Message | Quoi faire |
|---|---|
| « K can't be computed: choose the controller output (CO) or type ΔCO in step 1. » | Choisissez l'étiquette de la CO, ou choisissez **Typed ΔCO** et saisissez l'échelon. |
| « The controller output (CO) does not change between the cursors: K can't be computed. Move the cursors around the step. » | Une étiquette de CO est choisie, mais elle a la même valeur à C1 et à C2. Placez C1 avant l'échelon et C2 après, ou utilisez **Find step**. |
| « L and T can't be computed: the PV does not reach both model points (a % and b %) between the cursors. » | La PV ne dépasse pas les deux niveaux avant C2. Déplacez C2 plus tard, après que la PV a dépassé le deuxième niveau, ou choisissez une autre méthode. |
| « The PV is still moving at C2: move C2 later. » | Déplacez C2 plus tard, jusqu'à ce que la PV soit stable. |
| « The step is small compared with the noise: the results are uncertain. » | Utilisez un échelon plus grand, ou réglez **Reference** à **Mean before cursor** pour un signal bruité. |
| « L is negative: C1 is after the start of the response. Move C1 before the step. » | Déplacez C1 plus tôt, avant l'échelon. Ou utilisez **Find step**. |
| « L/T > 1: dead time dominates. Ziegler-Nichols and Cohen-Coon will be aggressive; prefer IMC / lambda or SIMC. » | Choisissez **IMC / lambda** ou **SIMC** dans le groupe Tuning. |
| "L is taken at the first movement of the PV, so lags such as transmitter damping are counted in T and L is short. Ziegler-Nichols and Cohen-Coon then give a Kp that is too high: choose the Smith method, or IMC / lambda or SIMC." | Affiché quand le point inférieur du modèle est à 0 % et que la règle est Ziegler-Nichols ou Cohen-Coon. Choisissez la méthode **Smith**, ou choisissez **IMC / lambda** ou **SIMC**. Voir Quelle méthode ? plus haut. |
| « The tangent is taken on noisy data, so its slope is uncertain. Set a smoothing S, or choose the Smith method. » | Affiché avec la méthode Tangent quand il n'y a pas de lissage et que le bruit dépasse 2 % de ΔPV. Réglez **Smoothing** dans l'onglet Setpoints, cochez **T from the 63.2 % point**, ou choisissez la méthode **Smith**. |
| « The model does not fit the response well (fit error > 8 %). » | Vérifiez que les curseurs encadrent l'échelon et que la courbe du modèle suit la PV. La réponse n'est peut-être pas du premier ordre : K, L et T sont alors approximatifs. |
| « The PV is still ramping at C2: is this an integrating process? Choose Integrating in Process type. » | Affiché (avec **The PV is still moving at C2**) quand la PV monte encore, à la fin, à la même vitesse qu'à son maximum. Choisissez **Integrating** dans **Process type**, ou déplacez C2 plus tard si la PV n'a pas fini sa montée. |
| « The controller output changes after the step: the loop looks closed. Put the controller in manual for an open-loop test, or use the Closed loop area. » | L'étiquette de la CO a bougé d'elle-même pendant que la PV réagissait (de plus de 10 % de ΔCO) : le régulateur agissait. Refaites l'essai avec le régulateur en manuel, ou passez à la zone **Closed loop** pour mesurer cette réponse. |

#### 4. Réglage

Le calculateur de réglage transforme K, L et T en réglages P, PI et PID. Choisissez une règle dans
**Rule**. Le tableau affiche une ligne pour chaque type de régulateur. Avec r = L / T, les règles
sont :

| Règle | Régulateur | Kp | Ti (s) | Td (s) |
|---|---|---|---|---|
| Ziegler-Nichols (open loop) | P | T / (K · L) | — | — |
| | PI | 0.9 · T / (K · L) | L / 0.3 (environ 3.33 · L) | — |
| | PID | 1.2 · T / (K · L) | 2 · L | 0.5 · L |
| Cohen-Coon | P | (T / (K · L)) · (1 + r / 3) | — | — |
| | PI | (T / (K · L)) · (0.9 + r / 12) | L · (30 + 3r) / (9 + 20r) | — |
| | PID | (T / (K · L)) · (4/3 + r / 4) | L · (32 + 6r) / (13 + 8r) | 4 · L / (11 + 2r) |
| IMC / lambda | P | not defined | — | — |
| | PI | T / (K · (λ + L)) | T | — |
| | PID | (T + L/2) / (K · (λ + L/2)) | T + L/2 | T · L / (2T + L) |
| SIMC | P | T / (K · (λ + L)) | — | — |
| | PI | T / (K · (λ + L)) | min(T, 4 · (λ + L)) | — |
| | PID | not defined | not defined | not defined |

- **λ** (lambda) est la constante de temps en boucle fermée de IMC / lambda et de SIMC, en secondes.
  Un λ plus grand donne un régulateur plus lent et plus doux. Entrez 0, qui s'affiche
  **Auto (= L)**, pour utiliser λ = L. La case n'est activée que pour IMC / lambda et SIMC.
- Le tableau ci-dessus est dans la forme idéale. Le tableau du panneau suit le groupe **Controller** :
  les en-têtes de colonnes et les valeurs changent avec la forme, l'unité du gain et l'unité de
  l'intégrale. Par exemple, avec Series, les colonnes sont Kc', Ti' et Td'. Avec Parallel, ce sont Kp,
  Ki et Kd. Avec **PB (%)**, la colonne du gain est la bande proportionnelle. Avec **Repeats/min**, la
  colonne de l'intégrale est 60 / Ti. La colonne **Kp (%/%)** n'est affichée que pour la forme Ideal
  avec Kp, parce que PB est déjà un pourcentage. Une ligne qui ne peut pas s'écrire dans la forme
  choisie affiche la raison sur toute la ligne, par exemple quand Series n'a pas d'équivalent (Ti
  inférieur à 4 Td) ou quand PB manque d'une plage. Placez le curseur de la souris sur une valeur pour
  voir d'abord la formule de la règle, puis la conversion avec les nombres.
- Les valeurs de Ti et de Td sont en secondes. Cochez **Ti, Td in minutes** pour les afficher en
  minutes (et Ki en 1/min, Kd en min). Le calcul est le même.
- La note sous le tableau donne la forme, par exemple pour la forme idéale :
  u = Kp (e + 1/Ti ∫e dt + Td de/dt). Pour Series et Parallel, elle ajoute « Converted from the ideal
  form. »
- Kp est exprimé en unité de la CO par unité de la PV. Si K est négatif (la PV diminue quand la
  sortie augmente), Kp est négatif aussi. La note affiche alors « K is negative: the controller must
  be direct acting (Kp is shown negative). »
- Le tableau est vide tant que K, L ou T est manquant, ou que L est nul ou négatif. Corrigez d'abord
  les résultats ci-dessus. « not defined » signifie que la règle ne donne aucun réglage pour ce
  régulateur.

Les règles ne sont qu'un point de départ. Essayez le régulateur sur le procédé avant de vous fier aux
valeurs. La zone Closed loop vous aide à le faire : voir [5. Prédiction](#5-prédiction).

#### Procédé intégrateur

Un procédé intégrateur n'a pas de niveau stable qui lui soit propre. Un réservoir à sortie par pompe en
est l'exemple : le débit de sortie ne dépend pas du niveau. Quand le débit d'entrée diffère de celui de
la sortie, le niveau monte ou descend en rampe jusqu'à ce que le réservoir soit plein ou vide. Après un
échelon de la sortie du régulateur, la PV ne se stabilise pas : elle monte en rampe avec une nouvelle
pente. Choisissez **Integrating** dans **Process type** (groupe **3. Model**) pour la mesurer.

Le modèle est une rampe avec temps mort : deux droites. Avant l'échelon, la PV suit une droite de pente
*Slope before*. Après l'échelon, elle suit une droite de pente *Slope after*, qui commence L secondes
après l'échelon. L est le temps entre l'échelon et le point où les deux droites se croisent.

- **Temps de l'échelon.** Avec une étiquette de CO, l'échelon est le premier saut de la sortie du
  régulateur entre les curseurs qui atteint au moins la moitié du plus grand saut. Les mouvements dans
  le même sens qui le suivent (un échelon qui prend plusieurs échantillons, par exemple une sortie à
  vitesse limitée) comptent comme un seul échelon, et ΔCO est le mouvement entier. Un saut qui ne se
  distingue pas du bruit de la sortie n'est pas un échelon. Sans étiquette de CO (**Typed ΔCO**),
  l'échelon est à C1.
- **Essai par impulsion (pulse, bump).** La sortie du régulateur fait un échelon puis revient à sa
  première valeur (à 20 % près du premier saut). Le panneau le reconnaît et mesure la pente après sur la
  partie qui précède le retour de la sortie. Les infobulles de *Slope after* et de Kv indiquent que
  l'essai est une impulsion. L'impulsion est la façon de mesurer un procédé intégrateur sans laisser
  le niveau s'emballer : la PV finit à un nouveau niveau et y reste. ΔCO est le premier saut.
- **Curseurs.** Placez C1 un peu avant l'échelon, pendant que la PV est stable (ou monte à une vitesse
  constante), et C2 une fois la rampe bien établie, ou après le retour de la sortie pour une impulsion.
  La pente après est mesurée sur les derniers 40 % du temps entre l'échelon et la fin (la fin est C2, ou
  le moment où la sortie revient pour une impulsion). Cette partie doit être sur la rampe droite. La
  pente avant est mesurée entre C1 et l'échelon, sur au moins 3 échantillons. Avec moins d'échantillons,
  elle vaut 0 (un départ équilibré).

Le tableau des résultats comporte ces lignes :

| Ligne | Signification |
|---|---|
| Slope before | La vitesse de la PV avant l'échelon, en unité de la PV par seconde. Près de 0 pour un départ équilibré. |
| Slope after | La vitesse de la PV après l'échelon. |
| ΔCO | Le premier changement de la sortie du régulateur, ou la valeur saisie. |
| Kv | Le gain intégrateur, Kv = (pente après − pente avant) / ΔCO, en unité de la PV par seconde par unité de la CO, par exemple `%/s/%`. |
| Kv (%/s/%) | Le même, en pourcentage des plages. Affiché seulement quand les deux plages sont définies. |
| L | Le temps mort, en secondes. |
| Fit error | L'écart entre le modèle en rampe et la PV mesurée, de C1 à la fin, en valeur RMS et en pourcentage du changement de la PV après l'échelon, avec les mêmes mots qu'avant (**Good**, **Acceptable**, **Poor**). |

Placez le curseur de la souris sur une valeur pour voir comment elle a été calculée, avec les nombres de
ce résultat. **Show model curve** dessine le modèle en rampe par-dessus la PV.

**Checks.** Voici les vérifications d'un résultat intégrateur :

| Message | Quoi faire |
|---|---|
| « Kv can't be computed: choose the controller output (CO) or type ΔCO in step 1. » | Choisissez l'étiquette de la CO, ou choisissez **Typed ΔCO** et saisissez l'échelon. |
| « The controller output (CO) does not change between the cursors: Kv can't be computed. Move the cursors around the step. » | Placez C1 avant l'échelon et C2 après. |
| « L can't be computed: the PV ramps with the same slope before and after the step. Move the cursors around the step. » | Les deux droites sont parallèles : l'échelon n'a pas changé la pente, ou il est hors des curseurs. |
| « L is negative: C1 is after the start of the response. Move C1 before the step. » | Déplacez C1 plus tôt. |
| « The PV levels off after the step: is this a self-regulating process? Choose Self-regulating in Process type. » | Affiché pour un échelon simple quand la pente de la PV à la fin est inférieure à 30 % de sa plus grande pente. Choisissez **Self-regulating**. |
| « The PV was already ramping before the step: the model takes it into account, but a balanced start gives a better Kv. » | Information seulement. Si possible, faites l'échelon à partir de la valeur de OUT qui maintient le niveau. |
| « The model does not fit the response well (fit error > 8 %). » | Vérifiez les curseurs et la courbe du modèle. |

**Tuning.** Le groupe **Tuning** donne les réglages à partir de Kv et de L (il n'y a pas de constante de
temps). Avec λ, les règles pour un procédé intégrateur sont :

| Règle | Régulateur | Kp | Ti (s) | Td (s) |
|---|---|---|---|---|
| Ziegler-Nichols (open loop) | P | 1 / (Kv · L) | — | — |
| | PI | 0.9 / (Kv · L) | L / 0.3 | — |
| | PID | 1.2 / (Kv · L) | 2 · L | 0.5 · L |
| Cohen-Coon | P, PI, PID | not defined | not defined | not defined |
| IMC / lambda (λ est le temps d'arrêt) | P | 1 / (Kv · (λ + L)) | — | — |
| | PI | (2 · λ + L) / (Kv · (λ + L)²) | 2 · λ + L | — |
| | PID | not defined | not defined | not defined |
| SIMC | P | 1 / (Kv · (λ + L)) | — | — |
| | PI | 1 / (Kv · (λ + L)) | 4 · (λ + L) | — |
| | PID | not defined | not defined | not defined |

- λ fonctionne comme avant : entrez 0 (**Auto (= L)**) pour utiliser λ = L. Pour un procédé
  intégrateur, c'est le temps dans lequel le régulateur arrête une perturbation. Un λ plus grand donne
  un régulateur plus doux.
- Cohen-Coon a été établi pour les procédés autorégulants : ses lignes affichent « not defined for an
  integrating process ». Choisissez une autre règle.
- Un régulateur PI sur un procédé intégrateur dépasse beaucoup la consigne lors d'un échelon de
  consigne, même s'il rejette bien les perturbations. C'est normal. Un λ plus grand réduit le
  dépassement.
- Si Kv est négatif, Kp l'est aussi, et la note affiche « Kv is negative: the controller must be direct
  acting (Kp is shown negative). »
- Le groupe Controller, les infobulles et **Copy results** fonctionnent comme pour un procédé
  autorégulant.

La zone Closed loop peut prédire la réponse avec un modèle intégrateur : voir
[5. Prédiction](#5-prédiction).

#### Résultats conservés

Un procédé est rarement linéaire. Le gain à un niveau de la PV n'est pas le gain à un autre, et une
vanne qui a de l'hystérésis donne un gain différent à la montée et à la descente. Le groupe **Kept
results**, sous **4. Tuning**, permet de faire plusieurs échelons (à différents points de
fonctionnement, vers le haut et vers le bas) et de les comparer.

- **Keep this result** ajoute le résultat actuel au tableau. Il est activé quand le résultat est valide
  avec K (ou Kv), L et, pour un procédé autorégulant, T. Sinon, son infobulle dit ce qui manque
  (« Needs a valid result with K, L and T. » ou « Needs a valid result with Kv and L. »). On peut
  conserver au plus 50 résultats : à la limite, le bouton est désactivé et dit « The maximum of 50 kept
  results is reached: remove one first. »
- Chaque résultat conservé est une ligne du tableau, nommée **Step 1**, **Step 2**, et ainsi de suite.
  Double-cliquez sur **Label** pour la renommer. Les colonnes sont **Label**, **Type** (Self-regulating
  ou Integrating), **PV at start** (le point de fonctionnement : le niveau de la PV à C1 pour un résultat
  autorégulant, et le niveau à l'instant de l'échelon, pris sur la droite précédant l'échelon, pour un
  résultat intégrateur), **ΔCO**, **K or Kv**, **L (s)**, **T (s)** et **Fit**.
- Les unités affichées dans le tableau sont celles de la PV et de la CO actuelles.
- **Remove** supprime les lignes sélectionnées. Les résultats conservés sont enregistrés dans le projet :
  vous pouvez fermer le logiciel et comparer plus tard. **Copy results** inclut le tableau.

Quand au moins deux résultats conservés sont du même type, un petit graphique apparaît. Il montre le
gain (K ou Kv) en fonction de la PV au départ, un symbole par résultat. Un symbole plein est un échelon
vers le haut, et un symbole vide est un échelon vers le bas. Une ligne plate signifie que le procédé
est linéaire. Les vérifications sous le tableau disent ce que le graphique montre :

| Message | Quoi faire |
|---|---|
| « K varies by more than 20 % with the operating point: the process is not linear. Tune at the operating point with the highest K (the safest). » | Le plus grand gain dépasse 1.2 fois le plus petit. Réglez pour le point de fonctionnement où le gain est le plus élevé : c'est celui où la boucle est la plus proche de l'instabilité. Pour un procédé intégrateur, le message parle de Kv. |
| « Steps up and down give different gains: valve hysteresis or stiction? » | Un échelon vers le haut et un échelon vers le bas, faits à peu près au même niveau (à 10 % de la plage de PV des résultats conservés), ont des gains qui diffèrent de plus de 20 %. Vérifiez la vanne. |

Les résultats de types différents ne sont pas comparés entre eux.

### Boucle fermée

Utilisez cette zone pour évaluer une boucle en Auto. Enregistrez la réponse de la PV (et, si possible, de
la sortie du régulateur) à un changement de consigne ou à une perturbation, puis placez C1 au début
de cette réponse et C2 après la stabilisation de la PV. La zone mesure la qualité de la régulation. Elle
n'a pas besoin d'un modèle pour cela : le modèle ne sert qu'à la prédiction.

#### 3. Essai

- **Test** : **Setpoint step** (échelon de consigne : la consigne a changé et la PV la suit) ou
  **Disturbance** (perturbation : la consigne reste constante et la PV revient après un changement de
  charge, par exemple quand une vanne est ouverte).
- **SP before** et **SP after** : les consignes, quand la SP de l'étape 1 est **Typed**. Avec **Setpoint
  step**, le panneau place l'échelon à C1 : la consigne vaut *SP before* à C1 et *SP after* ensuite. Avec
  **Disturbance**, il n'y a qu'une case, **Setpoint**. Quand une étiquette de SP est choisie, ces cases
  sont masquées et le panneau lit la consigne dans l'étiquette. Il prend comme temps de l'échelon le
  moment où la SP passe au milieu de son changement.
- **Settling band** (bande de stabilisation) : **2 %** ou **5 %**. La PV est considérée comme stabilisée
  quand elle reste dans cette bande autour de la consigne finale. La bande est un pourcentage de
  l'échelon de consigne, ou de la déviation maximale pour une perturbation. Une bande plus étroite
  donne un temps de stabilisation plus long.

Placez **C1** au changement de consigne (ou juste avant la perturbation) et **C2** après la
stabilisation de la PV. La ligne d'aide indique ce qui manque. Choisissez la PV à l'étape 1. Choisissez-y
aussi la CO si vous voulez les lignes sur la sortie.

#### 4. Performance

Le tableau a une colonne **Quantity** et une colonne **Measured**. Quand la prédiction est affichée, il a
aussi une colonne **Predicted**. Une valeur introuvable affiche « — ». Les temps sont comptés à partir
du changement de consigne (à partir de C1 pour une perturbation). Avec **e** = SP − PV, les lignes sont :

| Ligne | Signification |
|---|---|
| SP before, SP after | La consigne avant et après l'échelon (Setpoint step). |
| Setpoint | La consigne constante (Disturbance). |
| Overshoot | De combien la PV dépasse la nouvelle consigne (le dépassement), dans l'unité de la PV et en pourcentage de l'échelon. Zéro ou « — » quand elle ne dépasse pas. |
| Peak time | Le temps de ce pic. |
| Rise time (10-90 %) | Le temps que la PV met à aller de 10 % à 90 % de l'échelon (le temps de montée) : la rapidité de réaction de la boucle. |
| Max deviation | La plus grande distance entre la consigne et la PV après la perturbation (Disturbance). |
| Time of max deviation | Le temps de cette plus grande distance (Disturbance). |
| Settling time (2 % band) | Le temps de stabilisation : le temps après lequel la PV reste dans la bande. La bande est de 2 % (ou 5 %) de l'échelon, ou de la déviation maximale. « — » quand la PV est encore hors de la bande à C2. |
| Decay ratio | Le rapport d'amortissement : la taille du deuxième pic de l'erreur divisée par celle du premier. Il indique la vitesse à laquelle l'oscillation s'éteint. 0.25 est une atténuation au quart d'amplitude. Plus il est petit, mieux la boucle est amortie. « — » quand il y a moins de deux pics au-dessus de la bande. |
| Period | Le temps entre ces deux pics : la période de l'oscillation. |
| Steady-state error | L'erreur statique : ce qui reste entre la consigne et la PV à la fin, soit la SP moins la PV moyenne sur les derniers 10 % de l'essai. Un régulateur avec action intégrale la ramène à environ 0. |
| IAE | L'intégrale de l'erreur absolue, ∫\|e\| dt : l'aire entre la SP et la PV. Plus petite, c'est mieux. Comparez des réglages sur le même essai. |
| ISE | L'intégrale de l'erreur au carré, ∫e² dt. Comme IAE, mais les grandes erreurs comptent beaucoup plus : elle pénalise les gros dépassements. |
| ITAE | L'erreur absolue pondérée par le temps, ∫t \|e\| dt. Une erreur compte plus quand elle arrive tard : elle favorise un retour rapide à la consigne. |
| Output min, Output max | La plus basse et la plus haute sortie du régulateur pendant l'essai. Seulement avec une étiquette de CO. |
| Output travel | La distance totale parcourue par la sortie du régulateur. Moins de course, c'est moins d'usure de la vanne. Seulement avec une étiquette de CO. |

Aucune ligne n'est la meilleure à elle seule. Le dépassement et le temps de stabilisation décrivent
l'allure de la réponse. IAE, ISE et ITAE résument toute la réponse en un nombre. La course et la plage
de la sortie disent ce que cela coûte à l'actionneur. Placez le curseur de la souris sur une valeur
pour voir sa définition avec les nombres de ce résultat.

Sur Trend (tant que la zone Closed loop est affichée), le panneau dessine la bande de stabilisation et
un marqueur au dépassement (ou à la déviation maximale).

**Checks.** La liste sous le tableau montre les vérifications qui s'appliquent :

| Message | Quoi faire |
|---|---|
| « The setpoint does not change between the cursors: choose Disturbance, or move the cursors around the setpoint change. » | Placez C1 avant le changement de consigne et C2 après, ou choisissez **Disturbance** si la consigne reste constante. |
| « The setpoint changes between the cursors: choose Setpoint step. » | Vous avez choisi Disturbance, mais l'étiquette de la SP bouge. Choisissez **Setpoint step**, ou placez les curseurs sur une partie où la consigne est constante. |
| « The PV is still outside the settling band at C2: move C2 later. » | Déplacez C2 plus tard, jusqu'à ce que la PV soit dans la bande. Sans cela, il n'y a pas de temps de stabilisation. |
| « The output reached its limit: the response shows the limits of the valve, not only the tuning. » | La sortie du régulateur a touché les limites de sa plage (CO min et CO max à l'étape 1). Utilisez un échelon plus petit, ou ne vous servez pas de cette réponse pour juger le réglage. |
| « Choose the controller output (CO) in step 1 to see the output rows. » | Choisissez l'étiquette de la CO pour remplir Output min, Output max et Output travel. |

#### 5. Prédiction

Avant de faire un essai sur la vraie boucle, le panneau peut prédire la réponse à partir du modèle du
procédé et des réglages du régulateur. Après l'essai, vous comparez la prédiction avec ce qui s'est
passé. La prédiction simule le modèle du procédé (premier ordre avec temps mort, ou rampe avec temps mort pour
un procédé intégrateur) avec un régulateur PID de forme idéale. Elle part de la PV et de la sortie du régulateur au début de l'essai. La sortie du
régulateur est limitée à la plage de la CO. Il n'y a ni bruit, ni course de vanne, ni amortissement du
transmetteur.

- **Predict from the open-loop model** : cochez-la pour afficher la prédiction. La colonne
  **Predicted** apparaît dans le tableau de performance, et la PV et la sortie prédites sont tracées en
  tirets sur Trend.
- **Model** : la ligne montre les K, L et T que la prédiction utilise, et d'où ils viennent. Le modèle
  est enregistré dans le projet. Il est rempli pour vous à partir du résultat en boucle ouverte, la
  première fois que la zone Open loop a des K, L et T valides. Ensuite, il ne change plus : vous
  pouvez donc déplacer les curseurs vers l'essai en boucle fermée sans le perdre. Pour prendre un
  autre modèle :
  - cliquez sur **Use the open-loop model** pour copier K, L et T du résultat en boucle ouverte des
    curseurs actuels (le bouton est activé tant que ce résultat est valide), ou
  - saisissez vous-même **K**, **L (s)** et **T (s)**, par exemple à partir d'un énoncé de laboratoire
    ou d'un autre outil. L doit être 0 ou plus, et T plus grand que 0.

  Quand **Process type** de la zone Open loop est **Integrating**, le modèle est intégrateur : la ligne
  affiche « Model: Kv = ..., L = ... s », la case porte l'étiquette **Kv** (en unité de la PV par seconde
  par unité de la CO), et il n'y a pas de T. **Use the open-loop model** copie alors Kv et L du résultat
  intégrateur. La prédiction prend la sortie du régulateur au début de l'essai comme celle qui maintient
  la PV immobile : commencez donc l'essai avec la boucle équilibrée. **Load step** a la même signification
  qu'avant : un changement à l'entrée du procédé, en unités de la CO.

  Sans modèle, la ligne affiche « No model yet: do the open-loop step test first (Open loop area), or
  type one. », et il n'y a pas de prédiction.
- **Réglages du régulateur** : le gain, l'intégrale et la dérivée du régulateur à prédire, dans la
  forme choisie dans le groupe **Controller** (par exemple Kp, Ti et Td, ou PB et Repeats/min). **Off**
  signifie qu'il n'y a pas d'action intégrale (ou dérivée). Placez le curseur de la souris sur une
  case pour voir la conversion vers la forme idéale.
- **Take tuning** : choisissez P, PI ou PID dans la liste et cliquez sur **Use** pour copier dans les
  cases ci-dessus les réglages de la règle de réglage de la zone Open loop, calculés à partir du
  modèle. Cela prédit ce que la règle donnerait avant que vous l'essayiez. PI est le choix par défaut.
- **Load step (CO units)** : affiché pour **Disturbance** seulement. La taille du changement de
  charge, vu comme un changement à l'entrée du procédé, en unités de sortie du régulateur. Une valeur
  positive agit comme une sortie plus élevée. Une charge qui retire quelque chose au procédé, comme
  une vidange plus grande, est un échelon de charge négatif.

La colonne **Predicted** a les mêmes lignes que **Measured**. La comparaison des deux colonnes montre à
quel point le modèle décrit la boucle. Elles diffèrent quand le procédé n'est pas du premier ordre ou
n'est pas linéaire, ou quand il y a des retards que le modèle n'a pas. La différence est plus grande
pour des réglages agressifs.

### Essai ultime

Utilisez cette zone pour régler à partir du **gain ultime** Ku et de la **période ultime** Pu. Ku est le
gain du régulateur auquel la boucle oscille de façon entretenue, et Pu est la période de cette
oscillation. À partir de ces deux nombres, les règles en boucle fermée (Ziegler-Nichols et d'autres)
donnent des réglages PID. Il n'y a pas d'échelon à mesurer ni de modèle : vous enregistrez l'oscillation
et vous placez C1 et C2 autour d'au moins trois cycles complets, dans une partie où l'amplitude est
stable. Dans **1. Signals**, choisissez la PV et, pour l'essai à relais, la CO.

#### 3. Essai

**Test** a deux choix :

- **Sustained oscillation** (oscillation entretenue) : le régulateur est proportionnel seulement (ni
  intégrale ni dérivée) et vous avez augmenté son gain, un peu à la fois, jusqu'à ce que la PV oscille
  avec une amplitude stable. Ku est ce gain. Saisissez-le dans **Gain in use** (l'étiquette suit le
  groupe **Controller**, par exemple **Gain in use (Kp)**). C'est le gain que vous avez réglé dans le
  régulateur, dans la forme qu'affiche le groupe. Pu est mesurée sur la PV. Cet essai amène la boucle à la
  limite de stabilité : augmentez le gain par petits pas, et surveillez les limites de la sortie.
- **Relay test** (test à relais) : une sortie tout ou rien remplace le régulateur. Elle met la sortie à
  son biais plus **d** quand la PV est sous la consigne (moins l'hystérésis), et au biais moins d quand
  la PV est au-dessus de la consigne (plus l'hystérésis). La boucle oscille alors d'elle-même, avec une
  petite amplitude et sans risque d'instabilité. **Relay amplitude d** est l'excursion de la sortie, en
  unités de la CO. Laissez **From the CO** pour la prendre de l'étiquette de la CO : la moitié du
  maximum moins le minimum de la CO entre les curseurs. Ou saisissez-la. **Hysteresis h** est la bande
  morte de l'interrupteur du relais, en unité de la PV (0 pour aucune). Saisissez la valeur qu'utilise
  votre relais : elle entre dans la formule de Ku.

Le simulateur de boucle a un test à relais sur sa face avant : voir
[Le test à relais](SIMULATEUR_DE_BOUCLE.md#le-test-à-relais).

#### 4. Résultats

Les crêtes de la PV sont trouvées sur le signal brut. Un maximum compte quand le signal est descendu
sous lui de plus que la plus grande valeur entre 5 % de l'excursion de la PV entre les curseurs et trois
fois le bruit, sans jamais dépasser 30 % de cette excursion. Un minimum, c'est la même chose dans l'autre sens. Les lignes sont :

| Ligne | Signification |
|---|---|
| Ku | Le gain ultime, en unité de la CO par unité de la PV. Oscillation entretenue : le gain utilisé. Relais : Ku = 4 d / (π a). Avec une hystérésis h inférieure à a : Ku = 4 d / (π √(a² − h²)). |
| Ku (%/%) | Le même, en pourcentage des plages. Affiché seulement quand les deux plages sont définies. |
| Pu | La période ultime : la moyenne des temps entre maximums consécutifs et entre minimums consécutifs. |
| Cycles | Le nombre de cycles complets entre les curseurs (le nombre de maximums moins 1). Il en faut au moins 3. |
| Amplitude a | La moitié de l'excursion crête à crête moyenne de la PV. |
| Amplitude trend | **Sustained**, **Growing** ou **Decaying**, avec le rapport de la dernière excursion crête à crête sur la première. Sustained signifie un rapport entre 0.85 et 1.15. |
| Relay amplitude d | Le d utilisé. Test à relais seulement. |

Placez le curseur de la souris sur une valeur pour voir la formule avec les nombres. Sur Trend, un
marqueur est dessiné sur chaque maximum et chaque minimum, et une ligne en tirets joint le premier et
le dernier maximum, avec l'étiquette « Pu = 41.2 s », par exemple.

**L'estimation de Ku par relais est approximative.** La formule utilise l'harmonique fondamentale de
l'oscillation (la fonction de description). La PV d'un procédé dominé par un retard, comme le niveau
d'un réservoir, est proche d'un triangle, et non d'une sinusoïde : l'estimation de Ku sort donc trop
basse, en général de 10 à 20 % sous le gain qui fait vraiment osciller la boucle, et parfois davantage.
C'est du côté sûr : les réglages qui en découlent sont un peu plus doux que ceux que les règles
prévoient. Prenez-les comme un point de départ, et comparez Ku et Pu avec un essai d'oscillation
entretenue si vous avez besoin de plus de précision.

**Checks.** La liste sous les résultats :

| Message | Quoi faire |
|---|---|
| « Fewer than three full cycles between the cursors: Pu is uncertain. Move the cursors to include more cycles. » | Enregistrez plus de cycles, ou déplacez les curseurs. |
| « The amplitude is growing: the gain in use is above Ku. Lower the gain a little: Ku is reached when the amplitude stays constant. » | Oscillation entretenue : baissez le gain. |
| « The amplitude is decaying: the gain in use is below Ku. Raise the gain a little: Ku is reached when the amplitude stays constant. » | Oscillation entretenue : augmentez le gain. |
| « The amplitude is growing (or decaying) between the cursors: the relay oscillation has not settled yet, so Ku is uncertain. Move the cursors to the part where the amplitude stays constant. » | Test à relais : laissez de côté les premiers cycles. |
| « The controller output reached the limit of its range: the oscillation is clipped, so Ku and Pu are not reliable. Use a smaller relay amplitude or a lower gain. » | Utilisez un d plus petit, ou un gain plus bas. |
| « The PV spends much more time on one side of its mean than on the other: the oscillation is not symmetric. This can come from an offset in the output or from a non-linear valve, and Ku is less reliable. » | La PV est au-dessus de sa moyenne pendant moins de 40 % ou plus de 60 % du cycle. Utilisez un biais qui maintient la PV près de la consigne. |
| « Ku can't be computed: the relay amplitude d is unknown. Choose the controller output (CO) tag in step 1 (it must move between the cursors), or type d. » | Test à relais sans d : pas d'étiquette de CO, ou une étiquette de CO qui ne bouge pas entre les curseurs. |
| « The hysteresis h is not smaller than the amplitude of the PV: it does not match this oscillation, so Ku is computed without it and comes out low. Check the value of h that your relay uses. » | L'hystérésis **Hysteresis h** saisie est au moins égale à l'amplitude a. Ku vaut alors 4 d / (π a). Saisissez le h que le relais utilise vraiment. |

La vérification de l'amplitude s'applique quand la dernière excursion diffère de la première de plus de
15 %.

#### 5. Réglage

Choisissez une règle dans **Rule**. Le tableau a une ligne pour chaque type de régulateur et suit le
groupe **Controller**, comme le tableau de réglage de la zone Open loop. Une ligne que la règle ne
définit pas affiche « not defined ». Les règles, dans la forme idéale, sont :

| Règle | Régulateur | Kp | Ti (s) | Td (s) |
|---|---|---|---|---|
| Ziegler-Nichols (closed loop) | P | 0.5 · Ku | — | — |
| | PI | 0.45 · Ku | Pu / 1.2 | — |
| | PID | 0.6 · Ku | Pu / 2 | Pu / 8 |
| Tyreus-Luyben | P | not defined | — | — |
| | PI | Ku / 3.2 | 2.2 · Pu | — |
| | PID | Ku / 2.2 | 2.2 · Pu | Pu / 6.3 |
| Some overshoot | PID seulement | 0.33 · Ku | Pu / 2 | Pu / 3 |
| No overshoot | PID seulement | 0.2 · Ku | Pu / 2 | Pu / 3 |

Ku est toujours positif ici, donc Kp est affiché positif. Pour une boucle à action directe (la PV
baisse quand la sortie monte), réglez l'action du régulateur sur directe et utilisez ces valeurs
telles quelles.

Ziegler-Nichols est la règle classique, et une règle vive : elle vise un amortissement au quart
d'amplitude, alors attendez-vous à un grand dépassement. Tyreus-Luyben, Some overshoot et No overshoot
sont plus douces. Essayez les réglages sur la boucle avec la zone **Closed loop** avant de vous y fier.

**Copy results** copie les tableaux des résultats et du réglage de cette zone. **Export > Analysis
results (CSV)...** et le bouton CSV du panneau ne couvrent que les résultats en boucle ouverte. Avec
**Include Analysis results** coché, l'image du graphique affiche une ligne comme « Ultimate test (relay):
Ku = 5.43 %/%, Pu = 19.2 s, 4 cycles, amplitude sustained ».

### Repères et options

Ces options se trouvent dans le panneau **Setpoints**, un onglet à côté d'**Analysis**, du côté droit
(View > Setpoints).

- **Show setpoints on** : cochez la PV et les autres étiquettes tracées dont vous voulez voir les
  repères. Le panneau trouve aussi leurs temps de repère. Chaque étiquette cochée obtient des
  marqueurs sur Trend, des lignes de repère et des lignes dans le tableau des repères. La liste est
  enregistrée dans le projet. Une étiquette qui n'est pas tracée sur Trend n'affiche ni marqueurs, ni
  lignes de repère, ni courbe du modèle, ni lignes, même si elle est cochée. Une PV non tracée est
  tout de même analysée (résultats et réglage), et une étiquette non tracée autre que la PV n'est pas
  analysée du tout, de sorte que les résultats exportés correspondent à ce que le panneau affiche.
- **Reference** : la façon dont les niveaux 0 % et 100 % sont déterminés.
  - **Value at cursor** (par défaut) : la valeur enregistrée au curseur, interpolée entre les deux
    échantillons qui l'entourent.
  - **Mean before cursor** : la moyenne des valeurs enregistrées dans la fenêtre de **W** secondes
    avant le curseur (0.1 à 3600 s, 1 s par défaut). Utilisez-la quand le signal est bruité.
- **Smoothing** S (**Off** par défaut, jusqu'à 3600 s) : une moyenne mobile centrée de largeur S,
  appliquée aux échantillons entre les curseurs avant la recherche des temps de repère. Les niveaux ne
  sont pas lissés.

  Le lissage introduit un biais. Une moyenne centrée commence à monter jusqu'à S/2 avant la vraie
  réponse : le temps du repère 0 % sort donc trop tôt d'au plus S/2, et L est trop petit. Avec le
  lissage activé, utilisez un modèle avec **From %** supérieur à 0 (par exemple 10), ou gardez S
  petit par rapport à L.
- **Setpoints (%)** : les pourcentages de l'échelon dont les temps sont trouvés. Par défaut : 0 %,
  28.3 % et 63.2 %. Saisissez une valeur de 0 à 100 (deux décimales ; la case commence à 50) et cliquez sur **Add**. Sélectionnez une entrée et cliquez sur
  **Remove**. La liste reste triée, sans doublons, et contient au plus 20 valeurs.
- **Show time and value on plot labels** : ajoute deux lignes à chaque étiquette de repère sur le
  graphique : le temps (t = 15.512 s) et la valeur cible avec son unité (y = 56.32 °C).
- **Guide lines** (cochée par défaut) : pour chaque repère trouvé, une ligne en tirets de son marqueur
  jusqu'au bas du graphique, et une autre droit vers la gauche jusqu'à l'axe Y. Elles montrent le temps
  et le niveau de chaque repère. Elles suivent le zoom et le déplacement, et elles sont incluses dans
  l'image du graphique.
- **Tableau des repères** : une ligne pour chaque étiquette cochée et chaque repère, avec ces
  colonnes :

| Colonne | Signification |
|---|---|
| Tag | Pastille de couleur et nom [unité]. |
| % | Le repère. |
| Target | Le niveau du repère : y0 + % × ΔPV. |
| Measured | La valeur enregistrée (non lissée) au temps trouvé. |
| Time (s) | Le temps trouvé. « — » quand il n'est pas trouvé entre les curseurs. |
| t − C1 (s) | Le temps trouvé moins le temps du curseur le plus à gauche. |

Chaque repère trouvé est marqué sur Trend par une croix à son temps et à son niveau, de la couleur de
l'étiquette, avec une étiquette comme « 63.2 % ». L'étiquette est dessinée dans une boîte blanche
avec une bordure de la couleur de l'étiquette, ce qui la garde lisible là où elle croise une courbe.

#### Comment les temps sont trouvés

Pour chaque repère, les échantillons enregistrés entre les curseurs sont parcourus ainsi :

1. Le point à 50 % est trouvé en premier : le premier échantillon qui a atteint le niveau 50 %, à
   partir de la valeur de départ. C'est l'ancrage.
2. Pour un repère de 50 % ou plus, la recherche va vers l'avant à partir de l'ancrage, jusqu'au
   premier échantillon qui a atteint le niveau du repère.
3. Pour un repère inférieur à 50 %, la recherche va vers l'arrière à partir de l'ancrage, jusqu'au
   dernier échantillon qui est encore du côté de départ du niveau du repère.
4. Le temps est interpolé linéairement entre les deux échantillons de part et d'autre du niveau.

Les échantillons manquants sont ignorés. Quand le niveau n'est jamais atteint, le temps affiche « — ».

La recherche ne sort jamais des curseurs : elle se termine à C2 avec le niveau 100 %, et 100 % n'est jamais
après C2. Le repère à 0 % est toujours à C1 : son temps est C1, son niveau est y0, et t − C1 vaut 0. Cela
vaut même lorsque le signal recoupe y0 plus tard, par exemple pour un signal périodique ou pour **Mean
before cursor**. Les autres repères sont recherchés comme décrit ci-dessus.

Les points du modèle sont recherchés de la même façon, même s'ils ne figurent pas dans la liste
Setpoints.

### Infobulles

Chaque valeur des tableaux de résultats, de réglage, de performance et de repères a une infobulle. Elle
explique la valeur en trois parties :

1. le nom de la valeur et sa signification ;
2. la formule générale ;
3. la même formule avec les nombres de ce résultat, et la valeur.

Par exemple, l'infobulle de K se lit : « K, process gain: change of the PV per unit of controller
output, once settled. K = ΔPV / ΔCO, K = 12.5 / 10 = 1.25 °C/%. » Les infobulles de L et de T
montrent la formule de la méthode choisie avec les temps de franchissement (pour Tangent, la
construction de la tangente). Les infobulles des valeurs de réglage montrent la formule de la règle
avec K, L, T et λ remplacés par leurs valeurs, puis la conversion vers la forme du régulateur. Les
infobulles du tableau de performance donnent la définition de chaque ligne avec les nombres de l'essai,
et celles de la colonne **Predicted** indiquent que la valeur vient de la simulation du modèle. Les
nombres dans les infobulles ont 4 chiffres significatifs.

### Copier et exporter les résultats

- **Copy results** (le bouton en haut du panneau) copie les tableaux de la zone affichée, avec une ligne
  vide entre eux.
  - **Open loop** : le tableau des résultats, le tableau **Compare** (tant qu'il est affiché), le
    tableau de réglage, le tableau **Kept results** (quand il a des lignes) et le tableau des repères. Les lignes de réglage commencent par le type de
    régulateur (P, PI ou PID), et leurs colonnes suivent le groupe **Controller**. Sans résultat valide,
    le bouton reste activé quand le tableau **Kept results** a des lignes : il copie alors ce tableau et
    le tableau des repères.
  - **Closed loop** : le tableau de performance, avec sa ligne d'en-tête (**Quantity**, **Measured** et,
    quand elle est affichée, **Predicted**), puis le tableau des repères. Le bouton est activé quand il
    y a un résultat en boucle fermée.
  - **Ultimate test** : le tableau des résultats et le tableau de réglage seulement (pas le tableau des
    repères). Le bouton est activé quand il
    y a un résultat d'essai ultime.
- **Ctrl+C** sur un tableau copie les cellules sélectionnées. Sans sélection, il copie tout le
  tableau, avec sa ligne d'en-tête.

Le texte est séparé par des tabulations. Le coller dans Excel ou Word place chaque valeur dans sa
propre cellule.

**Export results (CSV)...** dans le panneau, ou **Export > Analysis results (CSV)...**, est activé
quand la PV a un résultat valide. Le nom par défaut est `analysis.csv`, dans le dernier dossier
d'exportation ou dans Documents.

- Le fichier est en UTF-8 avec des fins de ligne CRLF et des virgules comme séparateurs. Il comporte
  deux sections, séparées par une ligne vide. La première a une ligne par repère
  (`tag,percent,target,measured,time_s,time_from_c1_s`). La seconde a une ligne par étiquette
  (`tag,c1_s,c2_s,y0,y100,delta_pv,delta_co,step_time_s,gain_k,dead_time_l_s,time_constant_t_s,fit_rms,fit_rms_percent,note`).
- Une valeur manquante est une cellule vide : `fit_rms` et `fit_rms_percent` sont donc vides quand
  aucun modèle n'est valide. Pour un résultat invalide, `note` contient le texte de l'erreur.
- Le fichier ne contient que les résultats en boucle ouverte, quelle que soit la zone affichée. Tant que
  la zone **Closed loop** est affichée, le bouton du panneau est désactivé, et son infobulle indique
  « The CSV export covers the open-loop results. Use Copy results for the closed-loop numbers. »
  Utilisez **Copy results** pour le tableau en boucle fermée. Le bouton est aussi désactivé dans la zone
  **Ultimate test**, avec une infobulle semblable. **Export > Analysis results (CSV)...** ne dépend pas
  de la zone.
- Le fichier contient les nombres du procédé autorégulant : le bouton et **Export > Analysis results
  (CSV)...** sont donc désactivés tant que le **Process type** est **Integrating**. L'infobulle indique
  « The CSV export covers the self-regulating open-loop results. Use Copy results for the integrating
  numbers. »

**Export > Graph image...** exporte Trend avec les marqueurs de repères et les superpositions de la
zone affichée. Avec **Include Analysis results** coché, la boîte (voir
[Image du graphique](#image-du-graphique)) contient le résumé de l'analyse, après le texte des curseurs.

- **Open loop** : les temps de C1 et de C2, les K, L, T et l'erreur d'ajustement de la PV, et les temps
  de repère des autres étiquettes.
- **Ultimate test** : une ligne avec Ku, Pu, le nombre de cycles et la tendance de l'amplitude, par
  exemple « Ultimate test (relay): Ku = 5.43 %/%, Pu = 19.2 s, 4 cycles, amplitude sustained », puis les
  temps de repère des autres étiquettes.
- **Closed loop** : une ligne avec les nombres mesurés de l'essai à la place de la ligne K, L et T, par
  exemple « SP step 50 → 60 %: overshoot 0.5 % (5 % of the step), settling 21.0 s (2 % band), IAE
  40.1 » (ou « max deviation ... » pour une perturbation). Quand la prédiction est affichée, une
  deuxième ligne commence par « Predicted: ». Viennent ensuite les temps de repère des autres
  étiquettes.

### Sauvegarde

Les paramètres d'Analysis sont enregistrés dans le projet : les choix de PV, de CO et de SP, les
plages, la zone affichée, le groupe Controller, la méthode (Tangent compris) et ses options, les
méthodes comparées, les repères, la référence, les options du modèle et du réglage, le type de procédé, les résultats conservés, les étiquettes du
graphique, la courbe du modèle et les lignes de repère. Pour la zone Ultimate test : le type d'essai, le
gain utilisé, l'amplitude et l'hystérésis du relais, et la règle. Pour la zone Closed loop : le type d'essai, les
consignes saisies, la bande de stabilisation, la prédiction et ses réglages de régulateur, le modèle du
procédé et l'échelon de charge. Les curseurs ne sont pas enregistrés dans un projet. Une session les
conserve (voir [Sessions](#sessions)).

### Essai avec le serveur de test

Cet essai utilise la zone **Open loop**, qui est celle affichée au démarrage du panneau.

1. Démarrez le serveur de test dans une console : `build\msvc-debug\bin\modbus_test_server.exe --port 1502`.
2. Démarrez l'application, choisissez **File > Open example...** et ouvrez `demo.mbproj` dans le dossier
   des exemples, puis cliquez sur **Connect**.
3. Double-cliquez sur la cellule **Value** de **Setpoint** (HR 100), saisissez 0 et confirmez. Ou
   cliquez sur **A: 0** dans le panneau Quick write. Attendez quelques secondes.
4. Ouvrez le panneau **Analysis** (View > Analysis). Dans **1. Signals**, choisissez **Lag** comme PV
   et **Setpoint** comme CO.
5. Placez C1 maintenant, avant l'échelon : cliquez sur **Place cursors** sur Trend, puis cliquez une
   fois dans le graphique avant l'échelon.
6. Écrivez 1000 dans **Setpoint** de la même façon, ou cliquez sur **B: 1000** dans le panneau Quick
   write, et attendez environ 10 s. Le signal **Lag** (IR 10) commence à monter après son temps mort
   de 1 s, avec une constante de temps de 2 s. Quand il est stabilisé, placez C2 de la même façon, ou
   cliquez sur **Find step** dans **2. Cursors** et vérifiez les curseurs sur Trend.
7. Les résultats de **Lag** montrent K ≈ 1, L ≈ 1 s et T ≈ 2 s. L'erreur d'ajustement devrait être
   Good, la courbe du modèle devrait suivre la courbe mesurée, et la liste des vérifications devrait
   être vide.
8. Cochez **Smith**, **0 % / 63.2 %** et **Tangent** dans **Compare with:** (la case de la méthode
   utilisée est masquée) pour voir comment L et T changent avec la méthode.

Le serveur de test ne ferme pas de boucle. Pour essayer la zone **Closed loop**, avec un échelon de
consigne, le tableau de performance et la prédiction, utilisez le
[Simulateur de boucle](SIMULATEUR_DE_BOUCLE.md) et le projet `examples\loop101.mbproj` : il a un
régulateur de niveau avec un temps mort, du bruit et un réservoir non linéaire.

## Projets

Les projets sont enregistrés sous forme de fichiers `.mbproj`. Un projet contient les paramètres de
connexion, la numérotation des registres (à partir de 1 ou non), la liste des étiquettes, y compris
leurs couleurs, l'axe Y et les préréglages d'écriture rapide, les plages des axes Y de la tendance, ainsi que les paramètres d'Analysis. Les
données enregistrées, les curseurs et la fenêtre de la tendance ne sont pas enregistrés dans un
projet. Pour les conserver, enregistrez une [session](#sessions).

Dans le fichier, chaque étiquette a une clé `axis` (`"left"` ou `"right"`) et des clés facultatives
`quickA` et `quickB` (les préréglages d'écriture rapide) et `writeMin` et `writeMax` (les limites
d'écriture ; une clé n'est écrite que lorsque la limite est définie). Les paramètres d'Analysis sont
dans un objet `analysis` : `pvTag` et `setpointTags` (la PV et les étiquettes dont les repères sont
affichés), `deltaCoTag` et `deltaCo`, `method` (`"0-63.2"`, `"smith"`, `"sundaresan"`, `"tangent"` ou `"custom"`),
`modelPercents`, `percents`, `reference` (`"cursor"` ou `"mean"`), `referenceWindowS`, `smoothingS`,
`pvRange`, `coRange`, `showModel`, `modelColor` (`"#RRGGBB"`, `"#202020"` par défaut), `guideLines`, `detailedLabels`, `tuningRule` (`"zn"`,
`"cohen-coon"`, `"imc"` ou `"simc"`), `lambdaS` et `timeUnit` (`"s"` ou `"min"`). Les clés de la zone Closed loop et du groupe Controller sont aussi dans l'objet `analysis`, toutes facultatives : `mode` (`"open"`, `"closed"` ou `"ultimate"`, la zone affichée), `spTag` (l'étiquette de la SP ; 0 signifie une consigne saisie), `tangentT632` (vrai ou faux, la variante « T from the 63.2 % point »), `compareMethods` (un tableau de `"0-63.2"`, `"smith"`, `"sundaresan"` et `"tangent"`), `controller` (`form` : `"ideal"`, `"series"` ou `"parallel"` ; `gain` : `"kp"` ou `"pb"` ; `integral` : `"time"` ou `"repeats"`) et `closedLoop` : `test` (`"setpoint"` ou `"disturbance"`), `spBefore` et `spAfter` (les consignes saisies), `band` (la bande de stabilisation en %, plus grande que 0 et jusqu'à 50), `prediction` (`show`, `kp`, `ti` et `td`, en forme idéale, en s), `model` (`set`, `k`, `l` en s, `t` en s et `source`, un texte) et `loadStep`. Les clés ajoutées avec la zone Ultimate test, le procédé intégrateur et les résultats conservés sont aussi facultatives : `processType` (`"self-regulating"` ou `"integrating"`), `ultimate` (`test` : `"sustained"` ou `"relay"` ; `ku`, le gain utilisé, plus grand que 0 ; `relayD` et `relayH`, 0 ou plus ; `rule` : `"zn"`, `"tyreus-luyben"`, `"some-overshoot"` ou `"no-overshoot"`), `kept` (un tableau d'au plus 50 résultats conservés, chacun avec `label`, `processType`, `method`, `c1`, `c2`, `pvAtStart`, `deltaCo`, `deltaPv`, `gain`, `l`, `t` et `fit`) et, dans `closedLoop.model`, `integrating` (vrai quand le modèle est intégrateur, `k` contenant alors Kv). Une clé absente garde la valeur par défaut (la zone Open loop, une consigne saisie, la forme idéale, un procédé autorégulant). Un projet enregistré avec une `method` la conserve. Un ancien projet dont l'objet `analysis` n'a pas de `method` garde `"0-63.2"` (ou `"custom"` si ses `modelPercents` ne sont pas 0 et 63.2) ; un nouveau projet commence avec `"smith"`. Un objet
`yAxes` de premier niveau contient les plages fixées des axes Y de la tendance : `left` et `right` valent chacun `"auto"` ou une paire `[min, max]` avec min inférieur à max (par exemple `"left": [0, 100]`). Une clé absente vaut `"auto"`. Un tableau
`hiddenColumns` de premier niveau énumère les colonnes du tableau des étiquettes masquées dans ce
projet (par exemple `"raw"`, `"gain"`, `"quickA"`). Toutes ces clés sont facultatives : un fichier
qui en est dépourvu se charge avec les valeurs par défaut (la vue compacte pour `hiddenColumns`).

| Élément de menu | Raccourci | Action |
|---|---|---|
| File > New | Ctrl+N | Liste d'étiquettes vide. Les champs de connexion reprennent les derniers paramètres de connexion. |
| File > Open... | Ctrl+O | Ouvre un fichier `.mbproj`. |
| File > Open example... | | Ouvre un des projets d'exemple (`demo.mbproj`, `cm50.mbproj`, `loop101.mbproj`) du dossier des exemples. |
| Simulation > Charger une simulation... | | Charge une simulation du [simulateur de boucle](SIMULATEUR_DE_BOUCLE.md). Elle charge les étiquettes, ouvre le simulateur et s'y connecte. Voir [Charger une simulation](#charger-une-simulation). |
| Fichier > Ouvrir un fichier récent | | Les 8 derniers projets et sessions ouverts ou enregistrés. Les exemples n'y figurent pas. Un fichier qui n'existe plus est retiré de la liste quand vous le choisissez. **Vider la liste** efface son contenu. |
| File > Save | Ctrl+S | Enregistre dans le fichier courant. Demande un nom quand le projet n'en a pas. |
| File > Save As... | Ctrl+Shift+S | Enregistre sous un nouveau nom. `.mbproj` est ajouté s'il manque. |
| File > Quit | Ctrl+Q | Ferme l'application. |

Le titre de la fenêtre affiche `*` quand il y a des modifications non enregistrées. New, Open et Quit
demandent s'il faut enregistrer (Save, Discard ou Cancel).

Démarrage : l'application démarre avec un projet vide, non enregistré (Untitled, sans étiquette). Les
champs de connexion sont ceux de votre dernière connexion. Elle ne rouvre pas le dernier projet.
Ajoutez vos propres étiquettes, ou choisissez **File > Open example...** pour ouvrir un des projets
d'exemple. Les projets d'exemple se trouvent dans le dossier `examples` de l'installation. L'ouverture
d'un exemple demande d'abord ce qu'il faut faire des modifications non enregistrées, comme Open.
Pour démarrer avec un projet, donnez son chemin sur la ligne de commande :

```bat
build\msvc-debug\bin\modbus_control.exe examples\demo.mbproj
```

[`examples/demo.mbproj`](../../examples/demo.mbproj) contient les étiquettes de démonstration (Sine,
Triangle, Counter, Square, Noise, Sawtooth, Lag, Setpoint, Float sine, Float sine (CDAB) et Int32 saw)
et se connecte au serveur de test à 127.0.0.1:1502, unité 1, avec une période de 200 ms.
[`examples/cm50.mbproj`](../../examples/cm50.mbproj) est un point de départ pour un ABB CM50 (voir la
section suivante).
[`examples/loop101.mbproj`](../../examples/loop101.mbproj) sert au [simulateur de boucle](SIMULATEUR_DE_BOUCLE.md).

### Charger une simulation

Le menu **Simulation** charge une simulation du [simulateur de boucle](SIMULATEUR_DE_BOUCLE.md) en une
seule étape. Choisissez **Simulation > Charger une simulation...**. La boîte de dialogue liste les
simulations prises en charge par le simulateur de boucle, avec une description d'une ligne pour celle
qui est sélectionnée. Il n'y a pas de sélecteur de fichier. La liste contient huit entrées, une par
scénario. Chacune charge le projet indiqué dans le tableau :

| Entrée | Scénario | Projet |
|---|---|---|
| « Boucle de niveau LIC-101, essai à l'échelon » | `loop101-step.mbloop` | `loop101.mbproj` |
| « Boucle de niveau LIC-101, sortie par pompe (intégrateur) » | `loop101-integrating.mbloop` | `loop101.mbproj` |
| « Boucle de débit FIC-201, essai à l'échelon » | `flow201-step.mbloop` | `flow201.mbproj` |
| « Boucle de débit FIC-201, vanne qui colle » | `flow201-sticky-valve.mbloop` | `flow201.mbproj` |
| « Boucle de débit FIC-201, vanne linéaire » | `flow201-linear-valve.mbloop` | `flow201.mbproj` |
| « Boucle de température TIC-301, essai à l'échelon » | `temp301-step.mbloop` | `temp301.mbproj` |
| « Boucle de température TIC-301, faible débit traversant » | `temp301-low-flow.mbloop` | `temp301.mbproj` |
| « Boucle de température TIC-301, entrée froide (perturbation) » | `temp301-cold-inlet.mbloop` | `temp301.mbproj` |

L'entrée de sortie par pompe a une pompe à débit constant à la place de la vanne manuelle : le niveau est
donc un procédé intégrateur.

Choisissez une simulation et cliquez sur **Charger**. Modbus Control fait alors ce qui suit.

- Si le projet a des modifications non enregistrées, la question habituelle s'affiche d'abord
  (Enregistrer, Ne pas enregistrer ou Annuler). Avec Enregistrer, on vous demande un nom si le projet
  n'en a pas.
- Il charge les étiquettes du projet correspondant, comme le fait **Fichier > Ouvrir un exemple...**.
- Il ouvre le simulateur de boucle avec ce scénario.
- Il attend jusqu'à 10 s que le simulateur écoute, puis s'y connecte tout seul.

Si Modbus Control a ouvert un simulateur encore en marche, il demande s'il faut le redémarrer avec la
simulation choisie. Si un autre programme écoute déjà sur le port du simulateur, par exemple un
simulateur que vous avez lancé vous-même, Modbus Control vous demande de le fermer d'abord et ne change
rien.

Si le simulateur ne démarre pas, un avertissement en donne la raison. Les étiquettes restent chargées,
mais rien ne se connecte.

Fermer Modbus Control ferme aussi le simulateur qu'il a ouvert. Un simulateur lancé autrement n'est
jamais fermé.

**File > Open** et **File > Open example...** ne changent pas. Vos propres fichiers `.mbloop` ne figurent
pas dans la liste. Ouvrez-les depuis le simulateur lui-même, avec le menu File ou l'option `--scenario`.

## Sessions

Un fichier de session (`.mbsession`) conserve un enregistrement des données pour que vous puissiez le
consulter plus tard, sans connexion. Il contient :

- le projet : les paramètres de connexion, les étiquettes et les paramètres d'Analysis,
- l'enregistrement : l'historique de la tendance avec son heure de départ,
- les curseurs (C1 à C6) de Trend.

| Élément de menu | Action |
|---|---|
| File > Save session... | Enregistre le projet, l'enregistrement et les curseurs dans un fichier `.mbsession`. `.mbsession` est ajouté s'il manque. |
| File > Open session... | Ouvre une session. La connexion est d'abord fermée, si elle est ouverte. |

### Consultation et analyse hors ligne

Après **Open session...**, Trend, le panneau Cursors et le panneau Analysis affichent les données
enregistrées et les curseurs sauvegardés. Rien n'est scruté. Analysis fonctionne comme d'habitude, tout
comme les exportations de l'image du graphique et du CSV. Les écritures sont impossibles tant que vous
ne vous connectez pas.

Le titre de la fenêtre affiche le nom du fichier de session. Le projet contenu dans une session n'est
pas encore un fichier `.mbproj` : utilisez File > Save As... pour le conserver sous cette forme.

C'est la façon d'analyser un enregistrement de laboratoire à la maison : enregistrez la session au
laboratoire, copiez le fichier, puis ouvrez-le avec File > Open session... à la maison.

### Se connecter après l'ouverture d'une session

Quand vous cliquez sur **Connect** avec une session chargée, une question demande quoi faire de
l'enregistrement :

- **Continue this recording** : les nouveaux échantillons sont ajoutés après les données chargées. Un
  trou est dessiné dans la tendance, et le temps continue à partir de l'heure de départ chargée.
- **Start a new recording** : les données chargées sont retirées de l'affichage et le temps repart à
  0. Le fichier de session sur le disque n'est pas modifié.
- **Cancel** : rien n'est connecté.

### Enregistrements non sauvegardés

Modbus Control pose une question avant de perdre un enregistrement qui n'est pas sauvegardé. Elle apparaît
quand vous quittez, ouvrez une session, chargez une simulation, ou commencez un nouvel enregistrement après
avoir ouvert une session :

- Elle apparaît dès que l'enregistrement contient au moins 30 s non sauvegardées. Si vous vous êtes reconnecté
  pour continuer une session ouverte, chaque nouvel échantillon compte.
- **Enregistrer** ouvre la boîte de dialogue d'enregistrement de session, **Ne pas enregistrer** abandonne
  l'enregistrement et **Annuler** revient en arrière.
- Une session contient aussi le projet. Si le projet a également des modifications non enregistrées, la
  question le précise, et Enregistrer couvre les deux.

Nouveau et Ouvrir conservent un enregistrement en cours : ils ne posent la question que pour le projet. Une
exportation CSV ne compte pas comme une sauvegarde, car elle ne conserve ni les curseurs ni le projet.

### Après un plantage ou une panne de courant

Tant qu'un enregistrement n'est pas sauvegardé, une copie est écrite une fois par minute. Si Modbus Control ne
s'est pas fermé normalement, le démarrage suivant propose de restaurer l'enregistrement :

- **Restaurer** l'ouvre comme une session : hors ligne, avec ses curseurs et son projet, et pas encore
  sauvegardé. Sauvegardez-le avec **Fichier > Enregistrer la session...**
- **Supprimer** efface la copie.
- Fermer la question sans répondre garde la copie pour le prochain démarrage.

Vous perdez au plus la dernière minute. Si plusieurs fenêtres étaient ouvertes, l'enregistrement le plus récent
est proposé en premier. Après une restauration, les autres sont proposés au démarrage suivant.

### Taille des fichiers

Le fichier de session contient tout l'enregistrement en mémoire : sa taille suit donc la durée de
l'enregistrement et le nombre d'étiquettes. L'historique est limité à 72 000 lignes (environ 2 heures
avec une période de 100 ms). Pour 2 heures à 100 ms avec 20 étiquettes, le fichier fait environ 14 Mo.

## Connexion à un ABB ControlMaster CM50

Les faits ci-dessous proviennent du manuel ABB IM/CM/C-EN Rev. I. Vérifiez-les en fonction du
micrologiciel et de la configuration de votre régulateur.

**Configuration du régulateur**

- Modbus TCP nécessite l'option Ethernet du régulateur.
- Le port est fixé à 502. Entrez 502 dans le champ Port.
- Le régulateur accepte au plus 3 connexions simultanées : fermez donc les autres clients Modbus si
  Connect échoue.
- Le régulateur peut restreindre les clients par adresse IP (autorisation IP des clients). Si c'est le
  cas, ajoutez l'adresse de ce PC.
- **Unit** est l'adresse d'appareil (Device Address) du régulateur (1..247).

**Les numéros de registre dépendent de la révision du manuel.** Les registres eux-mêmes sont les
mêmes, mais ABB a changé la façon de les numéroter dans les tableaux :

- La Rev. A imprime des adresses à partir de 0 : le tableau des registres d'entrée commence à
  `0000` (Output 1), les bobines (coils) commencent à `0` et la variable de procédé de la boucle 1
  est `5008`.
- Les révisions suivantes (par exemple la Rev. I) impriment des numéros à partir de 1 : le même
  tableau commence à `0001`, les bobines commencent à `1` et la variable de procédé de la boucle 1
  est `5009`.

Regardez la première ligne du tableau des registres d'entrée de votre manuel. Si c'est `0001`,
cochez **Options > Use 1-based register numbers** et saisissez les numéros tels qu'ils sont
imprimés. Si c'est `0000`, laissez l'option décochée et saisissez-les aussi tels qu'ils sont
imprimés. Dans les deux cas, l'application envoie l'adresse 5008 pour la variable de procédé de la
boucle 1. Si une valeur semble encore fausse, comparez-la avec l'affichage du régulateur : un
registre décalé de un donne une valeur absurde (ou « Illegal data address »).

**Les valeurs à virgule flottante** sont en simple précision IEEE-754, mot de poids fort en premier :
ordre des octets `ABCD`. Si le paramètre « Reverse IEEE Data » du régulateur est à Yes, les mots sont
inversés : utilisez `CDAB`.

**Écritures.** Le manuel documente les registres de maintien pour FC03 (lecture) et FC06 (écriture
simple). Les consignes float32 de `examples/cm50.mbproj` sont écrites avec FC16 (Write Multiple
Registers) : une seule requête transporte les deux registres, de sorte que le régulateur ne contient
jamais une moitié d'ancienne valeur et une moitié de nouvelle. Si votre CM50 n'accepte pas FC16, il
rejette la requête (rien n'est écrit) et l'application le signale ; un tel régulateur ne peut pas
recevoir d'écritures float32 depuis cette application.

**Premières écritures vers un vrai régulateur**

1. Connectez-vous avec toutes les étiquettes en lecture seule (Writable décoché). Comparez chaque
   valeur avec l'afficheur du régulateur. L'ordre des octets et les numéros de registre ne sont
   corrects que si les valeurs concordent. Une étiquette avec l'icône d'avertissement a un encodage
   non confirmé : confirmez-le avec **Detect encoding...** (voir Détection de l'encodage) avant d'y
   écrire. Une étiquette 16 bits sur la moitié d'une consigne float32 est signalée de la même façon
   (voir [Une étiquette 16 bits sur la moitié d'une valeur 32 bits](#une-étiquette-16-bits-sur-la-moitié-dune-valeur-32-bits)).
2. Sur chaque étiquette inscriptible, réglez **Min** et **Max** à la plage permise par le régulateur
   pour ce paramètre.
3. Cochez **Writable** sur l'étiquette.
4. Réécrivez la valeur actuelle de la consigne sans la modifier, et vérifiez qu'elle est relue à
   l'identique.
5. Faites ensuite un petit changement, et vérifiez l'afficheur du régulateur et la tendance.
6. Gardez la confirmation des écritures rapides activée (**Options > Confirm quick writes**) tant que
   vous ne connaissez pas bien les étiquettes.

**Exemples d'étiquettes** (numéros à partir de 1, comme dans la Rev. I, avec l'option à partir de 1
activée; soustrayez 1 pour un manuel Rev. A) :

| Nom | Zone | Registre | Type | Remarques |
|---|---|---|---|---|
| Loop 1 Process Variable | Input | 5009 | float32, `ABCD` | Lecture seule. |
| Loop 1 Control Output | Input | 5013 | float32, `ABCD` | Lecture seule. |
| Loop 1 Local Setpoint 1 | Holding | 6639 | float32, `ABCD` | Inscriptible. Limites données en exemple : Min 0, Max 100 (valeurs provisoires). |
| Alarm 1 Trip | Holding | 6591 | float32, `ABCD` | Inscriptible. Limites données en exemple : Min 0, Max 100 (valeurs provisoires). |
| Totalizer 1 Batch Total | Input | 4001 | uint32, `ABCD` | Le manuel n'indique pas si la valeur est signée ; essayez `int32` si la valeur semble erronée. |
| Instrument Type | Input | 3 | uint16 | Lecture seule. |

`examples/cm50.mbproj` contient ces étiquettes, avec l'option à partir de 1 activée, l'hôte
192.168.1.50, le port 502, l'unité 1 et une période de 500 ms. Ouvrez-le avec File > Open, ou donnez
son chemin sur la ligne de commande, puis changez l'hôte et l'unité pour qu'ils correspondent à votre
régulateur. Les valeurs de consigne et de déclenchement (trip) sont écrites avec confirmation, mais
vérifiez-les d'abord par rapport aux limites propres du régulateur.

Le fichier d'exemple a des limites **Min** et **Max** de 0 et 100 sur **Loop 1 Local Setpoint 1** et
**Alarm 1 Trip**. Ce sont des valeurs provisoires, et non les vraies plages du régulateur.
Remplacez-les par la plage permise de chaque paramètre, d'après votre régulateur, avant d'y écrire.

**Bobines et entrées discrètes.** Le logiciel lit et écrit des bobines et lit des entrées discrètes (voir
[Bobines et entrées discrètes](#bobines-et-entrées-discrètes)), par exemple pour des états d'alarme ou
le mode automatique/manuel. Consultez le manuel de votre régulateur pour savoir quelles bobines et quelles
entrées discrètes il a. Elles sont numérotées comme les registres (voir la numérotation plus haut).

**Non pris en charge par cette application :** Modbus RTU (série). Utilisez la face avant du régulateur
ou un autre outil pour cela.

## Enregistrement des données

- Chaque cycle de scrutation est enregistré sous la forme d'une ligne, qui couvre toutes les
  étiquettes, et pas seulement celles qui sont tracées.
- L'historique est conservé en mémoire : 72 000 lignes, environ 2 heures avec une période de 100 ms.
  Les lignes les plus anciennes sont supprimées en premier.
- La base de temps commence à la première connexion de cette exécution. Se déconnecter puis se
  reconnecter continue la même ligne de temps, et les données enregistrées ne sont pas effacées.
  Utilisez **Clear data** au-dessus de la tendance (ou redémarrez l'application) pour commencer un
  nouvel enregistrement.

## Limites

- Un seul serveur à la fois.
- Modbus TCP seulement. Aucune connexion série (RTU).
- Registres de maintien, registres d'entrée, bobines et entrées discrètes. Les registres ont les types
  `int16` ou `uint16` (un registre) ou `int32`, `uint32` ou `float32` (deux registres) ; les bobines et
  les entrées discrètes sont `bool`.
- Certains serveurs TCP ignorent le numéro d'unité. Il est tout de même envoyé avec chaque requête.
- L'historique est en mémoire seulement. Un fichier de projet ne le conserve pas ; un fichier de
  session, oui (voir [Sessions](#sessions)).
