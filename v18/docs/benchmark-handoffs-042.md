# Campagne des échanges entre modules

Le scénario **Échanges entre modules et verrière · V18.042** est disponible dans
le laboratoire en ligne sur la branche `codex/v18-backend-adaptation`.
Le catalogue vérifie l’empreinte SHA-256 du script avant son exécution.
Le scénario nécessite WARP V18.042 ou ultérieur.

## Déroulement

1. Vérification du pack de scène et détection des articulations de la verrière.
2. Pour DX11, Vulkan et LumaTrace, rendu fixe avec les ombres, avec Z-Escargot,
   puis sans les ombres. Le laboratoire choisit ses vues de prévisualisation.
3. Pour chaque backend, ouverture et fermeture de la verrière à des instants
   simulés de 0, 25, 50 et 100 % du cycle. Une image est rendue à chaque point.
4. Mesure des pas physiques, des transformations et des requêtes du BVH de
   collision. Le coût de synchronisation du BVH est séparé des requêtes.
5. Export des temps de fonctions, des échanges et des copies quand ces données
   sont fournies par le moteur.

La résolution par défaut est 960 × 540. La limite globale est de 18 minutes.
Chaque backend reçoit une part du temps restant. Le script interrompt un
processus qui dépasse son budget et conserve les rapports disponibles.
Les exécutions incomplètes sont signalées. Aucun résultat n’est envoyé en ligne.

## Fichiers

| Fichier | Contenu |
|---|---|
| `render-summary.csv` | Temps de rendu, variantes et mises à jour de scène |
| `handoffs.csv` | Temps des étapes de transfert entre composants |
| `copies.csv` | Compteurs d’éléments capturés ou copiés |
| `functions.csv` | Temps CPU et GPU par fonction quand disponibles |
| `physics.csv` | Temps des pas, transformations et positions des articulations |
| `collision-bvh.csv` | Synchronisation et requêtes du BVH de collision |
| `campaign-summary.json` | État des phases et nombre de lignes |
| `scene-info.json` | Identité et empreintes de la scène et de l’exécutable |

Les rapports bruts et journaux restent dans le sous-dossier `measurements-*`.
Le temps fixe est un temps écoulé de bout en bout avec transfert de sortie.
Le temps mobile est celui du worker. Les pas de physique sont exécutés
synchroniquement pour reproduire les poses. Ils ne mesurent pas la cadence du
thread interactif. Les étapes peuvent se chevaucher et leurs durées ne
s’additionnent pas au temps de l’image. Les horodatages GPU dépendent du backend.
Comparer les mêmes scène, matériel, résolution et options entre révisions.
