# Z Escargot Object 008B — référence officielle CSE WARP V17

**Statut : validé par l'utilisateur le 28 novembre 2026 ; intégré dans `master` et activé par défaut dans le profil LumaTrace Windows.** Module `z_escargot` révision 008, moteur V17.031. Les révisions 006 et 007 ainsi que Z Reflect sont conservées pour comparaison et diagnostic.

- [Source 008B testée](https://github.com/glaby91/moteur3d/commit/bc1eb94d4a725c121f335ae4f4a769aad1746f0a) · [CI expérimentale réussie](https://github.com/glaby91/moteur3d/actions/runs/46172339017).
- [Intégration officielle](https://github.com/glaby91/moteur3d/commit/e90b749817c77c4749dc55b69ceafebda8193d82) · [README du moteur](../../README.md) · [Registre des modules](../../engine/render_modules.json).

## Suivi expérimental 008C — verrouillage des sources sous budget

La branche [feature/z-escargot-spirv-module](https://github.com/glaby91/moteur3d/tree/feature/z-escargot-spirv-module) conserve un planificateur commun pour HLSL et SPIR-V. Le plafond reste fixé à 120 000 triangles GPU rembourrés ; le compteur « rays » du raster ne représente pas ce budget.

Les blocs encore visibles des sources déjà retenues sont réservés en premier. Les nouveaux blocs d’une source verrouillée puis les nouvelles sources utilisent la capacité restante. Si la capacité manque, l’image conserve les anciens blocs verrouillés ; une nouvelle source reste admise en entier ou ignorée. Cette évolution vise le clignotement lié au changement de sélection et reste à valider par un tour caméra et une compilation sur le matériel cible.

## 1. Fonction et périmètre

Escargot calcule les réflexions géométriques sur les surfaces réfléchissantes (eau, vitrages et autres récepteurs éligibles). Il ne remplace ni les ombres portées, ni l'éclairage direct/indirect de LumaTrace, ni les fonctions de réfraction. Le chemin 008B ne lance pas de rayons BVH pour découvrir les objets à réfléchir ; LumaTrace conserve ses autres usages du BVH. Il ne s'agit pas d'un path tracer complet.

| Backend | Escargot | Z Reflect |
|---|---|---|
| LumaTrace Windows (profil normal) | 008B actif par défaut | Désactivé tant qu'Escargot est actif ; alternative/secours |
| DX11 Raster pur, Vulkan Raster, CPU PBR/GI, GPU Compute | Non utilisé | Non utilisé |

Escargot n'est pas porté vers Vulkan/Linux/macOS. Les profils de démarrage spécifiques et les tests historiques gardent leurs réglages propres.

## 2. Architecture et règles 008B

1. Catalogue de géométrie GPU résident et index spatial AABB construit une fois pour la scène.
2. Base de caméra réfléchie, parcours conservateur de l'index et sélection des sources par distance optique à l'AABB.
3. Budget global de 120 000 triangles soumis (incluant le rembourrage des blocs GPU), partagé entre quatre récepteurs maximum. Pas de plafond arbitraire de 160 sources ni de distance maximale.
4. Admission déterministe des blocs complets, du plus proche au plus éloigné ; au premier dépassement, retrait du candidat et exclusion du suffixe. Les identifiants antérieurs servent à la télémétrie, pas à privilégier une géométrie périmée.
5. Projection géométrique sur GPU, résolution adaptative selon la rugosité, puis composition matière/alpha/profondeur. Présentation DX11 native disponible sans relecture de l'image vers le CPU.

| Rugosité du matériau | Échelle de projection |
|---|---:|
| ≤ 0,12 | 75 % |
| ≤ 0,30 | 50 % |
| ≤ 0,55 | 35 % |
| > 0,55 | 25 % |
| Non renseignée | 75 % |

Ces échelles concernent le viewport actif ; l'allocation des textures et les effacements complets restent à 75 %. Pas de flou de rugosité supplémentaire ni de vrai LOD géométrique à ce stade.

## 3. Utilisation et retour arrière

| Commande / réglage | Effet |
|---|---|
| `LANCER_CSE_WARP.bat` | Profil Windows normal, Escargot 008B |
| F8 ou case Z Escargot | Alterne Escargot et Z Reflect sous LumaTrace |
| `CSE_WARP_ESCARGOT=0` | Désactive Escargot au démarrage |
| `CSE_WARP_ESCARGOT_ADAPTIVE_008=0` | Retour au planificateur 007 |
| `CSE_WARP_ESCARGOT_RESIDENT_007=0` | Retour au chemin 006 |
| `LANCER_CSE_WARP_ZREFLECT.bat` | Démarre avec Z Reflect |
| `PROFILER_ESCARGOT_008.bat` | Profil comparatif ; déposer le fichier scene.json sur le script |

En cas d'échec optique, le moteur dispose d'un secours Z Reflect explicitement identifié dans le nom du rendu. Le réglage historique `M3D_V17_ZREFLECT=0` désactive les vitrages planaires de Z Reflect, mais conserve l'eau ; ce n'est pas un arrêt complet de toutes les réflexions.

## 4. Validation

**Validation utilisateur :** piscine jugée convaincante et améliorée, moins de défauts globalement en déplacement. Des variations rapides de luminosité et des triangles visibles persistent sur certains vitrages extérieurs. Une origine dans l'éclairage général est soupçonnée, mais n'a pas encore été démontrée. Ne pas attribuer automatiquement cette anomalie à Escargot.

Le benchmark matériel 008B transmis par l'utilisateur et analysé le 28 novembre a montré une amélioration des FPS en déplacement par rapport à 007, et une réduction du coût GPU des réflexions par rapport à Z Reflect. Le test visuel utilisateur et la CI ont permis de retenir 008B ; cela ne signifie pas parité parfaite avec un ray tracing intégral ni validation de toutes les scènes et GPU.

| Campagne | Résultat constaté au moment de cette mise à jour |
|---|---|
| [008B expérimentale — Windows](https://github.com/glaby91/moteur3d/actions/runs/46172339017) | Réussie |
| [Master Windows — Build 12](https://github.com/glaby91/moteur3d/actions/runs/46178043387) | Réussie |
| [Master macOS — Build 12](https://github.com/glaby91/moteur3d/actions/runs/46178043377) | Réussie ; ne valide pas Escargot sous macOS |
| [Master Linux — Build 12](https://github.com/glaby91/moteur3d/actions/runs/46178043372) | Échec HTTP 403 lors de la récupération de la scène, avant compilation |
| [Master — validation Escargot 008B](https://github.com/glaby91/moteur3d/actions/runs/46178043365) | in_progress |

## 5. Limites et axes futurs

- À saturation, le préfixe strict peut laisser du budget inutilisé ; un objet proche trop volumineux peut empêcher l'admission des suivants.
- Le plafond des récepteurs reste distinct du budget global ; les changements de sélection peuvent être perceptibles. Pas d'hystérésis dédiée.
- Le LOD géométrique et la mutualisation de la géométrie GPU avec le rendu principal restent à développer.
- Le coût du rendu principal, les variations lumineuses par triangle et la fidélité de l'éclairage local doivent être étudiés indépendamment.
- Préserver la référence 008B validée et comparer toute optimisation ultérieure à cette base.

---

Les sections suivantes conservent l'historique technique et les simulations pré-compilation. Les anciennes règles 008 (160 sources, priorité historique des verrous) ne décrivent pas le mode officiel 008B.

## Historical development record — initial Object008 experiment
Base: Object007 GPU commit 077cd2b4333995a8bfd65f8c305a54468ec2cc6e. At this historical experimental stage, the instruction was to keep the principal branch and 007 unchanged. This restriction was superseded by the user's 008B promotion decision.
### Original 008 scope (superseded where noted by 008B)
- Preserve resident vertex shader projection, material/alpha/depth compositing and native DX11 presentation. No full RT.
- Build object AABB median-split index once; transform camera basis by mirror plane and conservatively traverse source boxes; no sparse discovery rays in 008. Geometry tests remain conservative; no guarantee of identical source admission to 007.
- Maintain admitted source IDs per receiver patch while its padded footprint intersects. Prior sources sort before new sources, with stable ID ordering. If a previously admitted source exceeds remaining quota, reuse its previous block set when it fits. This is not mesh simplification. Report `locked_kept`, `locked_lost_budget`, `index_visits`. Hard cap remains 120000 padded triangles, 4 receivers, 160 sources per receiver. Receiver admission is now generic (no water-first override). Receivers may still be displaced, and at saturation locks may fail or newly visible portions may be missing. Prioritization is history dependent under contention; exact return-to-pose parity is not guaranteed. No timer-based enrichment.
- Per-material authored roughness tiers: <=0.12:75%, <=0.30:50%, <=0.55:35%, otherwise 25%; missing roughness ->75%. Reduced viewport in each slice of 75% array with normalized sampling and half-texel guard. Allocation and full slice clears remain at 75%; pixel counters represent active viewport, not memory or measured shader invocations. No explicit roughness blur introduced.
- Default 008; set CSE_WARP_ESCARGOT_ADAPTIVE_008=0 for 007. Profiler runs six variants including 007-full and 008-full. Native smoke checks 007 unchanged and 008 plan/render/cache.
### Original 008 five pre-build passes
These are source inspection and independent synthetic JavaScript models, not execution of C++ or HLSL and not hardware benchmarks.
1. Reflection basis: 100000 random projections; maximum double precision difference 8.53e-14.
2. Spatial index: 8192 synthetic boxes, 256 randomized views, 2097152 brute force tests, 91104 leaf candidates, 50616 node visits, zero missed conservative support hits.
3. Locks and padded budget: 10000 two-frame randomized allocations, 700410 retained, 3116 previous-geometry fallbacks, 12398 budget losses, max work 95362 <= cap. Losses are explicit unresolved behavior under pressure, not a passed zero-loss criterion.
4. Viewport/scissor/normalized sample: 100000 randomized sizes/rectangles/tiers, bounds and sample guards passed.
5. Integration: 13 source contracts, 10000 receiver table index tests passed.
### Original 008 deferred work (historical)
True mesh LOD and shared GPU main mesh, full geometry revision separation, multi-plane-per-object packet redesign, local-light fidelity, absolute lock guarantees and cross-path determinism under saturation. Adaptive resolution currently uses authored roughness only. The source water-exclusion behavior and optical compositing are inherited; no scene-specific optimization added. DX11 only, Vulkan not ported. Native compile, shaders, WARP smoke and HD620 performance require verification.

### Revision 008B — global distance budget policy
Adaptive path now has one shared 120000 padded-triangle budget for all admitted receivers. No maxSources limit and no maximum optical distance. Gather conservative candidate pairs, order nearest AABB optical distance from reflected eye, deterministic patch/source ID ties, then admit whole visible block sets until the first real overrun. Roll back that source and omit only the remaining farther candidates. No history-dependent admission, and no stale partial geometry fallback. Candidate retention is stable within guard footprint when budget fits; previous IDs used for telemetry only. At saturation the strict prefix may leave some unused budget, or even no geometry for an oversized closest source. Geometry LOD is needed for that case. Receiver count/eligibility limits remain independent. Excluded telemetry counts conservative candidate pairs, not confirmed visible pixels. Old 006/007 planner body retained. The 008B native and user validation are recorded above.

### 008B five independent pre-build checks
Static source inspection and independent JavaScript algorithm simulations; no native C++/HLSL execution or measured performance claimed.
1. 100000 arbitrary plane/eye/AABB optical distance checks; max squared-distance numerical difference 3.2741809263825417e-11 (double).
2. 10000 sufficient-budget cases: 2795592 admitted nonempty source pairs, 7159 cases over 160 admitted, zero unnecessary exclusions.
3. 10000 randomized global budget cases over up to four receivers; 6920 saturated, 1156736 excluded candidate pairs; maximum submitted work 119733 <=120000; no incorrect distance order, spurious cutoffs or overflows.
4. 10000 return-to-pose model checks, changing intermediate distances and input ordering; zero model parity failures. Native smoke now checks exact return plan blocks and receiver data.
5. 14 static integration contracts and 10000 receiver packet index checks, zero failures.
Original run 46171503564 is for commit 795bb87a65bc11f867c882a365974ce3650575c3, NOT 008B. The earlier pre-build status was superseded by successful native build 46172339017 and subsequent user testing on the target machine.
