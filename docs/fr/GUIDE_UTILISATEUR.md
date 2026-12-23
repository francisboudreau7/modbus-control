# Guide de l'utilisateur de Modbus Control

Lire en ligne : [https://francisboudreau7.github.io/modbus-control/fr/guide/](https://francisboudreau7.github.io/modbus-control/fr/guide/)

English version: [User Guide](../USER_GUIDE.md) · Vous découvrez le logiciel? Faites d'abord le
[Guide de démarrage rapide](GUIDE_DEMARRAGE_RAPIDE.md).

Les formules, les tableaux et les formats de fichier sont dans la [Référence](REFERENCE.md). Pour vous
exercer sans matériel, utilisez le [serveur de test](../TEST_SERVER.md) (en anglais) ou le
[simulateur de boucle](SIMULATEUR_DE_BOUCLE.md).

## Fenêtre et installation

### Disposition de la fenêtre

| Zone | Emplacement | Contenu |
|---|---|---|
| Barre de connexion | en haut | Hôte, port, unité, délai, période, voyant d'état, **Connecter** / **Déconnecter**. |
| Tendance | au centre | Le graphique en direct et ses boutons. |
| **Étiquettes** | en bas | La table des étiquettes. |
| **Journal des écritures** | en bas, un onglet à côté d'Étiquettes | Chaque écriture envoyée à l'appareil. |
| **Curseurs** | à droite | Instants et valeurs des curseurs. |
| **Écriture rapide** | à droite | Un bouton pour chaque valeur prédéfinie. |
| **Analyse** | à droite | Essai à l'échelon, réglage, boucle fermée, essai ultime. |
| **Consignes** | à droite | Les repères de consigne et leur tableau. |
| Barre d'état | bord du bas | Messages, mention **Étiquettes verrouillées** et état de la connexion. |

Les menus sont Fichier, Exporter, Affichage, Simulation, Options et Aide. Pour rouvrir un panneau fermé,
utilisez le menu **Affichage**. La taille et la disposition de la fenêtre sont mémorisées.

![La fenêtre principale après un essai à l'échelon : tendance, panneau Analyse et tableau des étiquettes](../images/fr/main-window.png)

**Aide > Démarrage rapide** et **Aide > Guide de l'utilisateur** ouvrent les guides en ligne, ou la copie
installée quand le navigateur ne peut pas être ouvert.

### Langue

Choisissez **Options > Langue** : **Langue du système** (par défaut : le français sur un Windows en
français, sinon l'anglais), **English** ou **Français**. Le changement s'applique au prochain démarrage du
logiciel. Le simulateur de boucle suit le même réglage. Ce guide montre les libellés français.

Les fichiers sont écrits en anglais, avec le point comme séparateur décimal, quelle que soit la langue.
Quand vous tapez un nombre, la virgule décimale est aussi acceptée. Le séparateur de milliers ne l'est pas.

### Version portable

La version publiée comprend un fichier zip, `ModbusControl-<version>-portable.zip`, qui fonctionne sans
installation.

1. Faites un clic droit sur le zip, choisissez **Propriétés**, cochez **Débloquer** et cliquez sur **OK**.
2. Extrayez-le où vous voulez.
3. Lancez `bin\modbus_control.exe`.

Les réglages sont enregistrés dans `bin\settings`. Dans un dossier en lecture seule, ils vont plutôt dans le
registre Windows. La version portable n'a ni association de fichiers ni entrées dans le menu Démarrer.
Supprimez le dossier pour l'enlever.

## Connexion

### Se connecter à un appareil

1. Remplissez la barre de connexion.
2. Cliquez sur **Connecter**, ou appuyez sur Entrée dans **Hôte**.
3. Pour arrêter, cliquez sur **Déconnecter**.

| Champ | Quoi entrer |
|---|---|
| Hôte | Une adresse IPv4 ou `localhost`. Les autres noms d'hôte sont refusés. |
| Port | 1 à 65535. |
| Unité | Le numéro d'unité Modbus (Unit ID), 0 à 247. |
| Délai d'attente | Combien de temps attendre une réponse : 100 à 60000 ms. |
| Période | Temps entre deux lectures de toutes les étiquettes : 100 à 60000 ms. |

Les champs sont en lecture seule pendant la connexion. Les dernières valeurs utilisées sont mémorisées.

La flèche du champ Hôte donne la liste des 10 derniers serveurs auxquels vous vous êtes connecté, avec leur
port et leur unité. Choisissez-en un pour remplir les trois champs. `localhost` et `127.x.x.x` n'y figurent
pas. **Vider la liste** la vide.

Le voyant d'état indique l'état. Placez le pointeur dessus pour voir pourquoi le dernier essai a échoué.

| Couleur | État |
|---|---|
| Gris | Déconnecté. |
| Jaune | Connexion en cours. |
| Vert | Connecté, lecture en cours. |
| Orange | Reconnexion en cours. Le logiciel réessaie jusqu'à ce que vous cliquiez sur **Déconnecter**. |

Tant que la connexion est coupée, les étiquettes affichent la qualité **Déconnectée** et la tendance a un
trou.

Pour un régulateur ABB, voyez [Utiliser un régulateur ABB CM50](CM50.md).

### Charger une simulation

Une simulation est une boucle de procédé toute prête. Une seule commande charge ses étiquettes, démarre le
simulateur de boucle et se connecte.

1. Choisissez **Simulation > Charger une simulation...**.
2. Choisissez une boucle de niveau, de débit ou de température. Chaque entrée a une courte description.
3. Cliquez sur **Charger**. Répondez à la question d'enregistrement si le projet a des modifications non
   enregistrées.

![La fenêtre Charger une simulation](../images/fr/load-simulation.png)

Le logiciel attend jusqu'à 10 s que le simulateur soit à l'écoute, puis se connecte tout seul. Si un
simulateur qu'il a ouvert fonctionne encore, il demande s'il faut le redémarrer. Si un autre programme
utilise déjà le port du simulateur, fermez ce programme et réessayez. La fermeture de Modbus Control ferme
le simulateur qu'il a ouvert, jamais celui que vous avez démarré vous-même.

![Le simulateur de boucle : le réservoir et la face avant du régulateur](../images/fr/simulator.png)

## Étiquettes

Une étiquette est une valeur lue par le logiciel : un registre, une bobine ou une entrée discrète. Chaque
ligne de la table des étiquettes est une étiquette.

Pour ajouter une étiquette :

1. Cliquez sur **Ajouter**.
2. Choisissez la **Zone** et tapez l'**Adresse**.
3. Cliquez sur **Ajouter** dans la boîte de dialogue.

La table s'ouvre en vue compacte. Pour afficher une colonne masquée, faites un clic droit sur un en-tête de
colonne.

| Colonne | Ce que vous réglez ou lisez |
|---|---|
| Nom | Affiché dans la table, la légende et le panneau des curseurs. |
| Zone | Registre de maintien, registre d'entrée, bobine ou entrée discrète. |
| Adresse | 0 à 65535. Avec les numéros à partir de 1, la colonne s'appelle **Registre** : 1 à 65536. |
| Type | `int16`, `uint16` (un registre); `int32`, `uint32`, `float32` (deux). Les bobines et les entrées sont `bool`. |
| Ordre des octets | Ordre des deux registres : `ABCD`, `CDAB`, `BADC`, `DCBA`. |
| Gain, Décalage | Valeur = brut x gain + décalage. Le gain ne peut pas être 0. |
| Unité | Affichée dans la légende et l'en-tête CSV. |
| Inscriptible | Permet les écritures. Registres de maintien et bobines seulement. |
| Tracer, Axe, Couleur | Afficher la courbe, sur l'axe Y gauche ou droit, de cette couleur. |
| Brut | Le registre tel que lu. |
| Valeur | La valeur mise à l'échelle. Double-cliquez dessus pour écrire. |
| Min, Max | Plus basse et plus haute valeur que vous pouvez écrire. Vide signifie aucune limite. |
| Rapide A, Rapide B | Valeurs prédéfinies pour les écritures en un clic. |
| Qualité | **Bonne**, ou la raison de l'échec de la dernière lecture. Placez le pointeur dessus pour voir une écriture échouée. |

Une écriture hors de **Min** et **Max** est refusée, même quand ces colonnes sont masquées. Réglez-les sur
la plage que votre régulateur accepte.

Pendant la connexion, vous ne pouvez pas modifier **Zone**, **Adresse**, **Type**, **Ordre des octets** ni
**Inscriptible**. Déconnectez-vous d'abord.

### Ajouter une étiquette

Le bouton **Ajouter** de la boîte de dialogue reste désactivé tant que la zone et l'adresse ne sont pas
valides, ou que l'étiquette partage un registre avec une autre. Une ligne rouge nomme l'étiquette qu'elle
chevauche. Un nom laissé vide devient `Étiquette <numéro>`.

Pendant la connexion, la boîte de dialogue peut lire le registre pour vous :

1. Cliquez sur **Lire** pour voir la valeur brute et ce qu'elle vaut comme valeur 16 bits et comme
   `float32`.
2. Cliquez sur **Détecter le codage** pour choisir entre une valeur 16 bits et un `float32`. L'adresse peut
   reculer d'un registre, au début du nombre à virgule flottante.
3. Vérifiez le type et l'ordre des octets, puis cliquez sur **Ajouter**.

Un registre qui lit 0 ne permet pas de trancher. Réessayez quand la valeur n'est pas 0, ou choisissez le
type vous-même. Quand vous n'êtes pas connecté, l'étiquette est ajoutée telle que vous l'avez réglée et
vérifiée à la prochaine connexion.

### Valeurs 32 bits et ordre des octets

`int32`, `uint32` et `float32` utilisent deux registres : **Adresse** et le suivant. La plus haute adresse
d'une telle étiquette est 65534. **Ordre des octets** indique comment les quatre octets sont placés dans les
deux registres. `ABCD` est la valeur par défaut de Modbus.

Si une valeur 32 bits paraît fausse (beaucoup trop grande ou trop petite, ou qui saute), essayez d'abord
`CDAB`, puis les autres. Le [tableau de l'ordre des octets](REFERENCE.md#ordre-des-octets) montre chaque
disposition.

### Numérotation des registres

Modbus compte les adresses à partir de 0. Beaucoup de manuels d'appareils comptent à partir de 1.

- Cochez **Options > Numéroter les registres à partir de 1** pour taper et lire les numéros tels que le
  manuel les imprime. La colonne **Adresse** devient **Registre**. L'appareil reçoit la même requête.
- Le réglage est enregistré dans le projet. Il ne peut pas être modifié pendant la connexion.
- Les messages d'erreur de lecture dans la barre d'état montrent toujours des adresses comptées à partir
  de 0.

Un numéro copié d'un manuel peut pointer un registre à côté. Après la connexion, si une étiquette est
refusée mais que sa voisine répond, un message demande quoi faire. La vérification ne fait que lire.

| Bouton | Effet |
|---|---|
| **Utiliser des numéros à partir de 1** (ou **Utiliser des numéros à partir de 0**) | Déplace toutes les étiquettes d'un registre et change la numérotation : vous voyez toujours les numéros que vous avez tapés. Offert seulement si aucune étiquette n'a eu la qualité Bonne. |
| **Déplacer ces étiquettes** | Déplace seulement les étiquettes nommées, d'un registre. |
| **Conserver** | Le choix par défaut. Rien ne change. |

Une étiquette déplacée n'est plus **Inscriptible**. Quand les étiquettes sont verrouillées, le message ne
fait que vous informer.

### Bobines et entrées discrètes

Une bobine est un bit que vous pouvez lire et écrire. Une entrée discrète est un bit que vous pouvez
seulement lire. Les deux affichent `ON` ou `OFF`. Elles n'ont ni gain, ni décalage, ni ordre des octets, et
leur courbe est en escalier. Elles ne peuvent pas servir de PV, de CO ou de SP dans le panneau Analyse.

### Modifier et masquer des colonnes

- Double-cliquez sur une cellule, ou appuyez sur F2, pour la modifier.
- **Dupliquer** copie les lignes sélectionnées. **Supprimer**, ou la touche Suppr, les enlève.
- **Écrire la sélection...** écrit plusieurs étiquettes à la fois (voir
  [Écrire plusieurs valeurs](#écrire-plusieurs-valeurs)).
- Faites un clic droit sur un en-tête de colonne pour cocher ou décocher des colonnes, choisir **Afficher
  toutes les colonnes** ou choisir **Vue compacte**. Les colonnes masquées s'appliquent toujours. Le choix
  est enregistré dans le projet.

## Détection du codage

### Pourquoi et quand elle se fait

Une valeur 32 bits peut être lue de 12 façons : trois types dans quatre ordres des octets. Avec la mauvaise,
la valeur que vous lisez n'a aucun sens, et une valeur que vous écrivez arrive dans l'appareil comme un autre
nombre. L'appareil l'accepte.

Le logiciel compare les lectures avec les 12 façons :

- **Une étiquette 32 bits nouvelle ou déplacée** affiche une icône d'avertissement jusqu'à sa confirmation.
  Après trois bonnes lectures, le logiciel confirme l'étiquette, la modifie ou vous pose la question. Une
  étiquette qu'il a modifiée lui-même garde l'avertissement : comparez sa valeur avec celle de l'appareil
  avant d'écrire.
- **Quand vous vous connectez**, une étiquette 32 bits qui lit des valeurs invraisemblables est nommée dans
  un message. Cliquez sur **Examiner...** pour les vérifier une à une, ou sur **Fermer**.

### Choisir le codage

1. Faites un clic droit sur l'étiquette et choisissez **Détecter le codage...**.
2. Tapez le nombre affiché par l'appareil dans **Valeur affichée sur l'appareil (facultatif)**, par exemple
   `52.3`. C'est la façon la plus sûre de décider.
3. Sélectionnez la ligne qui convient. Après que vous avez tapé une valeur, seule une ligne qui correspond
   peut être appliquée.
4. Cliquez sur **Appliquer**. Le type et l'ordre des octets sont réglés et l'étiquette est confirmée.

Si les registres valent 0, ou contiennent un petit nombre entier, plusieurs lignes peuvent convenir :
utilisez la valeur affichée. La boîte de dialogue peut offrir **Utiliser aussi** le même ordre des octets
**pour les autres étiquettes 32 bits non confirmées**. Décochez la case si ces étiquettes sont différentes.

### Une étiquette 16 bits sur la moitié d'un float32

Un `float32` occupe deux registres. Une étiquette 16 bits sur l'un d'eux lit un nombre qui a l'air normal.
Une écriture 16 bits à cet endroit remplace la moitié du nombre à virgule flottante, et l'appareil contient
alors un nombre faux.

Le logiciel vérifie les étiquettes 16 bits quand vous les ajoutez ou les déplacez, et une fois à la
connexion. Une étiquette suspecte affiche l'icône d'avertissement, et un message offre :

- **Passer à float32 CDAB à HR 110** (avec l'ordre et le registre de votre étiquette) : l'étiquette devient
  le nombre à virgule flottante. Son gain, son décalage et ses valeurs rapides sont réinitialisés. Ses limites
  sont conservées.
- **Conserver int16** : l'étiquette est vraiment sur 16 bits. La réponse est enregistrée dans le projet.
- **Décider plus tard** : l'étiquette reste signalée.

Certains régulateurs, comme l'ABB CM50, refusent de lire un seul registre d'un nombre à virgule flottante.
La boîte de dialogue **Détecter le codage** s'ouvre alors et indique que le registre ne peut pas être lu
seul. Tapez la valeur affichée et cliquez sur **Appliquer**. **Annuler** laisse l'étiquette signalée. Si le
registre ne peut pas non plus être lu comme partie d'un nombre à virgule flottante, vérifiez le numéro de
registre.

La vérification n'est pas complète. Elle peut signaler deux vrais registres 16 bits, et elle manque certains
nombres à virgule flottante et toutes les moitiés d'`int32`. Voir
[les limites de la vérification](REFERENCE.md#la-vérification-16-bits).

### Écritures vers une étiquette non confirmée

Une écriture vers une étiquette qui porte l'icône d'avertissement demande d'abord :

- **Confirmer et continuer** : le codage affiché est bon (pour une étiquette 16 bits signalée : elle est
  vraiment sur 16 bits).
- **Détecter le codage...** : rien n'est écrit.
- **Annuler** (le choix par défaut) : rien n'est écrit.

## Écrire dans l'appareil

Seuls les registres de maintien et les bobines cochés **Inscriptible** peuvent être écrits. Sans connexion,
rien n'est envoyé.

### Écrire une valeur

1. Connectez-vous.
2. Double-cliquez sur la cellule **Valeur** et tapez la valeur en unités mises à l'échelle, pas le nombre
   brut.
3. Lisez la question. Elle montre la **Valeur actuelle**, la **Nouvelle valeur**, les **Limites** et, en
   petits caractères, le registre et la valeur brute.
4. Si la valeur actuelle est bien celle que vous attendez, confirmez.

Le logiciel arrondit à l'entier brut le plus proche. Une valeur hors de la plage du type est refusée. Une
valeur 32 bits est envoyée en une seule requête (FC16) : le régulateur n'en contient donc jamais la moitié.
Un appareil qui n'accepte pas FC16 rejette la requête et rien n'est écrit. Un tel appareil ne peut pas
recevoir d'écritures 32 bits ou de plusieurs registres.

La barre d'état affiche **Écriture réussie** ou **Échec de l'écriture** avec la raison. La colonne
**Valeur** change quand la lecture suivante retourne la nouvelle valeur.

### Écrire plusieurs valeurs

1. Sélectionnez deux lignes ou plus avec Ctrl ou Maj. Ce doivent être des registres de maintien
   inscriptibles, ou des bobines inscriptibles, à des adresses consécutives.
2. Cliquez sur **Écrire la sélection...**.
3. Modifiez les valeurs.
4. Vérifiez le tableau des valeurs actuelles et nouvelles, puis confirmez.

Le groupe est envoyé en une seule requête : au plus 123 registres, ou 1968 bobines. On ne peut pas mélanger
les registres et les bobines.

### Écrire une bobine

1. Cochez **Inscriptible** sur la bobine. Elle reçoit **Rapide A** = `ON` et **Rapide B** = `OFF` si elle
   n'avait aucune valeur prédéfinie.
2. Connectez-vous, double-cliquez sur sa cellule **Valeur** et choisissez `ON` ou `OFF`.
3. Confirmez.

Une bobine n'a ni **Min** ni **Max**. Certains appareils n'acceptent pas la requête pour plusieurs bobines
(FC15). Le logiciel le dit.

### Écritures rapides

Les écritures rapides envoient une valeur prédéfinie en un clic, par exemple une consigne que vous changez
souvent.

1. Tapez des valeurs dans **Rapide A** et **Rapide B** d'une étiquette inscriptible. Une valeur hors des
   limites est refusée.
2. Ouvrez le panneau **Écriture rapide**. Il montre les boutons de chaque étiquette, comme **A: 50**.
3. Cliquez sur un bouton et confirmez. Les boutons sont désactivés hors connexion.

Pour les étiquettes 16 bits et les bobines, la question a une case **Ne plus demander durant cette
session**. Après que vous l'avez cochée, toutes les écritures rapides vers des étiquettes 16 bits et des
bobines sont envoyées sans confirmation jusqu'au redémarrage. Décocher **Options > Confirmer les écritures
rapides** fait la même chose. Pour que la question revienne, cochez cette option. Elle est cochée au
démarrage.

Les écritures rapides vers des étiquettes 32 bits demandent toujours. Il en va de même pour les écritures
depuis la colonne **Valeur** et **Écrire la sélection...**.

### Sécurité des écritures

Avant d'envoyer une écriture, le logiciel vérifie :

| Vérification | Résultat en cas d'échec |
|---|---|
| Connecté | Rien n'est envoyé. |
| Valeur entre **Min** et **Max** | Refusée. |
| L'étiquette 32 bits a une lecture **Bonne** | Refusée. |
| Étiquette lue depuis qu'elle est inscriptible | Refusée. S'applique aussi de nouveau à chaque étiquette inscriptible après chaque nouvelle connexion. |
| Codage confirmé | Demande d'abord (voir [Écritures vers une étiquette non confirmée](#écritures-vers-une-étiquette-non-confirmée)). |
| La valeur entre dans le type | Refusée. |
| La valeur `float32` actuelle est vraisemblable | Offre **Écrire quand même**. **Annuler** est le choix par défaut. |

Une valeur actuelle étrange signifie habituellement un mauvais ordre des octets ou un mauvais numéro de
registre. N'écrivez pas malgré elle.

Les limites sont un filet de sécurité. Elles ne remplacent pas les plages propres au régulateur.

Avant d'écrire dans un vrai appareil, essayez la même étiquette sur le [serveur de test](../TEST_SERVER.md)
(en anglais) démarré avec `--log-writes`. Il affiche chaque écriture reçue, avec la valeur dans chaque ordre
des octets. Le serveur installé est dans le menu Démarrer sous **Modbus Test Server**, et le programme est
`bin\modbus_test_server.exe`.

### Sécurité en classe

Ces réglages préviennent les accidents sur un montage partagé. Ils n'empêchent pas un changement volontaire.

**Verrouillé pendant la connexion.** **Zone**, **Adresse**, **Type**, **Ordre des octets**, **Inscriptible**
et l'option de numérotation à partir de 1 ne peuvent pas changer. Vous pouvez quand même ajouter des
étiquettes, lancer **Détecter le codage...** et modifier le nom, l'unité, le gain, le décalage, les réglages
de tracé, les limites et les valeurs prédéfinies.

**Verrou de l'enseignant.**

1. Choisissez **Options > Verrouiller la configuration des étiquettes**. La barre d'état affiche
   **Étiquettes verrouillées**.
2. Enregistrez le projet. Le verrou est conservé dans le fichier.

Une fois verrouillé, vous ne pouvez plus ajouter, dupliquer ni supprimer des étiquettes, ni modifier les
réglages de registre, le gain, le décalage, **Inscriptible**, **Min**, **Max**, **Rapide A** ou **Rapide
B**. Les écritures dans les limites fonctionnent toujours. Pour déverrouiller, décochez l'option et cliquez
sur **Déverrouiller**. Le fichier de projet est en texte clair : le verrou n'est donc pas une mesure de
sécurité.

**Inscriptible.** Cocher **Inscriptible** demande **Rendre « nom » inscriptible ?** et montre le registre.
Si ce numéro était auparavant un registre d'entrée, la question avertit que le registre de maintien portant
le même numéro peut contenir une autre valeur. Vérifiez-la sur l'affichage du régulateur.

Si la zone, l'adresse, le type ou l'ordre des octets d'une étiquette inscriptible change, **Inscriptible**
est décoché et un message montre l'ancien et le nouveau registre. Cochez-le de nouveau quand vous l'avez
vérifié.

### Journal des écritures

Le panneau **Journal des écritures** donne la liste des écritures envoyées à l'appareil pendant cette
séance : heure, étiquette, registre, ancienne et nouvelle valeurs, données brutes et résultat. Les échecs
sont en rouge.

- Seules les écritures envoyées y figurent. Les écritures refusées ou annulées n'y sont pas.
- Une écriture restée sans réponse parce que la connexion a été perdue affiche **Aucune réponse
  (déconnecté)**.
- Chaque écriture est aussi ajoutée à un fichier quotidien dans `Documents\Modbus Control\Write logs`.
  **Ouvrir le dossier** l'ouvre.
- **Vider la liste** vide le panneau, pas les fichiers.
- Si le fichier ne peut pas être écrit, le logiciel affiche **Journal des écritures non enregistré**.
  L'écriture n'est pas bloquée.

Si une PV affiche soudain -25 % sur une entrée 4-20 mA, le courant est probablement de 0 mA (fil coupé ou
aucune alimentation). Le logiciel ne l'a pas écrite : consultez le journal des écritures. Voir
[les notes sur le CM50](CM50.md#une-pv-qui-affiche--25-).

## Observer et enregistrer

### Tendance

Chaque étiquette tracée est une courbe. L'axe X est le temps en secondes depuis la première connexion.

- La liste de durée au-dessus de la tendance : **60 s**, **5 min**, **30 min** ou **Tout**.
- **Pause** fige la vue. L'enregistrement continue. **Reprendre** revient aux données les plus récentes.
- **Ajuster Y** ajuste les deux axes Y aux données visibles et les met à Auto.
- **Effacer les données** demande confirmation, puis supprime l'enregistrement et les curseurs. Le temps
  repart à 0.
- Cliquez sur un nom dans la légende pour masquer ou afficher sa courbe.

Les étiquettes dont l'**Axe** est `Droite` utilisent un second axe Y, par exemple pour une température à côté
d'une position de vanne. Zoomer ou déplacer la vue met la tendance en pause (voir les
[actions de la souris](REFERENCE.md#actions-de-la-souris-sur-la-tendance)). Un trou dans une courbe signifie
des données manquantes.

### Plages des axes Y

Chaque axe Y est en **Auto** (il suit les données) ou fixe. Faites un clic droit sur l'axe, ou utilisez le
bouton **Axes Y**, et choisissez :

- **Définir la plage...** pour vos propres minimum et maximum.
- **0 à 100** pour une valeur en pourcentage.
- **Auto** pour suivre de nouveau les données.

Les plages fixes sont enregistrées dans le projet.

### Curseurs

Jusqu'à six curseurs, **C1** à **C6**, marquent des instants sur la tendance. Le panneau Analyse utilise
**C1** et **C2**.

1. Cliquez sur **Placer les curseurs**.
2. Cliquez sur la tendance. Les deux premiers clics placent C1 et C2. Ensuite, chaque utilisation du bouton
   place un curseur de plus.
3. Appuyez sur Échap pour arrêter.

Pour déplacer un curseur, faites glisser sa ligne. Retirez-en un avec son bouton dans le panneau
**Curseurs**, ou tous avec **Effacer les curseurs**. Placer ou déplacer un curseur met la tendance en pause.

Le panneau montre chaque instant, puis, pour la paire que vous choisissez (C1 et C2 par défaut), `Δt` et
`1/Δt`. Son tableau donne la valeur de chaque étiquette à chaque curseur (le dernier échantillon à cet
instant ou avant) et la variation `ΔY`. Un tiret signifie qu'il n'y a pas de valeur.

### Enregistrement des données

Chaque lecture de toutes les étiquettes est enregistrée, tracée ou non. Le logiciel conserve 72 000
lectures, environ 2 heures à une période de 100 ms, puis supprime les plus anciennes. La déconnexion suivie
d'une reconnexion continue le même enregistrement. Utilisez **Effacer les données** pour en commencer un
nouveau. Pour conserver un enregistrement, [enregistrez une session](#sessions).

## Mesurer un essai à l'échelon

### Analyse (réponse à l'échelon)

Régler une boucle demande habituellement trois étapes :

| Étape | Ce que vous faites | Où |
|---|---|---|
| Identifier | Régulateur en **manuel** : donnez un échelon à sa sortie et mesurez le procédé. | **Boucle ouverte** |
| Régler | Transformez la mesure en réglages PID. | **Boucle ouverte** (ou **Essai ultime**) |
| Évaluer | Régulateur en **Auto** : changez la consigne et mesurez la réponse. | **Boucle fermée** |

Ouvrez le panneau avec **Affichage > Analyse** et choisissez la zone avec son bouton. Les résultats se
mettent à jour à partir des données entre C1 et C2. Placez le pointeur sur un résultat pour voir sa formule
avec vos nombres.

**Choisissez les signaux (groupe 1. Signaux).**

- **Variable mesurée (PV)** : le signal qui réagit, par exemple une température.
- **Sortie du régulateur (CO)** : le signal auquel vous avez donné un échelon. Pour taper vous-même
  l'échelon, choisissez **ΔCO saisi**. Sans amplitude d'échelon, il n'y a pas de gain K.
- **Consigne (SP)** : utilisée seulement dans la zone Boucle fermée.
- **Plages pour les gains en %/%** (facultatif) : **PV min**, **PV max** et la plage de CO. Avec elles, les
  gains sont aussi montrés en pourcentage de la plage, et la bande proportionnelle peut être utilisée.

**Placez les curseurs (groupe 2. Curseurs).**

- **C1** va juste avant l'échelon, pendant que la PV a encore sa valeur de départ.
- **C2** va après la stabilisation de la PV.

Pour un échelon déjà enregistré, zoomez la tendance dessus et cliquez sur **Trouver l'échelon**. C1 et C2
sont placés autour du plus grand échelon de la CO. Vérifiez ensuite les curseurs. **Trouver l'échelon** sert
seulement aux échelons en boucle ouverte.

### Essai à l'échelon guidé

**Essai à l'échelon...** suit avec vous un nouvel essai. Il lui faut une connexion, une PV et une CO. Il
n'écrit jamais sans la confirmation habituelle, et il ne place jamais C2 de lui-même.

1. Mettez le régulateur en manuel.
2. Cliquez sur **Essai à l'échelon...**. Attendez que la bande indique que la PV est stable.
3. Tapez la **Nouvelle sortie** et cliquez sur **Écrire l'échelon...**. Si la CO n'est pas inscriptible,
   changez la sortie sur le régulateur : la bande voit le changement.
4. Regardez la PV réagir. Le logiciel place C1 juste avant l'échelon. Si la PV n'a pas bougé après 60 s,
   vérifiez la boucle et l'amplitude de l'échelon.
5. Quand la courbe semble stabilisée, vérifiez-la et cliquez sur **Placer C2 ici**.
6. Lisez les résultats, puis cliquez sur **Réécrire la sortie précédente...**.

![L'essai à l'échelon guidé, avant l'écriture de l'échelon](../images/fr/step-prepare.png)

![L'essai à l'échelon guidé, quand la PV semble stabilisée](../images/fr/step-settled.png)

**Arrêter** termine l'essai et laisse la sortie où elle est. Il en va de même pour une connexion perdue ou
un changement de PV ou de CO. Si une écriture reste sans réponse, vérifiez la sortie sur le régulateur :
l'appareil l'a peut-être appliquée. Si la PV dérivait déjà, la bande peut ne jamais indiquer qu'elle s'est
stabilisée. Jugez-en vous-même.

### Ce que signifient K, L et T

Pour un procédé qui se stabilise à un nouveau niveau, le panneau ajuste un modèle simple à trois nombres.
Vous pouvez les lire sur la courbe.

| Nombre | Signification | Comment le lire |
|---|---|---|
| **K**, gain du procédé | De combien la PV bouge pour une unité de CO. | Variation de la PV (ΔPV) divisée par l'amplitude de l'échelon (ΔCO). |
| **L**, temps mort (s) | Le retard avant que la PV commence à réagir. | Temps entre l'échelon et le début du mouvement de la PV. |
| **T**, constante de temps (s) | À quelle vitesse la PV suit après le retard. | Temps, après L, pour couvrir 63.2 % de ΔPV. |

Un grand K signifie un procédé sensible. Un grand L par rapport à T rend la boucle difficile à commander :
le panneau montre **L/T**. Sous 0.3, c'est facile. Au-dessus de 1, le retard domine.

![K, L et T dans le panneau Analyse](../images/fr/results.png)

### Le modèle (groupe 3. Modèle)

1. Gardez **Type de procédé** à **Autorégulant** si la PV se stabilise. Choisissez **Intégrateur** si elle
   continue de monter en rampe.
2. Gardez **Méthode** à **Smith**, la valeur par défaut, sauf si votre cours en demande une autre.
3. Cochez **Afficher la courbe du modèle** et comparez-la avec la courbe mesurée.
4. Lisez l'**Erreur d'ajustement** : **Bon** est sous 3 %, **Acceptable** sous 8 %, **Médiocre** au-delà.
5. Lisez les vérifications sous les résultats.
   [Signification des vérifications](REFERENCE.md#signification-des-vérifications).

| Méthode | Quand l'utiliser |
|---|---|
| Smith (28.3 % / 63.2 %) | La plupart des cas. Elle est peu touchée par le bruit ou les petits retards supplémentaires. |
| 0 % / 63.2 % (deux points) | La réponse est nette et vraiment du premier ordre. |
| Tangente (pente maximale) | Votre cours utilise la construction du manuel. Il faut une courbe nette ou lissée. |
| Sundaresan-Krishnaswamy, Personnalisé | Vous voulez d'autres points sur la courbe. |

Avec 0 % / 63.2 %, L est souvent trop court, parce que le premier mouvement de la PV arrive avant la fin du
vrai retard. Ziegler-Nichols et Cohen-Coon donnent alors un gain qui peut dépasser la limite de stabilité de
la boucle.

**Comparer avec** montre L, T et l'ajustement d'autres méthodes sur les mêmes données. Seule la méthode
sélectionnée sert au réglage. Les formules sont dans la [Référence](REFERENCE.md#méthodes-de-modèle).

### Procédé intégrateur

Un réservoir dont la sortie est pompée n'a pas de niveau qui lui soit propre : après un échelon, le niveau
continue de monter en rampe jusqu'à ce que le réservoir soit plein ou vide. Choisissez **Intégrateur** dans
**Type de procédé**.

Le modèle a deux nombres :

| Nombre | Signification | Comment le lire |
|---|---|---|
| **Kv**, gain intégrateur | De combien la pente de la PV change pour une unité de CO. | (Pente après - pente avant) / ΔCO, par exemple en %/s par %. |
| **L**, temps mort (s) | Le retard avant que la pente change. | Tracez la droite avant et après l'échelon. L est le temps entre l'échelon et leur croisement. |

- Placez C1 pendant que la PV est stable, ou en rampe à vitesse constante, avant l'échelon.
- Placez C2 bien après que la rampe est devenue droite.
- Pour éviter que le réservoir s'emballe, faites un **essai par impulsion** : donnez un échelon à la CO,
  puis ramenez-la à sa première valeur. Placez C2 après le retour de la sortie. Le panneau reconnaît
  l'impulsion.

Un départ équilibré (niveau stable avant l'échelon) donne un meilleur Kv.

### Conserver et comparer des résultats

Un vrai procédé est rarement le même partout. Pour comparer des échelons à d'autres niveaux, à la hausse et
à la baisse :

1. Après chaque essai, cliquez sur **Conserver ce résultat**.
2. Double-cliquez sur un **Nom** pour le renommer. **Retirer** supprime des lignes.
3. Lisez les vérifications et le petit graphique du gain selon la PV. Une ligne plate indique un procédé
   linéaire.

Si le gain varie de plus de 20 %, réglez au point de fonctionnement qui a le gain le **plus élevé**, le plus
sûr. Si les échelons à la hausse et à la baisse diffèrent, vérifiez la vanne. Les résultats conservés sont
enregistrés dans le projet (au plus 50).

## Régler

### Régler à partir de l'essai à l'échelon

1. Dans **Régulateur**, choisissez ce que montre le panneau de commande de votre régulateur, avec les trois
   listes : la forme (**Idéale (ISA)**, **Série (interactive)** ou **Parallèle**), le gain (**Kp** ou **PB
   (%)**) et l'intégrale (**Temps** ou **Répétitions/min**). Le panneau fait la conversion : vous pouvez
   taper les valeurs directement dans le régulateur.
2. Dans **4. Réglage**, choisissez une **Règle**.
3. Pour IMC / lambda ou SIMC, réglez **λ**. **Auto (= L)** utilise λ = L. Un λ plus grand donne un
   régulateur plus doux.
4. Lisez la ligne P, PI ou PID. Cochez **Ti, Td en minutes** si votre régulateur utilise les minutes.

| Règle | Caractère | Lignes |
|---|---|---|
| Ziegler-Nichols (boucle ouverte) | Vive. La règle classique en classe. | P, PI, PID |
| Cohen-Coon | Vive, ajustée pour le temps mort. Pas pour les procédés intégrateurs. | P, PI, PID |
| IMC / lambda | Vous choisissez la vitesse. | PI, PID (intégrateur : P, PI) |
| SIMC | Vous choisissez la vitesse. | P, PI |

Un **Kp** négatif signifie que le régulateur doit être à **action directe**. Un tableau vide signifie que K,
L ou T manque, ou que L est nul ou négatif.

Sur un procédé intégrateur, un régulateur PI dépasse beaucoup la consigne après un échelon, même quand il
rejette bien les perturbations. Un λ plus grand réduit ce dépassement.

Les règles sont un point de départ. Essayez les réglages sur la boucle (voir [Boucle
fermée](#boucle-fermée)) avant de vous y fier. Les formules sont dans la
[Référence](REFERENCE.md#règles-de-réglage).

### Essai ultime

Ici, vous réglez à partir de la réponse d'une boucle qui oscille, sans modèle.

| Nombre | Signification | Comment le lire |
|---|---|---|
| **Ku**, gain ultime | Le gain du régulateur auquel la boucle oscille de façon entretenue. | Le gain que vous avez réglé, ou une estimation au relais. |
| **Pu**, période ultime (s) | La période de cette oscillation. | Temps entre un pic de la PV et le suivant. |

Choisissez la zone **Essai ultime**, puis l'un de deux essais.

**Oscillation entretenue.** Cet essai pousse la boucle à la limite de la stabilité. Surveillez les limites de
la sortie et le procédé.

1. Réglez le régulateur en P seulement (ni intégrale, ni dérivée), en Auto.
2. Faites un petit changement de consigne.
3. Augmentez le gain par **petits** pas jusqu'à ce que la PV oscille avec une amplitude constante.
4. Tapez ce gain dans **Gain utilisé**.

**Essai au relais.** Une sortie tout ou rien remplace le régulateur et fait osciller la boucle avec une
petite amplitude. Le simulateur de boucle en a un sur son panneau de commande (voir
[Le test à relais](SIMULATEUR_DE_BOUCLE.md#le-test-à-relais)).

1. Lancez le relais.
2. Laissez **Amplitude du relais d** à **Selon la CO**, ou tapez-la.
3. Tapez **Hystérésis h** si votre relais en a une.

Ensuite, pour les deux essais :

1. Placez C1 et C2 autour d'au moins trois cycles complets, là où l'amplitude est constante.
2. Lisez **Ku**, **Pu** et **Tendance de l'amplitude**. Il doit être écrit **Entretenue**.
3. Choisissez une **Règle** : **Ziegler-Nichols (boucle fermée)** (vive), ou **Tyreus-Luyben**, **Avec un
   peu de dépassement** ou **Sans dépassement** (plus douces).

La valeur de Ku au relais est approximative. Pour un procédé lent comme un niveau de réservoir, elle est
généralement trop basse de 10 à 20 %, ce qui rend les réglages un peu plus doux. Pour une boucle à action
directe, réglez l'action du régulateur à directe et utilisez les valeurs telles qu'elles sont montrées.

### Repères de consigne

Le panneau **Consignes** marque les instants où une courbe atteint une part de son échelon, par exemple
63.2 %.

1. Dans **Afficher les consignes sur**, cochez les courbes.
2. Dans **Consignes (%)**, ajoutez ou retirez des pourcentages (au plus 20). Les valeurs par défaut sont 0,
   28.3 et 63.2.
3. Lisez les repères sur la tendance et le tableau : cible, valeur mesurée, temps et temps après C1.

Pour un signal bruité, réglez **Référence** à **Moyenne avant le curseur**. **Lissage** aide à trouver les
temps, mais fait paraître le temps mort plus court : gardez-le petit par rapport à L.

## Boucle fermée

Utilisez cette zone pour une boucle en Auto, pour voir la qualité de la régulation.

### Faire l'essai

1. Choisissez la zone **Boucle fermée**.
2. Dans **3. Essai**, choisissez **Échelon de consigne** ou **Perturbation** (la consigne reste, une charge
   change).
3. Choisissez l'étiquette SP à l'étape 1, ou choisissez **Saisie** et tapez les consignes.
4. Choisissez la **Bande de stabilisation** : 2 % ou 5 %.
5. Changez la consigne, ou perturbez le procédé, et attendez que la PV se stabilise.
6. Placez C1 au changement et C2 après la stabilisation de la PV.

### Lire la performance

| Regardez | Cela vous dit |
|---|---|
| **Dépassement** (ou **Écart maximal** pour une perturbation) | Jusqu'où la PV dépasse ou s'éloigne. |
| **Temps de stabilisation** | Quand la PV reste dans la bande. |
| **Temps de montée** | La rapidité de réaction de la boucle. |
| **Rapport d'amortissement** | La vitesse à laquelle une oscillation s'éteint. Plus petit est mieux amorti; 0.25 est un amortissement au quart. |
| **Erreur statique** | Ce qui reste à la fin. L'action intégrale devrait l'éliminer. |
| **IAE**, **ISE**, **ITAE** | Toute l'erreur en un seul nombre. Plus petit est meilleur, sur le même essai. |
| **Course totale de la sortie**, **Sortie min**, **Sortie max** | Ce que la réponse coûte à la vanne. |

Aucun nombre n'est le meilleur à lui seul. Si une vérification indique que la sortie a atteint sa limite, ne
jugez pas le réglage à partir de cette réponse : utilisez un échelon plus petit. Voir
[toutes les définitions](REFERENCE.md#nombres-de-la-boucle-fermée).

### Prédire à partir du modèle

Le panneau peut simuler la boucle avant que vous l'essayiez, puis montrer **Prédit** à côté de **Mesuré**.

1. Cochez **Prédire à partir du modèle en boucle ouverte**.
2. Vérifiez la ligne **Modèle**. Quand vous passez la première fois à Boucle fermée avec un résultat valide
   en boucle ouverte, le modèle en est copié. Il reste ensuite, pour que vous puissiez déplacer les
   curseurs. Pour le remplacer, cliquez sur **Utiliser le modèle en boucle ouverte**, ou tapez les valeurs.
3. Choisissez P, PI ou PID et cliquez sur **Utiliser** pour prendre les réglages de la règle de réglage, ou
   tapez les vôtres.
4. Pour une perturbation, réglez **Échelon de charge (unités de CO)**. Une charge qui enlève quelque chose,
   comme une sortie plus grande, est négative.

La prédiction n'a ni bruit ni retard de vanne ou de transmetteur. L'écart est plus grand avec des réglages
agressifs.

## Rapport et exportation

### Rapport de laboratoire (PDF)

Un PDF d'un seul fichier qu'un étudiant peut remettre.

1. Affichez la zone d'analyse que vous voulez dans le rapport et placez les curseurs.
2. Choisissez **Exporter > Rapport de laboratoire (PDF)...**.
3. Remplissez **Étudiants**, **Groupe**, **Titre** et **Commentaires**. Choisissez les sections et le format
   de page (**Letter** ou **A4**).
4. Cliquez sur **Exporter en PDF...** et choisissez le fichier.

Le rapport contient un en-tête, vos commentaires, le graphique, les sections de la zone (paramètres,
résultats, vérifications, réglage, et performance ou résultats conservés) et les écritures envoyées entre C1
et C2 (toutes les écritures si les deux curseurs ne sont pas placés).

### Image du graphique

1. Zoomez et déplacez la tendance comme vous voulez l'image.
2. Choisissez **Exporter > Image du graphique...** (Ctrl+E).
3. Choisissez un fichier `.png`, `.svg` ou `.pdf`. Vous pouvez ajouter un titre, la légende, les curseurs,
   la lecture des curseurs et les résultats d'analyse.

### Données CSV

Choisissez **Exporter > Données (CSV)...** (Ctrl+Maj+E). Exportez tout, ou seulement **Entre les curseurs**.
Toutes les étiquettes enregistrées sont incluses, même celles qui ne sont pas tracées.

### Résultats de l'analyse

- **Copier les résultats** copie les tableaux de la zone affichée. Collez-les dans Excel ou Word.
- Ctrl+C copie les cellules sélectionnées d'un tableau.
- **Exporter > Résultats de l'analyse (CSV)...** ne contient que les résultats en boucle ouverte d'un
  procédé autorégulant. Utilisez **Copier les résultats** pour les autres.

## Conserver votre travail

### Projets

Un projet (`.mbproj`) contient la connexion, la numérotation, les étiquettes, les plages Y et les réglages
d'analyse, avec ses résultats conservés. Il ne contient ni l'enregistrement ni les curseurs.

- **Fichier > Enregistrer** (Ctrl+S) et **Fichier > Ouvrir...** (Ctrl+O). `*` dans le titre signale des
  modifications non enregistrées.
- Le logiciel démarre avec un projet vide.
- **Fichier > Ouvrir un exemple...** ouvre les exemples : `demo.mbproj` pour le serveur de test,
  `cm50.mbproj` pour un ABB CM50, et `loop101.mbproj`, `flow201.mbproj` et `temp301.mbproj` pour le
  simulateur de boucle.
- **Fichier > Ouvrir un fichier récent** donne les 8 derniers projets et sessions que vous avez ouverts ou
  enregistrés. Les exemples n'y figurent pas. Un fichier qui n'existe plus est retiré quand vous le
  choisissez. **Vider la liste** vide la liste.

### Sessions

Une session (`.mbsession`) conserve le projet, l'enregistrement et les curseurs, pour étudier un
laboratoire plus tard.

1. Au laboratoire, choisissez **Fichier > Enregistrer la session...**.
2. À la maison, choisissez **Fichier > Ouvrir une session...**.

La tendance, les curseurs, l'analyse et les exportations fonctionnent alors sans appareil. Rien ne peut être
écrit tant que vous n'êtes pas connecté. Quand vous vous connectez, choisissez **Poursuivre cet
enregistrement**, **Commencer un nouvel enregistrement** ou **Annuler**.

### Enregistrements non sauvegardés ou récupérés

Le logiciel demande **Enregistrer**, **Ne pas tenir compte** ou **Annuler** avant de perdre un
enregistrement d'au moins 30 s qui n'est pas sauvegardé. Une exportation CSV ne compte pas comme une
sauvegarde. **Fichier > Nouveau** et **Fichier > Ouvrir...** commencent aussi un enregistrement vide, parce que
l'ancien appartient aux étiquettes du projet précédent.

Tant qu'un enregistrement n'est pas sauvegardé, une copie est écrite chaque minute. Après un plantage ou une
panne de courant, le démarrage suivant offre **Restaurer** ou **Supprimer**. Les données restaurées ne sont
pas encore sauvegardées : enregistrez-les en session.

## Limites

- Un serveur à la fois.
- Modbus TCP seulement. Aucune connexion série (RTU).
- L'enregistrement est gardé en mémoire : enregistrez une session pour le conserver.

Les limites numériques sont dans la [Référence](REFERENCE.md#limites).
