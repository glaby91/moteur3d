# Z-GPU Compare 002
Microbenchmark autonome pour CSE WARP / GENESIS. Comparaison DX11 Raster, Vulkan Raster, HLSL Compute et HLSL compilé en SPIR-V, mêmes triangles synthétiques, même résolution 1280×720, mêmes identifiants de primitives. GENESIS reste autonome : ceci n'est pas le moteur complet GENESIS015 ni la scène WARP.

## Lancer (Windows x64)
Extraire l'artefact complet et lancer BENCH_Z_GPU.bat. Ne pas déplacer les shaders/DLL.

- Défaut : 0,5 / 2 / 4 M triangles, empreintes 1 / 4 / 16 px, 25 % visibles, 3 images mesurées × 2 répétitions (ordre inversé au second passage). Budget de 96 M tests d'empreinte : cas dépassant le plafond explicitement ignorés.
- Compute et Compact : 1, 2, 4, 8, 16, 32, 64 lanes par triangle ; groupe fixe de 64 threads. Ce n'est pas une garantie de SIMD matériel.
- Raster : profondeur seule, visibilité + resolve, et visibilité filtrée. Le préfiltrage CPU conservatif est **statique** et hors du GPU timing ; son coût hôte est fourni, les transferts/allocations sont exclus.
- Vulkan : barrières globales de référence vs ciblées (raster et raster-filter, compute/compact lanes 1 et 16). Les dépendances de render pass et timestamps restent présentes.
- Compact : setup identique, append atomique des triangles potentiellement visibles, génération sur GPU des arguments, DispatchIndirect. Capacité records inchangée (32 octets par triangle d'entrée). Charge réelle et nombre compacté mesurés. Pas de garantie de gain : contention atomique et coût de setup à mesurer.
- Compteurs Vulkan KHR : inventaire réel (unit/scope/storage/flags), essais distincts sur 500 k triangles, taille 4, 1 image enregistrée. Sélection automatique de quelques compteurs pertinents **uniquement à portée command-buffer**. Si pilote/politique/extension ne permet pas la mesure, erreur explicite. Compteurs Intel INTEL simplement inventoriés en tant qu'extension. DX11 inventaire des compteurs exposés par le pilote, sans supposer de compteurs EU. Les mesures profillées portent sur la commande entière, pas sur une instruction ou chaque bloc. Elles sont exclues des timings normaux.

Exemples dans PowerShell:
```powershell
.\BENCH_Z_GPU.ps1 -Counts 2000000,4000000 -Sizes 1,4
.\BENCH_Z_GPU.ps1 -Sweep -Sizes 1 -Lanes 1,4,16 -Frames 3 -Rounds 2 -NoPerf
.\BENCH_Z_GPU.ps1 -Counts 500000 -Sizes 4 -Lanes 1,16 -Frames 2 -Rounds 1 -NoPerf
.\BENCH_Z_GPU.ps1 -PerfCounters 0,1
```
Sweep = 1,5 à 4 M par paliers de 100 k. Beaucoup plus long que le défaut. La limite -Sizes 1,4 est recommandée sur HD620. Aucun seuil de saturation imposé : saturation.csv contient pente marginale et débit mesurés.

## Sortie compacte
Renvoyer uniquement le ZIP ZGPU002-*.zip. Par défaut aucune carte propriétaire brute ni dump de buffers ; une fois les comparaisons terminées, suppression des owner.bin même en cas d'erreur. Option -KeepRaw uniquement pour diagnostic explicite (très volumineuse).
- results.csv : timings unitaires des répétitions valides, stats pipeline, nombre soumis.
- summary.csv : moyenne par API/mode/taille/lanes/barrières, statut d'équivalence.
- validation.csv : hashes SHA256 et écarts de couverture/propriétaires. Égalité stricte attendue entre variantes d'un même algorithme et API ; comparaison DX11 raster de référence informative (règles raster et arrondis différents).
- status.csv : erreurs/compaction réelle/skips ;
- saturation.csv : débit et coût marginal par million de triangles ;
- gpu.csv, *-capabilities.txt, vulkan.perf-counters.csv, vulkan.perf-status.txt, perf-results.csv, perf-status.csv : matériel, capacités et compteurs disponibles. Les logs des opérations échouées sont conservés.
Les comparaisons portent sur la dernière image répétée de chaque condition, pas sur chaque image. Les timings GPU excluent readback, génération CPU, compilation, allocation, upload et présentation. L'efficacité GPU réelle doit être vérifiée sur le matériel cible ; tests logiciels ne constituent pas une mesure HD620.
