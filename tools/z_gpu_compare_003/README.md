# Z-GPU Compare 003
Laboratoire autonome de CSE WARP / GENESIS. Les quatre backends partagent les mêmes triangles synthétiques, résolution 1280×720. Aucun changement de production automatique.

## Nouveaux tests
- DX11 / Vulkan : raster classique versus draw instancié (3 sommets par instance, identification directe du triangle, même ordre et même calcul). Variante filtrée statique équivalente, coût CPU séparé. Ce n'est pas le raster complet de WARP.
- HLSL / SPIR-V : compact-group, une réservation globale au plus par groupe de 64 threads, atomiques locales et trois synchronisations de groupe. Pool/identifiants/dispatch indirect identiques au compact de référence. Mesurer la contention et le coût des barrières; pas de gain présumé.
- Lanes 1/2/4/8/16 par défaut, 32/64 en option ; groupes 64 threads. Le contrôle de la répartition des EU reste au pilote/GPU.
- Vulkan KHR: inventaire, compteurs de portée COMMAND (2) et COMMAND_BUFFER (0). Total ou par intervalle clear/raster/prepare/depth/owner/shade lorsque scope le permet. Valeurs selon unités Vulkan, répétition des passes requises, une image mesurée isolément. Pas de temps cycle par instruction; impression de statistiques séparée des timings GPU normaux. Permission/erreur explicite.
- Saturation: paliers de 100 k de 1.5 à 4 M en mode Sweep, modes ciblés, empreintes 1 et 4 px. Aucun seuil inféré sans données.

## Windows
Extraire et lancer BENCH_Z_GPU.bat. Défaut: 0.5/2/4 M, taille 1/4/16, 25% visibles, 3 images par condition × 2 répétitions. Cas excessifs ignorés explicitement (budget 96M tests d'empreinte).
```powershell
.\BENCH_Z_GPU.ps1 -PerfOnly                          # compteurs Intel uniquement
.\BENCH_Z_GPU.ps1 -PerfOnly -PerfCounters 10,11,56   # indices sur la HD620 de référence
.\BENCH_Z_GPU.ps1 -Counts 2000000,4000000 -Sizes 1,4 -Visible 75 -NoPerf
.\BENCH_Z_GPU.ps1 -Counts 2000000,4000000 -Sizes 1,4 -Visible 100 -NoPerf
.\BENCH_Z_GPU.ps1 -Sweep -NoPerf                     # 26 paliers, test long
```
Le profilage par défaut couvre 2M, 4px; jusqu'à huit compteurs séparés, raster/raster-instanced/compute16/compact4/compact-group4. Sélection des noms par inventaire, indices variables selon GPU. Les passes de profilage n'entrent jamais dans la moyenne de performances. Un scope 0 ne peut mesurer que total. Les valeurs sont des mesures par intervalle de commandes, pas attribution exclusive à un pipeline physique.
- results.csv, summary.csv, validation.csv, status.csv, saturation.csv, gpu.csv, capabilities et perf-*.csv.
- Pas de cartes brutes dans le ZIP (option -KeepRaw réservée au diagnostic). Maps utilisées pour comparer les propriétaires sur la dernière image, puis supprimées. Égalité stricte intra-API/intra-algorithme attendue. Comparaisons DX11 raster vers Compute informatives seulement.
- Préfiltrage CPU statique exclu du timing GPU, coût hôte publié. Timings excluent readback, upload, création ressources, présentation. Tests logiciels CI = validation fonctionnelle, pas de performance HD620.
