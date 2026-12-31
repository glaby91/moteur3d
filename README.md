# CSE WARP — moteur 3D

## V18.072 — Mises à jour de scène et empreintes d’ombre

- Le journal des transformations conserve un historique borné par révision.
  Les consommateurs en retard utilisent un parcours complet de secours.
- Les mises à jour denses des deux hiérarchies de scène parcourent directement
  les nœuds dans l’ordre des enfants vers les parents.
- Un prototype CPU projette des volumes convexes sur un plan pour les lumières
  directionnelles et ponctuelles. Il reste expérimental et ne remplace pas
  encore les ombres affichées.
- Les tests et le microbenchmark CPU sont exécutables en CI. Les performances
  GPU et la qualité sur HD 620 restent à vérifier sur la machine cible.

| Module modifié | Révision |
| --- | --- |
| `object_scene_runtime` | 011 |
| `object_first_visibility` | 019 |
| `shadow_regions_v18` | 015 |

[Protocole et limites V18.072](v18/docs/cpu-scene-shadow-072.md)

## V18.071 — Coordination SSR et Z‑Escargot

En mode optique hybride, une surface déjà traitée par Z‑Escargot est exclue du SSR. Avec le MSAA, un pixel contenant un échantillon couvert exclu est également protégé. Les surfaces restantes peuvent utiliser le SSR selon leur rugosité. Le SSR dépend des informations présentes à l’écran. Les empreintes d’ombres projetées restent une piste de recherche indépendante.

## État des sources · WARP V18.072

Le visualiseur Windows x64 charge une scène indépendante dans le contrat neutre V18.
La scène de référence est **SCENE-18.001** (`civic-main`), issue de la scène
V17.653. Sa version évolue séparément de celle du moteur.

- [Publication WARP V18.062](https://github.com/glaby91/moteur3d/releases/tag/warp-v18-9ee13d82b723-621c886039c2c7e2d880ba209d56b99ecd95c0cd) · paquet Windows et mise à jour par modules
- [Archive WARP V18.049 complet avec la scène](https://github.com/glaby91/moteur3d/releases/download/warp-v18-98e043f2c06f-271be1e1a67ba88c2b1372e8cc3ed5ff40ccbbe2/CSE-WARP-Windows-x64.zip)
- [Paquet Windows V18.051, scène téléchargée au premier lancement](https://github.com/glaby91/moteur3d/actions/runs/52794563515/artifacts/18259508328) · artefact GitHub Actions, conservation limitée
- [Artefact Windows léger V18.049, scène téléchargée au premier lancement](https://github.com/glaby91/moteur3d/actions/runs/52731785860/artifacts/18234025261) · accès et durée de conservation des artefacts GitHub applicables
- [Guide du moteur V18](v18/README.md) · [Feuille de route et limites](v18/docs/roadmap.md)

Extraire toute l’archive dans un dossier accessible en écriture. Lancer
`LANCER_WARP.bat`. Le paquet complet contient `scene/`. Dans le paquet léger,
le lanceur télécharge et vérifie la scène au premier démarrage. Conserver les
DLL, `backends/`, `vulkan/`, `shaders/`, `materials/` et `audio/` avec
l’exécutable. `BUILD_INFO.json` identifie le commit et la branche.

### Changements des sources V18.070

- Transformations CPU par blocs avec voies réutilisées et parallélisme borné.
- Correspondance des triangles Vulkan conservée tant que leur disposition
  reste valide. Le profilage isole la construction du catalogue optique.
- Test mémoire CPU, DX11 et Vulkan dans **Matériel GPU**, avec export JSON.
- Comparaison GitHub avant/après en qualité moyenne, par backend et par option.
  Les mesures sur pilote logiciel ne valident pas les objectifs sur HD 620.
- [Protocole, limites et lancement local](v18/docs/cpu-pipeline-070.md).

| Module modifié | Révision |
| --- | --- |
| `function_profile` | 008 |
| `object_first_visibility` | 018 |
| `shadow_regions_v18` | 014 |
| `z_escargot` | 026 |
| `z_escargot_spirv` | 019 |
| `v18_viewer` | 028 |

### Changements des sources V18.069

- Audit de LT, DX11, Compute et CPU concernant le sol historique et les limites
  de géométrie. LT partage le maillage DX11 et respecte le sol fourni par V18.
- DX11 signale désormais un dépassement du budget de sol historique sans
  tronquer silencieusement la grille. Compute DX11 vérifie la taille des
  buffers structurés avant conversion en 32 bits.
- Les limites propres à Z Memory et aux structures GPU restent contrôlées.
  Les tests de politique de sol DX11 et de taille Compute sont exécutés en CI.

| Module modifié | Révision |
| --- | --- |
| `d3d11_mesh` | 007 |
| `d3d11_compute` | 007 |

### Changements des sources V18.068

- Vulkan respecte le sol fourni par les scènes V18. La grille de sol historique
  n’est plus générée par-dessus leur géométrie.
- Les limites de sommets restent contrôlées pour la géométrie réellement
  générée. En cas de dépassement, le message distingue les objets du sol historique.
- La modification des limites d’objets ne reconstruit plus une grille absente
  dans les scènes à sol fourni. Le test Vulkan couvre ces deux types de sol.

| Module modifié | Révision |
| --- | --- |
| `vulkan_mesh` | 005 |
| `vulkan_raster` | 027 |

### Changements des sources V18.067

- Correction des écritures de progression du benchmark et arrêt des processus
  de scénario après une exception.
- Suspension du rendu et de la physique de la vue principale pendant les
  benchmarks lancés depuis WARP. Le backend interactif libère ses ressources
  GPU avant le démarrage et reprend à la fin.
- Rattrapage physique jusqu’à 1 200 pas pour les images lentes.
- Les erreurs de délai indiquent l’étape de rendu. Le dépassement de la
  limite géométrique Vulkan reste à traiter dans le backend.
- [Protocole et correction du benchmark](v18/docs/motion-quality-066.md).

| Module modifié | Révision |
| --- | --- |
| `v18_viewer` | 027 |
| `benchmark_catalog_v18` | 008 |

### Changements des sources V18.066

- Scénario de benchmark des déplacements en qualité haute, moyenne et basse,
  avec puis sans physique. Trois parcours et trois backends par défaut.
- 60 secondes par cas, journaux par image, captures périodiques et comparaison
  des temps. La campagne dure 54 minutes hors chargements.
- Le scénario est disponible dans la fenêtre de benchmarks après mise à jour.
  [Protocole et lancement PowerShell](v18/docs/motion-quality-066.md).

| Module modifié | Révision |
| --- | --- |
| `v18_viewer` | 026 |
| `benchmark_catalog_v18` | 007 |

### Changements des sources V18.065

- Refit géométrique partagé et transferts d’ombres partiels pour DX11,
  LumaTrace et Vulkan.
- Profilage des mises à jour, attentes et présentations par API.
- Outils temporels LT3 partagés avec la préparation de visibilité LT2.5.
  Le contrat inclut les caches exacts bornés et les règles de validité par
  surface et par zone. Les régions de mouvement restent expérimentales.
  Aucun backend LT3 ni génération d’images n’est activé.
- [Détails des optimisations et protocole de validation](v18/docs/optimisations-et-lt3-064.md).
- [Outils temporels partagés V18.065](v18/docs/temporal-tools-065.md).

| Module modifié | Révision |
| --- | --- |
| `function_profile` | 007 |
| `d3d11_raster` | 049 |
| `vulkan_raster` | 026 |
| `object_first_visibility` | 017 |
| `shadow_regions_v18` | 013 |
| `lt2_async_prepare` | 003 |
| `lt3_temporal_tools_v18` | 002 |

### Changements des sources V18.063

- Validation réutilisable des objets LumaTrace en mouvement et calcul des
  bornes pendant le transfert des sommets.
- Mise à jour locale de l’atlas d’ombres lorsque sa disposition reste stable.
- Horodatages GPU asynchrones visibles dans le profilage lorsqu’ils sont
  disponibles. Les gains sur la HD 620 restent à mesurer.
- [Tests, limites et protocole de mesure](v18/docs/optimisations-lumatrace-063.md).

### Changements des sources V18.062

- Les mouvements de géométrie ordinaire, de maillages instanciés et de boîtes
  peuvent être envoyés ensemble après validation de leurs flux.
- Le chemin raster évite de reconstruire les métadonnées optiques propres
  à LumaTrace. Les révisions des modules concernés sont mises à jour.

### Changements des sources V18.051

- Z-Escargot 020 réserve une partie du budget aux faces extérieures des géodes
  présentes dans le champ réfléchi. Des places dans l’atlas sont également
  réservées à des faces de géodes déjà autorisées comme récepteurs.
- Sur DX11 en présentation native, le plafond commence à 120 000 triangles
  rembourrés. Il peut monter à 250 000 puis 400 000 si la demande et les mesures
  le permettent, ou descendre à 60 000 sous pression. Le plafond ne préalloue
  pas ces triangles. Sans horodatage GPU valide, il ne monte pas.
- Vulkan conserve son plafond de 120 000. Les diagnostics indiquent les faces
  de géode retenues et celles écartées. La validation visuelle et les temps
  sur Intel HD620 restent à mesurer.
- SSR expérimental séparé sur DX11 et LumaTrace. Un banc compare GEN10,
  GEN17 et la variante à faces préparées.
- [SSR et Genesys](v18/docs/optics-genesis-051.md).
- [Détails et protocole de test](v18/docs/z-escargot-geodes-051.md). Le dossier
  de livraison Windows attendu est `CSE-WARP-V18.051/`.

### Changements des sources V18.050

- Préparation partagée des lumières raster, avec invalidation par révision de
  lumière. Vulkan réutilise aussi les tableaux CPU de parité inchangés.
- Refit clairsemé du BVH physique. Les changements de topologie reconstruisent
  l’arbre. Les déplacements denses gardent un refit complet.
- **Étalonnage de l’image** commun aux backends, désactivé par défaut. Saturation,
  contraste et vignettage s’appliquent après rendu. En présentation native,
  cette option impose une lecture CPU et un nouvel envoi GPU.
- Variante DX11 expérimentale de rejet des lumières nulles, désactivée par
  défaut. Les gains GPU et la parité visuelle restent à mesurer sur le matériel cible.
- [Références techniques et décisions](v18/docs/README-techniques.md) réunissent
  Khronos, Rastertek, PCSX2, GDC, Richard’s Software, Microsoft, Jolt, O3DE et Bevy.
  [Examen détaillé de Bevy](v18/docs/bevy-review.md) et pistes pour WARP.
  Analyses [O3DE et Atom](v18/docs/o3de-review.md) et [Jolt Physics](v18/docs/jolt-review.md).
  Aucun code tiers n’est intégré.
- [Consigne générale de continuité](v17/docs/PROMPT_CONTINUITE_CSE_WARP.md)
  exige un dossier de livraison portant la version exacte, par exemple
  `CSE-WARP-V18.050/`. Le ZIP manuel contient ce dossier. Le ZIP du
  gestionnaire conserve sa structure interne.

Le [build Windows complet V18.051](https://github.com/glaby91/moteur3d/actions/runs/52794563515) a réussi, avec les tests configurés et les essais de lancement du Laboratoire. Le paquet est un artefact Actions, soumis à expiration. La dernière publication de version reste V18.049. Les performances et la qualité sur la HD620 restent à vérifier sur la machine cible.

### Fonctions et contrôles

- DX11 Raster, Vulkan, LumaTrace, Compute et CPU/GI sont sélectionnables selon le matériel.
- Le panneau **Modules** règle notamment Z-Escargot et Z-Reflect. Z-Reflect reste expérimental et désactivé par défaut.
- **Atmosphère** propose une brume de hauteur expérimentale, désactivée par défaut. Les ombres des lumières locales et la diffusion multiple restent à développer.
- **Physique** expose les articulations et les commandes de scène. La V18.049 ajoute les corps sphériques et les plans statiques avec gravité, frottement et rotation.
- Tous les outils sont accessibles depuis le panneau latéral, dont **Profilage**, **Laboratoire**, **Debug** et **Mises à jour**.

Les collisions des corps rigides restent discrètes. Le chargement progressif
des grandes scènes et les vérifications visuelles sur GPU physique restent à
faire. Voir la [feuille de route](v18/docs/roadmap.md) pour les limites détaillées.

### Laboratoire et mesures

Dans **Laboratoire**, cocher **Exécuter un scénario PowerShell en ligne**,
choisir la branche `codex/v18-backend-adaptation`, actualiser le catalogue
et sélectionner un scénario. Le catalogue et le script sont résolus sur le
même commit, puis le SHA-256 du script est vérifié avant lancement.

| Scénario | Usage |
| --- | --- |
| [Genesys GEN10 et GEN17](v18/docs/optics-genesis-051.md) | Compare GEN10, GEN17 et la variante à faces préparées sur les mêmes vues LumaTrace. |
| [Géodes et Z-Escargot](v18/docs/z-escargot-geodes-051.md) | Compare les géodes avec et sans sélection sur DX11, LumaTrace et Vulkan. Le script propose aussi la comparaison SSR sur DX11 et LumaTrace depuis PowerShell. |
| [Comparaison équilibrée 046](v18/docs/benchmark-paired-046.md) | Paires ABBA des options de rendu, avec marqueurs d’activation |
| [Comparaison rapide 045](v18/docs/optimisations-backends-045.md) | Options de rendu sur le même exécutable, surtout LumaTrace et Vulkan |
| [Comparaison ciblée 044](v18/docs/benchmark-targeted-ab-044.md) | DX11, Vulkan, LumaTrace, Compute et cycle de verrière ; comparaison entre deux exécutables si une référence est fournie |
| [Campagne longue 043](v18/docs/benchmark-long-5h-043.md) | Mesures prolongées du rendu, de la physique, du BVH et des échanges |

Les scénarios 051, 044 et 045 prévoient **12 minutes et 25 % de marge**, soit
**15 minutes au maximum**. Les essais principaux passent avant les essais
complémentaires. Une limite de temps conserve les résultats partiels et se
distingue d’un échec réel. Les CSV, JSON et journaux restent dans le dossier
de sortie. Les temps de worker incluent la lecture des pixels vers l’hôte.

#### Dernières révisions

| Version | Changements principaux |
| --- | --- |
| 18.045 | Réutilisation des matériaux raster, optimisations des shaders et comparaison ciblée des backends. |
| 18.046 | Tous les outils du visualiseur sont affichés dans le panneau latéral. |
| 18.047 | Réutilisation des entrées de caméra et d’éclairage inchangées. Suppression des ombres inutilisées par Compute. |
| 18.048 | Correction de la liaison de la direction solaire dans les modules de rendu. |
| 18.049 | Budget des campagnes corrigé, brume expérimentale, scripts de scène et physique des corps rigides. |
| 18.050 | Préparation raster partagée, refit physique localisé, étalonnage commun et comparaison 046. |

Révisions des modules modifiés en 18.050

| Module | Révision |
| --- | --- |
| `d3d11_raster_shader` | 019 |
| `raster_light_pack` | 001 |
| `d3d11_raster` | 040 |
| `vulkan_raster` | 024 |
| `z_escargot` | 019 |
| `image_grade_v18` | 001 |
| `render_request` | 009 |
| `physics_runtime_v18` | 004 |
| `backend_frame_v18` | 004 |
| `v18_viewer` | 021 |
| `benchmark_catalog_v18` | 003 |

Le [registre complet](engine/render_modules.json) reste la référence.
L’algorithme optique LumaTrace conserve sa révision. Les changements de préparation
communs sont décrits dans les modules concernés.

## Mises à jour

Le gestionnaire suit la branche fixée à la compilation et indiquée dans `BUILD_INFO.json`. Les
publications et archives sont vérifiées par commit et SHA-256. Une mise à jour
conserve la scène locale. Voir la [procédure de publication](v18/docs/update-publication.md)
et le [guide de compilation V18](v18/README.md#compilation-windows).

## Historique des révisions

Les sections suivantes conservent les notes et résultats des versions précédentes.

## Campagne PowerShell longue · 5 h

Le laboratoire propose une campagne en ligne pour mesurer les backends, la physique, le BVH et les échanges entre modules. Les résultats restent locaux. Voir [le protocole et les fichiers de sortie](v18/docs/benchmark-long-5h-043.md). Cette campagne ne nécessite pas de recompilation de WARP.

## Publication des mises à jour WARP

Le workflow Windows publie les archives de mise à jour après validation, avec un manifeste lié à la branche et au commit. Les artefacts Actions restent disponibles pour les téléchargements manuels. Le gestionnaire suit uniquement la branche de l'exécutable installé. Voir [la procédure de publication](v18/docs/update-publication.md).

## WARP V18.043 — coût des ombres pendant les mouvements

La campagne V18.042 a montré un premier déplacement coûteux, surtout dans les contours d’ombre. La carte initiale conserve maintenant les classements de profondeur et les projections des objets fins pour les mises à jour suivantes. Lorsque les ombres sont coupées, le moteur fournit une carte neutre sans tracer les rayons de la scène.

Le profilage sépare l’ajustement, les rayons proches et globaux, le classement, les contours fins, l’assemblage de l’atlas et ses rayons. Le transfert de pixels DX11/LumaTrace évite une copie intermédiaire dans le cas des pixels déjà empaquetés. La conversion opaque DX11 utilise SSE2 lorsqu’il est disponible.

Les gains sur la machine cible restent à mesurer. La campagne **Échanges V18.042** reste utilisable pour comparer les mêmes poses. Voir [les mesures d’ombres](v18/docs/shadow-performance-043.md).

Modules révisés `function_profile` 005, `shadow_regions_v18` 008 et `d3d11_raster` 035.


## WARP V18.042 — campagne des échanges

Le laboratoire propose un scénario en ligne pour comparer DX11, Vulkan et
LumaTrace en rendu fixe et pendant le mouvement de la verrière. Il exporte les
temps des fonctions et des échanges, les compteurs de copies et les mesures de
physique et de BVH. Le scénario vise 18 minutes au maximum par défaut.
Voir [la campagne](v18/docs/benchmark-handoffs-042.md) pour les limites de mesure.

La révision corrige aussi la direction utilisée lors du calcul des échantillons
d’ombre du module CPU. Modules concernés `cpu_shading` 007, `shadow_regions_v18` 007 et
`v18_viewer` 017.


## WARP V18.041 — organisation des échanges entre modules

La capture scène → rendu ne recopie plus systématiquement toutes les pièces déjà modifiées depuis le chargement. Le worker confirme la dernière révision appliquée. Les images en attente peuvent être remplacées tout en conservant les changements nécessaires. Une base complète reste disponible si les révisions sont incompatibles.

L’hôte des backends tient compte des changements de points de mise au point des ombres. Le parcours de repli évite aussi de construire une liste temporaire de tous les indices. Le thread physique attend une commande lorsqu’aucune articulation ne bouge et reprend à partir de l’heure de démarrage du mouvement. Les demandes synchrones attendent une place dans la file de rendu.

L’onglet **Échanges** de **Profilage** détaille les temps de passage entre modules et le coût des pas physiques. Le laboratoire exporte ces mesures dans `pipeline_handoffs` avec les compteurs de copies. Les durées CPU, les attentes et les horodatages GPU sont interprétés séparément. La [description des responsabilités et des mesures](v18/docs/pipeline-handoffs.md) précise les limites.

Le [modèle de suivi des révisions](v18/tests/pipeline_handoffs_simulation.py) a réussi 100 scénarios déterministes. Il a capturé 663 312 éléments contre 3 925 736 avec la base fixe dans ce modèle. Ce résultat porte sur des copies simulées. Les gains de temps sur WARP restent à mesurer.

Modules révisés `object_scene_runtime` 007 et `v18_viewer` 016. Nouveau module `pipeline_handoffs_v18` 001. Aucune compilation de WARP ni exécution GPU pour cette révision.

## WARP V18.040 — déplacement de la verrière et mesures

Les images de la verrière restent calculées à chaque pas de physique. Le relevé précédent montrait des reconstructions DX11 et Vulkan coûteuses après un déplacement, ainsi que des coûts d’ombres ponctuellement élevés. Cette révision prépare quatre corrections.

1. DX11 met à jour les triangles opaques et transparents modifiés quand leur disposition reste valide. Les identifiants optiques sont conservés et les bornes de visibilité sont élargies de façon conservatrice.
2. Vulkan regroupe les plages de sommets modifiées dans un transfert. Les ressources partagées sont protégées par le retrait des images en vol. Le chemin complet reste disponible si une plage ne peut pas être mise à jour.
3. Les contours d’ombre réutilisent les projections des boîtes inchangées. DX11 réutilise la texture d’atlas et Vulkan regroupe les transferts des images d’ombre. La visibilité des échantillons reste vérifiée avec la profondeur courante.
4. Le laboratoire enregistre l’étape active avant son exécution pour identifier un arrêt. Une campagne interrompue ne force plus la barre à 100 %.

La passe générale évite aussi les poses identiques et accélère les translations en conservant les normales. Les feuilles BVH consécutives ne sont visitées qu’une fois. LT regroupe les transferts de sommets et marque les ancêtres TLAS déjà visités. La physique indexe les corps et les articulations et ne parcourt que les corps dynamiques et les moteurs actifs pour leur intégration. Le laboratoire trie une seule fois les échantillons de statistiques.

La comparaison à une référence de même scène et de même matériel affiche le gain par fonction instrumentée, avec un objectif de 5 %. Les mesures manquantes sont signalées. Les gains sont à confirmer sur le matériel cible.

Modules révisés `d3d11_raster` 034, `vulkan_raster` 019, `vulkan_mesh` 004, `shadow_regions_v18` 006, `object_first_visibility` 010, `lumatrace2` 025, `lumatrace_ray_instances` 002, `lumatrace_gpu_compute` 022, `physics_runtime_v18` 002 et `v18_viewer` 015. Le module partagé `raster_object_updates_v18` 001 valide les plages avant toute écriture. Des tests ciblés couvrent les correspondances, les projections, la physique et la comparaison.

Aucune compilation ni mesure GPU réelle n’a été effectuée pour cette révision. Le gain et la fluidité de la verrière restent à mesurer sur Windows avec le laboratoire.

## WARP V18.039 — catalogue du laboratoire

Le laboratoire propose les scénarios PowerShell d’une branche GitHub sous forme de liste. Chaque entrée affiche sa description et peut être désactivée. Le catalogue et le script sont résolus sur le même commit. Le script est vérifié par SHA-256 avant la confirmation d’exécution. Une branche ou un scénario inaccessible bloque son lancement. La saisie manuelle reste disponible.

Le titre de la fenêtre affiche la version indépendante de la scène, par exemple SCENE-18.001. La révision source V17.653 reste utilisée pour la compatibilité des données.

Le [format du catalogue](v18/docs/benchmark-catalog.md) décrit les entrées et leur vérification.

Modules modifiés `v18_viewer` 014 et `benchmark_catalog_v18` 001. La compilation et le test Windows restent à effectuer.


## WARP V18.038 — correction du registre de compilation

Le registre commun ne référence plus `backend_module.cpp`. CMake le compile déjà séparément pour chaque backend avec son identifiant et ses définitions. La compilation ciblée inclut le test des rangs d’ombre.

Module révisé `shadow_regions_v18` 005.

## WARP V18.037 — correction de compilation Windows

La première compilation de V18.036 a signalé une variable de direction d’ombre hors portée et une chaîne HLSL trop longue pour MSVC. La direction est désormais disponible pendant la construction de l’atlas. Le shader LT est assemblé à partir de deux chaînes séparées. Les octets HLSL restent identiques. Les optimisations et la simulation V18.036 restent inchangées.

Modules révisés `lumatrace_gpu_compute` 021 et `shadow_regions_v18` 004.

## WARP V18.036 — mises à jour locales de la verrière et de LT

Cette révision vise à réduire le travail répété pendant les mouvements physiques. Le budget recherché reste de 33,3 ms par image pour 30 FPS, avec une cible de 25 ms pour 40 FPS.

- Le catalogue des surfaces planes LT25 est conservé si aucun triangle déplacé n’appartient à une surface cartographiée. Les preuves de visibilité sont invalidées et les atlas sont recalculés. Si une surface cartographiée bouge, le catalogue est reconstruit.
- Le BVH LT garde la révision de chaque nœud modifié. Les plages voisines sont regroupées avant transfert au GPU. Un transfert complet reste utilisé si la sélection est invalide, dépasse 25 % des nœuds ou demande plus de 64 plages. Les révisions tiennent compte des images sautées.
- La carte d’ombre est mise à jour sur place lorsque sa propriété est unique. Si une autre propriété partagée existe, une copie conserve l’ancienne carte. Les appels de rendu empruntent la carte pendant leur exécution.
- Les rayons d’ombre sont retracés sur des intervalles de pixels projetés, élargis et fusionnés par ligne. Les contours conservent leurs marges de sécurité. Les projections des boîtes fines sont réutilisées si leurs bornes et la projection restent identiques. Leur visibilité est vérifiée avec les profondeurs actuelles. La sélection des contours conserve la priorité des boîtes fines lorsque l’atlas est plein.

Les mesures facultatives « Catalogue surfaces LT » et « Transfert BVH LT » distinguent ces deux étapes dans le profil par fonction. Les temps de transfert indiquent la durée CPU de soumission des commandes.

La [simulation reproductible](v18/tests/partial_updates_simulation.py) et son [rapport](v18/tests/results/partial-updates-v18.036.json) comparent les mises à jour à des références Python indépendantes. Sur les rectangles synthétiques du rapport, les intervalles nécessitent 407 280 pixels contre 792 320 pour les tuiles précédentes, soit 48,6 % de moins. Le modèle illustratif part des 48,2 ms LT simulées précédemment à 540p et donne 38,85 ms si tous les gains supposés s’additionnent, ou 43,53 ms si la moitié se trouve sur le chemin critique. Les budgets par étape et taux de réutilisation sont des hypothèses consignées dans le rapport. Ils ne constituent pas une mesure de WARP. Le seuil de 33,3 ms reste à vérifier sur la machine cible.

Modules révisés `function_profile` 004, `lumatrace_cpu` 007, `lumatrace_gpu_compute` 020, `lumatrace2` 024, `object_first_visibility` 009 et `shadow_regions_v18` 003. Aucune compilation de WARP ni exécution GPU pour cette révision.

## WARP V18.035 — parcours LT instancié et éclairage local

Le parcours des rayons LumaTrace peut partager un BVH de maillage (BLAS) entre les instances. Un BVH d’instances (TLAS) est mis à jour lors des transformations. Les triangles non instanciés restent dans un BVH mondial élagué. Les rayons sont transformés sans normaliser leur direction locale pour conserver les distances. Le flux mondial demeure disponible pour les autres passes, les ombres et Z-Escargot.

Après un déplacement, l’éclairage direct peut être recalculé par groupes de 256 triangles. Les bornes des objets déplacés et les rayons d’influence des lumières déterminent les groupes concernés. Pour les sondes d’éclairage indirect, la sélection des rayons est disponible de nuit. En présence du soleil, si les paramètres changent, si les données sont incertaines ou si la sélection devient dense, le calcul complet est conservé. Le seuil de 75 % est un choix initial à profiler sur le matériel.

Les comparaisons peuvent désactiver le parcours instancié avec `CSE_WARP_LT_RAY_INSTANCING=0` et les mises à jour locales avec `CSE_WARP_LT_SPARSE_LIGHT_UPDATES=0`. La désactivation de l’instanciation désactive aussi ces mises à jour. `CSE_WARP_LT_INSTANCING=0` conserve le repli du dessin instancié V18.034.

Une [simulation Python reproductible](v18/tests/lt_instance_simulation.py) compare le parcours instancié au BVH mondial et à la recherche exhaustive. Le [rapport](v18/tests/results/lt-instance-simulation-v18.035.json) couvre 1 000 rayons, 36 instances, une transformation avec échelles non uniformes et négatives, ainsi que l’invalidation de l’éclairage. Après déplacement, le modèle teste 1 235 triangles contre 2 949 pour le BVH mondial. Les deux parcours concordent avec la référence exhaustive. Ce modèle utilise des BVH binaires équilibrés et des calculs Python sur CPU. Les temps du rapport ne prédisent pas ceux du GPU ou de WARP. Le moteur conserve aussi son BVH mondial pour les autres usages.

Modules modifiés `d3d11_raster` 033, `lumatrace_cpu` 006, `lumatrace_gpu_compute` 019 et `lumatrace2` 023. Nouveaux modules `lumatrace_ray_instances` 001 et `lumatrace_light_updates` 001. Aucune compilation de WARP ni exécution GPU n’a été effectuée pour cette révision.

## WARP V18.034 — instanciation LumaTrace

Le dessin opaque LT, y compris les passes de réflexion raster, partage les maillages des objets répétés et des objets uniques promus lors de leur premier déplacement. Les identifiants de triangles restent associés à chaque instance. Les transformations seules mettent à jour les plages concernées du flux mondial, les tampons d’instances et les bornes du BVH. Les surfaces transparentes conservent leur tri. Une modification de topologie, de matériaux ou des identifiants optiques peut déclencher une reconstruction complète.

Le BVH de rayons et le flux de triangles restent en coordonnées monde. L’instanciation du parcours des rayons à deux niveaux reste à réaliser. `CSE_WARP_LT_INSTANCING=0` rétablit le chemin précédent pour les comparaisons.

Modules modifiés `d3d11_raster` 032, `d3d11_raster_shader` 016, `lumatrace_cpu` 005, `lumatrace_gpu_compute` 018, `z_escargot` 018 et `object_first_visibility` 008. Les performances GPU restent à mesurer.


## WARP V18.033 — mises à jour des objets mobiles

Le coût de préparation des transformations augmentait avec le nombre d’objets statiques. Le runtime conserve les indices des pièces modifiées. Le rendu copie une base de scène au chargement, puis transmet les pièces modifiées depuis cette base. Le backend compare leurs transformations et évite le parcours des objets statiques. Les boîtes analytiques sont retrouvées par index. Pour les ombres, seules les premières et dernières limites de chaque objet en attente sont conservées.

Objectif de performance avec physique active, 30 à 40 images/s, soit 33,3 à 25 ms par image. Les mesures sur DX11, Vulkan et LumaTrace restent nécessaires. Le calcul des ombres et la transformation des triangles des objets mobiles restent des coûts à surveiller. Les indices cumulés peuvent couvrir tous les objets ayant bougé depuis le chargement.

Modules modifiés `object_scene_runtime` 006, `render_request` 007, `object_first_visibility` 007 et `v18_viewer` 013.


## WARP V18.032 — cadence physique et présentation

La physique avance selon une horloge monotone indépendante du rendu. La cadence d’intégration est ajustée à partir de la fréquence de présentation mesurée, entre 35 et 200 Hz. Les positions modifiées restent dans la mémoire de la scène physique. Le rendu récupère une copie cohérente des seules articulations modifiées quand il est prêt. Une seule image interactive est en cours de préparation ou de rendu à la fois, et les changements en attente sont regroupés par pièce. Si le rendu prend du retard, il affiche le dernier état disponible et le statut indique les pas non affichés. Aucun pas physique n’attend la présentation. Le temps simulé rattrape le temps écoulé par des pas bornés.

Modules modifiés `object_scene_runtime` 005 et `v18_viewer` 012. En dessous de 35 images/s, la physique reste à au moins 35 Hz. La cadence de présentation réelle dépend du matériel.

## WARP V18.031 — audit des limites et mises à jour locales

Les entrées physiques non finies sont rejetées, les déplacements du contrôleur sont bornés et les transformations des instances sont contrôlées avant leur application. Le refit BVH vérifie ses plages. Les boîtes analytiques déplacées sont mises à jour en un seul parcours. La validation du contrat de rendu couvre aussi les axes de caméra et les paramètres météo.

Les limites et les coûts restant à mesurer sont détaillés dans le [registre d’audit V18](v18/docs/audit-limits.md). La compilation ciblée exécute les tests de physique, de refit, de météo et de diagnostics du laboratoire.

## WARP V18.030 — contrôle du laboratoire

Les mesures pouvaient masquer un repli de backend ou rester bloquées dans un rendu synchrone. Les comparaisons d’images et la séparation des coûts de la verrière étaient également incomplètes.

- Le banc vérifie l’identifiant sélectionné et celui déclaré par le chemin exécuté. Une exécution non confirmée ou un repli est signalé en échec. L’identité de l’adaptateur matériel reste indicative.
- Un délai par image surveille le processus de rendu. En cas de dépassement, `benchmark.timeout.json` conserve le test et la dernière étape instrumentée. Le rapport partiel et le plan restent disponibles. Le délai par défaut est de 300 s, réglable dans le laboratoire. Zéro le désactive. Les scénarios disposent de `scenario.timeout.json`.
- Une image PNG locale par test peut être conservée. Le dossier `images` d’une campagne précédente peut servir de référence. Les écarts RGB sont rapportés sans seuil de réussite automatique. Les images ne sont pas envoyées sur GitHub.
- Les coûts des transformations, du refit BVH, de la visibilité et du catalogue optique sont séparés. Le profil de verrière exporte aussi les étapes d’ombre et les temps GPU disponibles. Les mesures GPU absentes restent vides.

Les empreintes incluent les enregistrements des ressources vérifiées au chargement. Les anciens rapports sans empreinte de ressources sont signalés comme non vérifiés. Les options `--benchmark-save-images`, `--benchmark-image-reference` et `--benchmark-frame-timeout-seconds` sont disponibles en ligne de commande.

Modules concernés `function_profile` 003, `object_first_visibility` 005, `backend_progress_v18` 001 et `v18_viewer` 010. Un test de diagnostics est ajouté aux sources. Aucune compilation ou campagne matérielle n’a été lancée.

## WARP V18.029 — journal du laboratoire

Le laboratoire enregistre le plan complet avant le premier rendu dans `benchmark.plan.json`. Chaque combinaison backend, caméra et variante possède un état. Les événements horodatés sont écrits dans `benchmark.events.jsonl` et affichés dans le journal de la fenêtre. Un échec indique la phase, l’erreur et les diagnostics du backend. Une annulation identifie les cas non exécutés. Après un arrêt brutal, les états `running` et `pending` permettent de repérer les tests interrompus ou jamais lancés.

Les rapports de scénarios indiquent aussi les étapes restantes. Le scénario PowerShell de la verrière conserve les sorties standard et d’erreur dans chaque dossier de scénario.

La révision `v18_viewer` passe à 009. Aucune campagne ni compilation n’a été lancée pour cette modification.

## WARP V18.028 — contours d’ombres adaptatifs

La reconstruction des contours parcourait encore toute la carte après chaque mouvement. Le module `shadow_regions_v18` 002 conserve les rangs issus de la profondeur et recalcule les tuiles affectées avec une marge de voisinage. Une modification étendue ou un cache absent déclenche le parcours complet. Les rangs des boîtes fines sont reconstruits depuis la scène à chaque passage.

Sur 50 scénarios synthétiques Python, la médiane de calcul des rangs et de sélection passe de 22,20 ms à 3,03 ms avec les régions adaptatives. Ces chiffres ne mesurent ni le rendu natif ni les rayons GPU. Un contrôle séparé de l’algorithme de tuiles sur 150 cas synthétiques a retrouvé les rangs du parcours intégral.

Un test natif de comparaison est ajouté aux sources. Aucune compilation ni mesure matérielle n’a été lancée. Les ombres dynamiques restent générées sur CPU.

## WARP V18.027 — ombres et objets mobiles

La campagne de mesure a montré que les déplacements de la verrière peuvent entraîner plusieurs secondes de préparation des ombres et de la géométrie, alors que le calcul physique lui-même reste court. Les contours d’ombres étaient reconstruits intégralement après chaque mise à jour locale. La révision réduit ce travail et permet aux maillages opaques mobiles compatibles d’utiliser les instances GPU existantes.

| Module | Révision | Changement |
|---|---|---|
| `object_first_visibility` | 004 | Promotion des maillages opaques uniques en instances lors du premier déplacement. Les déplacements suivants peuvent mettre à jour les transformations GPU. |
| `shadow_regions_v18` | 001 | Mise à jour des profondeurs par régions projetées, parallélisation des régions suffisamment grandes et réutilisation des échantillons de contour hors des zones affectées. |
| `function_profile` | 002 | Mesures séparées pour la copie, la profondeur et les contours de la carte d’ombre. |

Les chemins DX11 et Vulkan conservent leurs mécanismes d’instances existants lorsqu’ils sont compatibles. Le BVH conserve son refit local. Le premier déplacement peut encore provoquer une préparation GPU et les triangles en espace monde restent nécessaires aux requêtes CPU. Les chemins optiques ou transparents gardent leur traitement existant.

La génération des ombres dynamiques reste effectuée sur CPU dans cette révision. Un passage d’ombres dynamiques entièrement GPU reste à développer et à valider pour chaque backend. Aucune compilation ni mesure matérielle n’a été lancée pour V18.027. Une nouvelle campagne sur la verrière est nécessaire pour quantifier le gain.

## CSE WARP — moteur 3D V17

## GENESIS 008 / WARP V17.039 — état candidat
- Interface 013, gestion des profils 001, cache DXBC 001, laboratoire GENESIS 008. [Index des modules](v17/tools/MODULE_INDEX_GENESIS008.json).
- Sous Windows, LumaTrace démarre par défaut. Chaque backend charge son profil dédié (DX11 Compute/Raster → dx11, Vulkan → vulkan, LT → lt, CPU → master). Les profils sont isolés dans `scene-profiles/<profil>/scene.json`; mise à jour des archives indépendantes depuis moteur3d-scene, SHA-256 vérifié, repli sur MASTER locale si aucun profil utilisable. NRU ne reçoit jamais MASTER en secours et nécessite son dictionnaire spécifique compatible.
- V17.651 publiée comme canal bêta indépendant : [validation native et publication](https://github.com/glaby91/moteur3d-scene/actions/runs/50106427862). MASTER conserve la géométrie V17.650; le profil LT ajoute 33 001 triangles (borne de comptage du générateur : 1 574 365 → 1 607 366). La qualité de lumière et les FPS restent à mesurer.
- Cache DXBC : source complète, macros, options, compilateur et intégrité vérifiés. Les entrées invalides sont recompilées. Les pipelines Vulkan SPIR-V restent compilés à la construction. Le journal mesure le premier affichage effectif; pas de promesse de 15 s avant essai matériel.
- Laboratoire GENESIS : 2250 combinaisons couverture/ordonnancement, validation CPU/GPU des comptes de pixels. Ce n'est pas encore un rasteriseur de profondeur ni une intégration aux chemins d'éclairage LT2.5/ZE2. Ne pas activer un candidat de couverture comme remplacement de visibilité sans validation native d'images.
- A/B avant/après : `BENCH_GENESIS008_AB.bat` utilise deux exécutables distincts et la même scène V17.650, huit phases jour/nuit en positions statiques et mouvement. Le benchmark est séparé du changement de maillage V17.651.

| Commande / variable | Fonction |
|---|---|
| `moteur3d_v17.exe` | Lancement automatique par backend |
| `--scene-set <dossier> --profile auto\|master\|dx11\|vulkan\|lt` | Sélection du jeu de profils, puis changement de backend autorisé |
| `moteur3d_v17.exe <scene.json>` | Scène explicite (benchmark/édition), sans routage automatique |
| `CSE_WARP_SCENE_OFFLINE=1` | Désactive la recherche réseau; profil local puis MASTER |
| `M3D_V17_LT_STARTUP_PROFILE=1` | Trace shader et phases de démarrage |
| `M3D_V17_DISABLE_SHADER_BYTECODE_CACHE=1` | Désactive caches mémoire et disque |
| `M3D_V17_DISABLE_SHADER_DISK_CACHE=1` | Désactive uniquement le cache disque |
| `M3D_V17_SHADER_CACHE_DIR=<dossier>` | Répertoire de cache dédié pour essais/précompilation |
| `CSE_WARP_ADVANCED_UI=1` | Réglages avancés visibles |
| `CSE_WARP_START_NRU=1` | Mode historique NRU explicite, dictionnaire et empreintes requis |
| `CSE_WARP_NRU_DIR=<dossier>` | Dictionnaire NRU explicite, compatible avec la scène donneuse |
| `BENCH_GENESIS008_SWEEP.bat` | Balayage matériel des 2250 configurations |
| `bench.exe --warp --sweep` | Couverture sur adaptateur logiciel WARP, pas FPS matériels |
| `BENCH_GENESIS008_AB.bat -Reference <exe> -Candidate <exe> -Scene <scene.json> -Height 1080 -Rounds 2` | A/B natif, compteurs statiques et mouvement |
 
Les options historiques détaillées ci-dessous restent documentées avec leurs révisions d'origine. Le benchmark LT2.5.028 conserve sa référence V17.038 : ne pas confondre avec GENESIS V17.039. [Compilation et validation](https://github.com/glaby91/moteur3d/actions/runs/50107735137).


## LumaTrace — LT2.5.028 / Z-FLOW R027 — 17 décembre 2026

**Branche expérimentale `feature/lt25-temporal-core-001` : V17.038, scène V17.650.** [Registre complet des travaux LT](docs/research/LUMATRACE_WORK_INDEX.md) · [Modules et révisions](engine/render_modules.json) · [Index de la campagne](v17/tools/MODULE_INDEX_028.json) · [CI Windows](https://github.com/glaby91/moteur3d/actions/runs/49934132910).

La spécialisation du pixel shader LumaTrace réduit les instructions DXBC statiques de 4 796 à 1 995 et les temporaires de 31 à 23. Le gain FPS n'est pas encore mesuré. Les résultats Z-FLOW 025/026 démontrent un gain sur les chemins optiques isolés, pas sur le moteur complet. Les vingt pistes R028 restent des travaux de recherche. Le benchmark unique `BENCH_LT25_028.bat` compare le témoin 88 au candidat 4184 à qualité identique, après le contrôle CI des 48 paires d'images. Publication du package en attente de la validation complète. Master non modifié.

## ZE2 Spirale et NoRender Ultimate 012 — 14 décembre 2026

**[Télécharger le paquet Windows x64 n° 19](https://github.com/glaby91/moteur3d/actions/runs/49415777001/artifacts/16821096592)** · [Compilation et tests](https://github.com/glaby91/moteur3d/actions/runs/49415777001) · [Sources du paquet](https://github.com/glaby91/moteur3d/commit/8344abd955f4db60c8a85427f5c3d96fb637c556)

Version expérimentale de la branche `feature/z-escargot2-spiral-cluster-001`, moteur V17.037 et scène V17.650. Extraire le ZIP entier dans un nouveau dossier et ouvrir le lanceur voulu.

| Lanceur | Usage |
|---|---|
| `LANCER_ZE2_SPIRALE.bat` | LumaTrace DX11, sondes en spirale et sélection stabilisée des facettes |
| `LANCER_ZE2_SPIRALE_TEMOIN.bat` | Même scène et mêmes exécutables avec la sélection du paquet 16 |
| `LANCER_WARP.bat` | ZE2 de référence pour comparaison |
| `LANCER_ZE2_GPU.bat` | Essai de mutualisation de l’éclairage |
| `LANCER_NRU_texture.bat` | NoRender Ultimate 012 sur CPU avec textures |
| `LANCER_NRU_flat.bat` et `LANCER_NRU_color.bat` | Rendu simplifié et mode couleur |
| `BENCH_ZE2_1080P.bat` | Comparaison de jour et de nuit en 1080p |

### Résultats et limites

- **NoRender** retrouve son dictionnaire complet dans `benchmark-civic/nru012/`. Le test Windows a produit une image puis une vue déplacée pour chacun des trois modes. Les images initiales de `texture` et `color` sont identiques sur cette vue.
- **Géode** — [Stabilité des reflets et résultats sur 150 images](docs/research/ZE2_TEMPORAL.md). Sur les trois trajets, les 48 panneaux suivis restent présents. Les retours à la même pose sont plus stables. En gros plan, les reflets peuvent perdre en finesse et les variations modérées augmentent sur les plus grands déplacements testés.
- **Piscine** — Les captures de référence de jour et de nuit sont identiques entre les paquets 16 et 19 en mode Spirale. Les contrôles Windows ont utilisé un rendu logiciel.

[Protocole de stabilité](docs/research/ZE2_STABILITY.md) · [Résultats sur 1 024 poses](docs/research/ZE2_STABILITY_1024.csv) · [Sondes en spirale](docs/research/ZE2_SPIRAL_HITS.md) · [Éclairage mutualisé](docs/research/ZE2_GPU_LIGHT.md)

## Intégration CPU PBR + GI unifié — 12 décembre 2026

La branche `codex/cpu-pbr-gi-unified-build-20261211` (source `80a06a5`, [Build Windows 59 réussi](https://github.com/glaby91/moteur3d/actions/runs/48677026917)) est réunie avec le profil LT2 G2 + masque 7. Les anciens profils CPU restent des alias du même intégrateur. Fresnel, Snell, Beer-Lambert, réflexion totale interne et contrôles d'échantillons/rebonds sont décrits dans [CPU PBR + GI](v17/docs/CPU_PBR_GI_UNIFIED.md). Le Compute DX11 possède trois profils GI ; Vulkan refuse explicitement les maillages dépassant sa limite. Les optimisations LT2 Async et Geometry sont préservées.

Révisions : CPU Shading 005, CPU Renderer 002, CPU Intersection 002, Scene Runtime 005, DX11 Compute 004, Vulkan Mesh 003, Vulkan Raster 015, Native Backend Modules 002, UI 005, Native Benchmark 004. LT2 017 : adaptation de l'interface scenecompat uniquement ; algorithmes et profil LT2.016 inchangés. Le moteur reste V17.037. Les révisions des modules non modifiés restent identiques. La CI combinée et la validation visuelle ne sont pas encore certifiées.


## LT2 — profil géométrique retenu (12 décembre 2026)

Décision de promotion : Async Prepare 002 actif par défaut, Geometry 001 G2 et Experimental 004 masque 7 (Fine + Tight + Hierarchy), Shader 002 désactivé. Pré-passe de profondeur maintenue. Les essais Batch, Cache et Depth OFF restent des options de laboratoire, jamais activées par défaut. Aucun changement de scène ni intégration FSR2.

| Confirmation HD620 / scène V17.649 / MSAA 8x | G2 | Masque 7 | Gain FPS |
|---|---:|---:|---:|
| 1280 × 720 | 22,049 | 22,506 | +2,07 % |
| 1920 × 1080 | 13,643 | 13,978 | +2,45 % |

Source : LT2-Experimental-004-20261211-233526.zip, 84 phases, aucune erreur déclarée, build 72 ([commit mesuré](https://github.com/glaby91/moteur3d/commit/a146e40ecffd930f2f615465e2e3f87e84304a29)). En 720p, 1 % low 10,685 → 10,375 FPS : léger recul. Parité visuelle non certifiée ; vérifier eau, miroirs et transparences. Tests CPU 1250 cas et compilation Windows du build 72 réussis. Les autres plateformes ne sont pas benchmarkées pour ce profil.

Retour G2 : `CSE_WARP_LT2_EXPERIMENT_004=0` ; retour Geometry 001 G0 : ajouter `CSE_WARP_LT2_GEOMETRY_001=0`. La comparaison explicite des masques est conservée sur la branche expérimentale. Le profil de production ne prétend pas à une validation visuelle exhaustive.



**Intégration master : V17.037 · source Beta 56 + Modular 003 · scène indépendante V17.644.**
CSE WARP V17 réunit l’interface d’exploration, plusieurs backends de rendu, le noyau moteur partagé avec V16, les outils de benchmark et un mécanisme de mise à jour de scène. La V17 reste une version expérimentale : les performances et la présentation native doivent être mesurées sur le GPU visé.

> La branche principale du moteur est `master`. [État des branches](BRANCH_STATUS.md) · [Validation L01/L02 V17.029](v17/docs/L01_SOLAR_PCF_V17029.md) · [Build V17.031 validée](https://github.com/glaby91/moteur3d/actions/runs/46068889675).

**Accès rapide :** [Démarrage et profil](#v17031--profil-de-démarrage-et-philosophie-warp) · [Créer une scène](#construire-une-scène-v16v17--guide-du-créateur) · [Backends](#backends-disponibles) · [Télécharger les quatre versions](#distributions-v17031--quatre-plateformes) · [Compiler Windows/Linux/macOS/Android](#compiler) · [Éditeur de scène](#éditeur-de-scène-v17) · [Linux/Vulkan](#linux-natif--vulkan-x86_64) · [macOS/Vulkan](#macos-natif--arm64-moltenvk) · [Benchmarks](#benchmarks-en-ligne-de-commande) · [Audit historique](#audit-historique-et-registre-des-optimisations--26-novembre-2026)

## Dernier bilan d’audit et CI — 7 décembre 2026

Le [PR #111](https://github.com/glaby91/moteur3d/pull/111) a intégré les correctifs d’audit dans `master` au commit `c7424f0`. Le contrôle du paquet Windows a ensuite été aligné sur l’identifiant Z-Escargot 008C dans le commit `5e10a50`.

- Z Reflect est désactivé par défaut ; le diagnostic s’active explicitement avec `M3D_V17_ZREFLECT=1`.
- La plage d’indice de réfraction est harmonisée entre chargement et ombrage (1 à 3). Les rotations des objets et de leurs luminaires attachés partagent la même normalisation.
- La télémétrie reconnaît Z-Escargot 008C, y compris le module Vulkan SPIR-V.
- Sur Android, l’acquisition de l’image de présentation est différée après le rendu coûteux. Si l’activité est mise en pause, la frame est abandonnée avant d’acquérir une image WSI ; deux cycles pause/reprise ont réussi sur l’émulateur sans crash natif.
- Les contrôles CI périmés ont été corrigés, dont le contrôle Vulkan qui attendait encore 008B.

| Validation | Résultat | Run |
|---|---|---|
| Windows V17/V16 | Régressions complètes, 55 rendus WARP et suite CTest réussis. Les dix passes de scène sont conservées par les contrôles automatiques ; ce résultat n’est pas une validation artistique ou une mesure sur GPU physique. | [Run 826](https://github.com/glaby91/moteur3d/actions/runs/47785098690) · [Build V17](https://github.com/glaby91/moteur3d/actions/runs/47785098665) |
| Windows Vulkan natif | Paquet construit ; contrôle d’interface 008C et parcours caméra réussis après correction du guard. [Télécharger le ZIP](https://github.com/glaby91/moteur3d/actions/runs/47796126436/artifacts/16047324644) | [Run 28](https://github.com/glaby91/moteur3d/actions/runs/47796126436) |
| Linux Vulkan x86_64 | Build et tests réussis sur le runner logiciel. | [Build 62](https://github.com/glaby91/moteur3d/actions/runs/47795237410) |
| macOS ARM64 / MoltenVK | Build et tests de rendu/scène réussis. | [Build 62](https://github.com/glaby91/moteur3d/actions/runs/47795237455) |
| Android | APK x86_64 et ARM64 réussis après la relance de l’APK x86_64 (premier essai limité par Maven HTTP 429). La QA émulateur (deux reprises) et la comparaison d’images ont réussi sur le commit du PR. [APK x86_64](https://github.com/glaby91/moteur3d/actions/runs/47795237940/artifacts/16049246281) · [APK ARM64](https://github.com/glaby91/moteur3d/actions/runs/47795237940/artifacts/16049540599) | [Build 35](https://github.com/glaby91/moteur3d/actions/runs/47795237940) · [QA émulateur du PR](https://github.com/glaby91/moteur3d/actions/runs/47785098646) |
| Parcours piscine Z-Escargot 008C | Deux tours, quatre quadrants ; succès. | [Run 23](https://github.com/glaby91/moteur3d/actions/runs/47785098688) |

Les artefacts Actions liés à ces builds sont temporaires et soumis à la rétention GitHub. Les tests Android utilisent Vulkan logiciel/SwiftShader ; Linux utilise Lavapipe et Windows WARP. Aucun résultat de cette campagne ne garantit les FPS ni la parité visuelle sur un GPU physique. Les builds macOS utilisent MoltenVK.


## Bilan CI historique — Beta 56 + Modular 003 (3 décembre 2026)

Le moteur validé est **CSE WARP V17.037**, source **Beta 56** avec les optimisations **Modular 003**. La scène est versionnée indépendamment : **V17.644**. Le correctif C++ du commit `1e1832f` rend explicite la conversion en `float` ; le commit de workflow `0306906` passe le benchmark Windows à `setup-python@v6` (Node 24).

| Plateforme | Résultat vérifié | Run |
|---|---|---|
| Windows x64 | Compilation réussie ; benchmark court réussi : 18 images, 6 par backend (DX11, Vulkan, LT2) ; artefact téléversé. Aucun avertissement Node 20 dans les logs de cette run. | [Run 10](https://github.com/glaby91/moteur3d/actions/runs/47070431270) · [Artefact ZIP](https://github.com/glaby91/moteur3d/actions/runs/47070431270/artifacts/15701443789) |
| Linux Vulkan x86_64 | Compilation réussie. | [Build 24](https://github.com/glaby91/moteur3d/actions/runs/47069558660) |
| macOS ARM64 MoltenVK | Compilation réussie. | [Build 24](https://github.com/glaby91/moteur3d/actions/runs/47069558780) |
| Android | APK x86_64 et ARM64 compilés. La QA émulateur a échoué sur un crash natif ; le job de repli et la comparaison ont été ignorés. | [Build 24 et logs](https://github.com/glaby91/moteur3d/actions/runs/47069558892) |

**Bilan au 3 décembre :** les compilations des quatre cibles étaient réussies, mais la QA Android sur émulateur échouait alors sur un crash natif. Le statut corrigé du 7 décembre est indiqué dans le bilan d’audit en tête du README. Linux utilise Lavapipe ; macOS utilise MoltenVK. Ces runs ne prouvent pas la parité visuelle sur GPU physique.

### Ce que Modular 003 apporte

- Fonctions CPU ciblées extraites et partagées : émission commune, mise à l’échelle UV/projection boîte du raster, conversion sRGB et transparence de rayons côté LumaTrace.
- Contrats propres à chaque moteur préservés : layouts GPU DX11/Vulkan inchangés, transparence raster distincte de la transparence des rayons, shaders et algorithmes spécifiques LT2 conservés.
- Chemin raster allégé : DX11 et Vulkan évitent les recherches de noms UV inutiles hors Box/RoundBox ; Vulkan collecte une fois par image les plages visibles. Le modèle déterministe de vérification compte environ moitié moins d’évaluations de prédicat, **sans prétendre à un gain de FPS mesuré**.
- Benchmark de régression borné à 18 images : DX11, Vulkan et LT2, jour/nuit, six images par backend. Les contrôles CI confirment les trois profils et l’absence d’échec.
- Environnement Vulkan Windows vérifié avant compilation : SDK 1.4.309, loader détecté et manifeste ICD Lavapipe trouvé.

### Versions réellement sélectionnées

| Élément | Version / choix |
|---|---|
| Application et produit compilés | CSE WARP V17.037 |
| Base moteur | Source Beta 56 + optimisations Modular 003 ; code moteur au commit `1e1832f` |
| Noyau partagé | Composants communs issus de V16, réutilisés par l’application V17 ; l’exécutable produit reste V17.037 |
| Scène de benchmark | V17.644 |
| Backends testés | DX11 Raster, Vulkan Raster et LumaTrace 2 (LT2) |

La run Windows 10 est au commit `0306906` : il ne modifie que le workflow par rapport au code moteur compilé au commit `1e1832f`. Les images du runner logiciel contrôlent le fonctionnement, mais ne constituent pas une comparaison de qualité visuelle sur GPU réel.

Scène officielle : [V17.644](https://github.com/glaby91/moteur3d-scene/releases/tag/scene-reflect-V17.644) · [téléchargement direct](https://github.com/glaby91/moteur3d-scene/releases/download/scene-reflect-V17.644/V17-scene.zip).

### Audit et restructuration — Modular 003 intégré

[Branche audit/v17-core-stability-001](https://github.com/glaby91/moteur3d/tree/audit/v17-core-stability-001) · [Contrat Z Render et plan de migration](https://github.com/glaby91/moteur3d/blob/audit/v17-core-stability-001/v17/backends/README.md).

- Correctifs préparés sur la branche : validation des requêtes, contrôles d'allocation et d'overflow, propagation des erreurs CPU, nettoyage Vulkan en cas d'exception, centralisation des identifiants de backend et configuration Escargot.
- Z Render : interface C ABI versionnée et chargeur dynamique par nom créés, mais non raccordés au rendu de production. Cible : modules externes DLL (Windows), SO (Linux/Android), dylib (macOS), avec cycle de vie et version indépendants. Présentation GPU directe et partage des ressources à concevoir avant migration.
- Suppression des dépendances historiques V14/V16 et des noms de génération dans le code actif : chantier ouvert, références CMake recensées, déplacement non réalisé.
- Décomposition : une fonction par responsabilité, noms explicites, sans surcharge, sans copies ou synchronisations supplémentaires ; mutualisation des fonctions communes.
- Démarrage LumaTrace : mesurer les coûts de préparation et de construction BVH/BVH4 ; privilégier le cache CSP001 associé à la scène. Aucun gain nouveau mesuré.
- Parité DX11/Vulkan et optimisation HD620 : objectifs maintenus, à mesurer.
- Validation historique : l’audit Modular 003 est intégré dans `master`. Pour l’état des correctifs et des builds du 7 décembre, voir le bilan à jour en tête du README. Les modules optionnels restent soumis à leurs validations backend spécifiques.


## Chantiers en cours — 29 novembre 2026

Les optimisations Modular 003 sont intégrées dans `master`. Les validations et mesures associées sont récapitulées en tête de ce README.

**Philosophie de rendu : DX11 et Vulkan doivent fournir une qualité graphique équivalente à réglages comparables. LumaTrace est le backend le plus poussé, libre de dépasser les deux en qualité et en vitesse.** L'innovation LT doit privilégier les approximations crédibles et économes, sans limitation artificielle au niveau du Raster.

| Chantier | Référence | État |
|---|---|---|
| Z Scene Compiler 001 BETA + LT2.007 | [V17.033 Build 31](https://github.com/glaby91/moteur3d/actions/runs/46308068019) | CI Windows réussie ; validation réelle en attente |
| LT2.008 | [#99](https://github.com/glaby91/moteur3d/issues/99) | Code préparé, non compilé ; prochaine révision après analyse des résultats |
| LumaTrace 3 — anticipation N+1/N+2 | [#103](https://github.com/glaby91/moteur3d/issues/103) | R&D déjà engagée ; cible 100–200 FPS présentés par images intermédiaires, non validée |
| Multiscène | [#98](https://github.com/glaby91/moteur3d/issues/98) | MASTER éditable, variantes par backend |
| Générateur MASTER → profils | [#100](https://github.com/glaby91/moteur3d/issues/100) | Priorité active, génération automatique depuis une seule source |
| Parité Vulkan / DX11 | [#101](https://github.com/glaby91/moteur3d/issues/101) | Haute valeur ajoutée : qualité équivalente, performances préservées |
| Z Escargot Optics | [#102](https://github.com/glaby91/moteur3d/issues/102) | Étude des reflets multi-backends |
| Éditeur graphique V17 | [Éditeur V17](#éditeur-de-scène-v17) | Aperçu moteur intégré ; édition des transformations, sommets, triangles et propriétés PBR |

[Registre de reprise](docs/roadmap/2026-11-29_ZSCENE_LT2.md) · [Spécification du générateur](docs/architecture/Z_SCENE_GENERATOR.md) · [Philosophie des backends](docs/architecture/RENDER_BACKEND_STRATEGY.md).

## Éditeur de scène V17

L'éditeur est un programme séparé : ouvrez CSE_WARP_Scene_Editor ou lancez lancer-editeur.sh. La scène s'affiche au centre de la fenêtre grâce au moteur V17. L'arbre à gauche regroupe objets, maillages, matériaux, caméras et lumières. Les fiches à droite permettent de modifier les transformations des objets, les sommets et triangles des maillages triangulés, et les propriétés des matériaux.

Sélectionnez un objet pour changer sa position, ses dimensions, sa rotation, le maillage utilisé et le matériau associé. Sélectionnez un maillage triangulé pour déplacer un sommet ou modifier les sommets d'un triangle. Sélectionnez un matériau pour changer sa couleur de base, sa rugosité, sa métallicité, sa transmission, sa réflectivité, son indice optique et son émission. Les boîtes primitives se redimensionnent depuis la fiche Objet. L'aperçu se recalcule automatiquement après les changements et montre l'état de travail avant enregistrement.

La vue centrale propose trois modes : **Triangles** (maillage filaire), **Couleur** (matériaux sans leurs textures) et **Texturé**. Sous Windows, les deux derniers utilisent le raster DirectX 11 du moteur ; Linux/macOS utilisent l'aperçu CPU. Sélectionnez un objet dans l'arbre, puis cochez « Objet sélectionné seul » pour le cadrer indépendamment. Faites glisser le bouton gauche dans la vue pour orbiter autour de la scène ou de l'objet ; la molette règle le zoom et « Recentrer » restaure le cadrage. L'aperçu est recalculé après les changements. « Lancer dans le moteur » enregistre puis ouvre la scène dans le moteur V17. Une copie de travail peut être créée ; supprimer un objet retire aussi ses lumières attachées et nettoie ses relations parentales.

## Distributions V17.031 — quatre plateformes

Ces packages V17.031 sont des artefacts historiques compilés avant l’intégration. Les builds post-fusion sur `master` sont récapitulés dans le bilan à jour en tête du README. Les artefacts Actions ci-dessous restent liés à leurs commits d’origine et ont une rétention limitée.

| Plateforme | Package disponible | État avant intégration | Scène |
|---|---|---|---|
| Windows x64 | [Build 14](https://github.com/glaby91/moteur3d/actions/runs/46199017997/artifacts/15284538149) | CI réussie | Séparée |
| Linux x86_64 | [Build 14](https://github.com/glaby91/moteur3d/actions/runs/46199018059/artifacts/15285300645) | CI réussie (GPU logiciel) | Incluse |
| macOS ARM64 | [Build 14](https://github.com/glaby91/moteur3d/actions/runs/46199018001/artifacts/15285615697) | CI réussie (MoltenVK hors écran) | Incluse |
| Android ARM64 | [Build 11 APK](https://github.com/glaby91/moteur3d/actions/runs/46199090572/artifacts/15285026980) | APK compilé et vérifié ; QA incomplète | Incluse |
| Android x86_64 | [Build 11 émulateur](https://github.com/glaby91/moteur3d/actions/runs/46199090572/artifacts/15285530649) | APK compilé et vérifié ; test PAUSED échoué | Incluse |

Android reste expérimental : [Build 11](https://github.com/glaby91/moteur3d/actions/runs/46199090572), lancement Vulkan et déplacement testés, échec du contrôle de mise en arrière-plan (`Missing marker: CSE_ANDROID PAUSED`), comparaison d'images finale non exécutée. Aucun GPU physique Android validé. Windows/Linux/macOS : [sources 7c22d0d](https://github.com/glaby91/moteur3d/commit/7c22d0d2c0976beb922b0a8f874c15043caf2fcf) ; Android : [sources 0ecfc74](https://github.com/glaby91/moteur3d/commit/0ecfc7499ef731acea3f1400cc1bff3f5be27dc2). Workflows master : [Windows](https://github.com/glaby91/moteur3d/actions/workflows/build-main-v17.yml), [Linux](https://github.com/glaby91/moteur3d/actions/workflows/build-linux-vulkan.yml), [macOS](https://github.com/glaby91/moteur3d/actions/workflows/build-macos-vulkan.yml), [Android](https://github.com/glaby91/moteur3d/actions/workflows/build-android-vulkan.yml).

## V17.031 — profil de démarrage et philosophie WARP

**Recréer ce qui paraît réel, sans en avoir le coût.** Priorité à la cohérence visuelle, spatiale et temporelle, non à un pourcentage arbitraire de fidélité physique. Corriger les causes communes, précalculer et réutiliser les données ; préférer une approximation crédible et peu coûteuse si le calcul exact est trop lourd. Équilibrer CPU/GPU sans multiplier les transferts ni les synchronisations.

### Profil de démarrage Windows

- LumaTrace BVH4, Ultra, MSAA 8× demandé (repli matériel possible), anisotropie 16×, LOD 200 %, LOD adaptatif désactivé, culling conservatif activé.
- Rebonds indirects, couleurs équilibrées et compression filmique actifs ; exposition 0,85. Nuages désactivés par défaut pour LumaTrace ; Z-Escargot 008C et Z Material sont disponibles. Z Reflect est désactivé par défaut et reste un diagnostic explicite (`M3D_V17_ZREFLECT=1`) ; Z Atmosphere reste opt-in.
- Caméra piscine de la scène V17.634, ajoutée en mémoire côté moteur sans modification du dépôt scène : eye (29.90612030029297, 2.245000123977661, -18.339569091796875), target (29.043092727661133, 2.286057472229004, -18.843053817749023), FOV 61°. Les anciennes caméras et raccourcis sont conservés ; autres scènes gardent leurs vues d'origine.
- Le profil Ultra est réappliqué au lancement normal (les contrôles restent modifiables pendant la session). `M3D_V17_LEGACY_STARTUP=1` restaure l'ancien démarrage ; `M3D_V17_HD620_INTERACTIVE_REDUCE=1` autorise la réduction temporaire du MSAA à 2× en exploration HD620. Le profil Vulkan explicite et les smokes restent inchangés. La qualité maximale peut fortement réduire les FPS sur HD620.
- Pour exporter un cadrage : Fichier → Copier la position caméra (JSON). Le raccourci Ctrl+Maj+C peut être intercepté par la fenêtre GPU dédiée.

### Corrections et modules cumulés

| Élément | Révision | État |
|---|---|---|
| L01/L02, receiver-plane PCF | V17.029 | Validées visuellement DX11/Vulkan/LumaTrace |
| DX11 raster / shader partagé | 018 / 009 | Z Material intégré |
| Vulkan raster | 012 (optimisation macOS) | Fusion des draws visibles + BGRA, A/B validé |
| LumaTrace compute / CPU | 010 / 003 | Noyaux inchangés, bénéficie du shader partagé |
| Z Material | 001 | V17.030 compilée ; amélioration visuelle L03 confirmée, problème métallique non entièrement résolu |
| Scene runtime | 003 | Filtrage des matériaux actifs avant génération des textures |
| Z Reflect / Z Atmosphere | 001 / 002 | Conservés, atmosphère opt-in |

[Z Material 001 : architecture et benchmark](v17/docs/ZMATERIAL_001.md). Catalogue moteur unique de 8 192 références PBR synthétiques, maximum 256 matériaux actifs par scène ; textures de la scène et propriétés personnalisées prioritaires. Pas de nouveau fichier par scène. La V17.030 a passé les tests CI [build 1](https://github.com/glaby91/moteur3d/actions/runs/46064723180). L03 reste partiellement résolu : métal, lissage des normales et réflexions environnementales à étudier globalement. L04 (aliasing des arêtes) et L05 (scintillements) à diagnostiquer ; rendu périphérique à revoir après stabilisation de la qualité globale. Les mesures GPU réelles restent à effectuer.

## Audit rendu V17.031 — 27 novembre 2026

[Audit complet, simulations analytiques, registre AR01–AR17 et feuille de route](docs/audits/AUDIT_RENDU_V17_031_2026-11-27.md)

| Backend | Note technique indicative /10 |
|---|---:|
| LumaTrace BVH4 | 7,7 |
| DX11 Raster | 7,3 |
| CPU GI 4 rebonds | 7,1 |
| CPU GI 2 rebonds | 6,9 |
| Vulkan Raster | 6,5 |
| GPU DX11 Compute | 6,2 |
| CPU PBR direct | 6,0 |

Notes estimatives à poids égaux (visuel, matériaux, éclairage, efficacité, maturité), pas de nouveaux FPS mesurés. Constats majeurs : normales de faces du bridge, métallicité source des sondes LT ignorée, parité des réglages Vulkan (MSAA/anisotropie/exposition) et énergie solaire nocturne, sélection des lumières, cohérence des ombres et aliasing spéculaire. Priorités proposées : Z Normal 001, Z Material 002, harmonisation des backends, Z Light et stabilité temporelle. Aucun chantier implémenté. Le profil Ultra décrit plus haut correspond à la demande UI, pas à une garantie de réglages effectifs identiques entre backends.

## Scène de référence et paquet Windows

**[Compilations Windows x64 de master](https://github.com/glaby91/moteur3d/actions/workflows/build-main-v17.yml)**

Extraire le ZIP dans son dossier de build nommé, puis lancer `LANCER_CSE_WARP.bat`. Le paquet officiel contient le moteur, les outils et le catalogue Z Material, **pas la scène**, qui conserve son propre dépôt et son versioning. Au démarrage, le moteur vérifie la publication officielle avant de charger la scène locale ; en cas d'indisponibilité réseau, la scène locale reste utilisable. En l'absence de scène locale, accepter son téléchargement. Les vérifications suivantes sont asynchrones et proposent une mise à jour sans redémarrage forcé. Ctrl maintenu : accroupissement ; Espace : saut ; Tab ou < brièvement : Pip-Boy ; F2 : HUD.

- [Scène V17.634 — référence du cadrage piscine](https://github.com/glaby91/moteur3d-scene/releases/tag/scene-reflect-V17.634).
- [Scène CI Z Reflect V17.631](https://github.com/glaby91/moteur3d-scene/releases/tag/scene-reflect-V17.631) : géométrie V17.629, politique optique et caches BVH4/index schema 2 précalculés.
- [Dernière scène officielle](https://github.com/glaby91/moteur3d-scene/releases/latest)
- [Validation matérielle HD620 — V17.022/023](v17/docs/CSP001_ZREFLECT_V17023_VALIDATION.md).

Pour retrouver une ancienne compilation, consulter [V17.006, build 683 avec scène V17.623](https://github.com/glaby91/moteur3d/actions/runs/45493998985) ou [V17.003, build 587](https://github.com/glaby91/moteur3d/actions/runs/45080722276).

## Linux natif — Vulkan x86_64

**Mise à jour audit du 28/11/2026 :** [Build 11 validé](https://github.com/glaby91/moteur3d/actions/runs/46129493787) · [Package Linux Build 11](https://github.com/glaby91/moteur3d/actions/runs/46129493787/artifacts/15257341811) · **[Audit Linux, priorités et galerie](docs/platforms/LINUX_AUDIT.md)** · [Plan Vulkan 1.4](docs/platforms/VULKAN_14.md). Les tests CI restent logiciels (Lavapipe), GPU physique et WSI non validés.

![Rendu Vulkan Linux — piscine, Build 6](docs/platforms/renders/linux-build6-pool.jpg)

**Portage Linux validé fonctionnellement — CSE WARP V17.031, build Linux 8, scène V17.634 (28 novembre 2026).**

- [Télécharger le package Linux complet (120 Mo)](https://github.com/glaby91/moteur3d/actions/runs/46085728151/artifacts/15238388787) : moteur, scène, shaders, catalogue Z Material, Qt 6.8.3, ICU, XCB et TLS. Artefact GitHub Actions à rétention limitée.
- [Compilation native et audio validés — build 8](https://github.com/glaby91/moteur3d/actions/runs/46085728151).
- [Validation Vulkan sur la piscine Full HD — Ubuntu 24.04 / Mesa Lavapipe](https://github.com/glaby91/moteur3d/actions/runs/46083487533) · [PNG CPU/Vulkan et statistiques JSON](https://github.com/glaby91/moteur3d/actions/runs/46083487533/artifacts/15237877283).
- [Dernières compilations Linux](https://github.com/glaby91/moteur3d/actions/workflows/build-linux-vulkan.yml) · [Documentation Linux/Vulkan](v17/docs/LINUX_VULKAN.md).

| Fonction | Validation |
|---|---|
| Application Qt native, démarrage X11, chargement de scène hors ligne | OK |
| CPU Ray Tracing PBR direct | OK |
| CPU illumination globale, 4 rebonds, 16 SPP | OK |
| Vulkan Raster, scène complète, 1920 × 1080 | OK sur Mesa Lavapipe |
| Radio locale automatique, spatialisation et sortie PCM virtuelle | OK (build 8) |
| GUI Ubuntu, 10 caméras et navigation | OK (build 8) |
| GPU physique Intel / AMD / NVIDIA | À valider |
| Présentation Vulkan native X11 / Wayland sans relecture | Non portée |

Test comparatif CI (build 6 de référence) : scène V17.634, caméra `v7_pool_fresco`, 1920 × 1080, textures 2048, éclairage 14 h. CPU PBR direct : 9 714,26 ms ; Vulkan logiciel : première image 4 901,56 ms, suivantes 457,683 et 467,494 ms (moyenne 462,59 ms, soit ~2,16 FPS). Le ratio ~21× en régime stabilisé compare des techniques de rendu différentes et ne constitue ni une mesure sur GPU physique ni une preuve de parité visuelle. Écarts connus : Vulkan plus lumineux, ombres atténuées, réflexions dans l'eau différentes.

[Audit GUI Ubuntu — 5 campagnes](https://github.com/glaby91/moteur3d/actions/runs/46088634614) · [Rapport détaillé et anomalies ouvertes](v17/docs/LINUX_GUI_QA.md). Les 26 processus ont terminé normalement, mais les contrôles Raster liés à DX11 et le lanceur GI échouent ; la restauration de caméra et le changement de scène restent à diagnostiquer. La résolution Full HD du GUI reste à vérifier indépendamment du rendu hors écran validé.

Ubuntu 24.04 x86_64, Vulkan loader et périphérique API >= 1.3.204. Même moteur que Windows, sans Wine. Le package contient la dernière scène Reflect vérifiée par SHA-256 au moment du build ; la scène conserve son dépôt et son versioning indépendant via [moteur3d-scene](https://github.com/glaby91/moteur3d-scene/releases/latest).

Après extraction du ZIP GitHub puis du fichier `.tar.gz` :

```bash
sudo apt install libvulkan1 mesa-vulkan-drivers libgl1 libegl1 libxkbcommon-x11-0 libxcb-cursor0 libpulse0 unzip
cd CSE-WARP-V17.031-Linux-Vulkan-GitHub-8-x86_64
./lancer.sh
```

Pour démarrer directement hors ligne avec la scène embarquée : `./lancer.sh benchmark-civic/scene.json`. Le lancement normal conserve la vérification des mises à jour et sélectionne la scène locale la plus récente.

Utiliser le pilote Vulkan adapté au GPU. Vulkan est sélectionné par défaut ; les modes CPU sont disponibles sans GPU. La présentation Linux passe par QImage avec relecture GPU/CPU. DirectX 11 et LumaTrace GPU/Z Reflect ne sont pas portés sous Linux. Audio local de secours validé via Qt AudioSink/PulseAudio virtuel ; écoute physique et flux Internet non validés. GPU physique et parité graphique encore à valider.

## macOS natif — ARM64 MoltenVK

**Mise à jour audit du 28/11/2026 :** [Build 11 validé](https://github.com/glaby91/moteur3d/actions/runs/46129493750) · [Package Mac Build 11](https://github.com/glaby91/moteur3d/actions/runs/46129493750/artifacts/15256854128) · **[Audit macOS, priorités et galerie](docs/platforms/MACOS_AUDIT.md)** · [Plan Vulkan 1.4](docs/platforms/VULKAN_14.md). La campagne Commands 002 n'a pas validé la combinaison en performance ; conserver les réglages actuels.

![Rendu Vulkan macOS — extérieur, Build 11](docs/platforms/renders/mac-build11-exterior.jpg)

**Portage expérimental validé en CI hors écran — V17.031, macOS Build 4, scène V17.634, 28 novembre 2026.** Portage intégré à `master` sur décision du 28 novembre ; branche `test/macos-metal-vulkan` conservée comme historique.

[Build 4](https://github.com/glaby91/moteur3d/actions/runs/46094113757) · [Package développeur ARM64 (71,1 Mo)](https://github.com/glaby91/moteur3d/actions/runs/46094113757/artifacts/15243415241) · [PNG et diagnostics](https://github.com/glaby91/moteur3d/actions/runs/46094113757/artifacts/15243255647) · [Documentation technique et historique](v17/docs/MACOS_VULKAN.md).

Qt 6.10.3, SDK Vulkan 1.4.363.1, loader 1.4.363, API GPU 1.3.357 (minimum 1.3.204), MoltenVK 1.4.2. GPU Apple paravirtualisé, pas de Metal 4. Vulkan Raster 011 / Resources 003 : toutes les images optimal-tiling sont allouées en mémoire GPU privée dédiée sous Apple. Shaders et formats inchangés.

Compilation ARM64 réussie, 5/5 tests unitaires Vulkan, deux triangles et six rendus de scène exportés en PNG, test des commandes de navigation de l'application Qt réussi. À 640 × 360, MSAA 1×, 1 508 appels de dessin, les deux dernières images optimisées prennent 21,40 et 17,90 ms. Mesures ponctuelles statiques, non FPS en déplacement. Présentation QImage offscreen ; vraie fenêtre macOS, fidélité visuelle inter-backends, audio et table GI réelle restent à valider.

**Optimisation macOS 001 — [Build 7 validé](https://github.com/glaby91/moteur3d/actions/runs/46095834402), Vulkan Raster 012.** Regroupement des plages visibles et BGRA : 1 508 → 36 appels de dessin (statique), 288/288 images optimisées identiques bit à bit aux références. En Full HD mobile, médiane 23,34 → 22,22 ms (42,85 → 45,01 FPS équiv.). En 360p mobile, 17,54 → 15,23 ms (+15,2 % FPS équiv.). 384 images mesurées, 16 sessions ; GPU virtuel, MSAA 1×, hors écran. Les options restent facultatives. [Rapport détaillé](v17/docs/MACOS_VULKAN_OPT_001.md) · [JSON pérenne](benchmarks/macos-vulkan-012/build7-summary.json) · [CSV](benchmarks/macos-vulkan-012/build7-summary.csv) · [Artefact complet](https://github.com/glaby91/moteur3d/actions/runs/46095834402/artifacts/15243835709) · [Package Build 7](https://github.com/glaby91/moteur3d/actions/runs/46095834402/artifacts/15243449476). Full HD hors écran validé ; vraie fenêtre, GPU physique et audio restent à valider.

Le package nécessite Qt et le SDK Vulkan locaux ; voir le guide technique pour le lancement. Les artefacts Actions ont une rétention limitée. [CI macOS de master](https://github.com/glaby91/moteur3d/actions/workflows/build-macos-vulkan.yml) : smokes automatiques ; benchmark complet sur lancement manuel.

## Construire une scène V16/V17 — guide du créateur

Une scène est une base de données de ressources indépendantes, pas une succession d'images précalculées. Le même fichier est interprété par les backends CPU, Compute, DX11, Vulkan et LumaTrace. **Ne pas modifier le moteur pour ajouter un bâtiment, une texture, un objet ou un cadrage.** La scène peut être versionnée et publiée indépendamment de l'application.

### 1. Organisation et coordonnées

```text
ma-scene/
  scene.json                 # manifeste unique
  geometry/meshes.json       # modèles réutilisables
  instances/objects.json     # objets placés dans le monde
  materials/surfaces.json    # propriétés PBR et références
  pbr/textures.json          # recettes et résolution des textures
  lighting/day.json          # heure initiale et sources locales
  cameras/views.json         # cadrages de départ
  environment/site.json      # métadonnées facultatives
  textures/                  # images externes facultatives
  precomputed/               # caches générés, pas des sources d'édition
```

Toutes les références de fichiers sont relatives à la racine de la scène ; chemins absolus, fichiers manquants et sorties de racine (y compris liens symboliques) sont refusés. Le manifeste doit contenir `format: "m3d-scene-v16"` et un tableau `sectors`, avec des identifiants de secteur uniques. Chaque secteur référence des tableaux de chemins pour les catégories `geometry`, `instances`, `materials`, `pbr`, `lighting`, `cameras`, `environment`. Les secteurs servent à organiser les ressources : **ne pas supposer un streaming automatique par pièce ou une hiérarchie de transformations**. Le chargeur runtime agrège les ressources de tous les secteurs.

- Unités : mètres ; Y vertical, X/Z horizontaux. Une caméra à hauteur d'homme se place environ 1,70 m au-dessus du sol fini.
- Les instances de boîtes et sphères sont centrées sur leur position. Une dalle épaisse de 0,20 m dont le dessus est à Y=0 est centrée à Y=-0,10.
- Les maillages importés utilisent leur origine locale comme pivot. `size` multiplie leurs coordonnées locales, alors que pour une boîte/sphère il représente les dimensions. Avec des sommets déjà exprimés en mètres, utiliser `size: [1,1,1]` pour conserver l'échelle.
- `rotationY` est exprimé en degrés et appliqué autour de Y aux boîtes et aux maillages importés ; ne pas supposer des rotations X/Z ni une rotation effective des sphères et feuillages. `parent` est un regroupement logique, pas une transformation héritée.

### 2. Définir la géométrie et placer les objets

Le chargeur runtime lit `geometry.meshes[]` et `instances.instances[]`. Définir un modèle une fois, puis l'instancier autant que nécessaire. Les identifiants de modèles et de textures doivent être uniques à l'échelle de la scène (le chargeur peut écraser un doublon de modèle/texture) ; les doublons d'identifiants d'objets ou de matériaux sont rejetés. Un objet possède un identifiant, une référence de géométrie, un matériau, une position et une taille strictement positive.

| Type de géométrie | Usage et limite actuelle |
|---|---|
| `box` | Murs, sols, poutres, vitrages plans ; 12 triangles par boîte, possibilités d'instancing côté GPU. |
| `uv_sphere` | Objets ellipsoïdaux, végétation simple ; tessellation interne fixe (ne pas considérer les champs segments/rings comme pilotables dans le runtime actuel). |
| `foliage_canopy` | Couronne végétale procédurale, géométrie déterministe. |
| `triangle_mesh` | Maillage triangulé : sommets XYZ, faces à trois indices (base zéro), UV facultatives par sommet. Maximum 200 000 sommets et 80 000 faces par maillage importé dans le chargeur actuel. |

Exemple de maillage local, à ajouter au tableau `meshes` :

```json
{"id":"panneau","type":"triangle_mesh",
 "vertices":[[-1,0,0],[1,0,0],[1,2,0],[-1,2,0]],
 "faces":[[0,1,2],[0,2,3]],
 "uv":[[0,0],[1,0],[1,1],[0,1]]}
```

**Pour un asset GLB/GLTF/OBJ externe**, convertir hors ligne en géométrie triangulée et UV compatibles, séparer les primitives par matériau, conserver l'échelle et le pivot, vérifier orientation des faces et coutures UV. Le runtime de scène ne charge pas directement un chemin GLB dans une instance. Le bridge actuel reconstruit une normale de face pour les triangles importés : les normales de sommet personnalisées du GLB ne sont pas encore conservées par ce format. C'est une limite réelle pour les surfaces courbes (L03-B), pas une raison de densifier tous les objets. Un champ `normals` ajouté au JSON ne résout pas cette limite sans évolution du chargeur.

Construire d'abord la structure, puis les ouvertures et les volumes secondaires, ensuite les détails, les meubles et la végétation. Ne pas poser deux surfaces coplanaires l'une sur l'autre (risque de Z-fighting) ; éviter les triangles dégénérés, les faces internes inutiles et les petits détails géométriques pouvant être représentés par une texture normale. Garder les vrais reliefs de silhouette, les ouvertures et les surfaces de collision. Vérifier les pièces traversables en exploration.

### 3. Matériaux, Z Material et textures

Chaque instance référence un matériau par son identifiant de scène. Les propriétés PBR sont indépendantes du maillage :

| Champ matériau | Interprétation |
|---|---|
| `id` | Identifiant unique de scène ; peut être partagé par plusieurs objets. |
| `baseColor` | RGB normalisé 0–1, utilisé comme couleur albédo encodée sRGB pour la génération de texture. |
| `roughness` | Rugosité nominale 0–1 ; basse = reflet plus concentré. |
| `roughnessScale` | Multiplicateur de rugosité (défaut 1 ; borné à 0,01–2 par le bridge). |
| `metallic` | 0–1 ; 0 diélectrique, 1 métallique. |
| `reflectivity` | 0–1 ; F0 artistique facultatif. Sans ce champ, le CPU déduit F0 de l'IOR pour les diélectriques. |
| `transmission` | 0–1 ; 0 opaque. Le CPU PBR + GI unifié échantillonne la réflexion Fresnel et la réfraction ; les backends raster/Compute gardent leurs propres approximations. |
| `ior` | Indice de réfraction (défaut 1,5 ; eau typiquement 1,333). |
| `absorption` | RGB non négatif en unités inverses de la scène, appliqué par Beer–Lambert dans les volumes transparents. Défaut `[0,0,0]`. |
| `thinWalled` | Booléen ; défaut `true` pour les matériaux standard, `false` pour `surfaceModel: "water"`. Une vitre mince ne crée pas un volume. |
| `thickness` | Épaisseur optique des feuilles minces, en unités de scène ; défaut `0,02`. Pour un solide fermé, la distance traversée vient du maillage. |
| `textureSet` | Identifiant obligatoire d'un jeu de textures présent dans `pbr.sets[]`. |
| `libraryMaterial` | Référence facultative Z Material, ex. `inox_01_01` ; complète seulement les champs absents. |
| `surfaceModel` | `"standard"` ou `"water"` ; classification explicite, préférable à une reconnaissance par nom. |
| `emission` | Objet `{"color":[1,0.9,0.7],"intensity":2}` : RGB 0–1 et intensité 0–100 ; surface lumineuse. |
| `planarReflection` | Autorisation optique `"auto"`, `"enabled"`, `"disabled"`. |
| `textureDetail` | Politique de conservation de détail, par exemple `{"mode":"preserve","minResolution":1024}`. |

**Z Material 001** : 64 familles × 8 couleurs × 16 rugosités = 8 192 références synthétiques, dans un seul [catalogue moteur](v17/materials/zmaterial8192.json). Format d'identifiant `famille_CC_RR` (CC 01–08 ; RR 01–16). Le catalogue est ouvert et parsé seulement si un matériau actif le référence ; les couleurs de bibliothèque linéaires sont converties en sRGB et les propriétés explicites du créateur sont prioritaires. Le jeu de textures reste propre à la scène. Aucun fichier Z Material n'est ajouté à chaque scène.

Le CPU filtre les matériaux déclarés d'après les références des instances, préserve l'ordre des déclarations actives et génère les textures uniquement pour ces matériaux. **Maximum 256 identifiants de matériau actifs** (1–256 dans une scène rendue), même si plusieurs identifiants renvoient au même preset ; il n'y a pas de dédoublonnage automatique par égalité des propriétés. Une scène à 257 matériaux actifs est refusée. La table de constantes GPU existante contient les coefficients de shading ; leur préparation a encore lieu lors du remplissage des constantes par image, pas dans un cache permanent par matériau. Ne pas confondre le nombre de presets et les ressources GPU.

Les jeux PBR choisissent `pattern` (par exemple `concrete`, `metal`, `wood`, `brick`, `glass`, `water`, `porcelain`, `smooth_plaster`, `fabric`, `foliage`, `lawn`) et `resolution` : puissance de deux de 64 à 2048, adaptée au détail nécessaire. Le bridge génère albédo, normales et rugosité, puis leur pyramide de mipmaps et peut réutiliser un cache PBR sur disque. Le champ historique `recipe` ne remplace pas `pattern` dans ce chemin. `imageFile` peut remplacer l'albédo par une image de la scène ; il ne constitue pas un import arbitraire de toutes les cartes PBR. Pour une fresque/enseigne, préserver le domaine UV et utiliser `textureDetail.mode: "preserve"` seulement si nécessaire ; `minResolution` doit être une puissance de deux et ne pas dépasser la résolution source. La politique du matériau prime sur celle du jeu PBR. Toutes les textures ne doivent pas être en 2048.

### 4. Lumières, eau et réflexions

Définir les sources visibles via une géométrie et un matériau émissif ; définir les lumières locales dans `lighting.lights[]` avec `position` en mètres, `radius`, `intensity` et `color` RGB **0–255** (contrairement aux couleurs de matériaux). Le champ `group: "exterior"` identifie une source extérieure pour le contrôle jour/nuit ; éviter de compter deux fois la même énergie entre émissif et lumière d'appoint. `hour` est l'heure initiale (le bridge accepte 6–19 à la lecture) ; le cycle solaire du moteur calcule son propre éclairage. Les champs historiques `sun`, `ambient` et certaines métadonnées `environment` ne doivent pas être présentés comme des commandes toutes exécutées par le runtime actuel. Le sol est une géométrie, pas une extension automatique de `groundSize`.

Pour une piscine, séparer bassin, parois, fond et surface d'eau ; conserver les normales orientées et les UV, utiliser `surfaceModel: "water"`, `ior: 1.333`, une transmission appropriée et un coefficient `absorption` mesuré/ajusté à la scène. Pour un vitrage, utiliser une géométrie plane avec `transmission`, `thinWalled: true` et une épaisseur optique adaptée. Les solides transparents doivent avoir des frontières fermées et cohérentes. Le CPU applique la même intégration PBR/GI à tous ces matériaux ; les propriétés optiques règlent les lobes, l'IOR et l'absorption. Pour un miroir, le matériau peut porter `opticalMirror: true`. Éviter de déclarer chaque tube métallique comme miroir planaire.

Z Reflect respecte la décision du créateur : `planarReflection` sur l'instance > règle du matériau dans `scene.json.zReflectAuthorPolicy.materialRules` > propriété du matériau > défaut du manifeste. Exemple dans le manifeste (facultatif) :

```json
"zReflectAuthorPolicy": {
  "schema": 1,
  "sceneRevision": "V17.001",
  "materialRules": {
    "verre_fenetre": {"planarReflection": "auto"},
    "verre_ascenseur": {"planarReflection": "disabled"}
  },
  "sharedProbes": []
}
```

L'autorisation `enabled` ne garantit pas une caméra pour chaque surface : le moteur doit encore extraire un plan valide et le sélectionner suivant la vue et le budget de cibles. Les réflexions planaires ne sont pas de la réfraction multi-interface ; les sondes partagées déclarées restent non rendues. Ne pas ajouter de nouveau fichier de politique par scène si les propriétés existantes suffisent. [Politique optique et historique](v17/docs/CSP001_ZREFLECT_AUTHOR_POLICY.md).

### 5. Exemple complet : un laboratoire simple à deux matériaux

Créer les sept fichiers suivants. Il s'agit d'un exemple documentaire cohérent avec le chargeur V17.031, pas d'une scène dont le rendu a été exécuté dans cet audit. Le manifeste utilise une révision de scène d'exemple indépendante de la version du moteur. Les formats et clés sont issus du [Pavillon 01](scenes/v16/pavillon01/scene.json) et du runtime courant.

<details>
<summary>Afficher les sept fichiers JSON d'une scène minimale (sol et sphère inox)</summary>

**`scene.json`**

```json
{
  "format": "m3d-scene-v16",
  "name": "Laboratoire matériaux",
  "version": 1,
  "revision": "V17.001",
  "units": "m",
  "sectors": [
    {
      "id": "laboratoire",
      "geometry": [
        "geometry/meshes.json"
      ],
      "instances": [
        "instances/objects.json"
      ],
      "materials": [
        "materials/surfaces.json"
      ],
      "pbr": [
        "pbr/textures.json"
      ],
      "lighting": [
        "lighting/day.json"
      ],
      "cameras": [
        "cameras/views.json"
      ]
    }
  ]
}
```

**`geometry/meshes.json`**

```json
{
  "format": "m3d-geometry-v1",
  "units": "m",
  "meshes": [
    {
      "id": "unit_box",
      "type": "box",
      "size": [
        1,
        1,
        1
      ],
      "uv": "planar_per_face"
    },
    {
      "id": "unit_sphere",
      "type": "uv_sphere"
    }
  ]
}
```

**`materials/surfaces.json`**

```json
{
  "format": "m3d-materials-v1",
  "materials": [
    {
      "id": "sol_beton",
      "baseColor": [
        0.65,
        0.65,
        0.63
      ],
      "roughness": 0.83,
      "metallic": 0,
      "transmission": 0,
      "ior": 1.5,
      "textureSet": "tex_beton"
    },
    {
      "id": "inox_brosse",
      "libraryMaterial": "inox_01_01",
      "roughness": 0.35,
      "textureSet": "tex_inox",
      "planarReflection": "disabled"
    }
  ]
}
```

**`pbr/textures.json`**

```json
{
  "format": "m3d-pbr-v1",
  "sets": [
    {
      "id": "tex_beton",
      "material": "sol_beton",
      "pattern": "concrete",
      "resolution": 512
    },
    {
      "id": "tex_inox",
      "material": "inox_brosse",
      "pattern": "metal",
      "resolution": 512
    }
  ]
}
```

**`instances/objects.json`**

```json
{
  "format": "m3d-instances-v1",
  "instances": [
    {
      "id": "dalle",
      "parent": "Structure/Sol",
      "geometry": "unit_box",
      "material": "sol_beton",
      "position": [
        0,
        -0.1,
        0
      ],
      "size": [
        12,
        0.2,
        12
      ],
      "rotationY": 0
    },
    {
      "id": "sphere_inox",
      "parent": "Essais/Metaux",
      "geometry": "unit_sphere",
      "material": "inox_brosse",
      "position": [
        0,
        1,
        0
      ],
      "size": [
        2,
        2,
        2
      ],
      "rotationY": 0
    }
  ]
}
```

**`lighting/day.json`**

```json
{
  "format": "m3d-lighting-v1",
  "hour": 14.75,
  "lights": [
    {
      "position": [
        -2,
        3,
        1
      ],
      "radius": 6,
      "intensity": 1.3,
      "color": [
        255,
        220,
        185
      ]
    }
  ]
}
```

**`cameras/views.json`**

```json
{
  "format": "m3d-cameras-v1",
  "cameras": [
    {
      "id": "vue_01",
      "name": "01 · Sphère inox",
      "position": [
        4,
        1.7,
        5
      ],
      "target": [
        0,
        1,
        0
      ],
      "fovDegrees": 61
    }
  ]
}
```

</details>

Le sol supérieur est à Y=0 et la sphère de diamètre 2 m repose dessus. Les deux références de matériaux sont actives, pas les 8 192 presets. Changer de matériau ne demande ni duplication du maillage ni compilation moteur.

### 6. Caméras, validation et précompilation

Les caméras sont enregistrées dans `cameras.cameras[]` : `id`, `name`, `position`, `target`, `fovDegrees`. Elles définissent un point de vue métrique. Ajouter une caméra intérieure, extérieure et une vue des détails sensibles ; ne pas faire coïncider position et cible. Dans le JSON exporté par l'interface, `eye` correspond à `position`, `fovDeg` à `fovDegrees`. Le cadrage piscine V17.634 injecté au démarrage de V17.031 est une exception moteur de référence, pas une obligation de format pour d'autres scènes.

Ouvrir le manifeste avec **Fichier → Ouvrir une scène V16 (scene.json)…**. Contrôler : géométrie/pivots, normales/UV, matériaux, collisions, éclairage jour et nuit, transparence, reflets, caméra en mouvement et stabilité des détails. Tester DX11, Vulkan et LumaTrace, comparer ponctuellement au CPU sans exiger un résultat physiquement identique. Exporter les poses de diagnostic via le menu Fichier.

Depuis le dossier moteur extrait, préparer les accélérateurs hors ligne :

```bat
cse_scene_precompiler.exe "C:\scenes\ma-scene\scene.json"
cse_scene_precompiler.exe "C:\scenes\ma-scene\scene.json" --catalog-only
```

La première commande charge la scène et produit `precomputed/csp001-bvh.bin`, `precomputed/zreflect-index.json` et `precomputed/zreflect-candidates.json`, puis contrôle leur relecture. La seconde est un diagnostic du catalogue optique ; elle ne remplace pas la précompilation complète. Le chargeur vérifie les caches et revient à la construction native si nécessaire. Recalculer après une modification pertinente de géométrie, matériaux ou politique optique, sans réutiliser manuellement des caches d'une autre révision. `M3D_CSP001=0` permet un A/B du BVH précalculé ; `M3D_V17_DISABLE_PBR_CACHE=1` un A/B du cache de textures.

### 7. Publier et maintenir une scène

- Conserver les sources lisibles, les images et la provenance/licence des assets ; versionner les ressources et garder les identifiants stables.
- Pour une scène privée, le dossier suffit : aucun dépôt GitHub ni manifeste de publication supplémentaire n'est nécessaire.
- Pour la scène civique officielle, publier dans le dépôt distinct [moteur3d-scene](https://github.com/glaby91/moteur3d-scene), avec une nouvelle révision de scène et le contrat de release `V17-scene.zip` + `SCENE_VERSION.json` identique dans l'archive et à côté. Précompiler les caches et vérifier leurs empreintes. L'archive officielle contient `benchmark-civic/scene.json` et les ressources relatives ; conserver les conventions du dépôt de scène et les contrôles d'intégrité de l'updater. Le moteur sélectionne les releases Reflect compatibles, pas arbitrairement la dernière release de tout type.
- Valider avant publication : dossier autonome, fichiers JSON valides, références présentes, 256 matériaux actifs maximum, textures limitées, caches reproductibles, scènes chargées sur les backends cibles. Une correction de contenu ne demande pas de reconstruire le moteur, sauf si elle nécessite une évolution du format ou d'une fonctionnalité moteur.

Sources : [chargeur de manifeste](experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_scene_v16.cpp) · [bridge runtime](experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_v16_bridge.cpp) · [précompilateur CSP001](v17/tools/cse_scene_precompiler.cpp) · [Z Material](v17/docs/ZMATERIAL_001.md) · [documentation historique des scènes V16](docs/V16-MODULAR-SCENE.md). Les documents historiques ne priment pas sur le code V17 actuel.

### Scène historique de Pripiat — place centrale

La place centrale de Pripiat avec le Palais de la Culture Energetik et l’hôtel Polissya est un package séparé, compatible avec V16/V17. Il n’est pas fusionné dans la scène civique par défaut. Après extraction, l’ouvrir avec **Fichier → Ouvrir une scène V16 (scene.json)…**, puis sélectionner `Pripyat-V16/pripyat/scene.json`.

[Télécharger le package de la place centrale de Pripiat](https://github.com/glaby91/moteur3d-scene/releases/download/pripyat-scene-v16-compat-20261124.1/Pripyat-place-centrale-V16-V17-compatible.zip) · [Détails et version](https://github.com/glaby91/moteur3d-scene/releases/tag/pripyat-scene-v16-compat-20261124.1)

## Fonctionnalités

- Exploration interactive de la scène depuis ses caméras, avec compteur FPS et informations caméra.
- Choix du moteur de rendu depuis l’interface ; modes CPU et GPU conservés ensemble pour comparer qualité, coût et compatibilité.
- Fenêtres de rendu natives dédiées aux backends GPU. DX11, Vulkan et LumaTrace peuvent présenter par swapchain GPU directe sur Windows ; le chemin Qt/QImage reste disponible en solution de repli. Le chemin direct évite le readback d’image systématique, mais le temps de soumission CPU affiché ne garantit pas la durée GPU réelle.
- Navigation au sol avec collisions approximatives, escaliers, accroupissement, saut et échelles de piscine ; option de vol libre.
- Pip-Boy de diagnostic avec données moteur/scène, éclairage, ressources et état du backend.
- Radio 3D spatialisée à quatre haut-parleurs, flux Internet et fichier WAV local de secours ; bouton et volume dans l’interface.
- Mise à jour asynchrone de la scène civique, découplée du chargement initial.
- Benchmarks autonomes V16/V17 et cuisson hors ligne de la table d’éclairage global CPU.

## Commandes et touches

| Touche / action | Fonction |
|---|---|
| `Z Q S D` ou flèches | Marcher dans la direction regardée (AZERTY) |
| Souris | Orienter la caméra pendant l’exploration |
| `Maj` | Accélérer |
| `Ctrl` maintenu | S’accroupir en mode marche ; la caméra ne se redresse pas sous un plafond bas |
| `Espace` | Sauter depuis le sol en mode marche ; monter en vol libre |
| `Ctrl` en vol libre | Descendre |
| `E` près d’une échelle de piscine | Monter ou descendre l’échelle si le personnage est à proximité |
| Clic droit | Activer le zoom/lunette ×3 |
| `Tab` ou `<` brièvement | Afficher/masquer le Pip-Boy compact au poignet |
| `Tab` ou `<` maintenu environ 550 ms | Ouvrir le tableau de bord plein écran |
| `Échap` | Fermer le tableau de bord et arrêter l’exploration |
| `F11` | Basculer le viewport en plein écran |
| `F2` | Afficher/masquer le HUD de la fenêtre de rendu |
| `Ctrl + Maj + A` | Capturer l’anomalie courante en PNG et JSON |

La case **Marcher au sol** active le déplacement à hauteur d’homme (yeux à 1,70 m), les collisions et le saut. La décocher rend les commandes verticales de vol libre à `Espace` et `Ctrl`. Les collisions sont une approximation de navigation par rayons, pas une simulation physique complète.

Le Pip-Boy compact donne accès au tableau de bord plein écran. Celui-ci regroupe les pages **Aperçu**, **Scène**, **Lumières**, **Ressources** et **Diagnostic** : révision moteur/scène, objets et triangles, matériaux, lumières, caméra, résolution, cadence et signalements du backend. Une valeur non instrumentée est marquée comme indisponible plutôt que devinée.

La radio se pilote depuis le panneau latéral **SON AMBIANT** : démarrer/arrêter et régler le volume. Le lecteur tente le flux en ligne puis bascule sur `audio/pripyat_radio.wav` si le flux ne peut pas être lu. Le son spatial suit la caméra ; il ne bloque pas la boucle de rendu.

## Backends disponibles

| Choix dans l’interface | Calcul | Usage / limites |
|---|---|---|
| **CPU Ray Tracing PBR — direct** | Rayon primaire et éclairage direct CPU | Référence lente, utile pour comparer les rendus et les matériaux. |
| **GPU D3D11 Compute — rapide, ombres + verre** | Compute shader HLSL partagé avec V16 | Voie historique GPU, conservée pour compatibilité et diagnostics. |
| **CPU Éclairage global — 2 rebonds** | Ray tracing CPU et rebonds GI | Qualité réglable, coût élevé. |
| **CPU Éclairage global — 4 rebonds** | Ray tracing CPU et davantage de rebonds GI | Calcul plus lourd, destiné aux rendus de qualité. |
| **V17 GPU D3D11 Raster** | Rasterisation matérielle, profondeur et shaders | Backend recommandé pour explorer en temps réel. Éclairage raster approximatif. |
| **V17 Vulkan Raster** | Rasterisation Vulkan | Expérimental ; dépend du pilote et de la disponibilité du SDK à la compilation. |
| **LumaTrace BVH4 — éclairage GPU + réflexions** | Raster DX11 + Compute GPU BVH4, éclairage direct/indirect par sondes, réflexions planaires | Backend hybride temps réel, pas un path tracer multi-rebonds ni DXR. La télémétrie identifie Z-Escargot 008C ; Z Reflect est désactivé par défaut et réservé au diagnostic explicite (`M3D_V17_ZREFLECT=1`). |

Sur Windows, l’option **Affichage GPU direct natif** permet aux backends DX11, Vulkan et LumaTrace de présenter dans leur propre fenêtre. Désactivez-la pour utiliser la sortie Qt/QImage. Vulkan peut rester indisponible si le SDK n’était pas présent à la compilation ou si le pilote ne permet pas son initialisation. Le menu indique l’état du backend.

## LumaTrace — architecture hybride GPU

LumaTrace s'appuie sur le pipeline raster Direct3D 11 pour la visibilité principale, les matériaux PBR, les textures, la profondeur et la présentation native. Les calculs massifs restent sur le GPU : compute HLSL, parcours BVH4, radiance directe par triangle et éclairage indirect approximé par sondes spatiales. La voie de sondes utilise deux passes et n'est pas un path tracer à rebonds arbitraires. Les données de scène et buffers indexés restent autant que possible résidents sur GPU ; en présentation native, aucune lecture des pixels vers le CPU n'est nécessaire. Le CPU prépare la géométrie, les index, les sélections et commandes ; il ne recalcule pas une image GPU. Les caches précalculés de la scène réduisent le travail au chargement. Le module adaptatif de budget 0/1 reste optionnel (`M3D_V17_LUMA_ADAPTIVE=1`), pas activé arbitrairement.

### Z Escargot 008C — réflexions géométriques

La campagne de piscine Z-Escargot 008C est passée sur quatre quadrants ([run 23](https://github.com/glaby91/moteur3d/actions/runs/47785098688)). L’architecture géométrique héritée de 008B évite un rayon BVH pour les reflets, garde un budget global de triangles rembourrés, exclut les sources les plus éloignées seulement en cas de dépassement et limite les récepteurs. `CSE_WARP_ESCARGOT=0` force la désactivation au démarrage ; `CSE_WARP_ESCARGOT_ADAPTIVE_008=0` permet le retour à 007. Z Reflect n’est pas un remplacement automatique : il est désactivé par défaut et s’active explicitement avec `M3D_V17_ZREFLECT=1`. [Documentation technique](docs/research/Z_ESCARGOT_GPU_008.md).

### Z Reflect — réflexions planaires alternatives

1. Le catalogue optique et son index spatial identifient les surfaces autorisées par le créateur de scène. La politique distingue AUTO et exclusions ; l'ascenseur est exclu de la réflexion planaire. La sonde partagée de l'ascenseur reste une déclaration, pas un rendu actif.
2. Le CPU interroge les plans visibles, calcule leur surface projetée réelle (triangles découpés), réutilise le résultat à caméra strictement identique et retient les plans admissibles. Le HUD affiche `ZR ON actifs/total` ; les plans différés sont instrumentés. V17.631 comporte 5 plans, 121 objets candidats, 29 vues de référence ; 2 cibles partagées à demi-résolution sont disponibles à l'exécution. Ce plafond de ressources ne limite pas le catalogue.
3. Une caméra miroir est calculée pour chaque plan actif. Eau et vitrage utilisent les mêmes cibles réutilisables. Frustum et filtrage CPU conservatif des blocs entièrement derrière le plan réduisent la géométrie soumise. Les passes secondaires sont opaques, sans récursion. Le Z Prepass principal reste actif ; le prépass miroir est désactivé par défaut (configuration C validée).
4. La texture est composée dans le shader selon Fresnel, matériau et, pour l'eau, distorsion. Ce sont des reflets planaires, pas de vraie réfraction multi-interface ; les miroirs non planaires et sondes partagées ne sont pas implémentés.

Le coût n'est pas nul : une caméra miroir rasterise et éclaire une partie de la scène une seconde fois. En 720p HD620, la campagne V17.022 a retenu C : 21,71 FPS moyens sur quatre vues contre 19,63 pour B ; 1,77 ms GPU de reflet piscine et 18,07 ms façade. Les valeurs ne garantissent pas les FPS de V17.024. Objectif à terme : conserver la crédibilité visuelle (notamment silhouettes d'arbres dans les vitrages) pour un coût marginal, idéalement 5–10 % du budget image. Z Warp (rayons ciblés en escargot, matrices adaptatives) est une piste différée [#94](https://github.com/glaby91/moteur3d/issues/94), non implémentée.

| Option | Défaut / effet |
|---|---|
| `M3D_V17_ZREFLECT` | ON si Escargot est désactivé ; 0 désactive les vitrages planaires, l'eau reste active |
| `M3D_V17_ZREFLECT_CPU_CULL` | 1, filtrage conservatif miroir |
| `M3D_V17_ZREFLECT_PREPASS` | 0, prépass miroir seul |
| `M3D_V17_DISABLE_Z_PREPASS` | 0, contrôle global (ne pas confondre avec le prépass miroir) |
| `M3D_V17_ZREFLECT_GPU_TIMING` | 1 pour activer les timestamps GPU non bloquants de réflexion native |

Benchmarks : `LANCER_PARCOURS_30S.bat` (DX11/Vulkan/LumaTrace), `LANCER_ZREFLECT_AB.bat` (16 mesures), `LANCER_ZREFLECT_MATRIX.bat` (32 mesures A/B/C/D), `LANCER_LUMATRACE_01_AB.bat` (circuit complet), `LANCER_LUMATRACE_01_PISCINE.bat`. Les scripts téléchargent la scène officielle et vérifient ses empreintes ; le CSV mesure les FPS, la sélection/soumission CPU, le temps GPU cumulé des reflets et les triangles par plan. SYSTEM_INFO.json identifie le matériel, la compilation et les options.

Sources : [validation C](v17/docs/CSP001_ZREFLECT_V17023_VALIDATION.md), [matrice A/B/C/D](v17/docs/CSP001_ZREFLECT_V17022_MATRIX.md), [module adaptatif](v17/docs/LUMATRACE_ADAPTIVE_001.md). La CI principale vérifie les caches de la scène V17.631, les sélections, les quatre configurations et la parité pixel par pixel sur quatre vues WARP, ainsi que les plans de benchmark et les commandes d'exploration. L'ancien workflow exhaustif demeure disponible manuellement ; les tests matériels restent indispensables.

## Z Material et Z Atmosphere — état actuel

Z Material 001 améliore la restitution des métaux opaques non émissifs par pondération du diffus et approximation directionnelle de l'environnement ; les chemins optiques spéciaux sont conservés. DX11 et LumaTrace partagent le shader, Vulkan possède son implémentation. Le correctif ne crée ni rayon, ni caméra, ni lecture de texture ou tampon GPU supplémentaire. Le gain de cohérence visuelle constaté en V17.030 ne clôt pas L03 ; les 31 850 496 cas du [benchmark synthétique](v17/materials/benchmark_8192.py) ne mesurent ni FPS réels ni fidélité de l'image complète. Comparer avec `LANCER_SANS_ZMATERIAL.bat` (variable `M3D_V17_ZMATERIAL=0`).

Z Atmosphere 002 est une passe additive de grains lumineux, pas une simulation volumétrique physique ni un brouillard. Désactivée par défaut ; `LANCER_ZATMOSPHERE.bat` ou `M3D_V17_ZATMOSPHERE=1` l'active ; gain par défaut 0,002. Aucun nouveau rayon BVH4, coût GPU à mesurer. [Description et limites](v17/docs/ZATMOSPHERE_001.md).

## DirectX 11 — R001 validé sur HD620 (V17.025)

Branche de développement validée, intégrée au moteur principal master V17.029. R001 reste ON par défaut pour DX11 Raster (A/B : `M3D_V17_DX11_R001=0`). AABB conservatif, masques partagés profondeur/couleur, filtrage des lumières hors champ ou sans énergie, suppression des lectures d'ombre à daylight nul, contrôles des limites. Cette optimisation R001 ciblait DX11 Raster ; les changements ultérieurs du shader partagé (L01/L02, Z Material) bénéficient également à LumaTrace. Aucun changement de scène dû à R001.

Benchmark HD620, 1366×768, MSAA 2x, 4 × 90 images OFF/ON/ON/OFF, trajectoire déterministe, preview matériel avec readback : **14,3576 → 16,7388 FPS (+16,59 %)** ; GPU draw 55,94 → 44,20 ms ; 12 captures PNG identiques par indice. CI Windows et huit tests WARP jour/nuit réussis. [Rapport R001](v17/docs/DX11_R001.md) · [Données comparatives](v17/docs/benchmarks/DX11_R001_COMPARAISON.csv) · [Compilation validée](https://github.com/glaby91/moteur3d/actions/runs/46008251282).

**Décision historique du 27/11/2026 (avant L01–L03) :** R002 différé. Conserver Geometry Prep, ordre des triangles, rendu indexé, instancing et Z Prepass ; aucune réorganisation de géométrie sans preuve préalable. Ombres GPU, backface sélectif, Z Light par tuiles, compression et transparences restent des pistes différées. Simulations et 3–5 vérifications avant toute compilation d'une future modification. Fusionner sur master uniquement après décision explicite et contrôles de non-régression.

## Architecture modulaire

V16 et V17 assemblent les mêmes modules partagés ; la V17 n’est pas une deuxième copie indépendante du noyau. [`engine/render_modules.json`](engine/render_modules.json) sert de registre commun : identifiant, révision, sources, dépendances et caractère optionnel de chaque module. Une correction ciblée doit incrémenter le module concerné plutôt que modifier un numéro global sans traçabilité.

Le découpage récent place l’orchestration de l’interface dans `v17/moteur3d_v17_qt.cpp` et les chemins de rendu dans des fichiers distincts :

- `v17/moteur3d_v17_render.cpp` : orchestration partagée et préparation du rendu ;
- `v17/moteur3d_v17_render_cpu.cpp` : ray tracing CPU et GI ;
- `v17/moteur3d_v17_render_compute.cpp` : dispatch du backend Compute ;
- `v17/moteur3d_v17_render_d3d11.cpp` : raster DX11 ;
- `v17/moteur3d_v17_render_vulkan.cpp` : raster Vulkan ;
- `v17/moteur3d_v17_render_lumatrace.cpp` : interface de rendu LumaTrace ;
- `v17/scene_update_manager.h` : vérification, téléchargement et installation de scène ;
- `v17/diagnostic_dashboard.h` : interface Pip-Boy et pages de diagnostic ;
- `v17/vulkan/m3d_vulkan_resources.*` : durée de vie des buffers, images et mémoires Vulkan.

Le moteur partagé se trouve principalement dans `experiments/2026-10-30-cote-ete-gt/native_v14/src/`. Les modules CPU couvrent intersection, éclairage, matériaux, SIMD, post-traitement et GI. Les backends GPU restent spécialisés. Le registre et les révisions se trouvent dans `engine/render_modules.json` ; les configurations CMake V16/V17 assemblent les mêmes composants.

Détails du découpage : [`v17/README.md`](v17/README.md) · [registre des modules](engine/render_modules.json) · [architecture et validation Vulkan](v17/vulkan/README.md).

## Compiler

### Choisir la plateforme et le mode de compilation

Le moteur et la scène ont des versions indépendantes. Toutes les commandes ci-dessous partent de la racine du dépôt moteur. Installer les outils et SDK nécessaires **avant** d'entrer dans un environnement de simulation sans Internet.

| Plateforme | Architecture | Compilateur / dépendances de référence | Distribution |
|---|---|---|---|
| Windows | x64 | Visual Studio 2022 C++, Qt 6.8.3 Multimedia, SDK Vulkan | Moteur seul en CI ; scène locale ou téléchargée séparément |
| Linux | x86_64 | Ubuntu 24.04, GCC, Ninja, Qt 6.8.3 Multimedia, Vulkan | Package de simulation avec scène vérifiée et bibliothèques Qt |
| macOS | ARM64 Apple Silicon | Xcode/Clang, Ninja, Qt 6.10.3 Multimedia, SDK Vulkan 1.4.363.1 / MoltenVK | Package de développement avec scène, Qt et SDK locaux requis |
| Android | arm64-v8a (tablette), x86_64 (émulateur) | Hôte Linux, Qt 6.10.3 Android + Qt hôte, JDK 17, NDK 27.2.12479018, SDK 36 | APK expérimental avec scène ; cœur natif seul possible sur master |

CMake 3.24 minimum, C++17 et Python 3 (3.12 en CI) pour les outils et ressources générées. Vulkan requiert un périphérique/driver compatible avec le minimum du backend (API 1.3.204). Une compilation réussie ne valide pas le GPU physique.

**État des correctifs de packaging :** les options de compilation sans scène et le portage Android sont intégrés à `master`. Voir [politique desktop](v17/docs/SCENE_BUILD_POLICY.md) et [politique Android](experiments/android-vulkan/SCENE_BUILD_POLICY.md). Les builds master Windows Vulkan, Linux Vulkan, macOS MoltenVK et Android sont récapitulés dans le bilan d’audit en tête du README ; la validation Android émulateur a réussi sur le commit du PR et le run master correspondant est lié dans le tableau.

| Option CMake (master) | Défaut | Effet |
|---|---|---|
| `V17_BUNDLE_SCENE` | ON | Copie benchmark-civic si disponible ; OFF pour un moteur seul. |
| `V17_REQUIRE_SCENE` | OFF | ON : exige une scène locale valide ; nécessite BUNDLE=ON. |
| `V17_SCENE_SOURCE_DIR` | vide | Dossier extrait contenant scene.json, pas le ZIP ni son dossier parent. Un ancien chemin historique absent n'est plus bloquant en mode facultatif. |
| `M3D_REQUIRE_VULKAN` | ON dans les exemples | ON : exige le backend Vulkan à la configuration. |
| `CMAKE_BUILD_TYPE` | Release recommandé pour les benchmarks | Générateur monoconfiguration Ninja ; Visual Studio utilise --config Release. |
| `CMAKE_PREFIX_PATH` | Selon installation | Racine Qt du compilateur et de l'architecture sélectionnés. |

Pour le moteur seul sur master, utiliser `-DV17_BUNDLE_SCENE=OFF -DV17_REQUIRE_SCENE=OFF` dans un dossier de build neuf. Pour un build de simulation hors ligne, extraire au préalable [la scène officielle V17.634](https://github.com/glaby91/moteur3d-scene/releases/tag/scene-reflect-V17.634), conserver l'arborescence complète des ressources et passer `-DV17_SCENE_SOURCE_DIR=/chemin/benchmark-civic -DV17_BUNDLE_SCENE=ON -DV17_REQUIRE_SCENE=ON`. La CI vérifie les SHA-256 des publications avant utilisation. CMake ne télécharge pas automatiquement les assets. Les petites scènes historiques du dépôt restent présentes ; « moteur seul » signifie ici sans la grande scène benchmark-civic.

### Windows x64 — Visual Studio 2022

Installer la charge de travail C++ desktop de Visual Studio, Qt 6.8.3 MSVC x64 avec Multimedia, CMake, Python et Vulkan SDK (version de référence CI : 1.4.309.0). Depuis PowerShell, adapter les chemins :

```powershell
git switch master
cmake -S v17 -B build-windows -G "Visual Studio 17 2022" -A x64 `
  -DCMAKE_PREFIX_PATH="C:/Qt/6.8.3/msvc2022_64" `
  -DM3D_REQUIRE_VULKAN=ON -DV17_BUNDLE_SCENE=OFF -DV17_REQUIRE_SCENE=OFF
cmake --build build-windows --config Release --parallel 4 --target moteur3d_v17
```

Pour compiler avec la scène (y compris sur un ancien commit), utiliser un autre dossier de build et remplacer les options de scène par `-DV17_SCENE_SOURCE_DIR="C:/scenes/V17.634/benchmark-civic"` ; sur master ajouter `-DV17_BUNDLE_SCENE=ON -DV17_REQUIRE_SCENE=ON`. Déployer les DLL et plugins Qt avec windeployqt du même Qt pour une distribution autonome ; copier le catalogue `v17/materials/zmaterial8192.json` dans materials/ à côté de l'exécutable si absent. Le workflow officiel réalise le packaging complet. Les scènes CI épinglées V17.631 (optique), V17.633 (émission) et V17.634 (atmosphère) restent séparées du paquet officiel Windows.

[Workflow Windows](https://github.com/glaby91/moteur3d/actions/workflows/build-main-v17.yml) · [Build 14 correctif](https://github.com/glaby91/moteur3d/actions/runs/46199017997).

### Linux x86_64 — Vulkan natif

Sur Ubuntu 24.04, installer Qt 6.8.3 GCC x64 avec Multimedia et les dépendances :

```bash
sudo apt install build-essential cmake ninja-build python3 libvulkan-dev glslang-tools vulkan-tools mesa-vulkan-drivers libgl1-mesa-dev libegl1-mesa-dev libxkbcommon-dev libxkbcommon-x11-0 libxcb-cursor0 libxcb-icccm4 libxcb-image0 libxcb-keysyms1 libxcb-render-util0 libxcb-xinerama0 libxcb-xinput0 libpulse0
git switch master
export QT_ROOT_DIR="$HOME/Qt/6.8.3/gcc_64"
cmake -S v17 -B build-linux-local -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" \
  -DM3D_REQUIRE_VULKAN=ON -DV17_BUNDLE_SCENE=OFF -DV17_REQUIRE_SCENE=OFF
cmake --build build-linux-local --parallel 4 --target moteur3d_v17
```

Pour la simulation hors connexion, utiliser un nouveau dossier de build, ajouter `-DV17_SCENE_SOURCE_DIR="$HOME/scenes/V17.634/benchmark-civic"` et passer BUNDLE et REQUIRE à ON. Sur les anciens commits antérieurs à cette intégration, le chemin explicite de scène est obligatoire. Lancer le binaire avec un chemin de scène explicite ; prévoir Qt/ICU/XCB/TLS et le pilote Vulkan adaptés. Le package CI contient ces bibliothèques Qt et la scène ; il n'est pas équivalent à une simple sortie CMake.

[Workflow Linux](https://github.com/glaby91/moteur3d/actions/workflows/build-linux-vulkan.yml) · [Build 14 réussie](https://github.com/glaby91/moteur3d/actions/runs/46199018059) · [Guide Linux](v17/docs/LINUX_VULKAN.md).

### macOS ARM64 — Vulkan / MoltenVK

Installer Xcode et ses outils en ligne de commande, CMake, Ninja, Python, Qt 6.10.3 macOS avec Multimedia et le SDK LunarG Vulkan 1.4.363.1. Adapter les chemins ci-dessous (le SDK fournit MoltenVK) :

```bash
git switch master
export QT_ROOT_DIR="$HOME/Qt/6.10.3/macos"
export VULKAN_SDK="/chemin/vers/VulkanSDK/1.4.363.1/macOS"
export PATH="$VULKAN_SDK/bin:$PATH"
cmake -S v17 -B build-macos-local -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT_ROOT_DIR" \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=13.0 \
  -DM3D_REQUIRE_VULKAN=ON -DV17_BUNDLE_SCENE=OFF -DV17_REQUIRE_SCENE=OFF
cmake --build build-macos-local --parallel 4 --target moteur3d_v17
```

Pour une simulation hors ligne, mêmes options de scène que Linux, dans un dossier neuf. Sur les anciens commits antérieurs à cette intégration, fournir le chemin de scène explicitement. Pour exécuter le package macOS de CI avec sa scène intégrée, exporter QT_ROOT_DIR et VULKAN_SDK puis lancer `./lancer.sh benchmark-civic/scene.json`. Package développeur non signé/non notarisé, pas un .app autonome ; présentation QImage, validation CI hors écran.

[Workflow macOS](https://github.com/glaby91/moteur3d/actions/workflows/build-macos-vulkan.yml) · [Build 14 réussie](https://github.com/glaby91/moteur3d/actions/runs/46199018001) · [Guide macOS](v17/docs/MACOS_VULKAN.md).

### Android ARM64 — portage expérimental pour tablettes

Ne pas utiliser le CMake desktop v17 comme point d'entrée APK. Le portage utilise `experiments/android-vulkan/CMakeLists.txt` avec le cœur V16/V17 partagé et Vulkan, sur master. Pour reproduire l'environnement CI Linux, installer Qt 6.10.3 desktop GCC et Android arm64-v8a (ou x86_64 pour l'émulateur), JDK 17, Python 3.12, Ninja, glslangValidator et spirv-val. Installer préalablement via sdkmanager les packages `platform-tools`, `platforms;android-36`, `build-tools;36.0.0`, `ndk;27.2.12479018`. Le manifeste de cette application cible API 36 (minimum 36) ; la configuration NDK de référence emploie android-35.

```bash
git switch master
export QT_HOST_PATH="$HOME/Qt/6.10.3/gcc_64"
export QT_ROOT_DIR="$HOME/Qt/6.10.3/android_arm64_v8a"
export ANDROID_HOME="$HOME/Android/Sdk"
export ANDROID_NDK_ROOT="$ANDROID_HOME/ndk/27.2.12479018"
export ABI=arm64-v8a

# Coeur natif seul : ni APK, ni scene, ni telechargement de scene.
"$QT_ROOT_DIR/bin/qt-cmake" -S experiments/android-vulkan -B build-android-core -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DQT_HOST_PATH="$QT_HOST_PATH" \
  -DANDROID_SDK_ROOT="$ANDROID_HOME" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
  -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-35 \
  -DQT_ANDROID_BUILD_ALL_ABIS=OFF -DQT_ANDROID_ABIS="$ABI" \
  -DCSE_ANDROID_NATIVE_ONLY=ON
cmake --build build-android-core --target moteur3d_v16_core --parallel 3
```

**APK hors connexion :** disposer des deux fichiers officiels V17.634, V17-scene.zip et SCENE_VERSION.json (non modifiés), dans un dossier local. Préparer les assets :

```bash
export PACKAGE_DIR="$PWD/android-package"
python3 experiments/android-vulkan/stage_assets.py "$PACKAGE_DIR" \
  --scene-dir "$HOME/scenes/downloads"
```

Cette commande contrôle les SHA-256, extrait la scène complète, compile et valide les SPIR-V et génère l'index des assets sans curl. `--offline` seul utilise le cache scene-download situé à côté du dossier de package. Sans ces options, la préparation télécharge les fichiers en ligne.

Ensuite reproduire l'étape **Set landscape in the matching Qt manifest** du [workflow Android épinglé](https://github.com/glaby91/moteur3d/blob/0ecfc7499ef731acea3f1400cc1bff3f5be27dc2/.github/workflows/build-android-vulkan.yml) : copier le manifeste Qt en remplaçant l'orientation par sensorLandscape et QtActivity par org.csewarp.androidprobe.WarpActivity, copier WarpActivity.java à l'emplacement prévu. L'étape est indispensable à la reproduction du package expérimental CI (notamment tests de navigation). Configurer et construire :

```bash
"$QT_ROOT_DIR/bin/qt-cmake" -S experiments/android-vulkan -B build-android-apk -G Ninja \
  -DCMAKE_BUILD_TYPE=Debug -DQT_HOST_PATH="$QT_HOST_PATH" \
  -DANDROID_SDK_ROOT="$ANDROID_HOME" -DANDROID_NDK_ROOT="$ANDROID_NDK_ROOT" \
  -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=android-35 \
  -DQT_ANDROID_BUILD_ALL_ABIS=OFF -DQT_ANDROID_ABIS="$ABI" \
  -DQT_ENABLE_VERBOSE_DEPLOYMENT=ON -DCSE_ANDROID_PACKAGE_DIR="$PACKAGE_DIR" \
  -DCSE_ANDROID_BUILD_ID="$(git rev-parse HEAD)"
cmake --build build-android-apk --target cse_android_probe --parallel 3
cmake --build build-android-apk --target apk --parallel 2
python3 experiments/android-vulkan/check_package.py apk \
  build-android-apk/android-build/cse_android_probe.apk "$ABI" "$PACKAGE_DIR"
```

Pour l'émulateur, utiliser ABI=x86_64 et Qt android_x86_64 dans un répertoire de build séparé. Les SDK, composants Gradle/Maven et outils doivent déjà être disponibles pour une compilation totalement hors connexion ; l'APK produit contient la scène et n'a pas besoin de la télécharger pour démarrer. La compilation de l'APK est distincte de la validation KVM/Vulkan sur émulateur ou tablette physique.

[Build Android 11 correctif](https://github.com/glaby91/moteur3d/actions/runs/46199090572) · [Politique de compilation Android](https://github.com/glaby91/moteur3d/blob/0ecfc7499ef731acea3f1400cc1bff3f5be27dc2/experiments/android-vulkan/SCENE_BUILD_POLICY.md).

### VS Code / CMake Tools — erreur scene.json

Si CMake Tools affiche `V17 scene package is missing scene.json`, contrôler la branche et le chemin de scène. Pour un ancien commit ou une simulation complète, configurer dans .vscode/settings.json (exemple macOS, adapter le chemin sous Windows/Linux) :

```json
{
  "cmake.sourceDirectory": "${workspaceFolder}/v17",
  "cmake.configureSettings": {
    "V17_SCENE_SOURCE_DIR": "/chemin/vers/benchmark-civic"
  }
}
```

Sur master, remplacer configureSettings par `{"V17_BUNDLE_SCENE": "OFF", "V17_REQUIRE_SCENE": "OFF"}` pour compiler sans la grande scène. Exécuter **CMake: Delete Cache and Reconfigure** après un changement de chemin, de branche ou de toolchain. Préférer un dossier de build neuf par OS et par mode : ne pas recycler un dossier contenant déjà une scène pour constituer une archive moteur seul. Pour le lancement d'une simulation, conserver l'ensemble du dossier benchmark-civic et de ses ressources, et vérifier la révision dans SCENE_VERSION.json.

[Politique de compilation desktop](https://github.com/glaby91/moteur3d/blob/7c22d0d2c0976beb922b0a8f874c15043caf2fcf/v17/docs/SCENE_BUILD_POLICY.md). Les procédures locales ne remplacent pas les tests ni le packaging des workflows GitHub.

## Benchmarks en ligne de commande

Le paquet Windows fournit `LANCER_BENCHMARK.bat`, qui appelle `moteur3d_v17_campaign.exe` sans ouvrir l’interface. Les commandes s’exécutent depuis le dossier extrait. Les chemins d’entrée/sortie peuvent être relatifs à ce dossier.

### Campagne Full Benchmark multi-backend

```bat
LANCER_BENCHMARK.bat "benchmark-civic\scene.json" "results\full" --full-benchmark --all-scenes --include-cpu --rounds 6 --frames 12 --warmup 2
```

La matrice compare DX11 Raster (pipelines de lecture à 1/2/3 tampons), Vulkan Raster et LumaTrace aux mêmes tailles raster, puis Compute DX11, CPU ray tracing PBR direct et GI CPU à 2 et 4 rebonds dans un groupe de diagnostic basse résolution. Les cas CPU/Compute ne sont pas présentés comme comparables en FPS aux images raster 1366×768 et 1920×1080.

### Options de campagne (`moteur3d_v17_campaign.exe`)

La syntaxe complète est :

```text
moteur3d_v17_campaign scene.json outdir [--full-benchmark] [--rounds N] [--frames N] [--warmup N] [--all-scenes] [--include-cpu] [--smoke] [--simulation] [options raster]
```

| Option | Effet / valeurs |
|---|---|
| `--full-benchmark` | Lance la matrice étendue des backends ci-dessus. |
| `--rounds N` | Nombre de séries indépendantes, de 1 à 30 (défaut 6). |
| `--frames N` | Images mesurées par série, de 2 à 240 (défaut 12). |
| `--warmup N` | Images d’échauffement par série, de 0 à 20 (défaut 2). |
| `--all-scenes` | Parcourt les scènes de benchmark distribuées. Sans cela, utilise seulement le fichier scène fourni. |
| `--include-cpu` | Ajoute le profil de threads CPU et le diagnostic Compute DX11 hors Full Benchmark. |
| `--smoke` | Contrôle court : une scène, 320×180, 2 séries de 2 images et 1 image d’échauffement. Ignore `--all-scenes` et `--include-cpu`. Incompatible avec `--simulation`. |
| `--simulation` | Réduit les textures à 256 px, utilise 256×144 / 480×270 et fixe 2 séries, 2 images, 1 échauffement. Contrôle fonctionnel, pas une mesure de FPS matérielle. |
| `--raster-msaa N` | MSAA 1, 2, 4 ou 8. |
| `--raster-anisotropy N` | Filtrage anisotrope 1, 2, 4, 8 ou 16. |
| `--raster-lod-percent N` | Qualité/distance LOD, 50 à 200 %. |
| `--raster-culling 0\|1` | Désactive/active le culling de frustum. |
| `--raster-lod-enabled 0\|1` | Désactive/active le LOD dynamique. |

Chaque exécution crée un sous-dossier horodaté avec `summary.json`, `campaign_results.csv`, `campaign_frames.csv`, `campaign_report.html` et les PNG de référence disponibles. Le cas LumaTrace non pris en charge est marqué `skipped` plutôt que compté comme échec de toute la scène.

### Benchmark DX11 par caméras et captures fixes

```bat
moteur3d_v17_benchmark.exe "benchmark-civic\scene.json" "results\raster" --all-cameras --compare-readback --raster-msaa 2 --raster-anisotropy 8 --raster-lod-percent 85 --raster-culling 1 --raster-lod-enabled 1
```

Options utiles : `--quick` mesure une caméra à 1366×768 (6 images) ; `--smoke` fait un contrôle CI court avec textures réduites ; `--all-cameras` parcourt toutes les caméras ; `--camera-id ID` sélectionne une seule caméra ; `--readback-depth 1|2|3` règle le nombre de tampons GPU/CPU ; `--compare-readback` compare les pixels en 1/2/3 tampons ; `--compare-v16` ajoute les voies V16 Compute HLSL et CPU direct ; `--fhd-stills` produit une capture 1920×1080 ; `--hour H` choisit l’heure entre 0 inclus et 24 exclu. Les cinq options raster sont celles décrites dans le tableau précédent.

Pour un rendu CPU fixe, préciser la caméra et la résolution :

```bat
moteur3d_v17_benchmark.exe "benchmark-civic\scene.json" "results\cpu" --camera-id v7_pool_fresco --hour 14 --cpu-direct-still --cpu-direct-width 960 --cpu-direct-height 540
```

`--cpu-direct-width` et `--cpu-direct-height` acceptent 320 à 1920 pixels. `--cpu-direct-still` nécessite `--camera-id`.

### Trajectoire GPU matérielle DX11

```bat
moteur3d_v17_gpu_trajectory.exe "benchmark-civic\scene.json" "results\trajectory"
```

Ce benchmark Windows cible le GPU matériel, la scène et la caméra de vitrage `v8_glazing_raccords`. Par défaut il mesure une trajectoire de six secondes à 1366×768 sur 90 images ; `--fixed-camera` garde une vue fixe. `--ci-smoke` réduit le test à 640×360 et 4 images pour la CI. Les interrupteurs expérimentaux `--z-prepass=on|off` et `--light-aabb=on|off` permettent une comparaison A/B. Un adaptateur GPU matériel est requis hors `--ci-smoke`.

### Cuisson GI et benchmark V16

```bat
moteur3d_v17_gibake.exe "benchmark-civic\scene.json" "results\scene.m3dgi" --bench "results\gi.json"
moteur3d_v16_benchmark.exe "pavillon01\scene.json" "results\v16" --cpu-only
```

`moteur3d_v17_gibake.exe scene.json cache.m3dgi` calcule puis écrit une table GI CPU. `--smoke` utilise un volume réduit ; `--full-gi` garde la table complète même en smoke ; `--bench report.json` ajoute les médianes de cuisson, relecture disque et interpolation. Le benchmark V16 accepte `--quick` (équivaut à CPU-only rapide) ou `--cpu-only` (désactive le profil GPU Compute HLSL).

### Interpréter les mesures

Les rapports séparent chargement, compilation de scène, textures/PBR, construction BVH et rendu. Ils produisent médiane/P50, P95/P99, dispersion et FPS estimés lorsque le protocole s’y prête. Une construction BVH plus rapide ne signifie pas nécessairement un rendu plus rapide.

Les benchmarks d’aperçu lisent les pixels hors écran : ils ne mesurent ni la présentation native swapchain ni le rafraîchissement de l’écran. Le temps de soumission CPU en affichage direct n’est pas le temps réel d’exécution GPU. La CI Windows peut utiliser WARP, un GPU logiciel ; ses résultats ne prédisent pas les FPS d’une Intel HD 620 ou d’une carte matérielle. Pour comparer deux versions, garder ordinateur, scène, caméra, résolution, backend, qualité et protocole identiques, puis répéter les mesures.

## Validation et limites

Les workflows Windows, Linux, macOS et Android couvrent des builds, des tests de rendu logiciel et des contrôles d’interface ; les runs récents sont listés en tête. Ils ne réalisent pas de campagne FPS sur le GPU physique de l’utilisateur. Une CI verte valide les chemins exécutés sur le runner, pas la fluidité matérielle ni la parité visuelle complète. Vulkan et LumaTrace restent expérimentaux ; les performances matérielles et les coûts de présentation native doivent être vérifiés séparément.

La version **LumaTrace BVH4** est un backend hybride d’éclairage GPU et de réflexions planaires. Elle ne remplace pas le moteur CPU complet et ne constitue pas encore un path tracer multi-rebonds. Les résultats de benchmark doivent donc être lus comme des chemins distincts, pas comme une comparaison de qualité physique universelle.

## Organisation du dépôt

- `v17/` : interface, intégration V17, backends, shaders, gestionnaire de scène et outils.
- `v16/` : exécutable historique, benchmark et configuration du noyau partagé.
- `engine/render_modules.json` : registre des modules partagés, versions et dépendances.
- `v17/materials/` : catalogue Z Material 8192, précontrôles et benchmark numérique synthétique.
- `scenes/v16/` : scènes/fixtures internes de test et benchmark ; la scène civique de référence est publiée séparément ; elle peut être copiée dans une sortie CMake locale, mais pas dans le paquet officiel moteur.
- `experiments/` : code moteur partagé et prototypes conservés pour comparaison.
- `.github/workflows/` : compilation, tests de chargement/rendu, packaging et publication des artefacts.
- `docs/` et `v17/docs/` : architecture, validation, outils et protocoles de benchmark.

Références : [Guide moteur V17](v17/README.md) · [Full Benchmark](v17/docs/FULL_BENCHMARK.md) · [Version moteur](v17/version.json) · [Pistes d’optimisation raster](v17/docs/RASTER_PERFORMANCE_ROADMAP.md).

## Benchmark de déplacement de 30 secondes

1. Placer `LANCER_PARCOURS_30S.bat` à côté de `moteur3d_v17.exe`, dans le package Windows V17 décompressé avec ses DLL et ses plugins Qt. Le même BAT se réutilise à chaque campagne. [Télécharger le lanceur](https://raw.githubusercontent.com/glaby91/moteur3d/master/v17/tools/LANCER_PARCOURS_30S.bat).
2. Double-cliquer sur le BAT. Le paquet actuel inclut le script PowerShell, `route30.exe` et le noyau partagé utilisé par l’exploration. Un BAT téléchargé seul récupère le script sur GitHub. Le script consulte la dernière publication de `glaby91/moteur3d-scene`, télécharge `V17-scene.zip` au premier lancement et affiche la révision chargée. La scène du package peut être absente ou incomplète. Le benchmark extrait sa propre copie avec les textures. Il conserve les archives dans `benchmark-tools/archives`, en contrôle la taille et le SHA-256 à chaque lancement et télécharge à nouveau toute archive incomplète. [Publications de la scène](https://github.com/glaby91/moteur3d-scene/releases/latest).
3. Pendant la campagne, garder la fenêtre de rendu visible. À la fin, récupérer `benchmark-results/parcours30-<date>.zip`. Il contient `SCENE_VERSION.json` et `resultats.csv`. Si un backend échoue, sa ligne indique l’erreur, les autres parcours continuent et le ZIP conserve les mesures réussies.

DX11 Raster, Vulkan Raster et LumaTrace présentent directement les images dans une fenêtre de **1280 × 720 pixels**, via DXGI ou la swapchain Vulkan. Dans le parcours actuel, la synchronisation verticale est désactivée (intervalle DXGI 0 et mode Vulkan IMMEDIATE demandé). Le benchmark ne doit pas comparer silencieusement un backend plafonné par VSync à un autre non plafonné. Le benchmark contrôle à chaque image que le moteur rapporte zéro tampon de relecture. Les trois passages suivent le même mouvement latéral sinusoïdal devant la piscine et la fresque, à 14 h 45. Chacun commence par deux images d’échauffement avant les 30 secondes chronométrées.

Dans le CSV, `frames_completed_30s` compte les appels de présentation réussis avant la fin des 30 secondes et `fps_30s` vaut ce nombre divisé par 30. `mean_render_ms` mesure le temps écoulé côté application, y compris l’attente éventuelle de présentation et la dernière image commencée. Les mesures valides portent `presentation=native_swapchain`, `vsync=off` et `readback_buffers=0`. L’ancien parcours utilisait 1000 × 680 avec relecture GPU vers CPU. Le changement simultané de résolution et de présentation empêche d’en déduire le coût de la copie seule.

La préparation des triangles statiques est **activée par défaut** dans l’exploration et dans ce parcours pour DX11, Vulkan et LumaTrace. Elle a lieu avant les 30 secondes chronométrées. Dans `resultats.csv`, `geometry_prep_requested=on` indique la demande et `geometry_prep_enabled=true` confirme son application par le backend. `geometry_source_vertices` et `geometry_unique_vertices` comptent les sommets avant et après préparation. `geometry_index_count` donne le nombre d’indices du maillage préparé. Les compteurs restent vides si le backend échoue.

**Validation du 26 novembre 2026.** Sur la scène V17.629, le parcours piscine de 30 s en 720p a confirmé `geometry_prep_enabled=true` et `readback_buffers=0` pour les trois backends. DX11 a présenté 691 images (23,03 FPS), Vulkan 884 (29,47 FPS) et LumaTrace 815 (27,17 FPS). Ces valeurs correspondent à un passage historique par backend sur la machine de test, avec le protocole de cette révision ; elles ne sont pas des mesures du parcours actuel VSync OFF ni du profil Ultra V17.031. [Révision du parcours validé](https://github.com/glaby91/moteur3d/commit/900bf11df4833e881141682741ae814202cf2403).

Pour comparer avec la préparation désactivée, enregistrer le script à côté du BAT et lancer `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\route30.ps1 -Root . -GeometryPrep off` depuis ce dossier. Les deux modes utilisent le même exécutable et le même parcours. [Script du parcours](https://raw.githubusercontent.com/glaby91/moteur3d/master/v17/tools/route30.ps1).

## Audit historique et registre des optimisations — 26 novembre 2026

**Archive de l'état au 26/11, non feuille de route active :** les validations et décisions plus récentes du début de ce README priment (notamment L01/L02 résolues et L03 partiel). Les anciennes mesures sont conservées sans les réinterpréter.

**Périmètre :** origines BASIC (2019), premiers moteurs HTML/JavaScript d’octobre 2026, V9–V13.16, portage natif V14–V15, V16 et V17 jusqu’à V17.010. Audit documentaire et statique, sans nouvelle compilation ni mesure. Les résultats anciens restent liés à leur scène, leur matériel et leurs paramètres. Ce registre distingue les acquis, les prototypes, les essais décevants et les propositions ; il ne certifie pas la présence de chaque optimisation dans la tête actuelle.

### Historique algorithmique

| Génération | Travaux et enseignements |
|---|---|
| BASIC 2019 | Triangles, couleurs, éclairage, lecture BMP ; patrimoine conservé. |
| HTML initial (18 octobre) | Canvas, tri par profondeur moyenne, 32 buffers RGB565, prévisions N+1 à N+5, collisions simplifiées, patrouille. Les buffers futurs ne sont pas des rendus complets validés. |
| Anti-stuttering | Tuiles 16×16, réutilisation des régions stables lorsque caméra et lumière sont fixes ; pré-rendu concurrent et reprojection Z désactivés après artefacts. Le compteur de copie Canvas (~40 ms) ne mesure pas la reprojection seule. |
| V3–V4 | Carte Z lumineuse unique, cache statique, PCF, interpolation de deux cartes d'ombre pour stabiliser le mouvement. |
| V5 | Z-buffer caméra par pixel, clipping proche, framebuffer RGBA ; test d'inversion de 2 310 triangles : 0 pixel différent sur 76 800 pour la pose testée. |
| V6–V7 | Stress de tessellation ×10 (24 100 triangles), arbre détaillé, PCF 4×4, lissage de contours optionnel ; réutilisation du maillage natif pour les ombres. |
| V8–V8.1 | RGB565, mipmaps 8–4096, UV perspective-correctes, filtrage, LOD par tuile et face ; suppression de subdivisions coplanaires ; Z puis texturage des seuls pixels visibles. |
| V9–V9.2 | Ray casting analytique, BVH, candidats par tuile, un rayon par pixel interne ; arrêt anticipé PCF, cache matériaux, suppression d'allocations, LUT de brouillard ; ciel interpolé et résolution interne optionnelle. |
| V9.3 | Banc N+1 Web Workers synthétique, étude du rendu par frontières de visibilité, cache de surfaces et reprojection contrôlée. |
| V11–V13.16 | Scènes Côte été GT/restomod, nombreuses révisions HTML, modes FHD/upscale, contrat de backend CPU V13.15, workers V13.16 ; détail de chaque diff intermédiaire restant à auditer. |
| V14–V15 | C++/Qt/Win32, BVH, tuiles multicœurs, SIMD AVX2/FMA3, AABB, PBR/HDR, débruitage, Compute HLSL, DX11 raster, détection DXR. |
| V16 | Scènes modulaires, matériaux PBR, GGX/Schlick, espace linéaire, ACES/sRGB, GI CPU/GPU, cache indirect à demi-résolution, comparaison des backends. |
| V17 | Exploration, instancing, LOD, Z-prepass, light culling, sondes et tables GI, Vulkan, présentation GPU native, LumaTrace BVH4, cache de radiance, préparation géométrique indexée, scène séparée et versioning modulaire. |

Archives : [HTML et expérimentations](experiments/), [V9.2 archivée](https://github.com/glaby91/moteur3d/tree/archive/master-v9-before-warp-v17-261114), [V11–V13.16](experiments/2026-10-30-cote-ete-gt/), [audit V15](docs/audits/AUDIT_GLOBAL_MOTEUR3D_V15_2026-11-06.md), [audit V17 du 14 novembre](docs/audits/AUDIT_GLOBAL_CSE_WARP_FONCTIONNALITES_OPTIMISATIONS_2026-11-14.md), [audit du 18 novembre](docs/AUDIT_GLOBAL_MOTEUR3D_2026-11-18.md).

### Résultats historiques à préserver

| Expérience | Résultat | Limite / décision |
|---|---|---|
| V8.1 Z puis textures | 1 911 → 925 ms à 800×600 ; Z identique, erreur couleur max 2/255 | DOM/Canvas simulé ; conserver séparation visibilité/shading. |
| V9.1 shading | 5 824 → 5 039 ms | Banc simulé ; conserver les courts-circuits exacts et caches. |
| V9.2 demi-résolution | 10 932 → 2 915 ms à 1920×1200 affiché | Banc simulé, perte de résolution interne assumée. |
| N+1, i5-7200U | 3 758 ms sans worker ; 4 428 / 4 904 / 5 733 ms avec 1/2/3 workers | Charge synthétique concurrente, pas de vraies images candidates ; ne pas multiplier les workers aveuglément. |
| Rapture CPU FHD | 21,14 / 11,33 / 6,10 / 5,98 s avec 1/2/4/8 threads | Seulement ~2 % gagnés de 4 à 8 ; pool adapté au matériel. |
| AABB rejet anticipé | 12–16 % sur un relevé | Reprofiler le chemin actuel. |
| Feuilles AVX2 de 8 triangles | ~33 % de tests d'objets supplémentaires, gain non convaincant | Ne pas généraliser ; comparer feuilles sœurs et scalaire. |
| CPU GI Pavillon FHD | 4,03 s à 1 spp ; 15,87 s à 4 spp ; 94,91 s à 16 spp/2 rebonds | Le grain à 64 spp restait signalé ; débruitage guidé à étudier. |
| Triple buffering | +3,84 % débit moyen ; latence P50 35,60 → 91,58 ms | Ne pas imposer en exploration. |
| Z-prepass HD620, 1366×768 MSAA2 | GPU draw 64,41 → 39,94 / 41,18 ms ; débit calcul +50–52 % | Trois PNG identiques par campagne ; trajet ciblé, pas toutes caméras. |
| Multirésolution périphérique | ~12 % sur WARP dans une variante avec artefacts | Sous le seuil historique de 15 %, pas de généralisation. |
| Parcours 30 s, 720p, scène V17.629 | DX11 23,03 FPS ; Vulkan 29,47 FPS ; LumaTrace 27,17 FPS | Mesure documentée le 26/11, un passage par backend, préparation ON et zéro readback ; pas une comparaison ON/OFF. |

Sources : [V8.1](experiments/2026-10-19-v8-1-optimized-raster/README.md), [V9.2](experiments/2026-10-19-v9-2-fast-sky-16x10/README.md), [N+1](experiments/2026-10-29-v92-workers-4k-target/README.md), [Z-prepass HD620](docs/performance/V17.432-Z-PREPASS-RESULTATS-HD620-20261113.md), [campagne historique](docs/audits/AUDIT_GLOBAL_CSE_WARP_FONCTIONNALITES_OPTIMISATIONS_2026-11-14.md).

### Registre des pistes d'amélioration

Priorités proposées : P0 = fidélité/robustesse bloquante ; P1 = optimisation prioritaire sans perte visuelle ; P2 = expérimentation ciblée ; R = recherche séparée. Les statuts historiques ne valent pas certification de la V17.010.

| Domaine | Piste | État / action |
|---|---|---|
| Visibilité | Z-buffer, clipping, Z-prepass | Acquis ; conserver test d'invariance à l'ordre des faces opaques, vérifier tous backends. |
| Visibilité | Frustum/AABB, rejet spatial exact, tri opaque front-to-back | P1 : mesurer CPU/GPU, préserver les objets et ombres hors champ utiles. |
| Visibilité | Occlusion hiérarchique (Hi-Z) | P1 : prototype conservateur, repli pour cas ambigus, mesurer le coût. |
| Géométrie | Indexation, préparation statique, buffers persistants | P1 : préparation documentée active DX11/Vulkan/LumaTrace ; A/B à scène et parcours identiques. |
| Géométrie | Instancing, regroupement matériaux, LOD projeté | P1 : vérifier présence et efficacité, sans modifier silhouettes ni transparences. |
| Géométrie | Suppression subdivisions coplanaires redondantes | P1 : préserver normales, UV, matériaux, frontières, collisions et identifiants. |
| Géométrie | Tessellation adaptative près des sources | P2 : mesurer le compromis radiance/coût ; ne pas densifier partout. |
| Lumières | Boucle globale, limite de sources, rejet spatial | P1 : conserver les contributions réelles ; ne pas supprimer des lampes pour afficher un gain artificiel. |
| Lumières | Frustum des sphères d'influence (PR 44) | Prototype ; benchmark sur master actuel. |
| Lumières | Masques par tuile 32×32 (PR 45) | Prototype ; capacité historique 256 sources, mesurer coût CPU/upload. |
| Lumières | Z-light culling / tiled ou clustered lighting | P1 : exploiter profondeur min/max du Z-prepass, vérifier transparences et absence de lumière perdue. |
| Ombres | Cache carte Z, PCF anticipé, interpolation temporelle | P1 : réévaluer les optimisations V4/V9.1, mesurer lectures et stabilité. |
| Matériaux | RGB565 historique, mipmaps, UV, cache PBR disque | P1 : contrôler formats, bande passante, intégrité et cache sans baisser la qualité. |
| Matériaux | Normal mapping, GGX, Fresnel, transmission | P0 : parité et classification eau/verre, normales GLB, texture source, orientation et énergie. |
| Matériaux | Reflet piscine / caméra miroir | P0 : vérifier plan, matrice miroir, projection, clipping, coordonnées et dépendance caméra ; cause non confirmée. |
| Éclairage | Sondes 3D (16×8×16), 25 états horaires, table GI CPU | P2 : vérifier cache et fuites lumineuses, interpolation temporelle et cohérence d'énergie. |
| Éclairage | GI GPU à demi-résolution | P2 : reconstruction guidée par profondeur/normales ; comparer au rendu complet. |
| Éclairage | Débruitage CPU/GPU | P2 : guides albédo/normales/profondeur en HDR avant tone mapping ; préserver les détails. |
| LumaTrace | BVH4, cache de radiance par triangle, quatre rayons diffus déterministes | P1 : profiler premier dispatch et réutilisation ; comparer au CPU de référence. |
| LumaTrace | Regroupement des émissifs en cellules de 4 m, jusqu'à 16 sources d'appoint | P1 : valider projection des lampes, ombres, énergie, éviter double comptage. |
| LumaTrace | Invalidation locale / progressive du cache, jour-nuit | P1 : distinguer géométrie, matériaux, lumière locale et soleil ; cohérence temporelle. |
| LumaTrace | Interpolation de radiance, échantillonnage près des lampes, ombres de contact | P2 : vérifier fuites et discontinuités, budget de rayons fixe. |
| LumaTrace | Transparences, spéculaire, deuxième rebond sélectif | P0 pour transparence ; P2 pour transport additionnel. Pas un path tracer complet. |
| LumaTrace | BVH compact/quantifié, cache disque, calcul asynchrone | P2 : mesurer précision, mémoire, synchronisation et latence. |
| CPU | Pool persistant, ordonnancement des tuiles, localité mémoire | P1 : adapter le nombre de workers au matériel. |
| CPU | SIMD, SoA, AVX2/FMA3, feuilles sœurs, sélection adaptative | P2 : comparer au scalaire, ne pas présumer un gain. |
| GPU | Ressources/shaders persistants, atlas, formats compacts | P1 : mesurer allocations et transferts, éviter recompilation par frame. |
| GPU | Présentation DXGI / Vulkan WSI, zéro readback | Acquis documenté ; vérifier fallback Qt, resize, shutdown, temps GPU et latence écran. |
| GPU | 1/2/3 buffers, staging, UMA, frames in flight | P2 : privilégier fluidité et latence, pas seulement débit. |
| GPU | Vulkan vs DX11, durée de vie des ressources | P1 : profiler les mouvements et le cycle jour/nuit, vérifier absence de fuite. |
| GPU | MSAA, resolve, copy, anisotropie | P1 : instrumenter séparément ; conserver qualité de référence. |
| GPU | Multirésolution périphérique, résolution interne | P2 : options explicites, pas d'activation silencieuse. |
| Temporel | 32 buffers et prédiction N+1–N+5 | R : préférer anticipation ciblée des ressources plutôt que calcul spéculatif concurrent massif. |
| Temporel | Reprojection, régions stables, cache de surfaces | R : validation profondeur/identifiants, désocclusion et repli exact ; éviter les artefacts historiques. |
| Recherche | Rendu par frontières de visibilité | R : prototype analytique réduit, mesurer coût des frontières et pixels ambigus avant extension. |
| Recherche | PHOTON-RT adaptatif | R : le prototype PNG et le mode natif uniforme 25 % sont distincts ; véritable ordonnanceur adaptatif à valider. |
| Recherche | OpenGL, DXR, FPGA/Z80 | R : conserver les prototypes ; DXR détecté mais pas de backend matériel validé ; FPGA nécessite étude des transferts. |
| Scène | Photo2Scene, multivues, Gaussian Splatting | R : reconstruction d'assets distincte du rendu ; vérifier métrique/provenance. |
| Robustesse | Jour/nuit, ciel interpolé, radio asynchrone | P1 : profiler les saccades, découpler les tâches longues et les invalidations. |
| Robustesse | Scènes/versioning/manifestes, tests Release, packaging | P1 : tester réellement le démarrage, les contrôles et les transitions ; ne pas dépendre d'assertions désactivables. |
| Robustesse | Linux, licences et provenance des assets | P2 : qualifier avant distribution. |

Références de recherche : [rendu par frontières](experiments/2026-10-29-v92-workers-4k-target/CONCEPTION_RENDERING_PAR_FRONTIERES.md), [PHOTON-RT](docs/PHOTON_RT_ADAPTIVE.md), [CPU/FPGA](docs/CPU_FPGA_RENDER_BACKEND.md), [roadmap raster](v17/docs/RASTER_PERFORMANCE_ROADMAP.md), [LumaTrace one-bounce](v17/docs/V17_604_LUMATRACE_ONE_BOUNCE.md), [émissifs V17.008](v17/docs/V17_008_LUMATRACE_EMISSIVE_LIGHTS.md).

### Inventaire des PR historiques (77 recensées)

| Famille | Numéros |
|---|---|
| Temporel | 1 |
| CPU/PBR/Compute | 2, 3, 5, 6, 7 |
| Architecture V16 | 8 |
| Photo2Scene | 9–15 |
| Parité CPU/GPU | 16–20 |
| Exploration DX11/OpenGL | 21, 22 |
| Cache PBR/ombres | 23 |
| Présentation/versioning | 26 |
| GI et énergie | 27, 28, 30, 31 |
| Navigation/distribution | 29, 32 |
| Scène | 33, 35–38, 40, 43, 46, 49 |
| Raster/lumières | 39, 41, 42, 44, 45 |
| Z-prepass | 47, 48 |
| HUD/audio/navigation | 51, 52, 53, 55 |
| Anomalies | 56–60 |
| Profilage/multirésolution | 61–63 |
| Promotion master/enseigne | 64, 65 |
| Vulkan/présentation native | 69, 71–73 |
| Scène/GI/matériaux | 74–77 |
| Versioning/HUD/radio | 78 |
| LumaTrace et consolidation | 82–88 |
| Préparation géométrique | 89, 90 |

[Liste complète des pull requests](https://github.com/glaby91/moteur3d/pulls?q=is%3Apr). Une PR ouverte peut avoir été reprise dans une branche cumulative : vérifier son diff et son ascendance avant réintégration. L'inventaire n'est pas une revue ligne par ligne des 77 diffs.

### Feuille de route proposée

1. Geler la référence moteur/scène/build et reproduire les anomalies de lumière, réflexion piscine et transparence.
2. Comparer préparation géométrique ON/OFF et Z-prepass ON/OFF sur le même parcours de 30 s, puis élargir à plusieurs caméras.
3. Mesurer le Z-light culling et les masques de lumières par tuile avec contrôle strict de fidélité.
4. Profiler l'invalidation LumaTrace au cycle jour/nuit ; expérimenter la mise à jour locale sans blocage.
5. Réduire le coût de shading et de bande passante à qualité constante ; contrôler les temps GPU réels, P50/P95/P99 et latence de présentation.
6. Reprendre PHOTON-RT, rendu par frontières et reprojection dans des branches de recherche isolées ; ne les promouvoir qu'après validation visuelle et matérielle.

Objectif historique HD620 : 40–45 FPS (budget ~25–22,2 ms par image), non acquis ; aucune cible chiffrée de fidélité physique ni de FPS n'est garantie en Ultra. Objectif historique 4K/100 FPS : 10 ms par image, recherche à long terme sur matériel adapté. Aucun gain futur ne doit être annoncé avant mesure. Ne pas additionner les gains de campagnes hétérogènes ni assimiler WARP logiciel à un GPU matériel.

État relevé le 26/11 : [code V17.010](https://github.com/glaby91/moteur3d/commit/ef5461e06a9b4326620f451575b1599f70426066), [PR 90 / V17.009](https://github.com/glaby91/moteur3d/pull/90), scène [V17.629 build 42](https://github.com/glaby91/moteur3d-scene/releases/tag/scene-V17.629-42). Le code le plus récent ne constitue pas à lui seul une preuve de publication d'un package validé.

### V17.026 — correctif matériaux émissifs DX11/LumaTrace
Les déclarations d'émission de la scène sont désormais transmises au shader raster partagé. [Rapport et tests](v17/docs/DX11_EMISSION_V17026.md). R001 reste actif ; cette note décrit l'état à la V17.026, supersédé par les évolutions V17.028 à V17.031.

## V17.037 — LT2 V15 / MEMORY 004

Windows : LT2 V15 est sélectionné par défaut dans LumaTrace ; décocher la case LT2 pour comparer à LT1. Les optimisations MEMORY 004 restent communes. Le lanceur unique CSE_WARP.bat conserve les outils historiques, le catalogue en ligne et les benchmarks rapides Intel (7) / NVIDIA (8). L'option 9 donne accès à GPU Analyzer 005 autonome. Le benchmark rapide résout la scène V17.634 dans un chemin local indépendant avant les mesures. Les ZIP de rendu et de compteurs sont conservés localement puis envoyés au dépôt privé configuré. Le catalogue historique conserve ses scénarios LT1. Les ports Linux/macOS/Android et les paramètres de présentation existants sont conservés.

Référence matérielle build 40 : HD620, 1920×1080, 6/6 séquences, LT2 23,16 / 29,67 FPS sur deux séquences rapides. NVIDIA 930MX : capture NVML reçue, résultats FPS non validés. La nouvelle gestion des processus nécessite une validation Windows. Différences lumineuses résiduelles entre triangles connues ; aucune diffusion lumineuse supplémentaire ni modification de scène.

Voir [intégration MEMORY 004](docs/performance/MASTER_MEMORY004_INTEGRATION.md).


## Z Escargot 2 — Documentation technique et décisions (15/12/2026)

- [Documentation technique indépendante de Z Escargot](docs/research/Z_ESCARGOT_TECHNIQUE.md) : principes optiques, spirale, architecture, atlas, budgets, configuration et validation.
- [Journal des décisions ZE2](docs/research/ZE2_DECISIONS_2026-12-15.md) : choix retenus, commits, référence Blender V17.650 et limites des comparaisons.
- Passage expérimental à 128 récepteurs adaptatifs, plafond inchangé de 400 000 triangles soumis et 768 rayons. Compilation et qualification GPU requises avant promotion.
- [Référence Blender indépendante](https://github.com/glaby91/moteur3d/actions/runs/49523038402) ; [Build 34 témoin](https://github.com/glaby91/moteur3d/actions/runs/49516434204).


### Z Grain Light — recherche ouverte (15/12/2026)

Finition photographique localisée inspirée des fines poussières éclairées par les rayons lumineux, sans brouillard global ni recalcul de carte de luminosité. Priorité au coût marginal et à la réutilisation des données existantes. Aucun algorithme retenu, aucune implémentation ou performance validée. [Documentation et protocole expérimental](docs/research/Z_GRAIN_LIGHT.md).
