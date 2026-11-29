# Stratégie des backends — 29 novembre 2026

## Règle de qualité
**DX11 Raster et Vulkan Raster : même niveau de qualité graphique à scène et réglages équivalents.** Pas nécessairement une identité pixel à pixel entre API ; les différences de précision doivent être justifiées. Ni l'un ni l'autre ne doit servir de version graphique dégradée. Vulkan doit conserver son intérêt en performance et portabilité.

**LumaTrace : backend phare, le plus poussé.** Il n'est pas tenu de se limiter au socle Raster. Il peut surpasser DX11 et Vulkan en éclairage, ombres, rebonds, reflets et qualité globale, mais aussi en vitesse lorsque ses optimisations réduisent le travail. Aucune hiérarchie de FPS n'est imposée : mesurer. La philosophie est de recréer un rendu crédible avec le minimum de coût, non de concurrencer le ray tracing intégral à tout prix. LT1 reste une référence de comparaison ; LT2 évolue selon les résultats.

## Vulkan — #101
Comparer même MASTER et paramètres identiques, puis profils compilés. Audit PBR, sRGB, exposition/tonemapping, matériaux, textures, normales, émissions, ombres, lumière, transparence, ciel, profondeur et reflets. Isoler cause de chaque écart. Comparer latence CPU/GPU, P50/P95, mémoire, transferts, présentation native et readback séparément. Préserver Windows/Linux/macOS/Android. Préférer des contrats communs à un couplage des API.

## Escargot Optics — #102
Étudier extraction du module de reflets existant pour permettre son usage sur plusieurs backends, sans transformer automatiquement DX11/Vulkan en LumaTrace. Interfaces communes pour données optiques, sélection, budgets et composition, exécution native GPU lorsque possible. Vulkan prioritaire pour étude de portage ; DX11, LT, CPU/Compute à évaluer. Éviter transferts inter-API par image. Modes OFF/ON, fallback explicite, aucune activation par défaut sans A/B. Ne pas confondre Object008B et recherche rayons/matrices #94. Faisabilité, performances et qualité à démontrer.

## LumaTrace 3 — anticipation temporelle
R&D déjà engagée : préparation partielle des images N+1 et N+2 à partir de l'historique N-2/N-1. N prioritaire, N+2 moins préparée que N+1, présentation selon la pose réelle. [Suivi #103](https://github.com/glaby91/moteur3d/issues/103) · [Travaux historiques](https://github.com/glaby91/moteur3d/blob/bb13d1b86538254e895e527f8d678c3a803890fb/experiments/2026-10-29-v92-workers-4k-target/README.md). Ne pas confondre pré-calcul, reprojection et simple génération d'images. La qualité, la latence et le coût total doivent être mesurés avant intégration. Aucun gain natif démontré à ce jour.

**Objectif LT3 précisé : 100–200 FPS présentés sur machine récente, en intercalant des images intermédiaires entre deux vraies images N et N+1.** Corriger le moins possible la candidate N+1, privilégier le frame pacing et la latence, distinguer cadence de calcul réelle et cadence de présentation. [Spécification LT3](LUMATRACE3_TEMPORAL_PRESENTATION.md). Objectif non mesuré.
