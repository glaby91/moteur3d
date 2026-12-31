# WARP V18.072 — scène et ombres

## Journal de scène

Le journal garde les indices modifiés par révision, dans la limite de
262 144 événements et 256 révisions. Une requête trop ancienne parcourt les
révisions de tous les éléments. Une révision dépassant la capacité est
entièrement expirée. Plusieurs modifications du même élément sont dédupliquées.
Le journal appartient au thread propriétaire de la scène, comme la liste des
éléments de dessin.

## Recalcul des hiérarchies

Pour une plage contiguë couvrant au moins 87,5 % des primitives, les deux
hiérarchies sont parcourues des enfants vers les parents. Les mises à jour
clairsemées conservent le chemin existant. Ce calcul peut marquer davantage
de nœuds pour le transfert GPU. Le coût total du transfert doit donc être
mesuré sur le GPU cible.

## Empreintes d’ombre

Le prototype `planar_shadow_footprint.h` projette un objet convexe opaque
sur un plan. Une translation sous lumière directionnelle réutilise le polygone
projeté. Les cas limites renvoient un résultat incertain pour permettre un
autre calcul. Une rotation, une modification de la lumière et les lumières
ponctuelles imposent une reconstruction. Le prototype ne gère pas les surfaces
courbes, les objets non convexes en une seule pièce, les ombres douces ou les
occlusions entre récepteurs. Il n’est pas branché au rendu.

## Tests

Dans une configuration CMake V18 avec `BUILD_TESTING=ON`, compiler puis
exécuter `warp_v18_draw_change_journal_test`,
`warp_v18_scene_refit_test` et
`warp_v18_planar_shadow_footprint_test`. Le premier teste les révisions,
les doublons et l’expiration. Le deuxième compare les deux hiérarchies à
un recalcul complet. Le troisième compare la projection à des intersections
indépendantes rayon/boîte orientée.

Le microbenchmark du journal s’exécute avec
`warp_v18_draw_change_journal_test --benchmark journal.csv`. Il compare
500 requêtes répétées sur une même révision, avec un historique synthétique.
Les temps incluent les allocations des résultats du nouveau chemin. Il ne
mesure ni le coût d’écriture du journal ni une image complète. Les résultats
dépendent du cache et du compilateur.

Le workflow ciblé exporte le CSV et lance aussi la comparaison avant/après
du pipeline. Les mesures sur un pilote logiciel ne permettent pas de conclure
sur la HD 620. Pour valider les objectifs de 33 ms et 25 ms sous LT, mesurer
les trois backends sur la machine cible, physique active, qualité moyenne,
avec la même scène, le même parcours et la même résolution. Examiner les
temps CPU et GPU différés, les transferts, les percentiles et les images.
