# Benchmark automatique Z-Escargot 008B — DX11

Ce paquet lance le test complet sans question ni sélection dans WARP.

## Profil fixé par le paquet

- Scène V17.644, caméra piscine/fresque `v7_pool_fresco`
- DirectX 11 Raster, affichage GPU direct, Z-Escargot Object GPU 008B
- 1920 × 1080, préréglage Ultra, MSAA 8×, anisotropie 16×, LOD 200 %
- Exploration immobile pour garder la même charge pendant les captures
- GPU Analyzer sur l’adaptateur complet, avec deux groupes ciblés : `OA/RenderBasic` puis `OA/RenderPipeProfile`, 60 secondes chacun
- Télémétrie moteur locale pour la cadence présentée, le temps de rendu et les temps GPU Escargot

## Lancement

1. Extraire le ZIP complet puis ouvrir le dossier `V17.644`.
2. Fermer les autres applications utilisant fortement le GPU.
3. Lancer `LANCER_ZESCARGOT_DX11_GPU_BENCH.bat`.
4. Attendre la fin : le moteur et les deux captures démarrent et s’arrêtent automatiquement.

Les résultats sont écrits dans `benchmark-results` : `bench-report.html`, `bench-summary.csv`, `bench-manifest.json`, les deux archives GPU Analyzer et les fichiers de télémétrie locale. Aucun envoi automatique n’est activé.

## Portée

Sur Intel HD 620, le filtrage PID du pilote ne fournit pas d’échantillons exploitables. Le benchmark utilise donc la méthode globale LT2 et conserve la portée réelle dans chaque archive. Les groupes matériels sont mesurés successivement, pas simultanément. Le GPU Analyzer décrit l’activité de l’adaptateur ; la télémétrie moteur fournit en parallèle les temps et la cadence de WARP.

Le code 4 du collecteur signifie qu’aucun échantillon matériel exploitable n’a été lu. L’archive reste utile pour diagnostiquer l’inventaire, mais ne constitue pas une mesure de performance.
