# Visibilité des objets et pistes Vulkan

## Mise en œuvre V18

Les limites des parties appartenant au même objet sont réunies pour le rejet caméra.
DX11 et Vulkan utilisent ces limites pour leurs plages opaques. Les plages adjacentes
visibles peuvent être soumises ensemble. Les transparences et le terrain généré
conservent leurs chemins existants. Les autres scènes gardent le comportement historique.

Le BVH est construit d'abord sur les objets, puis sur leurs triangles. Les rayons
primaires, les ombres et les réflexions parcourent le même arbre complet. Les
transformations refont les limites des nœuds touchés. Les triangles restent stockés
en coordonnées monde dans l'adaptateur actuel.

Pour une direction solaire inchangée, les anciennes et nouvelles limites des objets
déplacés déterminent les tuiles des cartes d'ombre à retracer. L'atlas des bords
est reconstruit. Si les limites sortent de la couverture globale, ou si le soleil
change, la carte entière est recalculée. Les métriques `shadow_update` indiquent
`reused`, `regions` ou `full`.

## Références étudiées

- [Livre Vulkan, chapitre 19](https://github.com/lwjglgamedev/vulkanbook/blob/master/bookcontents/chapter-19/chapter-19.md) et [exemple Khronos de multi-draw indirect](https://docs.vulkan.org/samples/latest/samples/performance/multi_draw_indirect/README.html).
  Piste prioritaire à mesurer pour les grandes scènes. Regrouper les ressources,
  préparer les commandes indirectes et comparer le rejet CPU au rejet compute.
  Vérifier multiDrawIndirect et les limites du périphérique avant activation.
- [Chapitre 16](https://github.com/lwjglgamedev/vulkanbook/blob/master/bookcontents/chapter-16/chapter-16.md).
  Les cascades peuvent améliorer la résolution proche. Comparer à Z-Shadow sur
  une caméra mobile, notamment les ombres hors champ et les transitions.
- [Chapitre 18](https://github.com/lwjglgamedev/vulkanbook/blob/master/bookcontents/chapter-18/chapter-18.md).
  Les adresses de buffers sont une option pour l'accès aux données. Mesurer leur
  intérêt et contrôler les durées de vie avant de changer le contrat de ressources.
- [Chapitre 20](https://github.com/lwjglgamedev/vulkanbook/blob/master/bookcontents/chapter-20/chapter-20.md)
  et [discussion Khronos](https://community.khronos.org/t/why-my-multithread-rendering-in-vulkan-is-actually-slower/104663/2).
  Grouper les travaux similaires et éviter un command buffer par objet.
- [Tutoriel Khronos](https://docs.vulkan.org/tutorial/latest/00_Introduction.html) et
  [synchronisation](https://docs.vulkan.org/tutorial/latest/Synchronization/introduction.html).
  Examiner les barrières et ressources par image en vol. Le rendu dynamique et
  les sémaphores de chronologie sont des pistes à évaluer avec les capacités
  des GPU ciblés.

## Mesures à effectuer

Comparer sur le même GPU, la même scène et le même parcours les temps CPU de
préparation et de soumission, le temps GPU, les objets rejetés et les appels
de dessin. Inclure une verrière mobile, les reflets hors champ et les ombres
de jour et de nuit. Vérifier la parité visuelle avant de retenir un changement.
Aucun gain de performance n'a encore été mesuré pour ces modifications.

## Références DirectX

- [Microsoft Learn, optimisation DirectX](https://learn.microsoft.com/fr-fr/windows/uwp/gaming/directx-optimization-and-advanced-topics).
  Examiner la latence de présentation et la récupération après perte du périphérique.
- [Boucle d'entrée et de rendu](https://learn.microsoft.com/fr-fr/windows/uwp/gaming/optimize-performance-for-windows-store-direct3d-11-apps-with-coredispatcher)
  et [chaînes d'échange DXGI 1.3](https://learn.microsoft.com/fr-fr/windows/uwp/gaming/reduce-latency-with-dxgi-1-3-swap-chains).
  Le guide utilise UWP. WARP utilise Qt et des fenêtres natives, ce qui demande
  une adaptation des mécanismes de présentation. Mesurer la latence et les
  temps de blocage de Present avant de changer la boucle.
