# LT2.009 — recheck massif, 30/11/2026

Base auditée : a50fdf98d6bc35c8876bb5b65162a1a87040cd83. Aucun changement moteur, shader ou scène et aucune compilation lors de cet audit.

## Campagne réelle de référence
10 ZIP conformes SHA-256/CRC, 544 captures 1920x1080, 34 positions, 17 408 enregistrements frame (8 warmup + 24 mesures). V17.033 LT2.007 build 31, HD620, readback. Médianes des P50 wall : LT2 MASTER 88,34 ms, LT2 COMPILED 96,51 ms, LT1 MASTER 101,75 ms, DX11 MASTER 100,98 ms, Vulkan MASTER 57,77 ms. Cinq captures LT2 COMPILED avec travail en attente ; mesurer séparément démarrage et régime stabilisé.

## Géométrie et P6
MASTER V17.634 : 1 329 441 triangles, 1 311 337 opaques, 30 814 candidats LT2 ; capacité native 68 570 slots. LT COMPILED BETA : 1 641 779 triangles, 1 614 751 opaques, 212 521 candidats ; capacité native 182 138 slots. Modèle float32 sur les géométries et positions réelles, politique à froid, masque conservatif de groupes 256, sources déclarées uniquement ; pas de visibilité BVH, sources historiques ou alias natifs reproduits.
| Profil | P4 natif médian | P4 modèle | P6 modèle |
|---|---:|---:|---:|
| MASTER jour | 3309 | 3314 | 1792,5 |
| MASTER nuit | 8111 | 8119 | 5717 |
| COMPILED jour | 54824,5 | 55357 | 10551,5 |
| COMPILED nuit | 97826,5 | 95497 | 16628 |

P6 réduit les demandes, pas la capacité allouée, ni nécessairement le coût pixel. Aucun gain FPS ou qualité P6 démontré. P4 reste le défaut, P6 optionnelle. MASTER intact, remaillage BETA non promu.

## Couverture lumineuse et coutures
Analyse de 4064 grands triangles opaques de boîtes MASTER et des sources déclarées : 313 couples avec projection intérieure et contribution analytique positive. Parmi eux, 203 centres sombres, 199 centre et sommet choisi sombres, 173 centre et trois sommets sombres. Exemple terrain v17_000002, aire 15860 m², source index 80, rayon 18 m. Sans occultation : contre-exemples de couverture potentielle, non preuve que les spots sont réellement visibles. LT évalue aux points sélectionnés, Raster par pixel ; les conventions de liste, couleur et occultation diffèrent. Ne pas augmenter arbitrairement l'intensité ou réintroduire du double éclairage.
Test synthétique 1 000 000 de bords : écart nul aux extrémités réellement partagées, contre-exemples aux frontières candidat/noncandidat. Pas une mesure de défaut visuel réel.
Test indépendant JS du scheduler : 16 384 frames, 33 554 432 contrôles slot/frame, 394 invalidations d'époque, budgets 64/128/512/4096. Bornes, unicité, compteurs, transition et convergence vérifiés. Les deux modes ont des tirages différents, ne pas comparer leur débit. Pas de test C++/HLSL natif ni GPU.

## Règles de prudence et prochaines étapes
1. Protéger le MASTER, instances et matériaux ; éviter le maillage aveugle. Étudier intersection locale empreinte lumineuse/surface, échantillon intérieur ou subdivision strictement ciblée, sans double comptage. Cas de lumière ponctuelle à l'intérieur d'un grand triangle, ombres/occultation et frontières niveaux 1/2 à traiter.
2. P4/P6 et cache historique/nouveau en A/B 2×2 sur géométrie identique. Mesurer convergence, temps réel de présentation, coût GPU/CPU, mémoire, continuité et éclairage nocturne. Aucun réglage permanent avant validation visuelle.
3. Réconcilier LT2.009 et Build31 ZSCENE : branche actuelle descend de 008, moteur 17.032 et campagne annonçant encore 006 ; --scene-photo absent. Comparaisons GitHub : modifications 008/009 et ZSCENE après 007 sur fichiers distincts. Récupérer intégration de démarrage, benchmark, métadonnées et workflows sans perdre les autres fonctionnalités, contrôler divergence master et portages.
4. Cinq passes méthode et cinq passes code avant autorisation de compilation ; ne pas assimiler simulation et validation native.
5. #97 sources codées en dur reste distinct. Pas de fusion master ou build automatique.

Résultats locaux : LT2.009-massive-audit.json et LT2.009-light-seams-audit.json. Données brutes dans les archives utilisateur.