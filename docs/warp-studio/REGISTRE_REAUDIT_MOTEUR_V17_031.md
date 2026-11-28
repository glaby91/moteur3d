# CSE WARP Engine — Registre du réaudit V17.031

**Date :** 28 novembre 2026  
**Statut :** CONSIGNÉ — propositions seulement. Aucune autorisation d'implémentation, de fusion, de compilation ou de modification de scène.  
**Référence principale auditée :** [master 43642bd](https://github.com/glaby91/moteur3d/commit/43642bdc493b12325c32da081ef6dedc4d9bbf88), moteur V17.031.  
**Référence Escargot :** [GPU 008 bc1eb94](https://github.com/glaby91/moteur3d/commit/bc1eb94d4a725c121f335ae4f4a769aad1746f0a), branche expérimentale distincte.  
**Scène de recette :** piscine V17.634 ; archive exacte non inspectée lors du réaudit.

Ce registre complète [le cahier des charges](SPECIFICATION.md), [l'audit d'intégration](AUDIT_INTEGRATION_V17.md) et [le contre-audit en cinq passes](CONTRE_AUDIT_5_PASSES.md). Il prévaut sur les interprétations antérieures du périmètre Escargot. Il distingue les constats statiques, les conséquences à reproduire, les simulations isolées et les évolutions proposées.

## 1. Décision de périmètre

Escargot est une brique spécialisée dans la réflexion spéculaire de la lumière et de l'environnement sur les surfaces réfléchissantes (eau, vitrages, surfaces brillantes compatibles). Elle exploite les données du moteur principal. Les ombres portées existent déjà et restent de la responsabilité du moteur ; Escargot ne remplace ni leur calcul, ni l'éclairage direct, ni l'illumination indirecte LumaTrace, ni la réfraction. Ne pas transformer Escargot en path tracer intégral ni lui imposer des fonctions générales de physique ou d'éclairage. Le mode projeté actuel est planaire ; ne pas annoncer le support de toutes les surfaces courbes sans validation. Z-Reflect demeure une référence optique de comparaison ou un secours explicite.

## 2. État de référence

- L01 (anneaux concentriques) et L02 (éclairage triangulaire) : corrections précédemment validées sur V17.029, à préserver et à recontrôler lors des futures modifications.
- L03 (cohérence des matériaux) : partiellement résolu selon le registre des branches.
- L04 (crénelage), L05 (scintillement des détails fins) : ouverts.
- Différences de luminosité DX11/Vulkan : causes de code identifiées, part respective à mesurer.
- Escargot : expérimental, stabilité et performances à qualifier.

## 3. Registre des constats et propositions

P0 : prioritaire ; P1 : amélioration importante. C = constat statique ; H = conséquence hypothétique à reproduire ; E = évolution proposée. Aucun constat ne vaut validation graphique ou matérielle.

| ID | Priorité | Statut | Constat | Proposition |
|---|---|---|---|---|
| C01 | P0 | C/H | Vulkan ne pondère pas les termes solaires direct diffus et spéculaire par daylight, contrairement à DX11. | Vulkan Lighting 001 : appliquer le coefficient solaire cohérent, préserver ambiance et PCF, comparer jour/crépuscule/nuit. |
| C02 | P0 | C/H | Vulkan et LumaTrace compute plafonnent à 64 lumières, DX11 à 256 ; ordre de sélection différent, emplacements consommables par sources inactives. | Z Light 002 : filtrer sources éteintes, sélection conservative par influence ; ne pas éliminer hors champ les sources utiles à l'indirect. |
| C03 | P0 | C/H | Le bridge donne la même normale aux trois sommets des triangles importés ; facettes possibles sur surfaces courbes. | Z Normal 001 : normales importées ou lissage par connectivité, inverse-transposée, arêtes dures préservées ; aucune densification imposée. |
| C04 | P1 | C/H | Shader de sondes LumaTrace : albédo source multiplié par irradiance sans pondération diffuse de la métallicité. | Z Material 002 : pondérer le diffus source, conserver le spéculaire distinct ; comparer diélectriques, métaux, eau et verre. |
| C05 | P1 | C/H | Vulkan preserve texture force maxLod=0 ; mips des normales et filtrage spéculaire à qualifier pour L04/L05. | Z Texture 001 : préserver texture source, mips/variance/rugosité, transitions LOD stables. |
| C06 | P1 | C/H | Clé de cache LumaTrace contient paramètres solaires alors que CSShadeTriangles ne calcule que les contributions locales. | LumaTrace Cache 001 : clés radiance locale / sondes séparées, dépendances complètes (lampes modulées par heure, géométrie, matériaux selon passe). |
| C07 | P1 | C | Vulkan MSAA 1/2/4 et anisotropie plafonnée à 8, réglages DX11 distincts ; parité de capacités et de paramètres insuffisante. | Exposer valeurs demandées/effectives et capacités, harmoniser les contrats sans imposer un même algorithme. |
| C08 | P1 | C/H | Éclairages historiques codés par position, règles UV/matériaux par nom et traitement de certaines lumières par coordonnées. | Engine Core 001 : propriétés de scène génériques et compatibilité legacy explicite ; vérifier useLegacyWorldLights dans chaque backend. |
| C09 | P1 | C | Linux/macOS utilisent actuellement QImage/readback ; WSI natif non validé. | Vulkan Present 001 : portage du chemin swapchain, tests GPU physique, resize/DPI/minimisation/fermeture. |
| C10 | P0 expérimental | C/H | Escargot 008 trie les candidats selon distance, rollback de l'objet puis arrêt global sur dépassement ; le suivi locked ne garantit pas la rétention ; un plan admis par objet. | Comparer admission avec hystérésis/coût/importance, ressources partagées compatibles et résolution/allocation adaptatives ; ne modifier que le calcul des reflets. |

## 4. Vérifications numériques du réaudit

Modèles algorithmiques indépendants exécutés en JavaScript (LCG, graine 17031). Pas de shader exécuté, pas de nouvelle compilation, pas de FPS mesuré. Les cas synthétiques ne mesurent pas la fréquence des anomalies dans la scène réelle.

| Modèle | Résultat |
|---|---|
| Pondération solaire, 10 000 incidences positives synthétiques | daylight=0 : 10 000 contributions positives avant correction, 0 après ; daylight=1 : écart 0 dans le modèle. |
| Sélection de 80 lumières, 22 inactives en tête, plafond 64 | 42 actives retenues avant filtrage, 58 après ; 16 actives omises initialement. |
| Normales plates d'un cylindre régulier | Erreur angulaire maximale pour 8/16/32/64 faces : 22,5° / 11,25° / 5,625° / 2,8125°. |
| Composante diffuse métallique, 10 000 échantillons, métallicité=1 | Le terme diffus simplifié non pondéré est positif ; facteur (1-metallic) le ramène à zéro, sans préjuger du spéculaire réel. |
| Admission Escargot, 10 000 listes de 20 coûts synthétiques 1..60, budget 120 | 8 675 listes présentent une omission évitable après le premier dépassement ; stratégie skip sans dépassement dans ce modèle. |

La stratégie skip n'est pas automatiquement supérieure : préserver un objet proche important plutôt que plusieurs objets éloignés peut être préférable. Le modèle ne prouve ni un gain de FPS ni une amélioration graphique.

## 5. Plan de travail conservé, non autorisé à l'exécution

1. Z Normal 001 — import et lissage conservateur, mêmes triangles, comparaison objets courbes/arêtes dures.
2. Vulkan Lighting 001 — pondération solaire et comparaison énergétique, aucune modification du calcul d'ombres principal.
3. Z Light 002 — sélection des sources réellement utiles et diagnostics des dépassements.
4. Z Material 002 — transport diffus cohérent et spéculaire préservé.
5. Z Texture 001 — filtrage distant, stabilité des détails et des reflets.
6. LumaTrace Cache 001 — dépendances distinctes et invalidations mesurées.
7. Vulkan Present 001 — présentation native Linux/macOS.
8. Escargot — recherche indépendante strictement limitée aux reflets, branche expérimentale.
9. Engine Core 001 — généricité, modularité et préparation de l'édition dynamique.

Cet ordre constitue une recommandation, pas une demande de création de branche de code ou de build. Les trois premiers lots sont proposés en priorité ; des tests de référence doivent précéder leur exécution.

## 6. Préservation et vérification ultérieure

Ne pas réécrire le système général d'ombres, supprimer L01/L02, désactiver Z-Prepass, remplacer BVH4, modifier le contrôleur de déplacement, changer les workflows Windows fonctionnels ou élargir la limite des matériaux sans étude dédiée. Les risques de cache d'ombres après édition, concurrence de contextes, transformations XYZ, sauvegarde multi-fichiers, projection orthographique et hiérarchie restent dans le dossier d'intégration Studio ; ne pas les présenter comme des pannes avérées du lecteur statique actuel. Le coalescing des demandes de rendu existe déjà ; ne pas le réimplémenter sans analyser la présentation native.

Pour chaque lot autorisé ultérieurement : (1) code et dépendances, (2) fonctionnel et limites, (3) intégrité des données/caches, (4) simulation et comparaison graphique/performance, (5) non-régression. Distinguer simulations internes des résultats natifs. Fixer SHA moteur/scène, caméra, résolution, heure, qualité, GPU/driver et comparer médiane/p95, temps CPU/GPU, mémoire et images. Validation utilisateur avant promotion.

## 7. Sources

- [Audit rendu antérieur V17.031](https://github.com/glaby91/moteur3d/blob/43642bd/docs/audits/AUDIT_RENDU_V17_031_2026-11-27.md)
- [Registre des branches](https://github.com/glaby91/moteur3d/blob/43642bd/BRANCH_STATUS.md)
- [Vulkan raster.frag](https://github.com/glaby91/moteur3d/blob/43642bd/v17/vulkan/shaders/raster.frag#L91)
- [Vulkan raster C++](https://github.com/glaby91/moteur3d/blob/43642bd/v17/vulkan/m3d_vulkan.cpp)
- [Bridge de scène](https://github.com/glaby91/moteur3d/blob/43642bd/experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_v16_bridge.cpp#L65)
- [Shader LumaTrace](https://github.com/glaby91/moteur3d/blob/43642bd/experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace_shader.h#L106)
- [Cache LumaTrace](https://github.com/glaby91/moteur3d/blob/43642bd/experiments/2026-10-30-cote-ete-gt/native_v14/src/m3d_lumatrace_gpu_d3d11.cpp#L200)
- [Escargot admission 008](https://github.com/glaby91/moteur3d/blob/bc1eb94/v17/escargot/object_projected.h#L247)
- [Audit Linux](https://github.com/glaby91/moteur3d/blob/43642bd/docs/platforms/LINUX_AUDIT.md) et [audit macOS](https://github.com/glaby91/moteur3d/blob/43642bd/docs/platforms/MACOS_AUDIT.md)

**Décision de clôture : consigner seulement. Aucun correctif n'est réputé implémenté ni validé.**
