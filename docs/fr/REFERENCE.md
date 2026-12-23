# Référence de Modbus Control

Lire en ligne : [https://francisboudreau7.github.io/modbus-control/fr/reference/](https://francisboudreau7.github.io/modbus-control/fr/reference/)

English version: [Reference](../REFERENCE.md) · Des faits à consulter. Pour apprendre à faire quelque chose,
voyez le [Guide de l'utilisateur](GUIDE_UTILISATEUR.md).

## Menus et raccourcis

| Élément de menu | Raccourci | Action |
|---|---|---|
| Fichier > Nouveau | Ctrl+N | Projet vide. |
| Fichier > Ouvrir... | Ctrl+O | Ouvrir un fichier `.mbproj`. |
| Fichier > Ouvrir un exemple... | - | Ouvrir un projet d'exemple. |
| Fichier > Ouvrir un fichier récent | - | Projets et sessions récents. |
| Fichier > Enregistrer | Ctrl+S | Enregistrer le projet. |
| Fichier > Enregistrer sous... | Ctrl+Maj+S | Enregistrer sous un autre nom. |
| Fichier > Enregistrer la session... | - | Projet, enregistrement et curseurs. |
| Fichier > Ouvrir une session... | - | Ouvrir une session, hors ligne. |
| Fichier > Quitter | Ctrl+Q | Fermer. |
| Exporter > Image du graphique... | Ctrl+E | PNG, SVG ou PDF de la tendance. |
| Exporter > Données (CSV)... | Ctrl+Maj+E | Valeurs enregistrées. |
| Exporter > Résultats de l'analyse (CSV)... | - | Résultats en boucle ouverte d'un procédé autorégulant. |
| Exporter > Rapport de laboratoire (PDF)... | - | Rapport de la zone d'analyse affichée. |
| Affichage | - | Afficher ou masquer chaque panneau. |
| Simulation > Charger une simulation... | - | Charger une simulation. |
| Options > Numéroter les registres à partir de 1 | - | Numérotation des registres. |
| Options > Confirmer les écritures rapides | - | Demander avant les écritures rapides 16 bits. Les bobines et les étiquettes 32 bits demandent toujours. |
| Options > Verrouiller la configuration des étiquettes | - | Verrou de l'enseignant. |
| Options > Langue | - | Système, anglais ou français. |
| Aide | - | Démarrage rapide, Guide de l'utilisateur, À propos. |

Un chemin de projet peut être donné sur la ligne de commande : `modbus_control.exe my.mbproj`. Le programme
installé est dans le dossier `bin`.

| Touche | Où | Effet |
|---|---|---|
| Entrée | Champ Hôte | Se connecter. |
| F2 | Table des étiquettes | Modifier la cellule. |
| Suppr | Table des étiquettes | Supprimer les lignes sélectionnées. |
| Ctrl+C | Tableaux d'analyse | Copier les cellules sélectionnées, ou tout le tableau. |
| Échap | Tendance | Arrêter de placer des curseurs. |

### Actions de la souris sur la tendance

| Action | Effet |
|---|---|
| Molette sur le graphique | Zoomer l'axe du temps. |
| Maj + molette | Zoomer les deux axes Y et les fixer. |
| Molette sur un axe Y | Zoomer cet axe autour du pointeur et le fixer. |
| Glisser avec le bouton droit | Déplacer la vue. Une plage Y fixe se déplace aussi. |
| Clic droit sur un axe Y | Menu de la plage. |
| Glisser une ligne de curseur (à moins de 5 pixels) | Déplacer le curseur. Quand deux lignes sont proches, celle du numéro le plus élevé se déplace. |

## Connexion et qualité

Port par défaut d'un nouveau projet : 1502. Après une connexion échouée ou perdue, les nouveaux essais
attendent 0.5, 1, 2, 4 et 8 s, puis 10 s chaque fois.

| Qualité | Signification |
|---|---|
| Inconnue | Pas encore lue, ou la connexion a été fermée. |
| Bonne | La dernière lecture a réussi. |
| Délai dépassé | Aucune réponse dans le délai d'attente. |
| Exception | L'appareil a répondu par une erreur Modbus, par exemple adresse de données illégale. |
| Déconnectée | Aucune connexion. |
| Erreur | Tout autre échec. |

| Zone | Texte du registre | Lecture | Écriture |
|---|---|---|---|
| Registre de maintien | `HR 100` | FC03 | FC06, FC16 |
| Registre d'entrée | `IR 3` | FC04 | - |
| Bobine | `CO 12` | FC01 | FC05, FC15 |
| Entrée discrète | `DI 5` | FC02 | - |

## Fichiers

### Fichier de projet

Un fichier `.mbproj` est un texte JSON. Une clé facultative absente garde sa valeur par défaut.

| Clé | Contenu |
|---|---|
| `format`, `version` | `"modbus-control-project"`, 1. |
| `connection` | `host`, `port`, `unitId`, `timeoutMs`, `pollPeriodMs`. |
| `addressBase` | 0, ou 1 pour la numérotation à partir de 1. |
| `locked` | `true` pour le verrou de l'enseignant. |
| `nextTagId` | Numéro de la prochaine étiquette. |
| `tags` | Liste des étiquettes (ci-dessous). |
| `yAxes` | `left` et `right` : `"auto"` ou `[min, max]`. |
| `hiddenColumns` | Colonnes masquées de la table des étiquettes. |
| `analysis` | Réglages d'analyse (ci-dessous). |

| Clé d'étiquette | Valeurs (défaut) |
|---|---|
| `id`, `name` | Nombre à partir de 1, texte. |
| `area` | `holding`, `input`, `coil`, `discrete`. |
| `address` | 0 à 65535, comptée à partir de 0. |
| `type` | `int16`, `uint16`, `int32`, `uint32`, `float32`, `bool` (zones de bits seulement). |
| `byteOrder` | `ABCD`, `CDAB`, `BADC`, `DCBA` (`ABCD`). |
| `gain`, `offset`, `unit` | Nombres et texte (1, 0, vide). |
| `color`, `plotted`, `axis` | `"#RRGGBB"`, true ou false, `left` ou `right`. |
| `writable` | true ou false (false). |
| `writeMin`, `writeMax`, `quickA`, `quickB` | Nombres, écrits seulement quand ils sont réglés. |
| `encodingVerified` | `false` pour une étiquette non confirmée. |
| `confirmed16Bit` | `true` après **Conserver int16**. |

| Clés d'analyse | Valeurs (défaut) |
|---|---|
| `mode` | `open`, `closed`, `ultimate`. |
| `pvTag`, `deltaCoTag`, `deltaCo`, `spTag` | Identifiants d'étiquettes; échelon saisi; 0 signifie aucun ou saisi. |
| `processType` | `self-regulating`, `integrating`. |
| `method` | `0-63.2`, `smith` (nouveaux projets), `sundaresan`, `tangent`, `custom`. |
| `modelPercents` | Deux points pour Personnalisé. |
| `tangentT632`, `compareMethods` | Variante de la tangente; méthodes comparées. |
| `percents`, `setpointTags` | Pourcentages de consigne (au plus 20) et courbes. |
| `reference`, `referenceWindowS`, `smoothingS` | `cursor` ou `mean`; au plus 3600 s. |
| `pvRange`, `coRange` | `[min, max]` (CO : 0 à 100). |
| `showModel`, `modelColor`, `guideLines`, `detailedLabels` | Options du graphique. |
| `tuningRule`, `lambdaS`, `timeUnit` | `zn`, `cohen-coon`, `imc`, `simc`; secondes; `s` ou `min`. |
| `controller` | `form` : `ideal`, `series`, `parallel`; `gain` : `kp`, `pb`; `integral` : `time`, `repeats`. |
| `closedLoop` | `test` (`setpoint`, `disturbance`), `spBefore`, `spAfter`, `band`, `loadStep`, `prediction` (`show`, `kp`, `ti`, `td`), `model` (`set`, `k`, `l`, `t`, `source`, `integrating`). |
| `ultimate` | `test` (`sustained`, `relay`), `ku`, `relayD`, `relayH`, `rule` (`zn`, `tyreus-luyben`, `some-overshoot`, `no-overshoot`). |
| `kept` | Au plus 50 résultats conservés. |

### Fichier de session et réglages

Un fichier `.mbsession` est un texte JSON qui contient le projet, l'enregistrement et les curseurs de la
tendance. Deux heures à 100 ms avec 20 étiquettes font environ 14 Mo. La version portable garde ses réglages
dans `bin\settings` quand le fichier `bin\portable.txt` existe et que le dossier permet l'écriture. Supprimez
`portable.txt` pour utiliser le registre.

### Fichier du journal des écritures

Un fichier par jour : `Documents\Modbus Control\Write logs\writes-YYYY-MM-DD.csv`. UTF-8 avec une marque
d'ordre des octets, virgules, une ligne d'en-tête. Colonnes : `time`, `tag`, `tag_id`, `registers`,
`function_code`, `old_value`, `new_value`, `raw`, `source` (`table`, `selection`, `quick`), `result`,
`server`.

### Données CSV

UTF-8, fins de ligne CRLF. Le séparateur est la virgule ou le point-virgule (par défaut quand Windows
utilise la virgule décimale). En-tête : `timestamp,elapsed_s,<name> [<unit>],...`. `timestamp` est l'heure
locale avec les millisecondes et le décalage UTC; `elapsed_s` a 3 décimales. Les nombres utilisent le point.
Une valeur manquante est une cellule vide.

### CSV de l'analyse

Deux sections séparées par une ligne vide :

- une ligne par consigne : `tag,percent,target,measured,time_s,time_from_c1_s`;
- une ligne par étiquette : `tag,c1_s,c2_s,y0,y100,delta_pv,delta_co,step_time_s,gain_k,dead_time_l_s,time_constant_t_s,fit_rms,fit_rms_percent,note`.

Une valeur qui n'existe pas est vide. Pour un résultat non valide, `note` dit pourquoi.

### Image du graphique

Largeur et hauteur de 16 à 20000 pixels, résolution de 36 à 1200 ppp (96 par défaut). L'encadré de lecture
va sous le graphique (par défaut) ou dans un coin du tracé.

## Règles de codage

### Ordre des octets

Pour `0x42F6E979` (`float32` 123.456). A est l'octet de poids fort.

| Ordre des octets | Registre n | Registre n + 1 | Signification |
|---|---|---|---|
| `ABCD` | `0x42F6` | `0xE979` | Gros-boutiste (big endian), le défaut Modbus. |
| `CDAB` | `0xE979` | `0x42F6` | Mots inversés. Courant dans les automates et les compteurs. |
| `BADC` | `0xF642` | `0x79E9` | Octets inversés dans chaque registre. |
| `DCBA` | `0x79E9` | `0xF642` | Petit-boutiste (little endian). |

La colonne **Brut** montre la valeur 32 bits après application de l'ordre des octets.

### Résultats de la détection

| Résultat | Ce qui se passe |
|---|---|
| Clair, le codage de l'étiquette | Confirmée. |
| Clair, un autre, et la valeur actuelle n'a aucun sens | Étiquette modifiée, toujours non confirmée. |
| Plusieurs vraisemblables | La boîte de dialogue demande. |
| Tous donnent la même valeur (par exemple 0) | Attend d'autres lectures. |

La valeur affichée correspond quand elle ne diffère pas de plus que la moitié de son dernier chiffre saisi,
ou de 0.5 %.

Une étiquette est confirmée par **Appliquer**, par **Confirmer et continuer**, en choisissant vous-même son
**Ordre des octets**, ou par des lectures qui conviennent à son codage. Une étiquette 16 bits signalée est
aussi libérée par **Passer à float32...** ou **Conserver int16**.

### La vérification 16 bits

Une étiquette est suspecte quand son registre et un voisin se lisent comme un `float32` court et ordinaire
(comme 52.3 ou 1013.25) dans l'ordre `ABCD` ou `CDAB`. Un registre qui lit 0 n'est jamais signalé, et les
registres utilisés par d'autres étiquettes sont ignorés.

Elle manque les nombres à virgule flottante en pleine précision (comme 23.456789), ceux dont les octets sont
inversés et les moitiés d'`int32`. Elle signale environ 7 % des valeurs 16 bits voisines d'un registre vide,
et environ 0.5 % des valeurs analogiques brutes de 0 à 27648.

## Formules de la réponse à l'échelon

### Méthodes de modèle

Les temps sont mesurés à partir de l'échelon de la CO. ta et tb sont les instants où la PV atteint les deux
points.

| Méthode | Points | T | L |
|---|---|---|---|
| 0 % / 63.2 % | 0, 63.2 | t63.2 - t0 | t0 |
| Smith | 28.3, 63.2 | 1.5 (t63.2 - t28.3) | t63.2 - T |
| Sundaresan-Krishnaswamy | 35.3, 85.3 | 0.67 (t85.3 - t35.3) | 1.3 t35.3 - 0.29 t85.3 |
| Tangente | pente la plus forte | ΔPV / pente | là où la tangente croise le niveau de départ |
| Personnalisé | a, b | (tb - ta) / (ln(1 - a) - ln(1 - b)) | ta + T ln(1 - a) |

- K = ΔPV / ΔCO. K (%/%) = K x étendue de la CO / étendue de la PV.
- Tangente : la pente est prise sur le signal lissé. **T à partir du point à 63.2 %** utilise plutôt
  T = t63.2 - L.
- Erreur d'ajustement : écart quadratique moyen entre le modèle et la PV, aussi en pourcentage de ΔPV.

### Comment les temps sont trouvés

1. Le premier échantillon au-delà de 50 % de la variation est trouvé.
2. Pour 50 % ou plus, la recherche avance jusqu'au premier échantillon au-delà du niveau. Sous 50 %, elle
   recule jusqu'au dernier échantillon avant le niveau.
3. Le temps est interpolé entre les deux échantillons.

La recherche reste entre les curseurs. Les échantillons manquants sont sautés. 0 % est à C1. Un niveau
jamais atteint affiche un tiret. **Moyenne avant le curseur** prend chaque niveau comme la moyenne de la
fenêtre W avant le curseur.

### Trouver l'échelon

La fonction prend le plus grand saut de la CO dans la plage de temps visible. C1 va jusqu'à 5 s avant. C2 va
là où la PV reste à moins de 2 % de sa variation finale, plus 20 % du temps de stabilisation; si cela
n'arrive jamais, à la fin de la plage.

### Procédé intégrateur

- Modèle : une droite avant l'échelon et une autre après, qui se croisent L secondes après l'échelon.
- Kv = (pente après - pente avant) / ΔCO.
- La pente après est prise sur les derniers 40 % du temps entre l'échelon et la fin. La fin est C2, ou le
  retour de la sortie pour un essai par impulsion.
- La pente avant est prise de C1 à l'échelon. Avec moins de 3 échantillons, elle vaut 0.
- Un essai par impulsion est une CO qui revient à moins de 20 % du premier saut.

### Résultats conservés

Comparés seulement entre résultats du même type. L'avertissement de non-linéarité paraît quand le plus grand
gain dépasse 1.2 fois le plus petit. L'avertissement de hausse et de baisse compare des échelons partis à
moins de 10 % de la plage de la PV l'un de l'autre.

## Formes de régulateur

Le panneau calcule dans la forme idéale : u = Kp (e + 1/Ti ∫e dt + Td de/dt). Avec r = 1 - 4 Td / Ti :

| Montré comme | À partir de la forme idéale |
|---|---|
| Série (interactive) | Kc' = Kp (1 + √r) / 2, Ti' = Ti (1 + √r) / 2, Td' = Ti (1 - √r) / 2. Impossible quand Ti < 4 Td. |
| Parallèle | Kp, Ki = Kp / Ti, Kd = Kp x Td. |
| PB (%) | 100 / Kp(%/%), avec Kp(%/%) = Kp x étendue de la PV / étendue de la CO. Il faut les deux plages. |
| Répétitions/min | 60 / Ti, Ti en secondes. |

## Règles de réglage

Kp est en unité de CO par unité de PV, les temps en secondes, r = L / T.

### Procédé autorégulant

| Règle | Type | Kp | Ti | Td |
|---|---|---|---|---|
| Ziegler-Nichols | P | T / (K L) | - | - |
| | PI | 0.9 T / (K L) | L / 0.3 | - |
| | PID | 1.2 T / (K L) | 2 L | 0.5 L |
| Cohen-Coon | P | (T / (K L)) (1 + r/3) | - | - |
| | PI | (T / (K L)) (0.9 + r/12) | L (30 + 3r) / (9 + 20r) | - |
| | PID | (T / (K L)) (4/3 + r/4) | L (32 + 6r) / (13 + 8r) | 4 L / (11 + 2r) |
| IMC / lambda | PI | T / (K (λ + L)) | T | - |
| | PID | (T + L/2) / (K (λ + L/2)) | T + L/2 | T L / (2T + L) |
| SIMC | P | T / (K (λ + L)) | - | - |
| | PI | T / (K (λ + L)) | min(T, 4 (λ + L)) | - |

### Procédé intégrateur

| Règle | Type | Kp | Ti | Td |
|---|---|---|---|---|
| Ziegler-Nichols | P | 1 / (Kv L) | - | - |
| | PI | 0.9 / (Kv L) | L / 0.3 | - |
| | PID | 1.2 / (Kv L) | 2 L | 0.5 L |
| IMC / lambda (λ = temps d'arrêt) | P | 1 / (Kv (λ + L)) | - | - |
| | PI | (2λ + L) / (Kv (λ + L)²) | 2λ + L | - |
| SIMC | P | 1 / (Kv (λ + L)) | - | - |
| | PI | 1 / (Kv (λ + L)) | 4 (λ + L) | - |

### Essai ultime

| Règle | Type | Kp | Ti | Td |
|---|---|---|---|---|
| Ziegler-Nichols (boucle fermée) | P | 0.5 Ku | - | - |
| | PI | 0.45 Ku | Pu / 1.2 | - |
| | PID | 0.6 Ku | Pu / 2 | Pu / 8 |
| Tyreus-Luyben | PI | Ku / 3.2 | 2.2 Pu | - |
| | PID | Ku / 2.2 | 2.2 Pu | Pu / 6.3 |
| Avec un peu de dépassement | PID | 0.33 Ku | Pu / 2 | Pu / 3 |
| Sans dépassement | PID | 0.2 Ku | Pu / 2 | Pu / 3 |

## Nombres de la boucle fermée

e = SP - PV. Les temps comptent à partir du changement de consigne (à partir de C1 pour une perturbation).

| Nombre | Définition |
|---|---|
| Dépassement | Jusqu'où la PV dépasse la nouvelle consigne au plus loin, aussi en % de l'échelon. |
| Temps du pic | Instant de ce pic. |
| Temps de montée (10-90 %) | De 10 % à 90 % de l'échelon. |
| Écart maximal, son temps | Plus grand e après une perturbation. |
| Temps de stabilisation | Quand la PV entre dans la bande (2 % ou 5 % de l'échelon ou de l'écart maximal) pour de bon. |
| Rapport d'amortissement, Période | Deuxième pic de e divisé par le premier; temps entre eux. |
| Erreur statique | SP moins la PV moyenne sur les derniers 10 %. |
| IAE, ISE, ITAE | ∫\|e\| dt, ∫e² dt, ∫t \|e\| dt. |
| Sortie min, sortie max, course totale | Plage de la CO, et somme de ses mouvements. |

La prédiction simule le modèle avec un PID de forme idéale, la sortie étant limitée à la plage de la CO.

## Nombres de l'essai ultime

- Les pics sont trouvés sur la PV brute. Un pic compte une fois que la PV s'en est éloignée de la plus
  grande de ces deux valeurs : 5 % de son excursion ou trois fois le bruit, au plus 30 % de l'excursion.
- Pu est le temps moyen entre les maximums successifs et entre les minimums successifs.
- a est la moitié de l'excursion crête à crête moyenne. Cycles = maximums - 1; il en faut au moins 3.
- Tendance de l'amplitude : dernière excursion / première excursion. Entretenue de 0.85 à 1.15.
- Oscillation entretenue : Ku = le gain utilisé. Relais : Ku = 4 d / (π a). Avec une hystérésis h < a :
  Ku = 4 d / (π √(a² - h²)).
- **Selon la CO** : d est la moitié de la différence entre le maximum et le minimum de la CO entre les
  curseurs.

## Signification des vérifications

| Vérification (abrégée) | Cause | Quoi faire |
|---|---|---|
| K ou Kv : choisir la CO | Aucune amplitude d'échelon | Choisir la CO ou saisir ΔCO |
| La CO ne change pas | Les curseurs manquent l'échelon | Déplacer les curseurs |
| Ni L ni T | Points non atteints | C2 plus tard, autre méthode |
| L négatif | C1 trop tard | C1 plus tôt |
| PV en mouvement à C2 | Pas stabilisée | C2 plus tard |
| Échelon petit devant le bruit | Signal faible | Échelon plus grand |
| L/T > 1 | Le temps mort domine | IMC / lambda, SIMC |
| L au premier mouvement | Méthode 0 % | Smith, IMC, SIMC |
| Tangente sur données bruitées | Pente incertaine | Lisser, ou Smith |
| Erreur d'ajustement > 8 % | Le modèle ne convient pas | Vérifier les curseurs |
| Procédé intégrateur? | Monte encore en rampe | **Intégrateur**, ou attendre |
| Autorégulant? | La rampe se stabilise | **Autorégulant** |
| Rampe avant l'échelon | Départ déséquilibré | Partir équilibré |
| Même pente avant et après | Aucune réponse vue | Déplacer les curseurs |
| La CO change après l'échelon | Boucle en Auto | Manuel, ou **Boucle fermée** |
| Le gain varie > 20 % | Non linéaire | Régler au gain le plus élevé |
| Hausse et baisse diffèrent | Vanne | Vérifier la vanne |
| La consigne ne change pas | Mauvais essai | **Perturbation**, ou déplacer C1 |
| La consigne change | Mauvais essai | **Échelon de consigne** |
| Hors de la bande de stabilisation | Pas stabilisée | C2 plus tard |
| Limite de sortie (boucle fermée) | Saturation | Échelon plus petit |
| Bruit au-delà de la bande | Temps peu fiables | Bande de 5 % |
| Aucune ligne de sortie | Pas de CO | Choisir la CO |
| Moins de trois cycles | Pu incertaine | Plus de cycles |
| L'amplitude croît ou décroît | Le gain n'est pas Ku, ou relais non stabilisé | Ajuster le gain, déplacer les curseurs |
| Limite de sortie (ultime) | Écrêtée | d ou gain plus petit |
| Pas symétrique | Décalage ou vanne | Ajuster le biais |
| d inconnu | CO immobile, aucun d | Choisir la CO ou saisir d |
| h trop grand | Mauvais h | Saisir le h du relais |

## Limites

| Élément | Limite |
|---|---|
| Serveurs à la fois | 1, Modbus TCP seulement |
| Enregistrement | 72 000 lectures (2 h à 100 ms) |
| Écriture de la sélection | 123 registres ou 1968 bobines |
| Adresses | 0 à 65535; 65534 pour les étiquettes 32 bits |
| Curseurs | 6 |
| Pourcentages de consigne | 20 |
| Résultats conservés | 50 |
| Fichiers récents, hôtes récents | 8, 10 |
| Délai d'attente et période | 100 à 60000 ms |
