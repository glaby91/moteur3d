# Examen de Bevy pour WARP V18

## Périmètre

Les deux dépôts officiels ont été examinés séparément. Le moteur correspond à [dcba42879860faf8513a4b53c1cc2b8b04567c04](https://github.com/bevyengine/bevy/tree/dcba42879860faf8513a4b53c1cc2b8b04567c04) et annonce `0.20.0-dev`. Le site correspond à [55d698a34d6f325885f5998667b3402d93acd55f](https://github.com/bevyengine/bevy-website/tree/55d698a34d6f325885f5998667b3402d93acd55f). Le code de comparaison est WARP V18.051, branche `codex/v18-backend-adaptation`.

Le passage structurel a couvert les 2 127 fichiers Rust, 221 fichiers WESL et les 67 répertoires de crates du moteur. Il a aussi indexé les 855 fichiers Markdown du site, dont 51 chapitres du livre, 14 pages de démarrage et 18 guides de migration. Les exemples, tests, outils et historiques de versions ont été inclus dans l’inventaire. Les commentaires de référence Rust font aussi partie de la documentation du moteur.

La lecture des implémentations a porté en profondeur sur les domaines ci-dessous. L’inventaire et les recherches sur l’ensemble des fichiers ne constituent pas une revue manuelle ligne par ligne des centaines de milliers de lignes. Aucun moteur n’a été exécuté pour mesurer les gains. Aucun code Bevy n’a été incorporé.

## Décisions prioritaires

| Priorité | Sujet | Décision proposée |
| --- | --- | --- |
| 1 | Suivi des modifications | Mesurer le parcours des indices historiques de WARP. Essayer un journal borné seulement si ce parcours pèse dans le temps CPU. |
| 1 | SSR par matériau | Tester une pondération par rugosité avec les données de matériau déjà présentes dans WARP. Mesurer le coût du masque et de sa disponibilité dans chaque backend. |
| 1 | Transfert progressif des ressources | Étudier un budget de transfert par image et la publication cohérente des ressources prêtes. Priorité au temps de première image et aux saccades. |
| 2 | Visibilité avec profondeur hiérarchique | Comparer un essai à deux phases avec la visibilité par objets existante. Garder une voie conservatrice quand la profondeur précédente n’est plus fiable. |
| 2 | Reflets hors écran | Évaluer des sondes d’environnement statiques pour les surfaces lointaines. Comparer aux résultats Z-Escargot et SSR sur les géodes. |
| 2 | Création des pipelines et effets | Distinguer compilation du shader, création des ressources et première image. Étudier un bloom HDR à résolution réduite après vérification des données disponibles. |
| 3 | Ordonnancement et compilation | Garder les tâches indépendantes et les cibles CMake ciblées. Introduire davantage de parallélisme ou de dépendances explicites seulement après profilage. |

Ces priorités sont des propositions. Elles n’impliquent aucun gain mesuré sur la HD620.

## 1. Données et détection des changements

Bevy stocke les composants par tables ou ensembles clairsemés et associe des ticks aux changements. Une requête `Changed<T>` n’est pas un filtre d’archétype qui retourne automatiquement une liste de seuls éléments modifiés. Elle peut encore parcourir les éléments candidats. Les optimisations de propagation des transformations évitent certains sous-arbres immobiles, avec un coût de suivi qui peut dépasser le gain sur une scène très dynamique. Voir [filtres][ecs-filter], [stockage][ecs-storage] et [propagation][transforms].

Dans WARP, le runtime possède déjà des ressources partagées, des révisions et des commandes de transformation différées. `changedDrawItemsSince` retourne immédiatement si la révision est à jour, puis parcourt l’ensemble des indices ayant déjà changé depuis l’initialisation. Le worker peut sauter des images et le backend accepte des deltas compatibles. Voir [runtime](../../engine/scene/object_scene_runtime.cpp), [worker](../app/render_worker.cpp) et [hôte](../app/backend_host.cpp).

Une expérience possible consiste à garder des lots de changements par révision dans une fenêtre bornée. Chaque consommateur conserve sa dernière révision appliquée. Si le consommateur est trop ancien, si la génération change ou si le contrat des ressources change, il faut repartir d’une capture complète. Les changements de politique optique doivent rester pris en compte. Mesurer aussi la mémoire, les doublons, les indices visités et le coût de maintenance. Un simple parcours peut rester préférable pour les scènes très mobiles.

## 2. Ordonnancement et concurrence

Le [planificateur multithread][scheduler] de Bevy suit les conflits d’accès et les dépendances des systèmes. Les commandes structurelles peuvent être différées jusqu’à des points de synchronisation. Les [pools de tâches][tasks] séparent les usages selon les contraintes du travail.

WARP possède déjà des threads de physique et de rendu, une publication des transformations et un worker qui peut remplacer un travail interactif en attente. Un ordonnanceur général nécessiterait de décrire les lectures, écritures et dépendances de chaque tâche. Le premier essai utile serait de mesurer les attentes, le travail utile et les images remplacées dans [le profilage des échanges](pipeline-handoffs.md). Vérifier que la publication reste cohérente et que les travaux synchrones ne sont pas perdus.

## 3. Rendu et dépendances des passes

Dans cette révision de Bevy, `RenderGraph` est un label de schedule. Le graphe racine organise notamment préparation, rendu et soumission. Le [code du rendu][render] distingue extraction, préparation des ressources, mise en file, tri, rendu et nettoyage. Le [rendu pipeliné][pipelined] peut chevaucher simulation et rendu, au prix d’une extraction et d’une synchronisation.

WARP a déjà des contrats de rendu, des DLL de backends et des étapes séparées. Une piste consiste à documenter pour chaque passe ajoutée ses entrées, sorties, ressources temporaires et conditions d’activation. Les transitions Vulkan et les conflits de ressources DX11 restent spécifiques à ces API. L’étalonnage commun de WARP peut entraîner une lecture CPU et un nouvel envoi GPU. Un effet GPU par backend pourrait éviter ce transfert si le résultat et les coûts sont validés.

Ne pas ajouter de passe systématique aux backends qui n’en ont pas besoin. Mesurer les temps CPU et GPU, ainsi que le temps de bout en bout, avec et sans l’effet.

## 4. Ressources et chargement

Le [serveur de ressources][assets] de Bevy gère le chargement, les identifiants et les changements. Les [ressources de rendu][render-assets] peuvent être préparées avec un budget facultatif en octets par image. Seules les ressources qui indiquent leur taille participent au budget. La limite est souple. Un élément trop gros peut dépasser le budget pour garantir une progression. Les ressources prêtes et celles encore en attente ont des durées de vie distinctes.

WARP valide et partage des ressources de scène après publication. Le changement de catalogue peut obliger le backend à recréer sa scène. La scène du paquet Windows est téléchargée au premier démarrage. Ces opérations ont des coûts distincts.

Étudier d’abord la préparation en arrière-plan des données et un budget de transfert GPU, puis le chargement de cellules. Prévoir un propriétaire clair, des versions de ressources et une politique pour les éléments encore utilisés par le GPU. Mesurer les saccades, le délai de première image, le pic RAM et les allocations GPU disponibles. Tester un très gros élément, les annulations et un changement de scène pendant un chargement.

## 5. Visibilité et géométrie

Bevy propose une [occlusion GPU en deux phases][occlusion] avec une pyramide de profondeur. Une première phase s’appuie sur les objets visibles à l’image précédente, puis les boîtes des autres candidats sont évaluées. La méthode ajoute un prépassage et des tests. Elle est désactivée par défaut dans ce code et demande un prépassage de profondeur. La documentation du module signale aussi une incompatibilité avec le rendu différé dans cette révision.

WARP teste déjà des bornes de façon conservatrice dans [la visibilité des objets](../../engine/scene/object_visibility.h). Les ombres et les rayons ont leurs propres critères. Comparer une pyramide de profondeur à ce chemin sur des vues avec beaucoup d’objets masqués, puis sur une place ouverte. Conserver les objets incertains après un déplacement important de caméra ou une désocclusion. Vérifier les ombres, les reflets hors champ et l’égalité des images. Ne pas exclure une source de reflet au seul motif qu’elle sort du champ de la caméra.

Les [meshlets][meshlets] de Bevy subdivisent les maillages pour une visibilité plus fine. Ce chemin demande un prétraitement et des fonctions GPU spécifiques, et sa documentation signale des restrictions sur le MSAA. Comparer d’abord le découpage des objets et les tuiles Genesys de WARP. Une conversion générale des maillages reste une expérience distincte.

## 6. SSR et reflets

Le [SSR de Bevy][ssr] est lié au rendu différé et demande des données de profondeur et de matériaux. Ses paramètres comprennent des seuils de rugosité, une épaisseur, des pas de recherche et un raffinement. Le [shader][ssr-shader] recherche une intersection dans la profondeur. Il ne voit pas les objets hors écran ou cachés.

Le SSR V18.051 de WARP fonctionne sur DX11 et LumaTrace. Son [shader](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_ssr_shader.h) reconstruit une normale à partir de profondeurs voisines et cherche une intersection avec trois raffinements. Il dispose déjà d’une atténuation aux bords. La pondération ne lit pas la rugosité du matériau. Les [matériaux de scène](../../engine/scene/scene_resource_model.h) portent pourtant une rugosité et peuvent avoir une texture métallisation et rugosité.

Essayer d’abord un masque de rugosité uniquement si le matériau est accessible sans imposer une passe coûteuse. Comparer le nombre de pixels qui lancent la recherche, le temps GPU, les surfaces mates, la piscine et les géodes. Une stabilisation temporelle demanderait un historique, une reprojection et une remise à zéro lors des coupures de caméra. Elle peut produire des images fantômes.

Les [sondes et cartes d’environnement][probes] de Bevy fournissent une autre piste pour les objets hors écran. Une sonde statique ne reflète pas automatiquement les mouvements récents. Vérifier le placement, la résolution, la mémoire et les erreurs de parallaxe sur les géodes. Conserver Z-Escargot pour la comparaison géométrique.

## 7. Lumières et effets

L’[affectation des lumières aux groupes spatiaux][lights] et les [cascades d’ombres][cascades] de Bevy permettent de limiter les travaux à des régions pertinentes. WARP utilise déjà une sélection spatiale des lumières et prépare certaines données en commun. Comparer surtout les listes retenues, les révisions d’éclairage et les ombres des objets mobiles. Une lumière hors caméra peut encore projeter une ombre utile.

L’[occlusion ambiante en espace écran][ssao] de Bevy cible la lumière diffuse indirecte et demande profondeur et normales. Elle peut renforcer les contacts visibles. Le module inspecté impose aussi des limites de fonctionnalités GPU. Un essai WARP doit mesurer le coût des données supplémentaires et du débruitage, surtout sur HD620.

Le [bloom][bloom] utilise des niveaux de résolution pour étaler les hautes lumières. Une adaptation WARP devrait d’abord définir l’espace colorimétrique, les sources lumineuses et l’ordre avec l’étalonnage. Mesurer la bande passante et les textures temporaires. Le [TAA][taa] utilise un historique et des vecteurs de mouvement. Le coût et les erreurs sur les objets mobiles ou transparents doivent être évalués séparément.

## 8. Pipelines et création des shaders

Le [cache des pipelines][pipeline-cache] de Bevy suit notamment les créations en attente et les erreurs. Son API de mise en file ne déduplique pas automatiquement toutes les descriptions identiques. La spécialisation doit éviter les doublons.

WARP dispose déjà d’un [cache de bytecode DX11](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_dx11_shader_cache.h). Mesurer séparément la compilation du shader, la création des objets GPU et la première utilisation. Un cache de bytecode ne garantit pas la disparition de tous les délais du pilote. Préparer uniquement les variantes utilisées et invalider les entrées si le code ou les paramètres pertinents changent.

## 9. Physique et lancer de rayons

Le dépôt principal de Bevy contient les composants de scène, la géométrie de bornes et le picking. Il ne fournit pas dans ses 67 crates un solveur général de corps rigides équivalent à Jolt. Les fonctionnalités de sélection par rayon ne remplacent pas la résolution des contacts.

WARP possède son propre contrôleur et des corps sphériques et plans statiques. Conserver les tests de la verrière et du refit du BVH. Pour des formes convexes, des contraintes et des collisions continues, la [référence Jolt](README-techniques.md#physique) reste pertinente. Comparer les coûts et le comportement avant d’envisager un prototype isolé.

[Solari][solari] est une expérience de rendu par rayons qui demande notamment `EXPERIMENTAL_RAY_QUERY` et plusieurs fonctionnalités de liaison de ressources wgpu. Cette dépendance matérielle ne correspond pas au chemin DX11 de base de WARP. Aucune raison de la rendre obligatoire sur la HD620. Les techniques de sélection, de débruitage et d’éclairage restent des sujets d’étude distincts.

## 10. Animation, scène et outils

La propagation hiérarchique et les relations de Bevy éclairent les scènes animées et les objets articulés. WARP possède déjà des transformations parent-enfant et des scripts de scène. Pour la verrière, vérifier les parties effectivement modifiées avant d’étendre le modèle d’animation. Les animations squelettiques et leurs données GPU représentent un autre coût.

Les systèmes de réflexion de types de Bevy servent à l’inspection et à la sérialisation. Ils sont distincts des reflets graphiques. Pour WARP, privilégier les contrats de scène et les outils Qt existants. Un éditeur pourrait exposer des propriétés déclarées avec validation, sans introduire une réflexion générale dans le rendu.

Les sous-systèmes audio, saisie, fenêtres, accessibilité et interface de Bevy sont modulaires. WARP utilise déjà Qt et ses outils de laboratoire. L’intégration directe de ces sous-systèmes ajouterait des dépendances et des chemins de plateforme. Les vues de diagnostic et les outils de sélection sont des références utiles pour l’éditeur.

## 11. Diagnostic et compilation

Les [diagnostics GPU][diagnostics] vérifient la disponibilité des requêtes d’horodatage et récupèrent les résultats après soumission. Les mesures CPU et GPU peuvent se chevaucher. Dans WARP, garder les temps de fonctions, les temps GPU valides et le temps total de l’image dans des colonnes distinctes. Un horodatage absent doit rester absent.

Les guides Bevy sur [les compilations rapides][fast-build] et [les fonctionnalités facultatives][features] recommandent de réduire le code compilé et le coût de liaison selon la configuration. Les options Rust ne se transposent pas directement à C++. Garder les cibles CMake, les tests des modules modifiés et le paquet complet pour les livraisons. Mesurer les temps froids et incrémentaux avant de modifier les dépendances ou les en-têtes précompilés.

## Protocole proposé

1. Mesurer le suivi des transformations avec 0 %, 1 %, 10 % et 100 % d’objets mobiles, sur plusieurs vues. Faire varier le retard du worker. Comparer les transformations, les révisions et les images à la référence.
2. Pour les ressources, séparer téléchargement, décodage, préparation CPU, transfert GPU et première image. Tester une ressource plus grande que le budget et vérifier la mémoire maximale.
3. Pour le SSR, comparer la version actuelle et le masque de rugosité sur les mêmes vues de jour et de nuit. Garder les images locales et les temps GPU valides. Ajouter les sondes dans une expérience séparée.
4. Pour la visibilité, comparer les objets retenus et les images sur des déplacements rapides, des scènes ouvertes et des zones fortement masquées. Conserver les chemins d’ombres et de reflets indépendants.
5. Sur HD620, relever médiane et 95e percentile du temps total, temps GPU disponibles, mémoire et coût des passages. Utiliser des paires alternées et distinguer démarrage à froid et régime stabilisé. Les bancs V18.051 couvrent déjà Genesys et les géodes. Les expériences proposées nécessitent des mesures dédiées.

## Inventaire des domaines du moteur

Les noms ci-dessous omettent le préfixe `bevy_`. Chaque crate figure une fois dans cet inventaire.

| Domaine | Crates | Lecture pour WARP |
| --- | --- | --- |
| Exécution et outils de langage | app, ecs, tasks, time, state, platform, internal, utils, ptr, derive, macro_utils, dylib | Suivi des accès, temps et tâches à comparer aux contrats C++ existants. |
| Scènes et ressources | asset, scene, world_serialization, bsn, transform, gltf, extract, animation, curve, math, shape, mesh, image, shader, material, color | Ressources versionnées, transformations et formats à étudier selon les besoins de l’éditeur. |
| Rendu | render, core_pipeline, pbr, light, anti_alias, post_process, solari, encase_derive, camera, camera_controller, gizmos, gizmos_render, sprite, sprite_render | Pistes de visibilité, d’éclairage et d’effets à mesurer par backend. |
| Interface et périphériques | input, input_focus, picking, gilrs, window, winit, clipboard, text, ui, ui_render, ui_widgets, feathers, a11y, audio | Garder les outils Qt existants. Examiner les idées d’inspection et d’accessibilité au cas par cas. |
| Inspection et exploitation | reflect, reflect2, annotations, inspector, dev_tools, diagnostic, log, remote, settings, fuzzy | Diagnostics et outils d’édition utiles. Une réflexion de types générale n’est pas nécessaire au rendu. |
| Android | android | Référence de plateforme à évaluer avec les contraintes de portage de WARP. |

[ecs-filter]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_ecs/src/query/filter.rs#L1025
[ecs-storage]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_ecs/src/component/mod.rs#L760
[transforms]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_transform/src/systems.rs#L93
[scheduler]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_ecs/src/schedule/executor/multi_threaded.rs
[tasks]: https://github.com/bevyengine/bevy/tree/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_tasks/src
[render]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_render/src/lib.rs#L188
[pipelined]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_render/src/pipelined_rendering.rs#L98
[assets]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_asset/src/server/mod.rs#L361
[render-assets]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_render/src/render_asset.rs#L399
[occlusion]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_render/src/occlusion_culling/mod.rs
[meshlets]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_pbr/src/meshlet/mod.rs#L78
[ssao]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_pbr/src/ssao/mod.rs#L43
[ssr]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_pbr/src/ssr/mod.rs#L55
[ssr-shader]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_pbr/src/ssr/raymarch.wesl
[probes]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_light/src/probe.rs#L75
[lights]: https://github.com/bevyengine/bevy/tree/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_light/src/cluster
[cascades]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_light/src/cascade.rs
[bloom]: https://github.com/bevyengine/bevy/tree/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_post_process/src/bloom
[taa]: https://github.com/bevyengine/bevy/tree/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_anti_alias/src/taa
[pipeline-cache]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_render/src/render_resource/pipeline_cache.rs#L222
[solari]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_solari/src/lib.rs#L29
[diagnostics]: https://github.com/bevyengine/bevy/blob/dcba42879860faf8513a4b53c1cc2b8b04567c04/crates/bevy_render/src/diagnostic/internal.rs#L245
[fast-build]: https://github.com/bevyengine/bevy-website/blob/55d698a34d6f325885f5998667b3402d93acd55f/content/learn/book/development-practices/fast-compiles.md
[features]: https://github.com/bevyengine/bevy-website/blob/55d698a34d6f325885f5998667b3402d93acd55f/content/learn/book/releasing-projects/compiling-less-code.md
