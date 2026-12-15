# ZE2 — Journal des décisions, 15 décembre 2026

Branche expérimentale : `feature/z-escargot2-spiral-cluster-001`. Scène V17.650, moteur V17.037. Conserver la [Build 34](https://github.com/glaby91/moteur3d/actions/runs/49516434204) comme témoin matériel. Ne pas fusionner automatiquement dans le moteur officiel.

| Décision | Motivation | État |
|---|---|---|
| Groupes de sources complets | Éviter la disparition partielle arbitraire des objets | 8933efc, expérimental |
| Quotas par surface projetée et redistribution | Protéger les facettes puis réutiliser les budgets libres | 93883f6, 7342f15 |
| Budget 120k/250k/400k | Partir du niveau économique, élargir si nécessaire ; plafond absolu 400k triangles soumis | 370c005, 3c8b39a |
| Atlas compact | Exploiter les interstices sans agrandir la texture | 11b3cf3, 7efc456 ; 1000 configurations synthétiques : 57,92% à 87,91% de remplissage, pas un benchmark GPU |
| Fond directionnel | Ne plus assimiler tout pixel vide à une couleur uniforme | 53bf416, 2eecfd9, 0675660 ; approximation |
| Priorité aux impacts répétés | Donner plus de poids aux sources rencontrées par la spirale | 91fd580 |
| Découpage proche caméra | Préserver la partie visible des facettes | 4d1fb76, 46e9eec |
| Référence indépendante | Ne pas supposer que le CPU WARP est exempt d'erreur | ef3a935, 6ef0c759 ; workflow Blender réussi |
| 128 récepteurs adaptatifs | Dépasser la limite de 64 tout en gardant la mémoire atlas et les 768 rayons | ca27a94, 55246c2, df04cd0 ; validation GPU en attente |

## Référence optique
[Blender Cycles, run 49523038402](https://github.com/glaby91/moteur3d/actions/runs/49523038402), [archive](https://github.com/glaby91/moteur3d/actions/runs/49523038402/artifacts/16872082747).
Caméra (44.055, 4.700, 8.133) m, cap 180.3°, inclinaison 0.9°, FOV horizontal 61°, 1000x680. Archive scène V17.650 vérifiée SHA-256. L'import utilise les maillages et transformations auteurs, mais pas toutes les textures, le feuillage détaillé ni l'éclairage exact WARP. Le rendu et la carte des intersections sont une référence géométrique indépendante, pas un étalon photométrique absolu. La comparaison visuelle indique une disposition similaire du bâtiment réfléchi ; aucune équivalence pixel à pixel démontrée. Les 93 panneaux visibles rapportés lors de la comparaison motivent le plafond 128, sans garantir leur admission effective.

## Observations matérielles Build 34
Captures HD620 rapportées : 257713 à 396180 triangles ZE2, cache parfois à 0 rayon ; 5.3 à 17.9 FPS affichés dans les vues rapprochées, RAM système 90–91%. Poses et réglages différents : pas de comparaison causale. Le temps de rendu affiché n'est pas nécessairement le temps de trame complet.

## Suite et critères de promotion
- Préserver toutes les facettes utiles, ne pas réduire brutalement leur nombre pour gagner des FPS.
- LOD optique partagé : simplification préservant silhouettes, UV, matériaux et occultations ; pas encore intégré.
- Budget adaptatif lié à la surface visible et au coût réel ; éviter la saturation habituelle à 400k.
- Atlas haute définition local, mesure des rejets par limite / atlas / géométrie.
- Culling indépendant caméra et reflets, transparence, photométrie et stabilité temporelle.
- Comparaison à pose, exposition, résolution et réglages identiques ; P50/P95/P99, RAM, temps CPU/GPU, artefacts en mouvement.
- Compilation et tests de la version 128 avant promotion. Aucun gain FPS ni couverture totale garantis.

Voir [documentation technique Z Escargot](Z_ESCARGOT_TECHNIQUE.md).
