# Outils temporels partagés · V18.065

Le module `lt3_temporal_tools_v18` R002 reprend l'organisation temporelle V17
dans des en-têtes indépendants du backend. Les en-têtes V17 restent des points
d'entrée compatibles.

| Outil | Usage |
| --- | --- |
| `temporal_contract.h` | Vérification des révisions, de la pose et de l’âge. Une pose différente donne au mieux un candidat à vérifier. |
| `VisibilityMemo` | Mémorisation exacte des masques immuables, utilisée par la préparation LT2.5. Les données optiques sont recalculées. |
| `temporal_pipeline.h` | Cache exact borné, validité des zones et règles de réutilisation selon la surface. Le budget ne limite que le travail facultatif. |
| `temporal_visibility_region.h` | Prototype de classification d’une région de mouvement issu de V17. Il reste désactivé tant que ses hypothèses numériques et les plans de coupe n’ont pas été validés pour le backend. |

Les producteurs doivent renseigner toutes les dépendances, y compris les rayons
secondaires et les zones voisines. Un résultat synthétique, une zone réactive
ou une dépendance incomplète ne permettent pas une réutilisation exacte.

Aucun backend LT3 ni génération d’image n’est activé. Les adaptateurs profondeur,
mouvement et présentation restent à développer. La cadence présentée, la cadence
réellement rendue et la latence devront être mesurées séparément.

Les tests V18 couvrent les invalidations, collisions, limites de budget et
règles de surface. Les tests de recherche V17 restent exécutables. Voir
[les mesures CPU et le protocole graphique](optimisations-et-lt3-064.md).
