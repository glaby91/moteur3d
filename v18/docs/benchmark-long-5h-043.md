# Campagne longue WARP, cinq heures

## Utilisation

Dans **Outils → Laboratoire**, cocher **Exécuter un scénario PowerShell en
ligne**, choisir la branche `codex/v18-backend-adaptation`, puis **Actualiser**.
Sélectionner **Campagne longue 5 h · V18.043** et lancer. Le catalogue fournit
l’URL du script et vérifie son SHA-256. WARP V18.042 ou ultérieur est requis.
Le script n’exige aucune recompilation.

La limite est de 300 minutes, avec une réserve pour l’export final. Le laboratoire
affiche l’avancement et permet d’annuler. Une campagne interrompue conserve
les rapports disponibles. Prévoir de l’espace disque pour les rapports bruts.
Aucune image n’est enregistrée et aucun résultat n’est envoyé sur GitHub.

## Mesures

- DX11 Raster, Vulkan et LumaTrace aux résolutions 640 × 360, 960 × 540,
  1280 × 720 et 1920 × 1080. Les backends Compute et CPU/GI sont testés
  à résolution réduite.
- Plusieurs vues et passages avec et sans profilage, ombres, réflexions,
  Z-Escargot, Z-Reflect, pluie et atmosphère. Des variantes propres au backend
  couvrent notamment MSAA, visibilité, niveau de détail et paramètres LT.
- Ouverture et fermeture de la verrière à plusieurs positions, puis des autres
  articulations si la scène en contient. Les passages alternent les fréquences
  physiques simulées de 60, 35, 120 et 200 Hz.
- Temps de rendu, fonctions CPU/GPU disponibles, échanges entre composants,
  copies, transformations, mise à jour des ombres et du BVH, ainsi que des
  requêtes du BVH de collision.

Les variantes peuvent être ignorées par un backend ou modifier la qualité.
Les échecs et les blocs interrompus figurent dans `runs.csv`. Après deux échecs
consécutifs sans résultat valide, le backend est écarté pour la suite.

## Résultats

| Fichier | Contenu |
|---|---|
| `render-summary.csv` | Temps par vue, variante et position, percentiles quand disponibles |
| `comparisons.csv` | Écarts et accélérations par rapport à la variante de base |
| `functions.csv` | Temps des fonctions CPU/GPU rapportées par le moteur |
| `hotspots.csv` | Classement des fonctions par temps exclusif moyen pondéré |
| `handoffs.csv`, `copies.csv` | Étapes et volumes des échanges |
| `physics.csv`, `collision-bvh.csv` | Pas physiques, positions et coût des requêtes |
| `runs.csv`, `campaign-summary.json` | Couverture, statuts et compteurs |
| `scene-info.json` | Identité et empreintes de l’exécutable et de la scène |

Les rapports bruts sont conservés dans `measurements-*`. Le rendu fixe mesure
le temps écoulé côté hôte avec lecture des pixels. Le rendu mobile utilise le
temps du worker. La physique est avancée de façon synchrone dans un processus
séparé et ne mesure pas directement la cadence interactive. Les temps GPU
existent lorsque le backend fournit des horodatages. Les étapes peuvent se
chevaucher et leurs durées ne s’additionnent pas au temps de l’image.

Pour une analyse, transmettre les CSV, `campaign-summary.json` et
`scene-info.json`. Ajouter les journaux du bloc concerné si une erreur apparaît.
