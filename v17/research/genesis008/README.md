# GENESIS 008 — laboratoire de couverture

2250 combinaisons distinctes de paramètres : 3 algorithmes × (6+7+8+9) allocations de lanes pour groupes 32/64/128/256 × 5 dispatch pitches × 5 ordres de triangles. Certaines combinaisons peuvent produire une géométrie de dispatch identique sur les petits lots; les mesures le montrent. Le balayage utilise 2048 triangles échantillonnés dans le jeu 3D; deux mesures après échauffement, contrôle exact des compteurs pour chaque dispatch. Le benchmark sans --sweep conserve le jeu complet et 21 configurations initiales. 

`BENCH_GENESIS008_SWEEP.bat` : GPU matériel; `bench.exe --warp --sweep` : adaptateur logiciel CI. CSV `gpu_sweep.csv`. Les compteurs de couverture ne remplacent ni les masques de pixels, ni le depth test, ni la visibilité des ombres/reflets. Pas de modification active de LT2.5 ou ZE2. Toute intégration de rasterisation nécessite tests de profondeur/occlusion/MSAA et parité d'images sur vraie scène.

[Build et balayage 2250](https://github.com/glaby91/moteur3d/actions/runs/50107735137).
