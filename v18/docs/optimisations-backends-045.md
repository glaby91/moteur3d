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

## Comparaison des options

Dans **Laboratoire**, activer le scénario PowerShell en ligne et sélectionner
**Comparaison rapide des backends · V18.049**. Le profil rapide prévoit
12 minutes et 25 % de marge, soit 15 minutes au maximum. Il mesure d’abord les
références et les combinaisons sur LumaTrace et Vulkan, puis les options
individuelles si le temps le permet. Les deux vues sont rendues en
1280 × 720 avec et sans Z-Escargot.

`-Backend vulkan` limite le test à Vulkan. `-Backend dx11_raster` examine
le raster DX11. Le test de profondeur propre aux instances LT ne s’active pas
sur ce dernier chemin. Les comparaisons qui n’ont pas observé le chemin
requis sont marquées non vérifiées.

Le profil `-CampaignProfile detailed` prévoit 30 minutes, deux tours et
25 % de marge par défaut. Les paramètres `-Rounds`, `-MaxMinutes` et
`-OverrunPercent` permettent de les adapter.

Les résultats figurent dans `comparisons.csv`, `render-summary.csv`,
`functions.csv` et `runs.csv`. `campaign-summary.json` indique la raison
de l’arrêt. Le code 2 indique une annulation, 4 un échec d’essai et 6 une
limite de temps avant les comparaisons principales. Si ces dernières sont
terminées, un arrêt des essais complémentaires peut donner le code 0 avec
`stop_reason=optional_budget`.

Les temps du worker comprennent la lecture des pixels vers l’hôte. L’affichage
interactif natif dispose de son propre chemin de présentation. Les temps CPU
et GPU peuvent se chevaucher. Ajouter `-SaveImages` pour conserver des PNG
locaux et contrôler les différences. Une empreinte différente ne suffit pas
pour juger leur gravité. La validation graphique et les gains restent à
mesurer sur le matériel cible.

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
