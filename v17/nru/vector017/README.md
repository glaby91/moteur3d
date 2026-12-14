# NoRender Ultimate • NRU 017 Vector

Branche expérimentale du 15 décembre 2026 issue de [NRU 016](https://github.com/glaby91/moteur3d/commit/0be2f686a3b22e0def0437dc7d462c9842e0e61c). Aucun changement du rendu officiel. La restitution 017 reçoit exclusivement des vues 2D et des paramètres de composition. La fabrication des vues peut utiliser un appareil photo, du ray tracing ou un autre moteur.

## Ce qui existe

| Étape | Travail consultable | Limite |
|---|---|---|
| 012 | [NoRender Ultimate dans la branche ZE2](https://github.com/glaby91/moteur3d/blob/d2cc45063117a52497a474d4d2b383bcf5e4ba44/README.md), modes texture, flat et color | Branche distincte, ses correctifs ne sont pas fusionnés ici |
| 013 | [Test de la mémoire adaptative](../../tools/nru013_learning_test.cpp) | Apprentissage historique, facultatif pour la nouvelle piste |
| 014 | [Atlas canonique et matrices](../README-NRU014.md) | Intersections analytiques par pixel |
| 015 | [Acquisition 360° et banques NR15](../ray360/README.md) | Rayon, normale et couverture. Une surface radiale peut cacher les suivantes |
| 016 | [Reconstruction WebGPU](../gpu016/README.md) et [compilation Windows](https://github.com/glaby91/moteur3d/actions/runs/49414363814) | Reconstruit une grille triangulée |
| 017 | [Compositeur 2D CPU](compose.py) et [tests](test_compose.py) | Première référence fonctionnelle sur images synthétiques, sans branchement à WARP |

## Exécution

Depuis la racine du dépôt, avec Python 3 et Pillow 10 ou ultérieur pour le test de composition, exécuter

```sh
python v17/nru/vector017/check.py
python v17/nru/vector017/test_compose.py
```

Le premier programme vérifie les 72 mesures historiques. Le second contrôle la sélection angulaire, le raccord 359°/0°, l'inclinaison, la rotation, l'échelle, le découpage écran, le placage local, le gain lumineux, le partage des sources et la superposition alpha. Il ne mesure aucune performance GPU.

## Résultats matériels de NRU 016

Intel HD Graphics 620 sous Vulkan. Chaque résolution comporte 12 poses appariées pour chaque grille. La coque Z-ORB de référence compte 353 triangles. Chaque grille lit une banque 1 024 × 512 extraite du master 16K à 64 échantillons par pixel. Les durées médianes incluent la soumission et l'attente de fin du dessin. Les données brutes se trouvent dans [1080p.csv](hd620/1080p.csv) et [2160p.csv](hd620/2160p.csv).

| Résolution | Grille | Classique (ms) | NRU (ms) | Intersection / union des silhouettes | Écart moyen de profondeur (mm) |
|---|---|---:|---:|---:|---:|
| 1080p | 64 × 32 | 2,927 | 5,012 | 99,527 % | 20,05 |
| 1080p | 128 × 64 | 2,906 | 5,443 | 99,794 % | 6,24 |
| 1080p | 256 × 128 | 2,886 | 6,757 | 99,892 % | 2,77 |
| 2160p | 64 × 32 | 8,926 | 17,359 | 99,522 % | 20,15 |
| 2160p | 128 × 64 | 8,811 | 17,661 | 99,794 % | 6,40 |
| 2160p | 256 × 128 | 8,714 | 19,305 | 99,896 % | 2,91 |

La rastérisation a gagné les 72 comparaisons. Le test porte sur un objet isolé avec ciel procédural. Il ne permet aucune conclusion sur le coût du ray tracing intégral ou de NRU 017. La profondeur stockée en float16 limite la précision de la mesure.

## Architecture 017

- **Compilation hors ligne.** Préparer des vues par azimut et élévation. Conserver le pivot au recadrage. Séparer couleur, couverture, identifiants de zones, profondeur, ombre et contributions lumineuses. Partager les atlas entre instances. La conversion automatique des banques 015 reste à réaliser.
- **Composition actuelle.** Chaque couche référence des images RGBA. Le CPU sélectionne la vue la plus proche, applique un placage et un gain dans une zone délimitée par un contour vectoriel, puis transforme la couche par matrice affine et la compose par ordre et transparence. Aucun triangle, maillage ou rayon de scène dans ce chemin. Seuls les contours de sélection sont vectoriels. Le gain module les valeurs RVB et ne simule pas un éclairage physique.
- **Étapes à tester.** Interpolation par correspondances 2D, gestion des zones dévoilées, profondeur locale pour les objets qui se croisent, hiérarchie des couches et accélération des copies 2D sous DirectX ou Vulkan. Le tri de couches actuel ne résout pas une intersection partielle. Le choix discret peut sauter entre deux angles.
- **Validation.** Comparer des angles absents de la banque, des mouvements continus autour de 0°, deux objets en occultation et plusieurs tailles. Mesurer aussi la mémoire, les transferts, la stabilité et le coût complet sur HD620. Conserver le rendu officiel en attendant ces mesures.

## Projets examinés

L'identité exacte du projet historique évoqué reste incertaine. Les expériences suivantes répondent à des parties différentes du problème.

1. [QuickTime VR, documentation Apple, pages 41 et 42](https://leopard-adc.pepas.com/documentation/QuickTime/InsideQT_QTVR/insideqt_qtvr.pdf). Les vues peuvent être photographiées. Colonnes pour la rotation et rangées pour l'inclinaison. Ce mécanisme motive la sélection par deux angles. Il ne fournit pas la profondeur pour composer plusieurs objets.
2. [Tecchia, Loscos et Chrysanthou, Image-Based Crowd Rendering, 2002, pages 38 à 42](https://discovery.ucl.ac.uk/id/eprint/13405/1/13405.pdf). Les auteurs utilisent des vues précalculées, recadrent les rectangles utiles et indexent des zones pour varier les couleurs. Leur représentation part de modèles polygonaux et emploie un plan à l'affichage. Retenir la séparation des régions, en réservant un canal indépendant à la couverture pour les contours anticrénelés.
3. [Layered Environment-Map Impostors for Arbitrary Scenes, 2002](https://graphicsinterface.org/wp-content/uploads/gi2002-1.pdf). Des régions de navigation déterminent les couches précalculées pour les éléments distants. La position du spectateur conditionne la validité de ces couches.
4. [DOOM, r_things.c](https://github.com/id-Software/DOOM/blob/master/linuxdoom-1.10/r_things.c). R_ProjectSprite choisit une vue par secteur angulaire. R_DrawVisSprite et R_DrawMaskedColumn appliquent le découpage. Exemple antérieur aux années 2000.
5. [Godot Octahedral Impostors, code inspecté](https://github.com/wojtekpil/Godot-Octahedral-Impostors/tree/706e9a5550e77844815c8608879514e702d77e84/addons/octahedral_impostors/scripts/baking). Le fichier baker.gd traite les cartes et leurs bordures, scene_bakers/multi_bake_scene.gd place les prises de vue, exporter.gd construit un QuadMesh. La dilatation des bordures mérite un test pour éviter les fuites entre tuiles. Cette implémentation moderne conserve un support géométrique.

Aucun code externe de ces projets n'a été incorporé.
