# Benchmark automatique Z-Escargot 008B — DX11

Le paquet compare automatiquement deux exécutions DX11 sur la même machine, la même scène et la même caméra : grille conservative de lumières locale OFF, puis ON. Le défaut d’un rendu ou l’absence de grille activée est signalé comme variante invalide. Les compteurs GPU sont tout de même capturés lorsqu’un rendu de secours apparaît, pour aider à localiser l’échec.

## Profil fixe

- Scène V17.644, caméra piscine/fresque `v7_pool_fresco`
- DirectX 11 Raster, présentation GPU directe demandée, Z-Escargot 008B demandé
- 1920 × 1080, préréglage Ultra, MSAA 8×, anisotropie 16×, LOD 200 %
- Exploration immobile pendant les captures
- Chaque variante recueille `OA/RenderBasic` et `OA/RenderPipeProfile`, 60 secondes par groupe

Le lanceur confirme dans la télémétrie que le plan Escargot a été produit et présenté nativement. Un libellé de mode seul ou un repli vers le raster standard ne valide pas un essai 008B. Si le rendu optique échoue, le rapport expose le renderer, le motif de repli, les frames valides et les frames de secours. La cadence « validée » exclut ces dernières ; une cadence diagnostique séparée reste disponible.

## Lancement et résultats

1. Extraire le ZIP puis ouvrir le dossier `V17.644`.
2. Fermer les autres applications utilisant fortement le GPU.
3. Lancer `LANCER_ZESCARGOT_DX11_GPU_BENCH.bat`.
4. Attendre la fin des deux variantes. Le bench ne demande aucun paramètre et ferme chaque processus avant de lancer le suivant.

Le dossier A/B contient `eu-ab-report.html` et `eu-ab-comparison.csv`. Les sous-dossiers `off` et `on` conservent chacun leur manifeste, télémétrie, résumé des compteurs et archives GPU Analyzer. La comparaison rapporte la cadence présentée validée et diagnostique, le temps moyen de soumission CPU, GPU busy, EU Active/Stall, FPU du pixel et vertex shader, sampler et indicateurs du pipeline.

## Portée des compteurs

Le collecteur utilise les compteurs globaux de l’adaptateur : les mesures ne sont pas filtrées par PID. `slice=-1` et `subslice=-1` indiquent que les archives n’exposent pas de ventilation par sous-slice/EU. Les signaux « active », « stall » et « bottleneck » sont des mesures observées ; leur pourcentage seul ne prouve pas une saturation ni sa cause. Comparer les variations OFF/ON avec les FPS et le temps de soumission CPU.

Le mode profilage GPU synchrone Escargot n’est pas activé pendant l’A/B pour ne pas modifier la cadence mesurée. Les temps détaillés du moteur restent présents lorsqu’ils sont disponibles. Un code collecteur 4 signifie qu’aucun échantillon matériel exploitable n’a été lu ; l’archive reste utile au diagnostic, mais ne valide pas une comparaison.
