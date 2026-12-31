# WARP V18.064 — géométrie, ombres et outils temporels

## Postes ciblés

La capture V18.061 indiquait 123,03 ms en géométrie DX11, 43,78 ms en
soumission DX11 et 39,56 ms en ombres DX11, en temps CPU exclusifs.
Ces valeurs ne sont pas des mesures de V18.064. L’assemblage de l’atlas
d’ombres atteignait aussi 32 ms.

- **Géométrie commune** — le refit BVH conserve des marques de génération et
  un espace de travail. Les petites mises à jour trient seulement les nœuds
  touchés. Les grandes parcourent les marques dans l’ordre inverse des indices.
  La mémoire supplémentaire dépend du nombre de nœuds du BVH.
- **DX11 et LumaTrace** — les mises à jour géométriques partielles détachent les
  flux de géométrie concernés. Une reconstruction complète conserve le
  détachement intégral. Le profilage sépare mise à jour, reconstruction,
  attente de présentation et présentation.
- **Ombres DX11/LumaTrace et Vulkan** — comparaison exacte de lignes pour
  éviter les transferts identiques et limiter les transferts partiels. Une
  modification du format, de la plage de profondeur compacte ou des dimensions
  impose un transfert complet. Les modifications denses utilisent aussi le
  transfert complet. Le cache CPU est limité à 8 Mio par texture.
- **Vulkan** — les lignes modifiées sont regroupées dans une seule soumission
  de transfert pour les textures d’ombres. Le profilage sépare géométrie,
  préparation des textures, soumission, attente GPU et présentation.

Le mode `M3D_V17_DISABLE_SHADOW_UPLOAD_CACHE=1` force le chemin de transfert
complet pour comparer les rendus et les temps. Aucun changement de résolution,
de nombre de rayons, de filtrage ou de qualité n’est demandé.

## Outils temporels LT3 · R001

Le module `lt3_temporal_tools_v18` reprend les contrats de recherche V17.
Il fournit une vérification des révisions et de l’âge des données, une
distinction entre réutilisation exacte et candidat à revérifier, un budget
pour le travail facultatif et une mémorisation bornée des masques de visibilité.
LT2.5 utilise cette mémorisation avec son catalogue immuable et son comparateur
de caméra. Les résultats optiques ne sont jamais repris par ce cache.

Le contrat prépare les futurs adaptateurs de profondeur, de mouvement et de
visibilité. Les producteurs devront fournir des identifiants couvrant toutes
leurs dépendances. Les candidats doivent être validés avec la pose réelle.
Aucun backend LT3, aucune image intermédiaire et aucune prédiction de pose
ne sont activés. La cible historique de 100 à 200 images présentées par seconde
reste à vérifier sur matériel adapté.

## Validation

Les tests CPU couvrent 5 000 arbres avec 20 000 refits comparés à une
reconstruction complète, 5 000 mises à jour d’ombres comparées octet par octet,
et 10 000 invalidations temporelles. Les tests de compatibilité des prototypes
V17 restent disponibles dans `v17/temporal`.

Sur la machine cible, comparer les vues fixes puis la verrière en mouvement avec
les mêmes paramètres et l’heure fixe. Exporter le profil en JSON pour DX11,
Vulkan et LumaTrace. Examiner les temps exclusifs, les temps GPU disponibles
et la mémoire. Les mesures CPU synthétiques ne démontrent aucun gain de FPS
sur la HD 620.

### Mesures CPU synthétiques

Sur la machine Linux de développement, GCC en `-O3`, médiane de cinq séries
sur un arbre de 65 536 triangles avec ordre de primitives mélangé.

| Mise à jour | V18.063 | V18.064 |
| --- | ---: | ---: |
| 64 triangles | 0,098 ms | 0,039 ms |
| 1 024 triangles | 3,524 ms | 1,489 ms |
| 16 384 triangles | 35,691 ms | 7,666 ms |
| 65 536 triangles | 100,507 ms | 14,422 ms |

Pour une carte d’ombres 1 024 × 1 024 et une carte globale 512 × 512 avec une
ligne modifiée, l’encodage complet prenait 7,405 ms. La comparaison, l’encodage
partiel et la mise à jour de la copie CPU prenaient 0,192 ms. Les transferts
GPU et les attentes du pilote sont exclus de ce test.

Reproduire avec `python3 v18/tools/bench_hotspots_064.py`. Le script utilise
GCC ou Clang et extrait le refit de référence depuis le commit V18.063.
Passer `--base <commit>` pour choisir une autre référence.
