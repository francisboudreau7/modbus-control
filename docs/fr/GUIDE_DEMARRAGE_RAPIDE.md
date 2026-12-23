# Modbus Control — Guide de démarrage rapide

Lire en ligne : [https://francisboudreau7.github.io/modbus-control/fr/](https://francisboudreau7.github.io/modbus-control/fr/)

English version: [Quick Start](../QUICK_START.md) · Guide complet : [Guide de l'utilisateur](GUIDE_UTILISATEUR.md)

Votre premier laboratoire, en 10 minutes environ : faites un essai à l'échelon sur un réservoir simulé,
mesurez le procédé et remettez un rapport. Aucun matériel n'est nécessaire. Le simulateur de boucle, installé
avec Modbus Control, joue le rôle du réservoir et de son régulateur.

1. [Charger la simulation](#1-charger-la-simulation)
2. [Lire la tendance](#2-lire-la-tendance)
3. [Faire l'essai à l'échelon](#3-faire-lessai-à-léchelon)
4. [Lire K, L et T](#4-lire-k-l-et-t)
5. [Regarder le réglage](#5-regarder-le-réglage)
6. [Enregistrer le travail et produire le rapport](#6-enregistrer-le-travail-et-produire-le-rapport)

Vous avez un vrai régulateur? Faites d'abord ce laboratoire, puis consultez
[Utiliser un régulateur ABB CM50](CM50.md) ou le [Guide de l'utilisateur](GUIDE_UTILISATEUR.md) pour tout
autre appareil Modbus TCP.

**Avant de commencer :** installez Modbus Control avec le programme d'installation, ou lancez la
[version portable](GUIDE_UTILISATEUR.md#version-portable). L'interface est en français ou en anglais :
choisissez la langue dans **Options > Langue**. Ce guide utilise l'interface en français.

## 1. Charger la simulation

1. Démarrez **Modbus Control**.
2. Choisissez **Simulation > Charger une simulation...**
3. Sélectionnez **Boucle de niveau LIC-101, essai à l'échelon** et cliquez sur **Charger**.

Le simulateur de boucle s'ouvre dans sa propre fenêtre, et Modbus Control s'y connecte de lui-même. Le
simulateur montre un réservoir : une pompe et une vanne de régulation le remplissent, une vanne manuelle le
laisse se vider. Laissez cette fenêtre ouverte.

Le tableau **Étiquettes** affiche quatre valeurs lues dans le simulateur :

| Étiquette | Signification |
|---|---|
| **LT-101 PV** | le niveau mesuré, en % (la variable mesurée) |
| **LIC-101 SP** | la consigne du régulateur de niveau |
| **LIC-101 OUT** | la sortie du régulateur : l'ouverture de la vanne de régulation, en % |
| **LIC-101 A/M** | automatique ou manuel. Ici, la boucle est en manuel : la sortie reste où vous la mettez. |

## 2. Lire la tendance

La tendance trace le niveau et la sortie à mesure qu'ils sont lus, dix fois par seconde. Les deux courbes
sont plates, à environ 50 % : le réservoir reçoit autant d'eau qu'il en perd.

- La molette de la souris zoome dans le temps. Un glisser avec le bouton droit déplace la vue.
- La liste au-dessus de la tendance règle la durée affichée. Choisissez **5 min** : l'essai dure
  environ 3 minutes.

## 3. Faire l'essai à l'échelon

Un essai à l'échelon change une seule fois la sortie du régulateur, puis observe la réponse du procédé.

1. Ouvrez l'onglet **Analyse**, à droite. Dans **1. Signaux**, la variable mesurée (**LT-101 PV**) et la
   sortie du régulateur (**LIC-101 OUT**) sont déjà choisies.
2. Dans **2. Curseurs**, cliquez sur **Essai à l'échelon...** La bande qui s'ouvre indique si le niveau est
   stable. Attendez qu'il le soit : un essai qui commence sur un niveau en mouvement donne de mauvais
   résultats.
3. Dans **Nouvelle sortie**, tapez `60`. La bande affiche la variation, +10 %.
4. Cliquez sur **Écrire l'échelon...** et confirmez l'écriture. Le curseur **C1** se place tout seul, juste
   avant l'échelon.
5. Regardez le niveau monter. Il part quelques secondes après la sortie, grimpe rapidement, puis de plus en
   plus lentement. Ne changez rien pendant ce temps.
6. Après environ 3 minutes, la bande indique que le niveau semble stabilisé. Vérifiez la courbe vous-même :
   est-elle vraiment plate? Cliquez ensuite sur **Placer C2 ici**.

![L'essai à l'échelon guidé, quand la PV semble stabilisée](../images/fr/step-settled.png)

Vous pouvez aussi tout faire à la main, avec **Écriture rapide** et **Placer les curseurs**. Voir
[Analyse](GUIDE_UTILISATEUR.md#analyse-réponse-à-léchelon) dans le Guide de l'utilisateur.

## 4. Lire K, L et T

Le groupe **3. Modèle** affiche maintenant un modèle simple du réservoir. Sa courbe est tracée par-dessus
le niveau mesuré.

![K, L et T dans le panneau Analyse](../images/fr/results.png)

| Valeur | Signification | Vous devriez trouver environ |
|---|---|---|
| **K**, gain du procédé | la variation du niveau pour 1 % de sortie | 2.2 %/% |
| **L**, temps mort | le temps d'attente avant que le niveau bouge | 4 s |
| **T**, constante de temps | la vitesse de la montée : 63.2 % de la variation prend L + T | 32 s |

Vérifiez K vous-même. Le niveau est passé de 50 % à environ 72 %, et la sortie de 50 % à 60 % :
K = (72 − 50) / (60 − 50) = 2.2.

Placez le pointeur sur une valeur pour voir comment elle a été calculée. Si vos valeurs sont loin de celles
du tableau, regardez d'abord les curseurs : C1 doit être juste avant l'échelon, et C2 sur la partie plate
qui le suit.

## 5. Regarder le réglage

**4. Réglage** transforme K, L et T en réglages pour un régulateur P, PI ou PID. Choisissez une autre
**Règle** et comparez : certaines sont rapides et causent un dépassement, d'autres sont plus lentes et plus
douces. Le choix vous revient et dépend de ce que le procédé peut accepter.

Le laboratoire suivant essaie ces réglages en automatique :
[boucle fermée](SIMULATEUR_DE_BOUCLE.md#exercice--boucle-fermée).

## 6. Enregistrer le travail et produire le rapport

1. **Exporter > Rapport de laboratoire (PDF)...** Tapez vos noms, votre groupe et vos commentaires, puis
   cliquez sur **Exporter en PDF...** Le rapport contient la tendance, les curseurs, les résultats et le réglage.
2. **Fichier > Enregistrer la session...** conserve l'enregistrement, les curseurs et les étiquettes dans un
   seul fichier. Rouvrez-le plus tard avec **Fichier > Ouvrir une session...**, même sans le simulateur.

Si vous oubliez, Modbus Control pose la question avant de se fermer avec un enregistrement non sauvegardé.

## Pour continuer

- **Refaites l'essai à un autre niveau.** Faites passer la sortie de 50 à 30 %. K et T sont tous les deux
  plus petits : un réservoir n'est pas linéaire, et un réglage n'est bon que près du niveau où il a été
  mesuré.
- **Essayez un procédé plus rapide ou plus lent.** Chargez la
  [boucle de débit](SIMULATEUR_DE_BOUCLE.md#exercice--boucle-de-débit) (elle se stabilise en quelques secondes) ou la
  [boucle de température](SIMULATEUR_DE_BOUCLE.md#exercice--boucle-de-température) (elle prend des minutes).
- **Connectez un vrai appareil.** Voir [Utiliser un régulateur ABB CM50](CM50.md). N'écrivez jamais dans un
  régulateur qui conduit un vrai procédé sans en avoir l'autorisation.
