# WARP 18.073 — catalogue optique en mouvement

## Constat sur la campagne 18.072

La campagne HD620 à 960 × 540 indique environ 3 042 ms par image de construction du catalogue en DX11, 3 437 ms en Vulkan et 2 895 ms en LumaTrace avec physique active. Les mesures directes de physique sont respectivement de l’ordre de 16,56, 16,06 et 23,28 ms en médiane. Ces mesures portent sur des périmètres différents et ne doivent pas être additionnées. La campagne contient peu d’images avec physique active, ce qui limite la précision.

Le code recréait la session optique à chaque révision de scène. Un mouvement rigide incrémentait cette révision. La reconstruction reparcourait les triangles, reconstruisait les blocs résidents et les index, y compris pour les objets immobiles.

## Modifications

- Pour une scène identique et un mouvement rigide suivi, conserver des blocs résidents immuables par objet et reconstruire ceux des objets déplacés.
- Actualiser les bornes, réajuster les index spatiaux et recalculer les plans optiques si nécessaire.
- Conserver les anciens instantanés pour les travailleurs asynchrones. Le plan de rendu est recalculé pour la caméra courante.
- Reconstruire intégralement si le suivi est incomplet, si la topologie ou les matériaux changent, si les paramètres de matériau affectent l’admissibilité, ou si le mode utilise une traversée incompatible.
- Ajouter les mesures « Actualisation catalogue optique » et « Reconstruction catalogue optique » dans le profil par fonction.

Le test ciblé compare les bornes, blocs, candidats et plans avec une reconstruction complète. Il couvre un déplacement ordinaire, une rotation optique, des révisions sautées, le partage des blocs et les invalidations.

## Recherche en quatre passes sur GitHub

1. Revisions et cohérence. Le contrat local sépare géométrie, matériaux et paramètres. Le suivi explicite des buffers et la distinction entre modification et validation sont également documentés par Embree. [Mise à jour des buffers](https://github.com/RenderKit/embree/blob/master/doc/src/api/rtcUpdateGeometryBuffer.md) et [validation de scène](https://github.com/RenderKit/embree/blob/master/doc/src/api/rtcCommitScene.md).
2. Structure spatiale. Embree décrit le réajustement quand seuls les sommets changent. WARP applique ce principe à ses index d’objets en conservant une reconstruction sûre pour les autres cas. [Qualité de construction](https://github.com/RenderKit/embree/blob/master/doc/src/api/rtcSetGeometryBuildQuality.md).
3. Soumission GPU. Les exemples Vulkan décrivent les ressources par image et par thread ainsi que le coût de trop nombreux petits buffers de commandes. Les exemples Microsoft illustrent la réutilisation des allocateurs après clôture. Les chemins GPU de WARP restent inchangés dans cette révision. Mesurer les attentes avant de changer leur synchronisation. [Khronos](https://github.com/KhronosGroup/Vulkan-Samples/blob/main/samples/performance/command_buffer_usage/README.adoc) et [Microsoft](https://github.com/microsoft/DirectX-Graphics-Samples/blob/master/MiniEngine/Core/CommandAllocatorPool.cpp).
4. Validation. Comparer les résultats à la reconstruction complète, puis relancer le même parcours sur le HD620 avec et sans physique. Relever les temps des deux nouvelles étapes, le temps total par image, les FPS et les différences visuelles. Les résultats d’un runner sans GPU dédié ne mesurent pas les performances sur le HD620.

Aucun gain de FPS après modification n’est établi avant une nouvelle campagne comparable. Un déplacement optique peut encore reconstruire les plans et les index sont réajustés en entier. Si ces étapes dominent, mesurer leur coût avant d’ajouter une mise à jour plus fine.
