# LumaTrace — registre de reprise LT2.5 / Z-FLOW
17 décembre 2026 — branche `feature/lt25-temporal-core-001`. Master inchangé.
## Version et configuration
Moteur V17.038, scène indépendante V17.650, campagne LT2.5.028. Le [registre des modules](../../engine/render_modules.json) est la source de vérité ; le [profil indexé](../../v17/tools/MODULE_INDEX_028.json) sépare les révisions logicielles des masques d'essai et des noms de modes optiques. DX11 025, PS 013, Z-Escargot 014, LT2 018, GPU LT 014, CPU/BVH4 004, LT2 Experimental 005, UI 011, Native Benchmark 005, Vulkan 015, SPIR-V 007, Z Memory 005, GPU Analyzer 005.
## Historique et décisions
| Travail | Résultat et statut |
|---|---|
| LT2 géométrie | G2, masque 7, préparation asynchrone ; prépass conservé. |
| [LT2.5.014 HD620](LUMATRACE25_014_NATIVE_HD620.md) | Masque88 retenu comme témoin ; pas de promotion des PCF128, fine512, depth OFF256 ou depth order1024. |
| Z Depth dynamique | Bornes conservatrices en recherche, pas d'occlusion approximative en production. |
| [Z-FLOW 023](ZFLOW_023_HD620.md) / [024](ZFLOW_024_HD620_QUEUE.md) | Files et cohérence des rayons étudiées séparément ; 60,52 Mray/s meilleur débit rapporté, 81,66% EU active sur un autre profil. Pas de transposition automatique au moteur. |
| [Z-FLOW 025](ZFLOW_025_HD620.md) | Residual : -5,54% de temps GPU du traceur isolé, exactitude validée ; Power non retenu. |
| [Z-FLOW 026](ZFLOW_026_HD620.md) | Chemins optiques complets : -8,62% de temps GPU isolé, 9/9 gains, transcripts exacts. Moteur : 19,31 vs18,46 FPS en mouvement, 0/16 paires RAM comparables ; aucun gain global démontré. Residual désactivé par défaut. |
| [R027](ZFLOW_R027.md) | 500 passes, 3 072 000 comparaisons de visibilité sans différence dans le modèle ; 131 084 positions d'ombre bit à bit sur WARP. Mutualisation des en-têtes compilée mais désactivée pour la campagne 028. |
| [R028](ZFLOW_R028_20_OPTIMIZATIONS.md) | Vingt pistes, 500 passes supplémentaires et 891 938 comparaisons exactes dans les modèles d'adresses et de flux transparents. Recherche uniquement, pas vingt optimisations intégrées. |
## Candidat de consolidation
R027 spécialisation gardée par les constantes de frame (LumaTrace + atlas optique, pas de multires ni rendu secondaire). Le shader générique reste disponible. Compilation de référence : 4796 instructions DXBC, 31 temporaires, 254 contrôles dynamiques, 185 instructions de chargement texture. Spécialisé : 1995, 23, 102, 89. Ce sont des comptes statiques de bytecode, pas l'ISA Intel ni des FPS. Test des prédicats : 64 000 cas. CI de recherche [49931977386](https://github.com/glaby91/moteur3d/actions/runs/49931977386) réussie. Parité scène complète et gain natif encore à établir.
## Benchmark unique du moteur
[LT2.5.028](LT25_028.md) — [CI Windows 49934132910](https://github.com/glaby91/moteur3d/actions/runs/49934132910), tests portables et compilateur/parité R027 réussis, package complet encore en cours lors de cette mise à jour. Le package est conditionné à 48 paires d'images identiques et à la sélection effective du shader spécialisé.
- Témoin 88 (8+16+64) contre candidat 4184 (88+4096). Residual026, mutualisation ombres027, group bounds015 désactivés dans les deux profils.
- LANCER_LT25_088.bat / LANCER_LT25_028.bat pour inspection ; BENCH_LT25_028.bat pour une comparaison globale, un ZIP de résultats. 8 phases de 8 s par profil, 720p MSAA8 anisotropie16.
- Capture Intel whole-adapter demandée 3 s pendant la même phase de déplacement ; contrôler couverture, fréquences et RAM, pas d'attribution automatique au processus.
## Objectifs
Référence 026 : 51,78 ms/image, rendu principal hors profondeur 40,30 ms GPU. Cible 25 FPS (40 ms), puis 30 FPS (33,33 ms). Prioriser le travail utile par unité de temps, réduire les transferts par image et les EU Stall, sans fabriquer de charge inutile ni réduire la qualité. Aucun FPS généré artificiellement en LT2.5. LT3 prédictif distinct, non intégré à ce profil.
[Feuille de route raster](ZFLOW_RASTER_ROADMAP.md). Les simulations et validations CI précèdent un benchmark global court ; les gains ne s'additionnent pas sans mesure. Pas de promotion master sans validation.
