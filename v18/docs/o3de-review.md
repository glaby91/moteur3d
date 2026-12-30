# O3DE et Atom — examen pour WARP V18

Étude du 30 décembre 2026. Décision actuelle **référence d’architecture uniquement**. Aucun code, binaire ou outil O3DE n’est ajouté à WARP par cette étude.

## Périmètre et méthode

| Source | Révision examinée | Couverture |
| --- | --- | --- |
| [O3DE](https://github.com/o3de/o3de/tree/45f87d417b32832ccf0ba6a4475c65190fcb51c9) | `45f87d4`, branche de développement | 31 302 fichiers suivis. Analyse textuelle des 16 434 fichiers de code C/C++ et assimilés, 895 fichiers de shaders, 58 Markdown et 5 766 autres fichiers texte reconnus. Environ 3,2 millions de lignes de code. |
| [Site de documentation](https://github.com/o3de/o3de.org/tree/e4f03d1c0e78d38beee3c0d3c60bad954faf8bf2) | `e4f03d1` | 1 228 Markdown de `content` indexés, dont les guides Atom, rendu, matériaux, outils et moteur. Les modèles de tickets hors du contenu publié et les médias ne sont pas examinés. |

Le relevé automatique porte sur les chemins, le nombre de lignes et les termes liés aux passes, ressources, reflets, visibilité, éclairage, streaming, tâches et physique. Il inclut du code de tests, d’outils et des composants tiers présents dans le dépôt. La lecture détaillée porte sur les chemins Atom cités ci-dessous et leurs guides. L’indexation ne garantit pas une lecture manuelle de chaque ligne. Les scènes et performances O3DE n’ont pas été exécutées sur la HD620.

## Architecture observée

Le [guide du rendu][frame-doc] décrit le passage des composants vers les Feature Processors, puis les Draw Packets, vues, listes de dessin et passes. Le [système de passes][passes-doc] sépare la configuration des passes de leur exécution. Le [FrameScheduler][scheduler] construit et compile le graphe d’utilisation des ressources, puis le fait exécuter. Les transitions, la synchronisation et la réutilisation de mémoire transitoire dépendent du backend.

Les [backends RHI][rhi] présents dans cette révision sont DX12, Vulkan, Metal et Null. Ils ne constituent pas une implémentation DX11 prête à brancher dans WARP. Le [contrat V18](../../engine/render/backend_contract.h) expose déjà une interface C versionnée et des capacités. Il faut préserver cette frontière pour les backends DX11, Vulkan, Compute, CPU et LumaTrace.

## Comparaison et décisions

| Sujet | Ce que montre Atom | Situation WARP et piste proposée |
| --- | --- | --- |
| Passes et ressources | Les scopes déclarent les ressources utilisées. Le planificateur connaît les dépendances et durées de vie. [Code][scheduler] | WARP possède un contrat de backend et des options d’image communes. Cartographier d’abord les entrées/sorties des passes existantes. Tester un petit enchaînement désactivable avant toute généralisation. La synchronisation GPU reste propre à chaque API. |
| Reflets hors écran | Les sondes utilisent des cubemaps, des volumes et une correction de parallaxe optionnelle. [Sonde][probe] · [Shader][probe-shader] | Essayer une sonde statique locale pour la géode et les objets hors écran. Comparer à Z-Escargot et au SSR. Une sonde statique n’actualise pas automatiquement les objets mobiles. Tester les raccords et le déplacement de caméra. |
| SSR | Le [shader de trace][ssr] marche dans la profondeur et affine une intersection. Le [compositeur][ssr-composite] limite selon la rugosité et conserve le repli cubemap si nécessaire. Des passes de filtrage et d’historique sont optionnelles. [Réglages][ssr-code] | Le [compte rendu Bevy](bevy-review.md#6-ssr-et-reflets) relève déjà un SSR sur DX11 et LumaTrace. Priorité au masque de rugosité et à une mesure du coût des pixels traités. Tester le filtrage temporel séparément, avec remise à zéro après changement de scène, de caméra ou de résolution. |
| Lumières et visibilité | Les [passes de sélection des lumières][lights] et le [système de visibilité][culling] servent des besoins différents. La visibilité est évaluée pour les vues. | La grille d’éclairage et la sélection d’objets existent déjà dans WARP. Mesurer le nombre d’objets et de lumières retenus par vue avant d’envisager une nouvelle passe GPU. Une vue d’ombre ou de reflet peut voir ce que la caméra principale ne voit pas. |
| Matériaux | Les [groupes de ressources][srg] décrivent les données liées aux shaders. Le [guide matériaux][materials] suit les données du matériau vers le rendu. | Examiner les mises à jour de scène, de vue et de matériau séparément. V18.050 réutilise déjà certains tableaux et paramètres inchangés. Instrumenter les mises à jour réelles avant d’ajouter un cache. Une ressource modifiée doit invalider les données qui en dépendent. |
| États de pipeline | Le [cache d’états][pipeline-cache] est séparé du code des fonctionnalités. | Recenser les créations d’états et de shaders par backend. Précompiler les variantes utiles et mesurer démarrage, mémoire et saccades. Ne pas multiplier les variantes sans bénéfice mesuré. |
| Textures | Le [contrôleur][stream] et le [pool][stream-pool] gèrent niveaux de mip, priorités et budget mémoire. | Étudier des textures progressivement disponibles à distance. Séparer lecture, décodage et transfert. Publier une ressource seulement quand elle est prête et conserver l’ancienne tant que le GPU l’utilise. Tester les annulations et les ressources trop grandes. |
| Mesure GPU | Les [requêtes GPU][queries] et le [planificateur][scheduler] exposent des points de mesure et de travail distincts. | Associer les temps CPU et GPU aux passes. Lire les requêtes après disponibilité sans bloquer la présentation. Le banc local HD620 reste la référence pour décider. |

## Expérience proposée sur la géode

1. Conserver une référence WARP inchangée avec la même scène, les mêmes caméras et les mêmes réglages.
2. Comparer séparément SSR actuel, SSR pondéré par rugosité, Z-Escargot et sonde statique locale. Ne pas activer plusieurs changements à la fois.
3. Vérifier miroir, eau, géode et objet hors écran, de jour et de nuit. Ajouter un mouvement de caméra pour repérer les clignotements.
4. Relever les temps par passe, le temps total par image, les percentiles, la mémoire et le nombre de pixels traités. Séparer la première image du régime stabilisé.
5. Conserver une solution seulement si le résultat visuel et les temps justifient son coût sur la HD620. Les captures restent locales.

## Ce qui reste hors périmètre

Aucune migration vers O3DE, aucun remplacement des backends et aucun import de Gems. Les outils d’édition, la réflexion générale et le système d’assets d’O3DE peuvent inspirer des contrats limités si un besoin WARP est établi. Les [licences O3DE](https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/LICENSE.txt) et celles des composants tiers doivent être vérifiées individuellement avant toute réutilisation. La présente étude ne réutilise pas de code.

Voir aussi l’[étude Jolt](jolt-review.md) et l’[index des références](README-techniques.md).

[frame-doc]: https://github.com/o3de/o3de.org/blob/e4f03d1c0e78d38beee3c0d3c60bad954faf8bf2/content/docs/atom-guide/dev-guide/frame-rendering.md
[passes-doc]: https://github.com/o3de/o3de.org/blob/e4f03d1c0e78d38beee3c0d3c60bad954faf8bf2/content/docs/atom-guide/dev-guide/passes/pass-system.md
[materials]: https://github.com/o3de/o3de.org/blob/e4f03d1c0e78d38beee3c0d3c60bad954faf8bf2/content/docs/atom-guide/dev-guide/materials/material-system-data-flow.md
[scheduler]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/RHI/Code/Include/Atom/RHI/FrameScheduler.h
[rhi]: https://github.com/o3de/o3de/tree/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/RHI
[probe]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/Feature/Common/Code/Source/ReflectionProbe/ReflectionProbe.cpp
[probe-shader]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/Feature/Common/Assets/Shaders/Reflections/ReflectionProbeRenderCommon.azsli
[ssr]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/Feature/Common/Assets/Shaders/Reflections/ReflectionScreenSpaceTrace.azsli
[ssr-composite]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/Feature/Common/Assets/Shaders/Reflections/ReflectionScreenSpaceComposite.azsl
[ssr-code]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/Feature/Common/Code/Source/SpecularReflections/SpecularReflectionsFeatureProcessor.cpp
[lights]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/Feature/Common/Code/Source/CoreLights/LightCullingPass.cpp
[culling]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/RPI/Code/Include/Atom/RPI.Public/Culling.h
[srg]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/RPI/Code/Include/Atom/RPI.Public/Shader/ShaderResourceGroup.h
[pipeline-cache]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/RHI/Code/Include/Atom/RHI/PipelineStateCache.h
[stream]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/RPI/Code/Source/RPI.Public/Image/StreamingImageController.cpp
[stream-pool]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/RPI/Code/Include/Atom/RPI.Public/Image/StreamingImagePool.h
[queries]: https://github.com/o3de/o3de/blob/45f87d417b32832ccf0ba6a4475c65190fcb51c9/Gems/Atom/RHI/Code/Include/Atom/RHI/QueryPool.h
