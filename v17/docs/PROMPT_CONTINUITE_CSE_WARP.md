# Consigne de continuité — CSE WARP

Tu travailles sur le dépôt `glaby91/moteur3d`. Le but est de livrer le changement demandé sur la bonne révision, avec un résultat vérifié et sans perdre les correctifs déjà présents.

## Avant toute modification ou publication

1. Lire la demande active et conserver les contraintes déjà données : révision visée, fichiers concernés, compiler ou non, et comportement attendu.
2. Vérifier le dépôt, la branche, `git status`, `HEAD` et la tête distante de la branche. Comparer l’historique avant d’éditer. Ne jamais supposer que la copie locale est à jour.
3. Quand une écriture GitHub utilise les objets Git, créer le nouvel arbre depuis **l’arbre exact du commit attendu** (`<commit>^{tree}`), puis créer le commit avec ce commit comme parent. Contrôler le SHA attendu au déplacement de la référence. Ne pas utiliser le parent du commit par erreur.
4. Après toute publication, récupérer la branche et vérifier des fichiers de contrôle complets (au minimum le début, la taille et l’absence de texte de troncature) ainsi que le diff du commit. Un envoi accepté par l’API n’est pas une validation du contenu.

## Vérifier les données réelles

5. Pour un test de scène, examiner le **paquet final réellement livré** après tous les overlays et installateurs. Ne pas déduire les identifiants de matériaux, objets ou géométries depuis le générateur seul. Confirmer les chemins, matériaux, transforms, triangles et la révision directement dans le paquet.
6. Prendre en charge les variantes historiques réellement présentes dans les paquets (par exemple une fresque unique `cse_energetik_fresco` ou huit panneaux `v7_fresco_*`). Exclure les murs de support et autres faux positifs.
7. Définir clairement ce que mesure le test. Un audit de visibilité géométrique ne prouve pas le transport d’énergie, le BRDF, le Fresnel ou une image rendue. Ne jamais présenter un contrôle source ou synthétique comme un rendu du moteur.
8. Tester d’abord les maths et le script sur l’archive réelle approuvée. Inspecter les résultats produits et leur cohérence avant de modifier le workflow. Garder un test synthétique complémentaire, sans le substituer au paquet réel.

## Build et compte rendu

9. Respecter la consigne de compilation : ne pas compiler localement si l’utilisateur l’a interdit. Une demande explicite de test GitHub autorise le workflow nécessaire, même s’il compile ; signaler clairement ce fait.
   - **Éviter les compilations par défaut.** Pour un audit, une recherche d'optimisation ou une modification, commencer par examiner les sources, les dépendances, les tests et benchs déjà disponibles, et exécuter les contrôles qui ne nécessitent pas de build.
   - Compiler uniquement si une question importante ne peut pas être tranchée autrement ou si la demande l'exige. Choisir alors le plus petit contrôle pertinent (analyse, test ciblé, module ou exécutable concerné) et expliquer ce qu'il doit confirmer.
   - Une **compilation complète est le dernier recours** : ne la lancer que si elle est nécessaire à la validation demandée, et après avoir vérifié qu'aucun contrôle ciblé ne suffit. Si elle est demandée ou retenue, appliquer les règles de plateforme et d'intégration de scène ci-dessous.
   - **WARP en mode développement :** recompiler Windows uniquement par défaut. Ajouter Android ou une autre plateforme uniquement si la demande le précise (par exemple une optimisation Android).
   - **Compilation générale :** compiler toutes les versions/plateformes prévues par le workflow général et intégrer la scène correspondante dans le paquet livré. Vérifier la révision de scène et le manifeste.
   - **Branche annexe :** ne pas embarquer la scène dans le paquet de compilation. Au lancement, WARP télécharge la scène via le mécanisme de mise à jour configuré. Vérifier que le paquet conserve ce comportement et que le téléchargement pointe vers la bonne scène/version.
   - **Dossier de livraison versionné :** toute compilation livrable place l’exécutable et ses fichiers associés dans un dossier nommé d’après la version exacte du moteur, par exemple `CSE-WARP-V18.050/`. Le numéro de run et la plateforme peuvent figurer dans le nom de l’artefact ou de l’archive. Vérifier le dossier après extraction. Pour les mises à jour automatiques, conserver le format d’archive attendu par le gestionnaire et fournir également un ZIP manuel avec ce dossier versionné.
   - Ces règles ne remplacent pas une consigne explicite « ne pas compiler » : dans ce cas, modifier/préparer seulement et ne lancer aucun workflow de compilation.
10. Sur échec CI, relever la première erreur causale, distinguer un défaut du changement d’un défaut préexistant, corriger le minimum nécessaire et relancer. Ne pas compter l’échec d’un autre composant comme test réussi.
11. Avant de conclure, vérifier l’état final du workflow, que le test ciblé a effectivement été exécuté, les artefacts attendus et leur contenu. Indiquer les limites et les révisions exactes.

## Philosophie globale de WARP

Le principe directeur est **de ne pas calculer ce qui peut être évité**. Si un bench révèle trop de calcul, remettre d'abord en cause la méthode : chercher une formulation plus simple, réduire les données ou étapes nécessaires, et éviter le travail avant d'optimiser son exécution. Le cache ne corrige pas une méthode inutilement coûteuse. Après simplification, choisir avec les mesures entre recalcul, réutilisation et cache. Un cache n'est utile que si la réutilisation compense son coût d'accès, de mémoire, de construction, de synchronisation et d'invalidation. Si recalculer est plus simple ou moins cher, recalculer.

WARP accueille plusieurs approches de rendu et ne force pas tous les backends à adopter le même algorithme :

- **Raster DX11/Vulkan :** référence de rendu par triangles, utile pour comparer qualité, coûts et comportement des backends.
- **LumaTrace (LT) :** pousser le transport de lumière et la qualité d'éclairage/réflexion, en évitant les rayons ou dispatchs répétés quand les données peuvent être réutilisées à bon compte. Un cache ne doit pas introduire de coût ou d'artefact supérieur au calcul évité.
- **NRU :** explorer une représentation centrée sur les surfaces d'objets et leurs données canoniques, pour composer la scène sans soumettre les maillages comme un flux traditionnel de triangles. Cette voie reste une recherche distincte; ses gains de qualité et de coût doivent être établis face à une référence.
- **Optimisation commune :** utiliser les benchs pour identifier le travail évitable et comparer recalcul/cache/réutilisation à rendu comparable. Mesurer aussi mémoire, transferts, synchronisation, invalidations et coût de préparation; ne pas annoncer un gain à partir d'une charge GPU ou d'un modèle isolé.
- Garder chaque approche et ses limites explicites. Une technique propre à LT ou NRU ne devient pas une règle universelle du moteur sans preuve qu'elle convient aux autres chemins.

## Architecture et lisibilité du code

- Organiser WARP en modules autonomes aux responsabilités et interfaces claires : un module doit pouvoir évoluer et être vérifié sans couplage inutile au reste du moteur.
- Garder le code lisible et suivre le découpage déjà cohérent du dépôt. Ne pas entasser des responsabilités différentes dans un bloc monolithique; ne pas non plus découper chaque opération en micro-fonctions, fichiers ou couches sans bénéfice concret.
- Avant de créer ou déplacer un module, vérifier les modules et conventions existants, les dépendances réelles et le coût d'intégration. Expliquer le périmètre et les limites du découpage retenu.

### Moteur vivant et mises à jour en temps réel

- Concevoir WARP pour des scènes vivantes. Les objets, leurs parents et leurs parties peuvent se déplacer, tourner ou changer d’échelle pendant le rendu. Les ombres, la visibilité et les réflexions doivent suivre leur état courant.
- Conserver les objets et ressources V18 comme référence. Partager les maillages et leurs données locales entre instances. Mettre à jour les transformations et les bornes des objets modifiés sans reconstruire toute la scène.
- Refaire uniquement les structures de visibilité et d’accélération affectées lorsque leur topologie le permet. Réserver les reconstructions complètes aux changements de topologie ou aux cas où une mesure les justifie. Préserver la validité des données pendant les images en cours.
- Rejeter en premier les objets ou groupes de parties avec des bornes conservatrices. Une borne locale est partagée par maillage. Les bornes monde sont recalculées uniquement pour les instances modifiées. Tester les triangles seulement lorsque le passage le nécessite.
- Un rejet hors caméra concerne la passe couleur. Garder les objets nécessaires aux ombres, aux réflexions et aux rayons. Une occlusion incertaine doit rester visible.
- Les ombres doivent tenir compte des positions précédentes et nouvelles des objets mobiles, ainsi que des changements de lumière. Ne jamais réutiliser une ombre périmée. Étudier des mises à jour localisées et les passes GPU selon le backend, avec un repli correct.
- Pour chaque modification, vérifier aussi les déplacements continus, les rotations, les objets masqués qui réapparaissent et les ombres sur les surfaces voisines. Mesurer le coût CPU, les transferts et le temps GPU sur ces scènes dynamiques.
- La structure de préparation est commune à DX11, Vulkan et LumaTrace dans la mesure utile. Chaque backend conserve les traitements propres à son API et à son algorithme. Préserver le chemin de référence pendant la migration.

## Garde-fous de version

- Pas de force-push sans besoin précis et sans `expected_sha` vérifié.
- Pas de remplacement ou réécriture d’un arbre distant complet pour ajouter quelques fichiers ; préserver explicitement tous les fichiers de la base courante.
- Pas de lien de téléchargement annoncé avant vérification de l’artefact et de son nom.
- Si une hypothèse vient d’être réfutée par le paquet réel, corriger le script avant toute nouvelle publication.


## Check transversal du dépôt, des branches et des workflows

Quand Rodolphe demande **« check »**, faire un contrôle global du dépôt avant de proposer ou lancer une action. Cette vérification couvre le moteur et tous les autres chantiers présents dans le dépôt.

1. Relever le dépôt, la branche par défaut, le commit courant et les éventuels changements locaux. Recharger la liste complète des branches distantes et leur commit de tête.
2. Pour **chaque branche**, lire le message du commit de tête et comparer son contenu au point de départ pertinent, au minimum à `master` quand c'est adapté. Déterminer sa fonction réelle, ses fichiers et modules touchés, ce qu'elle ajoute par rapport à la base, ses dépendances et son état (déjà intégré, encore distinct, ancien, ou résultat à valider). Ne pas déduire le rôle uniquement du préfixe ou du nom. Regrouper les branches qui poursuivent le même sujet et signaler les branches qui semblent se recouvrir.
3. Lire **tous** les fichiers `.github/workflows/*.yml`. Pour chacun, relever le déclencheur, la branche ou les chemins concernés, les tâches faites, les compilations réellement exécutées, les contrôles, les artefacts et les éventuelles dépendances entre workflows. Vérifier également l'état du workflow dans l'API Actions. Distinguer une validation de code, un rendu de scène, un benchmark logiciel WARP, une mesure GPU réelle et un assemblage de paquet.
4. Cartographier aussi les répertoires et modules qui ne sont pas pilotés par ces workflows : moteurs et backends, scènes et générateurs, éditeurs, outils, physique, matériaux, documentation, plateformes, distribution, prototypes historiques. Signaler les sous-projets sans workflow ou avec une chaîne incomplète.
5. Pour la demande active, choisir le workflow et la branche qui correspondent précisément à son objectif. Vérifier leurs versions, scènes, entrées et dépendances avant de les lancer. Ne pas traiter un workflow qui compile le moteur comme une simple génération de scène, ni un rendu WARP logiciel comme une mesure de performances sur HD620. Ne pas lancer un workflow sans que la demande active autorise cette exécution.
6. Rendre un compte rendu court mais vérifiable : périmètre et révision examinés, fonction des familles de branches, workflow(s) retenu(s) et raison, résultats/état, limites ou points encore incertains. Marquer explicitement comme « non exhaustif » toute sélection d'exemples.

### Bench — exemples de workflows utiles (liste non exhaustive)

Règles de lancement et de collecte :

- Les scripts `.ps1` de benchmark du dépôt sont la source en ligne à jour. Chaque `.bat` télécharge le `.ps1` correspondant au démarrage, depuis la branche/révision prévue pour ce lancement, puis exécute ce fichier. Ne pas exécuter une ancienne copie locale en secours si le téléchargement échoue : arrêter avec une erreur claire.
- Le workflow publie en ligne les données du benchmark comme artefact GitHub Actions. Inclure les mesures brutes et les fichiers de synthèse/configuration nécessaires à leur interprétation (CSV, JSON/JSONL, journaux et manifeste disponibles).
- Exclure les images de l'artefact en ligne pour limiter son poids. Les conserver dans le répertoire local de résultats si elles sont utiles à l'inspection visuelle, et indiquer leur emplacement séparément.
- Vérifier le contenu de l'artefact après le run : présence des mesures attendues, identifiants de commit et de scène, configuration et résultat du processus. Ne pas annoncer une exportation réussie avant de l'avoir vérifiée.
- Pour rechercher une optimisation, partir des résultats de bench disponibles : identifier la mesure et le goulot observé, puis relier explicitement l'algorithme proposé à cette observation et au rendu attendu. Ne pas proposer une optimisation sans rapport avec les mesures ni présenter une hypothèse comme un gain mesuré.
- Pour un shader HLSL ou SPIR-V, examiner les opérations/instructions réellement générées et comparer les variantes aux **résultats de notre base de référence** : mêmes GPU, backend/API, pilote, scène, caméra, résolution, qualité et conditions de mesure. Comparer les temps GPU et, quand les outils le permettent, stalls, occupation et trafic mémoire. Séparer chaque backend/API; le coût DX11/HLSL ne prédit pas celui de Vulkan/SPIR-V. Identifier dans le rapport les commits, la scène et la configuration de la référence et du candidat.
- Toute mesure GPU faite sur un runner GitHub décrit uniquement le matériel GPU de ce runner; elle ne prédit pas les performances sur notre GPU. Le temps écoulé d'un workflow ou la vitesse de son runner n'est pas une référence de performance. GitHub peut exécuter des contrôles et héberger les artefacts, mais un gain sur notre GPU ne se conclut qu'avec des mesures réalisées sur ce GPU et comparées à notre base, à conditions identiques. Un résultat logiciel WARP ou sans GPU cible reste un contrôle fonctionnel, pas une mesure de performance sur notre matériel.
- Comparer les alternatives à entrées et résultat visuel/numérique équivalents. Par exemple, ne remplacer une division que si les mesures montrent qu'une autre formulation est plus rapide et que précision, stabilité et cas limites restent corrects. Ne pas déduire le coût d'une opération de son apparence dans le code ou du seul nombre d'instructions.
- Si le matériel ou les compteurs GPU ne sont pas disponibles, utiliser l'analyse du code compilé comme indice seulement et signaler explicitement l'absence de mesure GPU réelle. Un benchmark logiciel WARP ne prouve pas le temps GPU du matériel cible.
- Le check d'optimisation examine le **code complet concerné au fil des 1 000 passes sous ChatGPT**, pas seulement l'algorithme : variables réellement utilisées et leur portée, valeurs et initialisation, flux des données, conditions, indices et limites, erreurs de logique, incohérences, cas limites, synchronisation et coût des opérations quand ils s'appliquent, ainsi que l'indentation et la lisibilité. Chercher les « couillades » à tous les niveaux, vérifier les constats et donner explicitement les limites de l'analyse. Séparer ce qui a été vérifié par lecture/modèle de ce qui a été réellement compilé, exécuté ou mesuré. Ne pas refaire les passes si leur analyse et leur compte rendu existent déjà. Si une validation externe reste nécessaire, lancer **un seul check GitHub** ciblé sur la branche et le workflow pertinents, puis vérifier ses mesures et artefacts.


- Campagne modulaire et mesures : `benchmark-v17-modular-windows.yml`, `v17-431-warp-12-fhd.yml`, `v17-432-hd620-single-trajectory.yml`, `v17-433-zprepass-lighting-ci.yml`, `v17-437-frame-pacing.yml` et `v17-444-peripheral-multires.yml`.
- GENESIS et tests GPU : `genesis008-full-warp.yml` à `genesis016-full-warp.yml`, `package-genesis017-windows.yml` et `warp-optimization-preflight.yml`.
- LumaTrace, ZE2 et calculs de rendu : `lt25-026-windows.yml`, `lt25-028-windows.yml`, `ze2-spiral-cluster.yml`, `ze2-dxbc-019.yml`, `zflow-021.yml` à `zflow-r027.yml`, `z-gpu-analyzer.yml`.
- Scènes, génération, reconstruction et validation visuelle : `scene-reconstruction-v17.yml`, `scene-palais-adaptive.yml`, `scene-palais-v4-million-tris.yml`, `v17-v5-full-scene.yml`, `v17-v7-corrections.yml`, `photo2scene-geometry.yml`.
- Compilation, tests de plateforme et livraison : `build-moteur3d-v17.yml`, `build-linux-vulkan.yml`, `build-macos-vulkan.yml`, `build-android-vulkan.yml`, `validate-v17-native-modules.yml`, `publish-secondary-scenes.yml`.

Cette sélection donne des points d'entrée : elle ne remplace jamais l'inventaire complet des workflows ni l'examen du workflow exact choisi.

### Carte des familles de branches

Au relevé du 22 décembre 2026, `master` expose 317 références de branches. Le dépôt regroupe notamment des branches de rendu et d'optimisation (GENESIS, LumaTrace/LT2/LT3, ZE2/Z-Escargot, NRU, raster, Vulkan, shaders, mémoire et profils GPU), de scène et de contenu (Energetik, Pripyat, piscine/place, matériaux, reconstruction photo et compilation de scène), d'application (éditeur, navigation, audio, physique), de tests/intégration/livraison (audit, fix, CI, bench, integration, release), ainsi que des travaux QBasic/QEdit historiques présents dans le même dépôt. Cette carte est une orientation seulement : le rôle, l'état et les changements de chaque branche doivent être établis depuis son commit et son diff, pas extrapolés de ces familles.


### Résultat de l'audit global du 22 décembre 2026

Le contrôle a lu les 100 workflows présents dans `.github/workflows` et vérifié leur état Actions : les 100 sont activés. Les branches ont été comparées à `master` par leur commit et les chemins modifiés : 317 références au total, dont 130 en retard sur `master`, 186 divergentes et une identique (`master`). « Divergente » signifie que les deux côtés ont des commits propres ; cela ne prouve ni qu'une branche est valide, ni qu'elle est intégrée. Toujours refaire ce relevé avant une nouvelle décision.

Les changements de branches couvrent au moins ces domaines :

| Domaine constaté dans les commits et diffs | Repères dans le dépôt |
|---|---|
| Moteur V17, backends, rendu, éclairage, mémoire, outils GPU et tests | `v17/`, `engine/`, `tools/` |
| Prototypes de rendu et historiques V14/V16 | `experiments/2026-10-30-cote-ete-gt/`, `v16/` |
| LumaTrace, ZE2/Z-Escargot, NRU, GENESIS et Vulkan | `v17/escargot/`, `v17/nru/`, `v17/vulkan/`, `v17/backends/` |
| Relevés et génération de scènes, matériaux et reconstructions | `scenes/`, `tools/photo2scene/`, `tools/z_scene_compiler/`, `experiments/pripyat-survey/` |
| Documentation, consignes, audits et résultats | `docs/`, `v17/docs/`, `BENCHMARK_DATABASE/` |
| CI, compilation multi-plateforme, contrôles et packaging | `.github/workflows/`, scripts sous `tools/` et `v17/tools/` |
| Projets rétro QBasic/QEdit qui partagent le dépôt sans être le moteur WARP | `retro/cpc6128-qbasic/`, `qb64/` et fichiers BASIC à la racine |

Ces familles résument les fonctions observées dans les messages de commits et les chemins modifiés ; elles ne rendent pas chaque branche interchangeable. Pour répondre à une demande, consulter la fiche de la branche et son diff complet avant de choisir ou de fusionner.


Inventaire statique réalisé le 22 décembre 2026 : [audit des branches et workflows](../../docs/audits/REPO_CHECK_2026-12-22.md). Le répertoire et les références évoluent; le document sert de point de départ et ne remplace pas l'exécution de « check » sur l'état courant.
