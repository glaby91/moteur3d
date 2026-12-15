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

## Un seul aplat par objet

**Cible de NoRender.** Chaque surface possède une adresse stable dans un atlas 2D commun aux instances de la même famille. Une adresse associe un identifiant de région et deux coordonnées locales. Le recto et le verso peuvent occuper des régions distinctes. Les cartes de couleur, de couverture et de réponse lumineuse partagent cet adressage. L’atlas peut donc contenir plusieurs couches sans stocker une image complète par angle.

**État du code.** Le prototype 017 sélectionne encore une vue entière avec `nearest()`. Il sert de témoin multi-angle. La piste à reprendre dans [NRU 014](../README-NRU014.md) est l’adressage canonique. Les intersections analytiques de 014 sont exclues de la restitution 2D visée.

### Du point de vue au pixel

1. Pendant la préparation, déplier les surfaces de l’objet et attribuer des adresses distinctes aux parties qui peuvent se masquer. Des captures multiples peuvent servir à la préparation. Une seule profondeur radiale de NR15 ne révèle pas les surfaces cachées.
2. Préparer les contours visibles, leurs transformations 2D et les changements de visibilité en fonction de la caméra. Conserver les couleurs dans l’aplat unique. Mesurer aussi la taille des données de transformation et des masques.
3. À la restitution, délimiter les zones visibles à l’écran. Pour chacune, appliquer la transformation inverse du pixel vers la région de l’atlas, lire ses coefficients et composer les couches dans l’ordre de visibilité. Si cet ordre change dans une zone, il faut la subdiviser ou disposer d’un masque local.
4. Sur Z-ORB, suivre une même facette jusqu’à son occultation par le bord de la porte, puis à sa réapparition. Contrôler que son adresse reste stable, que le fond est visible à travers la porte et que la lumière ne modifie pas les contours. Tester séparément la rotation de caméra et le déplacement de la source.

### Trois références techniques

- [Epic Games, Impostor Baker](https://dev.epicgames.com/documentation/en-us/unreal-engine/impostor-baker-plugin-in-unreal-engine). Le rendu courant mélange les trois captures les plus proches de la caméra. Le chemin mobile en échantillonne une. Ce dernier garde une banque de vues. Comparer les deux méthodes au prototype et au futur atlas à angles intermédiaires identiques.
- [Malzbender, Gelb et Wolters, Polynomial Texture Maps, HP Labs, 2001](https://www.cs.jhu.edu/~misha/ReadingSeminar/Papers/Malzbender01.pdf). Dans la variante à chromaticité fixe, six coefficients par texel décrivent une luminance approximative en fonction des deux composantes locales de la direction lumineuse. Évaluer le polynôme dans l’espace linéaire avant conversion d’affichage. Vérifier séparément les matériaux colorés et brillants. Une teinte stable est une hypothèse à tester.
- [Sloan, Kautz et Snyder, Precomputed Radiance Transfer, 2002](https://www.microsoft.com/en-us/research/publication/precomputed-radiance-transfer-real-time-rendering-dynamic-low-frequency-lighting-environments/) et [Direct3D 9](https://learn.microsoft.com/en-us/windows/win32/direct3d9/precomputed-radiance-transfer). Pour un environnement lumineux à variations angulaires douces, le transfert précalculé peut intégrer ombres douces et interréflexions. Tester cette contribution indépendamment de la lumière directe afin de ne pas la compter deux fois. Un reflet miroir précis d’un objet en mouvement reste un problème distinct.

Ces pistes décrivent les prochains essais. Aucun calcul PTM ou PRT n’est actif dans le compositeur actuel.

## Prototype 017 et référence multi-angle

- **Préparation du témoin multi-angle.** Préparer des vues par azimut et élévation. Conserver le pivot au recadrage. Séparer couleur, couverture, identifiants de zones, profondeur, ombre et contributions lumineuses. Partager les atlas entre instances. La conversion automatique des banques 015 reste à réaliser.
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
