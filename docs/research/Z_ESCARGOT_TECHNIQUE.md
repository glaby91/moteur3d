# Z Escargot — Documentation technique

**Statut :** technologie expérimentale CSE WARP, ZE2, 15 décembre 2026. Moteur V17.037, scène de référence V17.650. Ce document décrit l'architecture et distingue les fonctions intégrées des pistes de recherche.

## 1. Objectif et principe
Reconstruire des reflets géométriquement cohérents à coût limité, sans lancer un path tracing complet pour chaque pixel. Z Escargot acquiert des informations optiques par un balayage spiralé déterministe, sélectionne les objets réfléchis, puis projette leur géométrie sur les surfaces réfléchissantes. La spirale est une méthode de découverte, non une garantie de couverture exhaustive. ZE2 privilégie l'intégrité des groupes de sources et le partage des ressources entre récepteurs. Z Reflect est une technique distincte ; LT3 n'est pas une dépendance.

## 2. Modèle optique
Pour un point P sur un miroir de normale unitaire N, un rayon incident I orienté vers P est réfléchi selon :
```
R = I - 2 dot(I,N) N
```
La transformation miroir d'un point Q relativement au plan N·X=d est :
```
Q' = Q - 2 (dot(Q,N)-d) N
```
Pour un miroir plan, projeter la géométrie réfléchie revient à observer la scène depuis la caméra symétrique. Le clipping doit conserver le demi-espace physique correct, la profondeur doit départager les objets occultants, et la projection doit utiliser la même caméra que le rendu principal. Les facettes planes d'une géode sont traitées individuellement. Les surfaces courbes continues et les réflexions récursives exactes ne sont pas garanties.

## 3. Chaîne ZE2
```mermaid
flowchart TD
 A[Caméra et scène] --> B[Catalogue de récepteurs autorisés]
 B --> C[Visibilité, clipping, priorité projetée]
 C --> D[Admission et atlas]
 D --> E[Sondes spiralées et intersections BVH]
 E --> F[Classement des groupes de sources]
 F --> G[Quotas et redistribution globale]
 G --> H[Projection GPU et profondeur]
 H --> I[Composition Fresnel et environnement]
 I --> J[Image et télémétrie]
```

- Catalogue : identifier les objets et surfaces autorisés ; utiliser les plans et propriétaires de triangles de la scène.
- Visibilité : empreintes projetées, masque de visibilité et priorité par surface ; découper les triangles traversant le plan proche.
- Acquisition : progression centre-bord dans les coordonnées barycentriques avec angle d'or 2,39996323 rad et rayon proportionnel à la racine de l'indice normalisé. Les impacts répétés augmentent la priorité. Les sondes hors écran sont ignorées.
- Sélection : index spatial des sources, test de demi-espace et d'empreinte réfléchie, blocs contigus de triangles. Mode atomique : admettre un groupe visible complet ou le différer ; ce n'est pas encore un LOD de maillage.
- Budget : quotas pondérés par racine de surface projetée ; seconde passe sur les groupes différés. Compter la géométrie réellement soumise, y compris le padding GPU. Limiter le total à 400 000.
- GPU : géométrie résidente, blocs indexés, projection miroir et profondeur, atlas recadré ; composition des transparences. La texture optique est approximative en éclairage.
- Cache : réutilisation lorsque la clé caméra est identique ; un HUD à zéro rayon peut représenter un plan réutilisé, pas une désactivation.

## 4. Paramètres et invariants
| Paramètre | Valeur / règle |
|---|---|
| Récepteurs de base | 4 couches |
| Atlas standard | Jusqu'à 24 récepteurs |
| Dense historique | 64 |
| Dense atomique expérimental | Jusqu'à 128 ; atlas et candidats peuvent limiter le nombre réel |
| Rayons globaux | 768 maximum ; répartition adaptative jusqu'à 12 par récepteur |
| Budget géométrique | 120k initial, 250k intermédiaire, 400k absolu en mode automatique atomique |
| Résolution optique des tuiles supplémentaires | 25/35/50/75% suivant empreinte et espace disponible |
| Atlas physique | 75% de la résolution par dimension, couches existantes ; pas d'agrandissement prévu pour 128 |

Configuration expérimentale Windows (variables avant le lancement de WARP) :
```bat
set CSE_WARP_ZE2_HITS=1
set CSE_WARP_ZE2_ATOMIC_SOURCES=1
set CSE_WARP_ZE2_MAX_TRIANGLES=AUTO
```
Les valeurs explicites 120000, 250000 et 400000 fixent le plafond en mode atomique. AUTO correspond à l'absence de valeur numérique reconnue. Le mode ZE2 doit également être choisi dans le lanceur ou l'interface. L'ancien comportement est conservé sans opt-in atomique.

## 5. Implémentation
| Composant | Fichier |
|---|---|
| Planificateur, sélection et cache | [object_projected.h](../../v17/escargot/object_projected.h) |
| Allocation atlas | [atlas010.h](../../v17/escargot/atlas010.h) |
| Visibilité | [ze2_visibility.h](../../v17/escargot/ze2_visibility.h) |
| Historique | [ze2_temporal.h](../../v17/escargot/ze2_temporal.h) |
| Projection DX11 résidente | [m3d_escargot_projected_d3d11.h](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_escargot_projected_d3d11.h) |
| Composition | [m3d_directx11_raster_shader.h](../../experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_directx11_raster_shader.h) |
| Référence indépendante | [ze2_blender_reference650.py](../../v17/tools/ze2_blender_reference650.py) |

La présente implémentation cible le chemin HLSL/DX11 utilisé par LumaTrace. Ne pas présumer une parité Vulkan/SPIR-V ou macOS.

## 6. Validation et mesures
1. Figer scène, pose, exposition, heure, résolution et qualité.
2. Comparer CPU WARP, ZE2 et Blender : identifiants des objets rencontrés, profondeur, silhouette et couleur. L'import Blender approximant les matériaux et la lumière, séparer géométrie et photométrie.
3. Vérifier la stabilité en déplacement, aux bords d'écran, à travers les occultations, au passage proche et en jour/nuit.
4. Mesurer triangles réels et paddés, rayons, récepteurs admis et différés, taux de couverture, coût CPU/GPU, mémoire et temps de trame P50/P95/P99.
5. Contrôler budget, bornes de tuiles, non-chevauchement, indices valides, absence de trous et régressions du rendu de l'eau.
6. Rejouer les tests synthétiques et les parcours réels ; les simulations ne remplacent pas la compilation et les mesures matérielles.

La référence V17.650 utilise la caméra X44.055 Y4.700 Z8.133, cap 180.3°, inclinaison 0.9°, FOV 61°, 1000x680. Voir le [journal des décisions](ZE2_DECISIONS_2026-12-15.md) pour les résultats et les limites.

## 7. Limites et prochaines évolutions
- Un groupe complet coûte parfois trop cher : créer de vrais LOD optiques avec conservation des contours, UV, matériaux et normales. Partager les maillages entre facettes, mais compter séparément chaque soumission GPU.
- Distinguer une absence réelle de géométrie (ciel) d'une omission due au budget ; le fond directionnel actuel ne le garantit pas.
- Réserver la haute résolution aux grandes facettes, contrôler les rejets de l'atlas et leur stabilité.
- Décorréler le culling de la caméra principale et celui des caméras réfléchies.
- Contrôler l'énergie, Fresnel, transparences et illumination ; ne pas assimiler ZE2 à un path tracer multirebond.
- Instrumenter les motifs de rejet dans le HUD et mesurer les performances en mouvement.
- Le passage à 128 est codé, non encore qualifié sur GPU au moment de la rédaction. Aucune promesse de FPS ni de fidélité chiffrée.

## 8. Politique de développement
Conserver la spirale et la fidélité visuelle comme invariants. Optimiser à qualité constante, archiver les résultats négatifs et positifs, publier les commits et les rapports, maintenir une référence reproductible, ne promouvoir qu'après validation. Les futures versions doivent mettre à jour ce document et le journal des décisions.
