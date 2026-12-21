# Architecture de CSE WARP

**V17.050 · Windows x64** · [Run n° 9](https://github.com/glaby91/moteur3d/actions/runs/50868452114) · [Code compilé](https://github.com/glaby91/moteur3d/commit/82e5847e8d552d371f6cf497c794864795721a5f) · [Registre des modules](../../engine/render_modules.json)

Le lanceur Windows ouvre **LT2.5 avec Z-Escargot 2, module 016**. Le tracé vert indique cette sélection. Dans le menu, LT1, LT2 et LT2.5 correspondent à trois profils du même backend LumaTrace.

[![Architecture de WARP. La scène et les commandes Qt alimentent le fil de rendu, qui choisit entre CPU, Compute, Vulkan, DirectX 11 et LumaTrace.](warp-moteur.svg)](warp-moteur.svg)

## De la scène à l’écran

1. **Choisir la scène.** Le [gestionnaire de profils](../../v17/scene_profile_policy.h) cherche la version locale valide du profil demandé. Si le profil manque, [l’application](../../v17/moteur3d_v17_qt.cpp) peut ouvrir la scène `master` locale. L’[éditeur de scène](../../v17/SCENE_EDITOR.md) est une application distincte qui lance WARP pour prévisualiser le fichier.
2. **Préparer les données.** `loadScene()` lit le manifeste et les secteurs dans `SceneDatabase`. `buildRuntime()` prépare la géométrie, les matériaux et les structures d’intersection. La [couche de compatibilité](../../v17/scene_runtime_compat.h) expose ces objets au code V17. La cible CMake [`cse_warp::core`](../../engine/CoreTarget.cmake) conserve le nom de bibliothèque Windows `moteur3d_v16_core.dll`.
3. **Calculer une image.** Qt envoie au fil de rendu une [`Request`](../../v17/moteur3d_v17_render.h) avec la scène, la caméra, l’heure, la résolution et les réglages. [`execute()`](../../v17/moteur3d_v17_render.cpp) vérifie que la requête est toujours d’actualité et sélectionne le backend. Pour le CPU et les chemins raster, LumaTrace compris, `getOrBuildShadow()` réutilise ou reconstruit les ombres.
4. **Présenter le résultat.** En mode direct, le GPU présente l’image dans la fenêtre. Le résultat confirme la présentation et transporte les mesures. En mode aperçu, Qt reçoit une `QImage`. Les indicateurs `nativeFallback` et `featureFallback` signalent respectivement un changement de présentation ou le recours à un rendu de secours.

## Quel chemin est actif ?

Le [catalogue](../../v17/backends/backend_catalog.h) définit les identifiants de rendu. La [correspondance du menu](../../v17/lt_profile_selection.h) ajoute le profil LT. Les liens de la première colonne ouvrent les points d’entrée de chaque famille.

| Famille | Profil de scène | Calcul | Reflets Z-Escargot au lancement |
|---|---|---|---|
| [CPU](../../v17/moteur3d_v17_render_cpu.cpp) | `master` | Tracé de rayons, matériaux PBR et éclairage global | Sans ZE2 |
| [Compute](../../v17/moteur3d_v17_render_compute.cpp) | `dx11` | HLSL ou SPIR-V sur demande | Sans ZE2 |
| [Vulkan Raster](../../v17/moteur3d_v17_render_vulkan.cpp) | `vulkan` | Rasterisation et shaders SPIR-V | Désactivé. 008C disponible sur demande via le module SPIR-V 009 |
| [DirectX 11 Raster](../../v17/moteur3d_v17_render_d3d11.cpp) | `dx11` | Rasterisation HLSL, révision 030 | **ZE2 016 activé** |
| [LumaTrace](../../v17/moteur3d_v17_render_lumatrace.cpp) | `lt` | BVH4, calcul GPU et rasterisation HLSL | LT1 sans ZE2. **ZE2 016 activé sur LT2 et LT2.5** |

Le profil de scène dépend de l’entrée de rendu. Ainsi, `LANCER_SPIRV_COMPUTE.bat` sélectionne la variante SPIR-V de Compute. Ce lanceur ouvre directement la référence V17.650 et contourne le choix automatique des profils.

### Les trois profils LumaTrace

Les trois profils partagent le [BVH4](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace_bvh4.cpp), une hiérarchie de volumes qui accélère la recherche des triangles touchés par un rayon. [Le moteur DX11](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_directx11.cpp) choisit ensuite le traitement de la lumière.

- **LT1** conserve le calcul de base.
- **LT2** active le calcul étendu de LumaTrace 2.
- **LT2.5** active le [traitement des surfaces V15](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace15_gpu_d3d11.inl). Il peut réutiliser les informations de visibilité et d’éclairage d’une image à la suivante.

Le choix du profil LT et celui des reflets sont deux réglages distincts. Avec LT2 ou LT2.5, la touche **F8** permet de comparer la vue avec et sans Z-Escargot.

### Composants partagés

| Composant | Rôle dans le moteur |
|---|---|
| [Z Material 001](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zmaterial.h) | Prépare les paramètres des matériaux et les données PBR. |
| [Z Memory 007](../../engine/render_modules.json) | Regroupe notamment la [grille de lumières](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zmemory_light_grid.h) et les [horodatages GPU DX11](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_zmemory_timing_d3d11.h). |
| [Préparation LT2](../../v17/lt2/camera_preparation.h) | Peut anticiper une vue. La clé de caméra et le profil doivent correspondre à la requête avant réutilisation. |
| [Z Telemetry 009](../../v17/telemetry/frame_snapshot.h) | Enregistre les mesures disponibles pour chaque image. Un temps GPU différé peut concerner une image précédente. |

## Z-Escargot 2 et les miroirs

Sur une facette de la géode, **le récepteur** est le panneau métallique. **La source** est l’objet qui doit y apparaître, par exemple la fresque. Le CPU recherche les sources, puis le GPU projette leur géométrie et combine le reflet au matériau.

[![Schéma optique de ZE2. Une direction de vue rencontre une facette et repart vers la fresque. Quatre étapes détaillent le calcul sur CPU et GPU.](warp-ze2.svg)](warp-ze2.svg)

| Symptôme | Où regarder |
|---|---|
| La piscine reflète la scène, mais les miroirs restent ternes. | Le [shader raster HLSL](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_directx11_raster_shader.h) traite l’eau séparément. Pour les miroirs, examiner la réflectivité, la métallisation, la rugosité et la transmission. |
| Une facette n’affiche que le ciel. | Vérifier les [autorisations du matériau](../../v17/escargot/footprint.h), puis les [récepteurs admis et les sources retenues](../../v17/escargot/object_projected.h). Le [lanceur ZE2](../../v17/tools/LANCER_WARP_ZE2.bat) fixe le budget des sources à 120 000 triangles. |
| Le bandeau indique `rays 0`. | La réutilisation du plan remet le nombre de nouveaux rayons à zéro. Lire aussi `tri`, les récepteurs et les éléments différés. Ces compteurs décrivent l’image entière, pas un miroir précis. |
| Le menu affiche `8×`. | Il s’agit du niveau d’anticrénelage MSAA. La [sélection du mode optique](../../v17/escargot_mode.h) et la révision du module sont indépendantes de ce réglage. |

## Mesurer sans mélanger les essais

Les campagnes BENCH003 utilisent la **référence commune V17.650**. Le lanceur principal utilise les profils V17.651, dont LT002 pour LumaTrace. Pour comparer des captures, conserver la même scène, la même caméra, la même heure et le même MSAA.

| Objectif | Commande dans le package Windows |
|---|---|
| Comparer ZE2 016 et OFF sur six vues, de jour et de nuit | `BENCH_REFLETS.bat` |
| Ajouter volontairement le mode historique | `BENCH_REFLETS.bat -Include008C` |
| Comparer la campagne courte avec et sans ZE2 | `BENCH_WARP_10MIN.bat` puis `BENCH_WARP_10MIN.bat -NoZE2` |
| Isoler le coût des lumières, ombres et normales sous DX11 et Vulkan | `BENCH_WARP_10MIN.bat -Probe Raster` |

Le [benchmark de reflets](../../v17/tools/BENCH_WARP_README.md) mesure les déplacements en présentation native, puis produit les PNG fixes hors chronométrage. Vérifier `status.csv`, puis `mode` et `module` dans `reflets.csv`. Un changement de l’empreinte du PNG indique une différence dans l’image. Pour juger la fresque, comparer la zone du miroir dans les deux captures.

### Périmètre du run n° 9

Le [workflow Windows](../../.github/workflows/package-genesis017-windows.yml) compile les chemins de rendu intégrés. Les [bibliothèques de backends externes](../../v17/backends/README.md) sont optionnelles et désactivées dans ce package. [Genesis 018](../../v17/tools/genesis010_bench.cpp) dispose de son propre instrument hors écran. [Z GPU Analyzer](../../tools/z_gpu_analyzer/README.md) collecte des données matérielles séparément.

[LT3](LUMATRACE3_TEMPORAL_PRESENTATION.md) décrit une piste de présentation temporelle. NRU012 reste désactivé dans l’application. Le portage de ZE2 016 vers Vulkan reste à réaliser.

---

Les deux schémas sont des SVG autonomes et modifiables. Pour les actualiser, vérifier les révisions dans [`render_modules.json`](../../engine/render_modules.json), les choix du [lanceur](../../v17/tools/package_genesis017_windows.ps1) et le [plan du benchmark](../../v17/tools/BENCH_WARP.ps1).
