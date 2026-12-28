# WARP V18.015 — État des fonctions V17

La V18 réutilise les backends natifs derrière le contrat neutre. Ce tableau décrit le raccordement des commandes. La validation visuelle et matérielle reste nécessaire.

| Fonction | V18 | Importance |
| --- | --- | --- |
| Backend, résolution, FOV, MSAA | Commandes du viewer et contrat | P1 |
| LT1 / LT2 / LT2.5 | Sélection et profil transmis | P1 |
| Préparation LT2 | Option transmise, préparation du dernier point de vue pour la génération suivante, validation exacte avant réutilisation | P1 |
| Débruitage direct LT | Drapeau transmis, filtre GPU restant à raccorder | P1 |
| Z-Escargot / Snail Vision | Options transmises, selon backend | P1 |
| Z-Reflect et pré-passe | Options transmises, exclusivité avec Z-Escargot dans l’interface | P1 |
| ZE2, temporel, éclairage partagé, sources atomiques, tri par largeur | Commandes et campagnes de bench, selon backend | P2 |
| Z-Memory | Commandes DX11 LT2+, sommets, textures, grille, rayons partagés, profondeur, mesures GPU | P2 |
| Métriques Z-Memory | Octets, couches, grille, géométrie et temps GPU disponibles dans les diagnostics lorsque mesurés | P2 |
| Z-Atmosphere | Gain et passe GPU additive DX11 / Vulkan selon chemin | P2 |
| Pluie | Modes manuel et automatique, passe GPU ou aperçu CPU | P2 |
| Raster | Culling, LOD, anisotropie, éclairage hybride, équilibre des couleurs, filmique, nuages | P1 |
| Compute / CPU | Profils GI Compute et réglages CPU | P2 |
| Physique et scripts | Runtime de scène, commandes et travail de simulation séparé | P1 |
| Bancs rapide / complet | Campagnes et exports existants, nouveaux interrupteurs Z-Memory et LT | P1 |
| Z-GPU | Fenêtre Matériel GPU, lancement du script Windows précompilé sélectionné, sans envoi automatique | P2 |
| Genesis | Lancement du benchmark V17 précompilé sélectionné, avec sa scène | P2 |
| Comparaison V17 / V18 | Script de comparaison de deux images de même taille | P2 |
| Éditeur de scène | Sélection et déplacement local des objets en mémoire | P2 |
| Matériaux | Inspection et export JSON des paramètres modifiés, application au rendu non intégrée | P2 |

## Laboratoire matériel

Extraire les packages existants et choisir leurs scripts dans la fenêtre Matériel GPU. Z-GPU utilise le PID du viewer et l’option NoUpload. Les compteurs disponibles dépendent du pilote et du matériel. Genesis reste exécuté par son programme existant. Aucun outil n’est compilé par cette fenêtre.

## Comparaison des images

Capturer V17 et V18 avec la même scène, caméra, heure, résolution et options. Exécuter sur Windows PowerShell, avec un dossier de sortie neuf.

```powershell
.\v18\tools\Compare-WarpV17V18.ps1 -V17Image .\v17.png -V18Image .\v18.png -OutputDirectory .\comparaison-01
```

Le script produit une carte des différences absolues RGB et un rapport JSON. Il ne réaligne pas les images et ne corrige pas leur colorimétrie. Les différences de caméra, de chronologie ou de tonemapping influencent les mesures.

## Limites et validation

Les résultats de compilation, de rendu, de performances et de compatibilité GPU ne sont pas vérifiés pour cette révision. Les options peuvent être demandées sans être applicables à tous les backends. La reconstruction des ressources après modification peut avoir un coût. Les transformations de l’éditeur restent en mémoire et les matériaux exportés sont des propositions JSON, sans application à chaud.

À vérifier sur la machine cible, lancer les tests ciblés des contrats et de la météo, puis comparer DX11, Vulkan et LT2.5 à caméra fixe. Vérifier les diagnostics de présentation, la préparation LT2 et les mesures Z-Memory. Effectuer un bench court avant toute campagne longue.
