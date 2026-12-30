# CSE WARP 18

[Feuille de route WARP 18](docs/roadmap.md) · Atmosphère, reflets, scripts, physique et grandes scènes.

WARP 18 starts from version-neutral scene and resource contracts in the shared
engine modules. The V18 target does not include V16/V17 runtime headers, scene
builders, UI types, or backend dispatch code.

A scene describes reusable assets, their mesh parts, material slots and object
placements. The neutral resource catalog loads meshes, PBR materials and
encoded textures once, with resource-pack SHA-256 checks.
After the catalog is sealed and the scene is published, each runtime draw item
contains the placement matrix plus resolved mesh and material resources. A
backend can instance the same mesh at many placements and apply per-instance
material overrides without rewriting the geometry.

Physics and scene-script threads submit local-transform commands. The render
thread applies each batch at a frame boundary, recomputes only affected
subtrees and updates only those draw-item transforms. It does not rebuild the
mesh resources or the full scene geometry for a moving object.

V16/V17 scene formats remain accepted only by an offline conversion or import
adapter. That adapter must emit the neutral object, mesh and material formats;
the renderer and V18 runtime must not call a V16/V17 scene builder or store a
V16/V17 scene object.

## Windows preview · V18.005

Extract the versioned folder and run **CSE_WARP.exe**. The first view frames the
two geodes. The camera menu also exposes the scene's 45 authored views. Drag with
the left button to look around, use ZQSD/WASD or arrows to fly, Space/Ctrl for
height, Shift for speed and the wheel for field of view. R returns to the
selected view. F11 toggles full screen and F12 saves the DX11 frame as PNG.
The initial window fits the available desktop, including 1366 × 768 displays.
The camera document supplies an optional `openingView` and `preview` flags.
Without them the viewer opens and captures the first authored camera.

The optional `warp_viewer` target uses the public frame contract in
`engine/render/render_request.h`. DX11 uploads local geometry once, groups
opaque placements by material and mesh, and sorts transmissive surfaces by
depth. A new transform revision updates changed instance ranges. A camera
move reuses the geometry, material textures and directional shadow map.
The frame timer includes Present. It is not a GPU benchmark.
Each draw-item mesh has one local axis-aligned box. The DX11 camera pass
transforms its eight corners and skips an instance when the whole box lies
outside one clip plane. Visible instance transforms are compacted by the
existing material and mesh batches. The directional shadow pass still includes
off-camera objects so their cast shadows remain visible. Objects whose boxes
intersect the view are drawn in full. This pass does not resolve occlusion.

The preview uses the scene's ambient and solar defaults, albedo, metallic,
roughness, emission, alpha cutouts and simple transmission. Glossy surfaces
sample an analytic sky and ground. Local lights, true scene reflections,
Vulkan, LumaTrace, physics and scripts are outside this first viewer.

## V17.653 scene conversion

The V18 conversion sets the Olympic pool's finished water depth to 3.0 m.
The water level and deck remain fixed. The floor, mosaic, lane markings,
walls and ladder uprights are adjusted, and three lower rungs are added to
each of the two ladders. The source V17.653 archive remains unchanged.


The [official object archive](https://github.com/glaby91/moteur3d-scene/releases/download/scene-reflect-V17.653/V17.653-object-scene-v1.zip)
is maintained in the scene repository. The offline converter writes the
`warp.object-scene/1` descriptor, resource pack, cameras and lighting to a
local directory. It deduplicates 1,080 meshes by content, keeps the transforms
for 5,114 placements, and verifies resource references and SHA-256 digests.
Both geodes share one asset.

The civic archive mixes UV origins. The offline converter normalizes the
bottom-origin mural panels, engravings, lane numbers and far-side truck sign
before hashing the meshes. No per-frame correction or texture copy is needed.
The upright geode and facade mosaics keep their original UVs.

The source-scene sidecar may retain source revision labels for traceability.
Those labels are metadata and do not determine the V18 engine ABI or runtime.

## Quick Windows check

[v18-contracts.yml](../.github/workflows/v18-contracts.yml) verifies the
release archive against the pinned SHA-256, converts it in the runner's
temporary directory and builds the smoke executable with its V18 library.
The job has a 20-minute ceiling. CTest allows 180 seconds for the smoke,
which checks the revision, 249 assets, 5,114 placements, 7,221 resolved
parts, the mural binding on both geodes and the vertical orientation of 650
textured parts, including the seam between the two mural rows. This exercises the render
request's draw view without a GPU or a graphical application.

Pushes on `feature/warp-v18-object-runtime` also build the viewer, deploy Qt
and the converted scene, and run the packaged executable with Microsoft's
software D3D11 driver. The check reads back the opening shot and all 45
authored cameras, rejects uniform frames and retains six PNGs plus a log.
The same runner reuses the scene
conversion and library. A manual run can disable the viewer. The output ZIP
has one versioned directory with the executable, launcher, x64 Visual C++
runtime libraries, scene and build metadata.

To reproduce from the repository root with Qt Core, CMake and Python installed,
place the verified archive in the root and use a fresh output directory.

```sh
python v18/tools/import_legacy_scene.py V17.653-object-scene-v1.zip build-v18/scene
cmake -S v18 -B build-v18 -DBUILD_TESTING=ON -DV18_TEST_SCENE_DIR:PATH="$PWD/build-v18/scene"
cmake --build build-v18 --config Release --target warp_v18_scene_pack_smoke --parallel 4
ctest --test-dir build-v18 -C Release --verbose --no-tests=error -L '^v18$' -L '^quick$'
```

For the viewer add `-DWARP_BUILD_DX11_VIEWER=ON` to the configure command
with Qt Widgets, MSVC 2022 and the Windows SDK installed. Build the target
`warp_viewer` and start `CSE_WARP.exe --scene <converted scene directory>`.
The Windows SDK compiles the shaders into the executable. Use `--software`
to force WARP and `--capture-dir <output directory>` for the six preview views.
Add `--check-all-views` to also check all the other cameras without saving extra PNGs.

## Profilage global V18.010

Le bouton **Profilage** ouvre une fenêtre séparée et active la collecte.
Fermer la fenêtre ou décocher **Mesures actives** arrête la collecte.
`CSE_WARP.exe --profile` l’active dès le chargement de la scène.

- **Image CPU / GPU** affiche les durées exclusives des sections instrumentées
  du thread de rendu, avec parts, durées inclusives, maxima et appels.
  La barre CPU couvre le temps écoulé dans le backend, y compris les attentes.
  Les temps GPU proviennent des horodatages disponibles et peuvent être
  différés. Ils ne s’additionnent pas aux temps CPU.
- **Threads CPU** présente le travail cumulé des threads auxiliaires instrumentés.
  Les temps se chevauchent et peuvent dépasser la durée d’une image.
- **Fonctionnalités** agrège les activités de l’application, dont le chargement,
  les ressources, la préparation des images, les backends, la physique,
  la navigation, l’interface et les démarrages audio. Les totaux peuvent se chevaucher.
- **Exporter JSON** enregistre les 120 derniers profils d’image au maximum et
  les compteurs d’activité. La vue image moyenne les 30 derniers profils.

La collecte est facultative. Une image est demandée toutes les 500 ms pendant
la collecte, en plus des changements de scène ou de caméra. Les sections
instrumentées sont des fonctions et passes choisies. Les boucles par pixel,
triangle et instruction shader ne sont pas chronométrées individuellement.
Les horodatages GPU dépendent du backend et du pilote. Le coût de l’instrumentation
et la précision des mesures restent à vérifier sur la machine cible.

## Laboratoire et mises à jour V18.011

Le bouton **Laboratoire** ouvre une fenêtre séparée. Choisir les backends,
la campagne rapide ou complète et, facultativement, un rapport JSON de
référence. Les vues et réglages sont identiques entre les variantes Z-Escargot
activé et désactivé sur DX11, Vulkan et LumaTrace. Les backends Compute et CPU
ont une seule variante. Les mesures portent sur des images hors écran et
incluent la lecture des pixels et les échanges avec le backend. Le CPU utilise
une résolution réduite de 320 × 180. Les campagnes produisent JSON et CSV,
les échantillons bruts et les percentiles p50, p95 et p99. Une campagne
interrompue conserve les résultats partiels déjà écrits. Une erreur de backend
est signalée dans le rapport et dans la fenêtre.

La comparaison utilise la scène, le matériel système identifié et les
paramètres du scénario. L’adaptateur système indiqué peut différer du GPU
réellement choisi par un backend. Les comparaisons entre machines et pilotes
restent à contrôler manuellement. Les temps de profilage par fonction sont
accessibles séparément dans **Profilage**.

L’envoi facultatif des deux rapports sur GitHub nécessite la variable
d’environnement CSE_WARP_BENCH_GITHUB_TOKEN avec accès Contents en écriture
au dépôt choisi. Les rapports sont ajoutés sur la branche
warp-benchmark-data. Aucune image n’est envoyée par ce mécanisme. Vérifier
les métadonnées matérielles et les identifiants de caméra avant un partage public.

Le workflow [laboratoire V18](../.github/workflows/warp-v18-laboratory.yml)
se lance manuellement dans Actions sur la branche choisie. Il peut exécuter
une campagne sur un runner Windows hébergé, stocker les données et publier
un paquet de mise à jour. Le matériel du runner peut limiter ou empêcher
certains backends. Le mode logiciel demande le pilote logiciel quand le
backend le permet. Les résultats signalent les erreurs. Pour mesurer une carte
précise, utiliser le laboratoire local sur cette carte.

## Mises à jour

**Outils → Vérifier les mises à jour** et le bouton **Mises à jour** ouvrent
la même fenêtre. Une vérification non bloquante est affichée au démarrage
quand elle est activée. La progression du téléchargement est affichée dans
cette fenêtre. Une mise à jour vérifiée est installée à la fermeture de WARP.
Le bouton d’installation permet aussi de fermer puis redémarrer WARP.
La vérification automatique peut être désactivée dans cette fenêtre.

La branche est fixée à la compilation. Un exécutable de main accepte uniquement
un paquet publié pour main. Un exécutable de branche accepte uniquement un
paquet publié pour cette branche exacte. Le commit candidat doit descendre du
commit installé et appartenir à l’historique actuel de la branche. Aucun
changement de branche n’est proposé. Les compilations locales sans SHA et
branche renseignés ne sont pas mises à jour automatiquement.

Pour publier, lancer manuellement le workflow laboratoire sur la branche
voulue avec publish_update activé. Le paquet de mise à jour contient
l’exécutable et ses dépendances et omet la scène et ses images. La scène
installée est conservée. Le premier passage nécessite une installation V18.011
complète avec sa scène et son fichier BUILD_INFO.json. Les futures mises à jour
doivent rester compatibles avec cette scène. Pour une nouvelle scène, installer
séparément son paquet.

Le manifeste de publication contient la branche, le commit et le SHA-256 du
ZIP. Le téléchargement et l’installation vérifient ce SHA-256. Le programme
d’installation vérifie aussi l’identité du paquet, sauvegarde les fichiers
remplacés et tente une restauration en cas d’erreur. Le journal et les
sauvegardes se trouvent dans le dossier local de mises à jour de WARP.
Une installation dans un dossier protégé peut échouer faute de droits.
Aucune élévation automatique n’est demandée.

Le dépôt de publication est glaby91/moteur3d. Un dépôt privé peut nécessiter
CSE_WARP_UPDATE_GITHUB_TOKEN en lecture. Le SHA-256 vérifie la cohérence du
paquet avec le manifeste publié. Il ne constitue pas une signature indépendante.
Les droits de publication sur le dépôt doivent rester contrôlés.


## Campagne des échanges V18.042

Le scénario en ligne du laboratoire et ses limites sont décrits dans [la documentation de campagne](docs/benchmark-handoffs-042.md).
