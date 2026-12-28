# Marche et benchmark WARP V18.013

## Physique

Dans le panneau Physique, activer « Marche au sol et collisions ». La navigation libre reste disponible lorsque cette option est désactivée. ZQSD / WASD ou les flèches déplacent le personnage, Espace permet de sauter, Ctrl de s’accroupir et Maj de courir. La pause physique suspend la marche.

Le contrôleur appartient à `engine/physics`. Le moteur de scène fournit les maillages et leurs transformations. Les arbres des maillages sont partagés entre instances et l’arbre des instances est mis à jour après déplacement. Les surfaces transparentes (alpha blend ou transmission ≥ 0,5) sont exclues par défaut. Les sémantiques `warp.collision.none` et `warp.collision.solid` permettent de préciser ce comportement. Une exclusion explicite est prioritaire.

Le contrôleur utilise des rayons échantillonnés pour les murs, le sol et le plafond. Les marches et les petits joints de dallage sont traités par des seuils. Les collisions latérales complexes et les objets très fins nécessitent encore une validation en scène. Un test synthétique couvre sol, mur mobile, saut et accroupissement.

## Configuration des mesures

Le moteur exécute les rendus et applique les options. Le script PowerShell lance le moteur, sélectionne les backends et récupère les rapports. Les fichiers versionnés sont `v18/tools/Invoke-WarpBenchmark.ps1` et `v18/tools/benchmark-variants.json`.

```powershell
.\v18\tools\Invoke-WarpBenchmark.ps1 -Executable 'C:\WARP\CSE_WARP.exe' -Scene 'C:\WARP\scene' -Mode quick -Backends dx11_raster,vulkan,lumatrace
```

Le moteur accepte aussi directement `--benchmark-run --scene <dossier> --benchmark-dir <dossier> --benchmark-config <json> --benchmark-mode quick --benchmark-backends dx11_raster,vulkan,lumatrace`. La configuration est validée avant le chargement de la scène. Sans configuration, les variantes historiques restent disponibles.

Le JSON contient `schema: 1`, une largeur et une hauteur facultatives (à fournir ensemble), et une liste de 1 à 64 variantes avec `name` et `options`. Les valeurs omises utilisent les valeurs du benchmark. Chaque variante est exécutée pour chaque backend et chaque caméra sélectionnés. Les options demandées sont enregistrées dans le rapport et dans la clé de comparaison.

| Groupe | Options |
| --- | --- |
| Éclairage et image | `exposure`, `shadows`, `reflections`, `edgeAntialiasing`, `denoising`, `progressive` |
| Qualité | `msaaSamples`, `sampleCount`, `maximumRayBounces`, `functionProfiling` |
| Raster | `rasterAnisotropy`, `rasterLodPercent`, `rasterCull`, `rasterDynamicLod`, `rasterHybridLight`, `rasterColorBalance`, `rasterFilmic`, `rasterClouds` |
| Profils | `lumaProfile` (1, 2, 25), `computeGiProfile` (0, 1, 2) |
| Z et réflexions | `escargot`, `snailVision`, `zReflect`, `reflectionCull`, `reflectionPrepass` |
| ZE2 | `ze2`, `ze2Temporal`, `ze2SharedLight`, `ze2AtomicSources`, `widthBucket` |

Les paramètres dépendent du backend. Une option demandée peut être sans effet sur un backend qui ne la prend pas en charge. Le rapport décrit les paramètres demandés. Vérifier les diagnostics du backend avant de conclure à un gain lié à une fonction. `escargot` et `zReflect` sont exclusifs. `snailVision` nécessite `escargot`. Les réglages de fenêtre, d’audio et de présentation interactive ne font pas partie des mesures hors écran.

Les mesures produisent `benchmark.json`, `benchmark.csv` et un fichier de progression. `-Baseline` compare une référence compatible. `-UploadRepo` utilise le mécanisme de publication existant du moteur et nécessite des droits GitHub. `-Software` sélectionne le mode logiciel. Le temps principal inclut le rendu hors écran et la lecture de l’image.

## Exécution en ligne

Le workflow manuel « WARP V18 benchmark script » récupère un paquet Windows V18.013 ou ultérieur déjà construit à partir de son identifiant de run et du nom de son artefact. Il exécute le script de la branche sélectionnée et publie les rapports en artefact. Il ne compile rien. Le workflow doit être disponible sur la branche par défaut pour être déclenchable depuis GitHub Actions.

Les machines hébergées par GitHub peuvent manquer de GPU matériel ou de pilotes Vulkan. Les résultats servent à vérifier le fonctionnement sur ce matériel. Pour mesurer les performances du GPU local, exécuter le script sur la machine cible.

Pour récupérer les variantes depuis GitHub, utiliser `-ConfigUrl` avec l’URL HTTPS raw du fichier JSON sur la branche souhaitée. Le script téléchargé depuis GitHub peut également être exécuté localement après lecture. Aucune exécution automatique de script distant n’est effectuée.
