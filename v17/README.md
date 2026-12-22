# CSE WARP Beta X — V17

## WARP V17.050 — comparaison visuelle des backends (captures de la scène V17.651)

Les cinq images ci-dessous montrent la vue « comparaison backend » de la scène V17.651, autour de la piscine. Elles donnent un bon aperçu des différences de lumière, de couleur et de traitement de l’eau. Les chiffres sont recopiés tels qu’ils apparaissent dans chaque capture.

| Backend | FPS affichés | Temps affiché | Lecture visuelle |
|---|---:|---:|---|
| DX11 Raster — capture A | 6,4 | 115,9 ms | Image assez neutre et mate. Le dallage beige tire vers le gris; l’eau reste bleu-gris et les reflets sont discrets. |
| DX11 Compute | 0,3 | 2 983,6 ms | Contraste et relief plus marqués, dalle plus chaude, eau plus sombre et plus réfléchissante. Un grain très visible couvre l’eau et certaines surfaces. |
| DX11 Raster — capture B | 4,8 | 122,4 ms | Aspect proche de l’autre capture DX11 Raster; les matériaux restent doux et relativement peu contrastés. |
| Vulkan Raster | 2,8 | 131,5 ms | Rendu global proche du raster DX11, avec une impression un peu plus claire et chaude sur le sol; l’eau garde une teinte cyan assez douce. |
| LumaTrace LT2.5 | 6,4 | 45,4 ms | Rendu toujours proche du raster, avec une eau légèrement plus claire et uniforme. Pas de grain comparable à celui du Compute sur cette image. |

### Ce que montrent les images

Le **DX11 Raster et Vulkan Raster se ressemblent le plus** : ils gardent une palette sobre, des ombres lisibles et une eau assez uniforme. Dans ces captures, le DX11 paraît légèrement plus gris; Vulkan donne au dallage une nuance un peu plus chaude. La différence reste modeste.

Le **DX11 Compute se distingue nettement**. Les textures et le contraste donnent plus de matière au dallage, tandis que le bassin paraît plus profond et plus réfléchissant. En contrepartie, le bruit moucheté est fort, surtout sur l’eau et le sol. La capture utilise le profil Compute « HighEnd », avec 3 rebonds et 4 échantillons; elle affiche aussi 0,3 FPS et environ 3 secondes de calcul. Le relief visible ne constitue donc pas encore un résultat propre ou fluide.

**LumaTrace LT2.5 reste plus proche des deux rasters** que du Compute dans cette vue. L’eau est un peu plus claire, et le rendu est propre sur cette image; la capture seule ne permet cependant pas de conclure à une parité des reflets, ni à une qualité identique sur les miroirs de la scène.

Ces valeurs d’écran ne forment pas un benchmark normalisé : le Compute est affiché en 1440×900 via Qt/QImage avec son profil à 4 échantillons, Vulkan utilise ici la présentation GPU directe en 1440×1040, et les autres vues sont en résolution adaptative. Les FPS et le temps de rendu affichés ne sont pas nécessairement le même compteur. Il faut donc lire les images comme une comparaison visuelle qualitative, sans en tirer un classement de performances.

<details>
<summary>Afficher les cinq captures originales</summary>

#### DX11 Raster — capture A

<img src="docs/assets/v17.050/dx11-raster-a.webp" alt="WARP V17.050 — DirectX 11 Raster, capture A" width="1100">

#### DX11 Compute — profil HighEnd, 3 rebonds et 4 échantillons

<img src="docs/assets/v17.050/dx11-compute.webp" alt="WARP V17.050 — DirectX 11 Compute, profil HighEnd" width="1100">

#### DX11 Raster — capture B

<img src="docs/assets/v17.050/dx11-raster-b.webp" alt="WARP V17.050 — DirectX 11 Raster, capture B" width="1100">

#### Vulkan Raster

<img src="docs/assets/v17.050/vulkan-raster.webp" alt="WARP V17.050 — Vulkan Raster" width="1100">

#### LumaTrace LT2.5

<img src="docs/assets/v17.050/lumatrace-lt25.webp" alt="WARP V17.050 — LumaTrace LT2.5" width="1100">

</details>


## GENESIS 008 / WARP V17.039 — état candidat
- Interface 014, gestion des profils 001, cache DXBC 001, laboratoire GENESIS 008. [Index des modules](tools/MODULE_INDEX_GENESIS008.json).
- Sous Windows, LumaTrace démarre par défaut. Chaque backend charge son profil dédié (DX11 Compute/Raster → dx11, Vulkan → vulkan, LT → lt, CPU → master). Les profils sont isolés dans `scene-profiles/<profil>/scene.json`; mise à jour des archives indépendantes depuis moteur3d-scene, SHA-256 vérifié, repli sur MASTER locale si aucun profil utilisable. NRU012 reste visible mais grisé (non sélectionnable) ; aucun dictionnaire ni lanceur NRU012 dans le package WARP. NRU018 reste un développement séparé.
- V17.651 publiée comme canal bêta indépendant : [validation native et publication](https://github.com/glaby91/moteur3d-scene/actions/runs/50106427862). MASTER conserve la géométrie V17.650; le profil LT ajoute 33 001 triangles (borne de comptage du générateur : 1 574 365 → 1 607 366). La qualité de lumière et les FPS restent à mesurer.
- Distribution GENESIS : aucun profil ni scène de démonstration dans le ZIP moteur. Premier lancement connecté : téléchargement du profil demandé, puis réutilisation du cache local persistant. Sans profil ni MASTER locale et sans Internet : message explicite, pas de rendu. Les shaders précompilés restent livrés. Le ZIP de référence V17.650 est un artefact de benchmark séparé ; extraire `benchmark-civic` à côté du lanceur A/B ou fournir `-Scene` explicitement.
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
| `CSE_WARP_START_NRU=1` | Désactivé dans WARP GENESIS 008 ; démarrage normal à la place |
| `CSE_WARP_NRU_DIR=<dossier>` | Historique NRU012, sans activation dans WARP GENESIS 008 |
| `BENCH_GENESIS008_SWEEP.bat` | Balayage matériel des 2250 configurations |
| `bench.exe --warp --sweep` | Couverture sur adaptateur logiciel WARP, pas FPS matériels |
| `BENCH_GENESIS008_AB.bat -Reference <exe> -Candidate <exe> -Scene <scene.json> -Height 1080 -Rounds 2` | A/B natif, compteurs statiques et mouvement |
 
Les options historiques détaillées ci-dessous restent documentées avec leurs révisions d'origine. Le benchmark LT2.5.028 conserve sa référence V17.038 : ne pas confondre avec GENESIS V17.039. [Compilation et validation](https://github.com/glaby91/moteur3d/actions/runs/50107735137).


## Genesis 008 — interface 012 : démarrage mesuré

Le bandeau de commandes est séparé du rendu. Le chargement montre les étapes de construction de scène, puis une barre indéterminée et le temps écoulé jusqu'au premier résultat du moteur. Les messages après 30 secondes signalent un calcul en cours et non un blocage confirmé. Le journal `[WARP startup]` indique `parse_ms`, `runtime_ms`, `optical_prepare_ms`, `first_render_ms` et `total_scene_to_first_frame_ms` (ce dernier démarre à l'ouverture de la scène et exclut la recherche réseau préalable). `M3D_V17_LT_STARTUP_PROFILE=1` active les mesures DX11/LumaTrace par shader et phase d'initialisation ; `M3D_V17_DISABLE_SHADER_BYTECODE_CACHE=1` désactive le cache mémoire pour diagnostic uniquement. Objectif sur machine réelle : première image locale en 15 s ou moins, à mesurer. Historique UI012 : ces chantiers ont été repris par UI013 ci-dessus. Aucun changement de la scène de référence du benchmark V17.650.


## LT2.5.028 — branche expérimentale V17.038

[Registre des travaux LumaTrace](../docs/research/LUMATRACE_WORK_INDEX.md) · [Protocole du benchmark unique](../docs/research/LT25_028.md) · [Index des modules](tools/MODULE_INDEX_028.json) · [CI Windows](https://github.com/glaby91/moteur3d/actions/runs/49934132910).

Scène V17.650, DX11 Raster 025, shader 013, Z-Escargot 014, LT2 018. Le candidat R027 spécialise le shader uniquement sous garde des constantes de frame. Aucun gain natif démontré à ce stade. Le témoin 88 reste inchangé et les essais non consolidés sont désactivés.

**Révision moteur : V17.031 — Z Material 001 et profil de démarrage piscine V17.634 · scène CI V17.631.** [Z Material](docs/ZMATERIAL_001.md). [Validation L01/L02](docs/L01_SOLAR_PCF_V17029.md). Les fenêtres moteur et rendu dédié affichent les deux révisions. Le paquet Windows contient le moteur et ses outils ; la scène est versionnée et distribuée séparément. LumaTrace utilise maintenant les surfaces lumineuses de la scène comme sources locales et réutilise leur éclairage calculé par triangle.

**V17 réunit l’exploration temps réel, les backends CPU/GPU et le noyau partagé avec V16.** DX11 Raster est le choix temps réel général ; Vulkan et LumaTrace sont expérimentaux. Le chemin de présentation GPU directe est disponible sous Windows, avec Qt/QImage comme solution de repli. La CI WARP ne mesure pas les performances du GPU matériel.

V16 et V17 utilisent le même manifeste de modules de rendu : [`engine/render_modules.json`](../engine/render_modules.json). Il donne une révision par module ; CMake contrôle les entrées et place le manifeste dans le paquet. Une correction ciblée doit faire évoluer la révision du seul module concerné.

## Modules de rendu

Le registre commun garde une organisation courte par responsabilité :

- **DX11 Raster** : construction des maillages CPU (`d3d11_mesh`), shaders et orchestration/presentation réparties entre les modules communs et raster.
- **Vulkan Raster** : maillage, politique de mise à jour, mipmaps, lecture d’image et cycle de vie des buffers/images (`vulkan_resources`).
- **LumaTrace CPU** : module `lumatrace_cpu`, sans dépendance graphique. Il convertit le BVH partagé en BVH4, valide les primitives et prépare la correspondance et l’ordre des triangles transmis au calcul.
- **LumaTrace GPU Compute DX11** : module `lumatrace_gpu_compute`, distinct du CPU. Il possède les buffers GPU, le shader, le cache des radiances et le dispatch. Le raster DX11 affiche ensuite la géométrie éclairée.
- Le rendu CPU PBR complet existe dans `cpu_renderer`, `cpu_intersection` et `cpu_lighting`, mais ce n’est pas un traceur LumaTrace CPU : LumaTrace reste un prototype d’éclairage GPU et n’a pas encore de noyau CPU de parcours et de calcul de radiance.

Les dépendances et révisions sont inscrites dans le même manifeste. Les modules optionnels Vulkan et LumaTrace Compute ne sont ajoutés au build que lorsque leur backend est disponible. V16 et V17 assemblent les mêmes modules partagés ; ils ne maintiennent pas deux copies indépendantes du moteur.

## Validation historique V17.600

Le commit moteur `ceaa6a6` (V17.600) a passé la [CI Windows x64, run 44437496051](https://github.com/glaby91/moteur3d/actions/runs/44437496051) : compilation Release avec Vulkan, contrôles du paquet, validations du chargeur de scènes, rendus de contrôle WARP, audit de rayons de la fresque et suite de régression V16/V17. L’artefact Windows est produit par GitHub Actions.

Cette validation porte sur la compilation, les contrôles automatisés et les chemins de rendu exécutés en CI. Les rendus DX11 concernés utilisent WARP, l’adaptateur logiciel de Microsoft. Ils ne valident pas les performances sur une carte Intel ou NVIDIA, la fluidité en mouvement sur le Dell HD620, ni le rythme d’affichage du swapchain natif. Les images sont contrôlées automatiquement pour leur présence et leur intégrité ; cela ne remplace pas une inspection visuelle.

Aucun gain de performances BVH n’est établi par le seul statut « CI verte ». Pour comparer deux versions, utiliser le même ordinateur, la même scène, la même caméra, la même résolution, le même backend et les mêmes réglages ; répéter les mesures et comparer les médianes et percentiles. Séparer le temps de construction du BVH du temps de rendu. Pour DX11/Vulkan en présentation directe, le compteur CPU de soumission ne constitue pas une mesure de fin d’exécution GPU ni du temps de balayage écran. Voir [Full Benchmark](docs/FULL_BENCHMARK.md) et le README principal pour les commandes et options complètes.

## Exploration et backends disponibles

- `v17/moteur3d_v17_qt.cpp` : fenêtre V17, mode Exploration, ZQSD/flèches, souris, Maj, accroupissement, saut, échelles de piscine, Pip-Boy, radio et sélection du backend. Voir le README principal pour la table complète des touches.
- `v17/CMakeLists.txt` : **réutilise directement le moteur V16 complet** (CPU PBR + GI unifié, D3D11 Compute, D3D11 Raster, Vulkan Raster et scènes), sans recoder de moteur.
- Les anciens identifiants CPU (`cpu`, `cpu_gi`, `cpu_gi_extended`) convergent vers le même intégrateur PBR/GI progressif. Les contrôles CPU règlent désormais le nombre d'échantillons et de rebonds, tandis que DirectX Compute, D3D11 Raster, Vulkan Raster et LumaTrace gardent leurs propres moteurs.
- FPS mesurés à l'écran pendant l'exploration et durée de rendu disponible. Leur interprétation dépend du backend et du chemin de présentation ; voir les limites de mesure ci-dessus.
- **Présentation GPU directe :** DX11, Vulkan et LumaTrace peuvent utiliser une swapchain native dédiée sous Windows ; Qt/QImage reste un chemin de repli. Une mesure CPU de soumission ne donne pas à elle seule le temps de fin GPU.
- Build Windows sur GitHub Actions avec `actions/checkout@v5` et `actions/upload-artifact@v6`, tests de non-régression V16 conservés.

## Tester sur le Dell

Ouvrir `moteur3d_v17.exe`, choisir le preset **Dell 1366×768**, et cliquer sur **Démarrer exploration (V17)**. Tester la caméra 02, noter la fluidité et les FPS. Comparer le backend **V17 GPU D3D11 Raster** avec le **V16 GPU D3D11 Compute** en mode image fixe, puis les modes CPU. Noter le backend, la présentation directe ou Qt, la résolution, la caméra, le nombre d’échantillons et les temps de chargement/construction/rendu. Les chiffres Windows CI WARP ne prédisent pas le temps réel du HD620.

Le document de référence, avec objectifs vérifiables, risques, conditions de validation et étapes de développement, est : **[Objectifs V17 — temps réel, DirectX 11 / OpenGL et qualité lumineuse](../docs/V17-OBJECTIFS-TEMPS-REEL-QUALITE-261110.md)**.

## Priorités

1. **Navigation fluide** : caméra libre et images continues sur Intel HD Graphics 620, en commençant à **1366 × 768**. 30 FPS premier palier, 40 FPS / **25 ms** cible à mesurer, 60 FPS optionnel.
2. **Qualité d'atmosphère** : la géométrie V16 existe, mais l'image est encore trop froide/plate. Viser une finesse d'objets, des contrastes, des textures PBR et des effets de lumière dans l'esprit de **S.T.A.L.K.E.R.: Call of Pripyat**, **sans DXR** ni copie de ses ressources.
3. **Pipeline GPU hybride** : rasterisation matérielle + shaders PBR + GI ciblée, réutilisation temporelle, ombres et reflets spécialisés ; analyser d'abord DirectX 11 déjà présent, puis OpenGL/GLSL pour Qt et Linux.
4. **CPU intégral conservé** : ray tracing + path tracing GI, ombres, verre/eau, tous les matériaux et export ; référence visuelle et calcul sans GPU.
5. **Aucune régression V16** : conservez Full HD, QHD, 4K, scènes, assets et backend GPU Compute HLSL pour comparaisons.
6. **Mesures sur la vraie machine** : distinguer CI WARP, rendu hors écran, soumission CPU et temps GPU ; mesurer sur le matériel cible avant de déclarer une cible de FPS atteinte.

## Règle de développement

Les évolutions de V17 sont versionnées dans GitHub. Les modules partagés sont consignés dans [`engine/render_modules.json`](../engine/render_modules.json) et les builds Windows sont produits par GitHub Actions. La scène publiée séparément est contrôlée et empaquetée avec le moteur ; son gestionnaire peut proposer une version plus récente au lancement.


## Tableau de bord de diagnostic

Le moteur comprend un Pip-Boy compact au poignet et un panneau plein écran pendant l’exploration. Un appui bref sur `Tab` affiche ou masque le Pip-Boy compact au poignet. Maintenir `Tab` environ 550 ms ouvre l’interface plein écran ; un appui bref la ferme et revient au Pip-Boy. `Échap` garde son rôle habituel et arrête le mode caméra (les deux interfaces se ferment avec lui). `F11` conserve son comportement de plein écran du viewport.

Le panneau sépare les pages **Aperçu**, **Scène**, **Lumières**, **Ressources** et **Diagnostic**. Il affiche la version et la révision Git du moteur, la révision fournie par le manifeste chargé, les objets source, triangles compilés, matériaux, albedos image, lumières, caméra, résolution, cadence, dernier temps moteur et charge mémoire système. Les valeurs non instrumentées (mémoire du processus et VRAM) sont explicitement signalées.

Le comptage des triangles provient de la géométrie triangulée de la scène chargée. La révision moteur est la version produit compilée plus la révision Git empaquetée ; la révision de scène vient des métadonnées du manifeste. En présentation GPU directe, le temps affiché peut correspondre à la soumission CPU et ne constitue pas un temps GPU de fin d’exécution. Voir [la fiche de reprise et les limites](docs/DIAGNOSTIC_DASHBOARD.md).


### Exploration : accroupissement et saut

En mode « Marcher au sol », maintenir **Ctrl** permet de s’accroupir. La hauteur de vue et le gabarit de collision diminuent ; le personnage ne se redresse pas tant que le plafond est trop bas. **Espace** déclenche un saut uniquement depuis le sol. En vol libre, Espace et Ctrl gardent leurs commandes verticales.

### Radio de scène

La radio tente d’abord le flux Internet de la station, avec délai et repli automatique vers le WAV local si la playlist, le réseau ou la lecture échoue. Le paquet Windows contient le WAV de secours et l’implantation des quatre haut-parleurs ; la compilation échoue si l’un des deux fichiers manque.

## Chargement et mise à jour de la scène (historique du mode classique, avant UI013)

La scène civique est maintenue séparément dans `moteur3d-scene`, puis empaquetée avec le moteur à la compilation. Au démarrage, CSE WARP cherche d’abord une scène déjà installée dans les données utilisateur, puis `benchmark-civic/scene.json` dans le paquet. Il charge immédiatement la scène locale trouvée ; la vérification GitHub ne retarde pas ce chargement.

Avec une scène locale, la première vérification réseau asynchrone attend 10 minutes après le chargement ; les suivantes sont espacées de 30 minutes. Si une révision plus récente est publiée, le moteur propose de la télécharger et de redémarrer. La scène courante reste active jusqu’à l’acceptation ; le moteur ne charge pas une seconde scène par-dessus la première. Si aucune scène civique n’est installée, le moteur vérifie immédiatement le dépôt, propose le téléchargement et ne charge la scène qu’une fois. « Plus tard » mémorise la révision proposée et évite de répéter la même alerte ; une nouvelle publication sera signalée.

## Z Atmosphere 002 (V17.028 expérimental)
Grain lumineux additif très discret pour DirectX 11, LumaTrace et Vulkan, sans brouillard ni atténuation. [Architecture, paramètres, limites et essais](docs/ZATMOSPHERE_001.md).

## V17.031 — profil de démarrage

LumaTrace BVH4, Ultra 8x MSAA, anisotropie 16x, LOD 200%, LOD adaptatif désactivé, exposition 0,85. Pose piscine exacte ajoutée en mémoire pour V17.634 ; pas de changement du dépôt scène. Voir le [README principal](../README.md#v17031--profil-de-démarrage-et-philosophie-warp) pour les options et l'état L03–L05. Les noyaux LumaTrace restent 010/003 ; DX11 raster 018, shader 009, Vulkan 010 et Z Material 001.

## GENESIS 009 / V17.040 (candidate)
Z MEMORY 006: opt-in real CPU screen-local LT visibility preparation and exact normal/roughness authored mip deduplication. Use LANCER_GENESIS009.bat. Set CSE_WARP_ZMEMORY006_COPY=1 to compare arena copying against default no-copy scheduling. The whole-scene BVH/texture cross-module working set remains a research task; current live adapter covers visibility records only. The coverage009 64-bit CPU reference is not a GPU raster/depth replacement. MSVC Inline profile is opt-in; LTCG excluded due to audit failure. No performance guarantee. Normal launch preserves 008 behavior.

The standalone benchmark bundle includes the validated V17.039 reference and V17.650 scene. BENCH_GENESIS009_AB.bat measures 6 modes (008 reference, 009 baseline, visibility, textures, combined, combined+copy) with 2 reversed-order rounds; the 720p launcher is optional. Actual CPU visibility activation and texture allocation are logged. No image parity or FPS claim until the real hardware test.

## GENESIS 009 / V17.041, Z MEMORY 007
Persistent CPU visibility records are interleaved once per catalogue generation in Morton world order; no screen reprojection, per-frame graph or per-frame staging copy. Still visibility only, not a fully shared BVH/texture allocator. Texture dedup stays enabled in candidate launcher. Optional outside-grid light rejection, backed by conservative grid construction and CPU tests. Bench modes compare V17.040 texture-only reference, persistent, persistent+grid, +constant roughness shader, +skip depth prepass (diagnostic, not default). No quality settings reduced; depth and shader candidates require real rendered parity and timing validation. GPU samples are delayed by several frames. No claim of FPS gain before physical hardware measurements.

## GENESIS 010 — LT2.5 Compute opaque pipeline, V17.042
Independent Scanline, Pineda, hybrid visibility and depth at 1/2/4/8 standard subpixel positions, then Compute composition using the actual LT2.5 material, shadow, probe and radiance/atlas functions. No raster Draw in candidate benchmark; the separate DX11 reference has identical opaque-only scope. Excludes transparency, sky geometry, Z Escargot and atmosphere; those are not silently rasterized. No pixel-identical DX claim: float clipping/top-left/depth precision, sample pattern and resolve can differ. Internal candidate image equality on fixture is required. Existing LT2.5 ray dispatch and atlas remain unchanged; no claim of ray scheduler fusion yet. Benchmark CSV reports real draws, GPU timestamps and wall/readback. Run BENCH_GENESIS010.bat or pass -Height 1080 -Samples 8. Production remains on original default renderer.
