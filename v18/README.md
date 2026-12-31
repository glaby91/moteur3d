# CSE WARP 18

**Sources V18.070** · Windows x64 · Scène de référence
**SCENE-18.001** (`civic-main`, source V17.653).

Le moteur utilise des contrats neutres pour les objets, ressources et requêtes
de rendu. Les backends natifs sont adaptés à ce contrat. Les placements
partagent les maillages et matériaux. Les changements de transformation sont
publiés aux limites d’image et mettent à jour les éléments concernés.

[README du dépôt](../README.md) · [Feuille de route](docs/roadmap.md) ·
[État de la parité V17/V18](docs/parity-v17-v18.md) ·
[Z-Escargot et géodes](docs/z-escargot-geodes-051.md) ·
[SSR et Genesys](docs/optics-genesis-051.md)

[Géométrie, ombres et outils temporels LT3 V18.064](docs/optimisations-et-lt3-064.md) ·
[Outils temporels partagés V18.065](docs/temporal-tools-065.md)

[Mesures CPU, mémoire et comparaisons V18.070](docs/cpu-pipeline-070.md)

[Optimisations LumaTrace V18.063 et protocole de mesure](docs/optimisations-lumatrace-063.md)

## Installer et lancer

1. Télécharger le [paquet Windows V18.062](https://github.com/glaby91/moteur3d/releases/tag/warp-v18-9ee13d82b723-621c886039c2c7e2d880ba209d56b99ecd95c0cd).
2. Extraire le dossier entier et lancer `LANCER_WARP.bat`.
3. Garder les bibliothèques Qt, les dossiers `backends/`, `vulkan/`,
   `shaders/`, `materials/`, `audio/` et `scene/` à côté de l’exécutable.

Le [paquet léger](https://github.com/glaby91/moteur3d/actions/runs/52731785860/artifacts/18234025261)
ne contient pas la scène. Son lanceur `Start-Warp.ps1` la télécharge au premier
démarrage, vérifie son SHA-256 et son identité, puis démarre WARP. Une connexion
à GitHub est nécessaire. Le fichier `BUILD_INFO.json` indique le commit et la
branche. Les artefacts Actions peuvent expirer.

## Visualiseur

| Commande | Fonction |
| --- | --- |
| ZQSD, WASD ou flèches | Déplacement |
| Glisser avec le bouton gauche | Orientation de la caméra |
| Molette | Champ de vision |
| Espace / Ctrl, Maj | Hauteur et accélération |
| R | Retour à la caméra sélectionnée |
| O | Ouvrir ou fermer la verrière, sauf commande de scène associée à cette touche |
| F11 / Échap | Plein écran / quitter le plein écran |
| F12 | Capture PNG sans interface |

Le panneau latéral donne accès aux outils. **Modules** règle les options
optiques et le rendu. **Environnement** pilote l’heure et l’éclairage.
**Atmosphère** propose la brume expérimentale. **Physique** expose les
articulations, les commandes et la marche avec collisions. **Profilage**
présente les temps des sections instrumentées. **Debug** affiche et exporte
le journal. **Laboratoire** lance les mesures. **Matériel GPU** propose un test
indépendant de la mémoire CPU, DX11 et Vulkan.

Le visualiseur accepte notamment les commandes suivantes depuis le dossier
installé, si la scène est présente.

```powershell
.\CSE_WARP.exe --backend cpu_gi --camera overview --size 320x180 --capture-dir .\captures
.\CSE_WARP.exe --software --capture-dir .\captures --check-all-views
.\CSE_WARP.exe --profile
```

`--software` demande le pilote logiciel Microsoft pour DirectX. Les captures
et les backends dépendent des capacités disponibles. Voir
[les réglages de rendu](docs/RENDER_SETTINGS.md) et
[les mesures de profilage](docs/pipeline-handoffs.md).

## Laboratoire

Cocher **Exécuter un scénario PowerShell en ligne**, saisir la branche,
actualiser le catalogue et choisir une entrée. Le catalogue et le script sont
résolus sur un même commit. Le lanceur vérifie le SHA-256 avant exécution.
Les résultats sont conservés dans le dossier choisi.

- [Références et choix techniques](docs/README-techniques.md) réunissent les
  sources étudiées pour le rendu et la physique.
- [Comparaison 046](docs/benchmark-paired-046.md) mesure les variantes en
  ordre ABBA avec une limite de 15 minutes par défaut.
- [Comparaison 045](docs/optimisations-backends-045.md) compare les options
  sur le même exécutable. L’ordre favorise les références et les variantes
  combinées de LumaTrace et Vulkan avant les essais individuels.
- [Comparaison 044](docs/benchmark-targeted-ab-044.md) mesure les backends et
  la verrière. Pour comparer deux révisions, fournir un exécutable de référence.
- [Campagne 043](docs/benchmark-long-5h-043.md) mesure les échanges, le rendu,
  la physique et le BVH sur une durée prolongée.

Les scénarios 044 et 045 prévoient 12 minutes avec 25 % de marge, soit
15 minutes au maximum. Les résultats partiels sont conservés. Une limite de
temps, une annulation et un échec d’essai ont des statuts distincts.
Les mesures incluent la lecture des pixels vers l’hôte. Vérifier les fichiers
`runs.csv`, `campaign-summary.json`, `render-summary.csv` et les journaux
avant de conclure à un gain. Les temps CPU et GPU peuvent se chevaucher.

Les images sont facultatives et restent locales. L’envoi facultatif des
rapports JSON/CSV depuis le laboratoire local exige
`CSE_WARP_BENCH_GITHUB_TOKEN` avec les droits d’écriture Contents. Vérifier
les métadonnées avant publication. Voir
[le format du catalogue](docs/benchmark-catalog.md).

Pour un lancement direct sous Windows PowerShell 5.1 depuis le dépôt.

```powershell
powershell.exe -NoProfile -File .\v18\tools\scenarios\warp-v18-045-backend-ab.ps1 `
  -Executable 'C:\WARP\CSE_WARP.exe' -Scene 'C:\WARP\scene' `
  -Output 'C:\WARP\bench-045' -CancelFile 'C:\WARP\annuler.flag'
```

Utiliser un dossier de sortie neuf et un fichier d’annulation absent au
démarrage. Créer le fichier pour demander l’annulation. Le profil 045
`-CampaignProfile detailed` prévoit 30 minutes et 25 % de marge par défaut.
Le paramètre `-SaveImages` conserve des PNG locaux.

## État de la feuille de route

La brume de hauteur est optionnelle sur les chemins GPU compatibles. Elle
utilise la profondeur, jusqu’à quatre lumières locales et la carte d’ombres
du soleil lorsqu’elle est disponible. Les ombres des lumières locales et la
diffusion multiple restent à développer. Z-Reflect reste désactivé par défaut.

Les scripts de scène pilotent les articulations par touche, bouton, heure ou
butée. La physique prend en charge les sphères, les plans statiques, la
gravité, le frottement et la rotation. Les collisions sont discrètes. Les
boîtes orientées, les maillages de collision et les collisions continues
restent à développer. Le chargement progressif des grandes scènes reste à
intégrer. Voir [la feuille de route](docs/roadmap.md) pour les formats et exemples.

La dernière compilation Windows publiée documentée est la V18.049. Les
sources V18.050 ajoutent la validation ciblée du rendu et du BVH. Les gains
GPU et la stabilité visuelle restent à mesurer sur les machines cibles.

## Mises à jour

**Mises à jour** ou **Outils → Vérifier les mises à jour** ouvre le gestionnaire.
La branche est fixée à la compilation. Le gestionnaire vérifie le commit,
la branche et le SHA-256. Il conserve la scène installée et prévoit une
restauration en cas d’échec. Une installation dans un dossier protégé peut
échouer faute de droits. Voir [la procédure de publication](docs/update-publication.md).

## Compilation Windows

Prévoir CMake 3.24 ou plus récent, Visual Studio 2022 avec le SDK Windows,
Qt 6.2 ou plus récent avec Core, Gui, Widgets, Concurrent, Network et
Multimedia, ainsi que le SDK Vulkan pour les backends Vulkan.
Récupérer la scène référencée dans `config/civic-main.scene-lock.json` et
vérifier son SHA-256. Le dossier de test doit contenir `scene.json` et
`scene-resources.json`. Le workflow
[Windows V18](../.github/workflows/v18-contracts.yml) automatise cette préparation.

Depuis la racine du dépôt, adapter les chemins Qt et scène.

```powershell
cmake -S v18 -B build-v18 -G "Visual Studio 17 2022" -A x64 `
  "-DCMAKE_PREFIX_PATH=$env:QT_ROOT_DIR" "-DV18_TEST_SCENE_DIR=C:\WARP\scene" `
  -DBUILD_TESTING=ON -DWARP_BUILD_DX11_VIEWER=ON `
  -DWARP_BUILD_BACKEND_MODULES=ON -DM3D_REQUIRE_VULKAN=ON
cmake --build build-v18 --config Release --parallel 4
ctest --test-dir build-v18 -C Release --output-on-failure --no-tests=error
```

Le [workflow de compilation ciblée](../.github/workflows/warp-v18-targeted-build.yml)
produit un paquet portable sans embarquer la scène. Pour une modification
documentaire ou PowerShell, utiliser les contrôles correspondants sans
recompiler le moteur. Les tests PowerShell sont dans
[le workflow de laboratoire](../.github/workflows/warp-benchmark-scripts.yml).


## Benchmark des déplacements V18.066

Le scénario PowerShell « Déplacements et physique » mesure les mêmes trajets
en qualité haute, moyenne et basse, avec puis sans physique. Il produit les
journaux par image, les captures et les comparaisons locales. Voir
[le protocole de mesure](docs/motion-quality-066.md).
