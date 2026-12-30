# Optimisations des backends de WARP V18.045

## Chemins modifiés

- La préparation des matériaux et de leurs indicateurs est réutilisée pour les scènes suivies. L’identité de la scène, les révisions de géométrie, de matériaux et de paramètres, le tableau des matériaux et le facteur des lampes invalident les résultats. Les scènes sans identité restent préparées à chaque image.
- Les puissances fixes 5 et 14 du shader utilisent des multiplications sur des valeurs comprises entre 0 et 1. Le calcul du reflet solaire est évité lorsque son coefficient est nul. Les arrondis peuvent différer légèrement du shader de référence.
- Le passage couleur des instances opaques LumaTrace peut utiliser une comparaison de profondeur stricte sans écriture. Cette option est limitée aux instances qui utilisent le même shader de sommets dans les deux passages. Elle est désactivée par défaut en attendant une vérification sur GPU. Les réflexions secondaires et le rendu multirésolution conservent leur chemin habituel.

## Options de comparaison

Les variables sont lues par le processus de rendu.

| Variable | Valeur |
| --- | --- |
| `CSE_WARP_DX11_MATERIAL_CACHE` | `0` désactive le cache des matériaux. |
| `CSE_WARP_DX11_SHADER_045` | `0` sélectionne le shader de référence. |
| `CSE_WARP_LT_DEPTH_EQUAL` | `1` active la comparaison stricte pour les instances LT admissibles. |
| `CSE_WARP_OPT_DIAGNOSTICS` | `1` signale dans la sortie d’erreur les chemins réellement utilisés. |

## Comparaison courte

Dans **Outils → Laboratoire**, choisir **Comparaison ciblée des backends · V18.045**. Le scénario alterne l’ordre des variantes sur deux tours. Il teste LumaTrace et Vulkan sur le même exécutable. Sous LumaTrace, il mesure la référence, les matériaux, le shader, la profondeur et leur combinaison. Les vues sont testées à 1280 × 720 avec et sans Z-Escargot.

Le paramètre `-Backend vulkan` limite le test à Vulkan et compare la référence, les matériaux, les transferts et leur combinaison. `-Backend dx11_raster` examine le raster seul. Dans ce dernier cas, le test de profondeur propre aux instances LT ne s’active pas. Une comparaison dont le chemin requis n’a pas été observé est marquée non vérifiée.

Les résultats figurent dans `comparisons.csv`, `render-summary.csv`, `functions.csv` et `runs.csv`. Les temps du worker comprennent la lecture des pixels vers l’hôte. L’affichage interactif natif dispose de son propre chemin de présentation. Les temps CPU et GPU peuvent se chevaucher.

Ajouter `-SaveImages` pour conserver des images et contrôler les différences. Une empreinte différente ne permet pas à elle seule de juger la gravité d’une différence visuelle. La validation graphique et les gains restent à mesurer sur le matériel cible.

## Vulkan

Vulkan réutilise également les matériaux préparés. Le cache de transfert
optionnel compare les octets du tampon de paramètres avec ceux du dernier envoi
dans le même emplacement en vol. Il conserve son propre historique pour chaque
tampon et l’invalide lors de sa recréation.

| Variable | Valeur |
| --- | --- |
| `CSE_WARP_VK_MATERIAL_CACHE` | `0` désactive le cache des matériaux. |
| `CSE_WARP_VK_PARITY_MEMO` | `1` active la suppression des transferts identiques. |

La suppression de transferts reste désactivée par défaut en attendant les
mesures sur le GPU cible.
