# Références techniques de WARP V18

Ce document rassemble les sources étudiées pour le rendu et la physique.
Leurs principes sont examinés pour les besoins de WARP. Aucun code ni moteur
tiers n’est repris tel quel dans cette passe.

## Rendu

| Source | Piste étudiée | Décision pour WARP |
| --- | --- | --- |
| [Rastertek, DirectX 11 et Windows 10](https://www.rastertek.com/tutdx11win10.html) | Visibilité, instanciation, ombres, réflexions et rendu différé. | WARP dispose déjà de tests de visibilité et d’instanciation. Les passes de flou ou de rendu différé demanderaient une mesure dédiée. |
| [Khronos, synchronisation Vulkan](https://docs.vulkan.org/guide/latest/synchronization.html), [barrières](https://docs.vulkan.org/samples/latest/samples/performance/pipeline_barriers/README.html), [images en vol](https://docs.vulkan.org/tutorial/latest/Synchronization/Frame_In_Flight/01_introduction.html) | Préciser les dépendances, conserver les ressources tant que le GPU les utilise et éviter les attentes inutiles. | Le cache V18.050 concerne la préparation CPU. Les buffers par image en vol, les soumissions et la synchronisation restent en place. Voir aussi les règles de [mémoire mappée](https://docs.vulkan.org/spec/latest/chapters/memory.html). |
| [PCSX2, discussion 13255](https://github.com/PCSX2/pcsx2/issues/13255) | Réduire les zones copiées et réutiliser une copie si les écritures ne l’ont pas modifiée. Les constantes sont aussi mémorisées. | WARP compare déjà les constantes et met à jour partiellement la géométrie. Le mélange logiciel par primitive décrit par PCSX2 n’a pas été retrouvé dans le chemin examiné. Une copie régionale supplémentaire doit être justifiée par une mesure. |
| [GDC 2013, Forward+ et rendu différé](https://www.gdcvault.com/play/1017627/Advanced-Visual-Effects-with-DirectX), [exemple AMD TiledLighting11](https://gpuopen.com/learn/tiledlighting11-directx-11-sdk-sample/), [ForwardPlus11](https://gpuopen.com/learn/forwardplus11-directx-11-sdk-sample/) | Sélectionner les lumières par région peut réduire les évaluations inutiles. | WARP possède déjà une grille de sélection spatiale en DX11. Une passe Compute par tuiles reste une expérience éventuelle. La page GDC décrit le programme de la session. |
| [Richard’s Software, tutoriels DirectX 11](https://richardssoftware.blogspot.com/p/directx-11-tutorials.html) | Exemples de terrain avec LOD, instanciation, ombres, réflexions et SSAO. | Repères pour vérifier les fonctions existantes et comparer un effet isolé. Les exemples utilisent C# et SlimDX, que WARP n’ajoute pas. |
| [Microsoft, multithreading DX11](https://learn.microsoft.com/en-us/windows/win32/direct3d11/overviews-direct3d-11-render-multi-thread-support) | Vérifier les capacités du pilote avant de multiplier les contextes différés. | Garder les contextes actuels tant qu’un essai sur la machine cible ne démontre pas de gain. |
| [O3DE](https://o3de.org/download/), [Gems](https://docs.o3de.org/docs/user-guide/gems/), [Atom](https://docs.o3de.org/docs/atom-guide/what-is-atom/), [passes](https://www.docs.o3de.org/docs/atom-guide/dev-guide/render-pipelines/), [matériaux](https://docs.o3de.org/docs/atom-guide/look-dev/materials/material-system/) | Observer la séparation des passes, du matériel graphique et des données de matériaux. | Référence d’architecture uniquement. Aucun composant O3DE n’est ajouté. Conserver les contrats et backends propres à WARP. |

| [Bevy 0.1, article de présentation (2020)](https://bevy.org/news/introducing-bevy/) | ECS, suivi des changements, dépendances entre systèmes et passes, chargement asynchrone des ressources, modules et compilation incrémentale. | Pistes pertinentes à évaluer dans les contrats C++ existants. Voir l’analyse Bevy ci-dessous. |

## Analyse de Bevy

L’article présente Bevy 0.1 en 2020. Les noms d’API et les temps de compilation cités décrivent cette version. Ils ne constituent pas une mesure de WARP.

| Idée | État dans WARP | Suite proposée |
| --- | --- | --- |
| Suivi des changements | Le runtime partage les ressources et publie les révisions des transformations. Le worker accepte des images sautées. `changedDrawItemsSince` parcourt les indices déjà modifiés lorsque la révision avance. | Mesurer ce parcours après de nombreux déplacements. Si son coût devient notable, comparer un journal borné des changements avec le parcours actuel. Prévoir une capture complète si un consommateur est trop ancien ou si la scène change. |
| Dépendances entre passes | Les backends disposent d’étapes séparées et le profilage mesure leurs échanges. Le SSR et l’étalonnage ne sont pas universels ni gratuits. | Décrire les entrées, sorties et durées de vie des ressources pour une passe ciblée. Vérifier les barrières Vulkan et les conflits de ressources DX11 avant d’envisager un ordonnanceur commun. |
| Ressources asynchrones | Les ressources de scène sont partagées après publication. Le chargement progressif des cellules reste à intégrer. | Étudier le chargement en arrière-plan avec validation des versions, publication cohérente et respect des ressources encore utilisées par le GPU. Mesurer aussi la mémoire et le temps de première image. |
| Modules et compilation | WARP possède ses contrats C++, ses bibliothèques et ses révisions de modules. | Garder les cibles CMake indépendantes. Comparer les temps d’une modification locale et de ses tests avant de modifier les dépendances de compilation. |

La priorité proposée est de mesurer le coût CPU du suivi des changements sur des scènes statiques, peu mobiles et très mobiles. Comparer les temps médian et au 95e percentile, la mémoire et les indices transmis. Vérifier aussi les images sautées, le changement de génération de scène et l’égalité des transformations appliquées. Sur HD620, mesurer séparément le temps GPU et le temps total de l’image.

Une migration générale vers ECS ou `wgpu` n’est pas prévue par cette analyse. Aucun code Rust ni dépendance Bevy n’est ajouté. Les dépendances de rendu et les transferts GPU restent propres à chaque backend.

## Physique

| Source | Piste étudiée | Décision pour WARP |
| --- | --- | --- |
| [Jolt Physics](https://github.com/jrouwe/JoltPhysics), [architecture](https://github.com/jrouwe/JoltPhysics/blob/master/Docs/Architecture.md), [licence MIT](https://github.com/jrouwe/JoltPhysics/blob/master/LICENSE) | Formes convexes et maillages, collisions continues, contraintes, ajout groupé et organisation de la phase large. | En V18.050, le BVH de WARP ne réévalue que les branches concernées par une modification clairsemée. Les déplacements denses gardent un passage complet. Jolt reste une possibilité de prototype séparé. |

Jolt n’est pas intégré ni distribué avec WARP. Un prototype devrait comparer
la marche, les contacts de la verrière et les transformations avec les résultats
actuels. Il faudrait ensuite évaluer les formes, les unités, les contraintes,
le coût de compilation et les licences sur Windows et Linux.

## Changements retenus en V18.050

- Préparer une seule fois les lumières raster inchangées. Invalider sur les
  révisions de scène, de lumières, de paramètres et les changements
  d’éclairage. Les scènes sans identité suivie sont préparées à chaque fois.
- Réutiliser les tableaux CPU de parité Vulkan lorsque les matériaux et les
  lumières sont identiques. La mémoire GPU et sa synchronisation restent gérées
  par image en vol.
- Proposer un rejet des lumières d’intensité nulle en shader DX11. Cette
  variante reste désactivée par défaut. Vérifier la compilation, les images et
  les temps sur chaque GPU avant de l’activer.
- Réfitter uniquement les branches affectées du BVH physique lorsque peu
  d’instances bougent. Après ajout d’une instance, reconstruire l’arbre. Les
  mouvements denses utilisent un refit complet.
- Ajouter un étalonnage d’image commun aux backends. La saturation, le contraste
  et le vignettage s’appliquent après rendu et avant les superpositions du
  visualiseur. Le réglage est désactivé par défaut. Il travaille sur des pixels
  ARGB32 déjà encodés pour l’affichage. En présentation native, il impose une
  lecture CPU et un nouvel envoi GPU. Mesurer ce coût avant de l’utiliser en
  temps réel.

Les effets qui exigent la profondeur, les normales ou une image HDR nécessitent
des données supplémentaires. Un bloom HDR ou un SSAO commun reste à étudier
avec un contrat explicite de ces données. La brume et la pluie gardent leurs
chemins actuels.

Une qualité comparable à S.T.A.L.K.E.R. dépend aussi des contenus, des matériaux,
de l’éclairage et de la direction artistique. Les références ne garantissent
aucun niveau de qualité ni gain GPU à elles seules.

## Vérification

La [campagne 046](benchmark-paired-046.md) compare les options de rendu. Les
tests du BVH comparent les rayons après refit à une reconstruction indépendante.
Le workflow de validation cible les backends modifiés, les shaders et les tests
physiques. Les résultats GPU sur HD 620 et Iris restent à recueillir.
