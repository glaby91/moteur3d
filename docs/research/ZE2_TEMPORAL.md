# ZE2 Spirale — stabilité des objets réfléchis

[Version Windows 19](https://github.com/glaby91/moteur3d/actions/runs/49415777001/artifacts/16821096592) · [150 images et sélections par facette](https://github.com/glaby91/moteur3d/actions/runs/49415777001/artifacts/16821306929) · [Mesures des blocs](ZE2_TEMPORAL_BLOCKS.csv) · [Mesures RVB](ZE2_TEMPORAL_PIXELS.csv)

## Essai dans le moteur

Extraire le paquet dans un répertoire neuf et lancer `LANCER_ZE2_SPIRALE.bat`. Pour retrouver la politique du paquet 16, fermer le moteur puis ouvrir `LANCER_ZE2_SPIRALE_TEMOIN.bat`. Les deux utilisent les mêmes exécutables et la même scène V17.650. Le réglage qui change est `CSE_WARP_ZE2_TEMPORAL` (1 ou 0).

Sur un ensemble de huit miroirs simples ou plus, chaque facette active peut mémoriser jusqu’à huit sélections de blocs. Le moteur réutilise la plus ancienne encore valable et recalcule la projection et l’ordre des transparences pour la caméra courante. Il renouvelle la sélection en fonction de la distance depuis la pose d’origine, de l’orientation, du déplacement des bords et du côté du miroir. Un changement de champ, de taille de fenêtre ou un saut important de caméra invalide l’historique. Une image peut afficher zéro nouvelle sonde pendant cette réutilisation.

Si les miroirs occupent plus de 60 % du masque de visibilité, les tuiles passent de 50 % à 35 % de la résolution linéaire. Elles remontent à 50 % lorsque la couverture descend à 51 % ou moins. Ce compromis évite de retirer des panneaux en gros plan et peut réduire la précision des détails fins.

## Résultats Windows en rendu logiciel

Trois trajets de 25 images par variante à 320 × 180 pixels, FOV horizontal de 61°. La caméra vise le centre de la géode depuis le recul de 36 m, la place et le gros plan. Elle parcourt d’abord 5,5 cm aller-retour, puis 32 cm aller-retour. Une entrée ou sortie du groupe suivi compte pour un changement de panneau. Un changement de blocs se mesure uniquement sur une facette présente dans les deux images consécutives.

| Mesure | Témoin | Stabilisé |
|---|---:|---:|
| Entrées et sorties de panneaux | 12 | 0 |
| Facettes dont les blocs changent sur les petits mouvements | 55 / 992 | 0 / 1 152 |
| Facettes dont les blocs changent sur tous les mouvements | 211 / 2 997 | 108 / 3 456 |
| Sondes cumulées sur les 75 images | 37 548 | 5 556 |
| Temps cumulé de préparation du plan | 1 568,5 ms | 765,0 ms |
| Maximum de triangles soumis par image, remplissage compris | 117 264 | 119 115 |

### Contrôle des couleurs

Les comparaisons portent sur les pixels situés à l’intérieur de la même facette projetée dans les deux images, avec une marge barycentrique de 10 %. Le masque tient compte des autres panneaux de la géode. Des objets extérieurs peuvent les masquer. La mesure compte les écarts absolus moyens sur les trois canaux, entre 0 et 255.

| Paires comparées | Nombre de pixels comparés | Écart > 20, témoin → stabilisé | Écart > 50, témoin → stabilisé |
|---|---:|---:|---:|
| Images successives, mouvements de 5,5 cm | 288 680 | 2 175 → 1 806 | 1 302 → 960 |
| Images successives, mouvements de 32 cm | 558 286 | 8 492 → 10 222 | 5 039 → 4 630 |
| Toutes les paires à pose identique | 620 208 | 1 811 → 0 | 937 → 0 |

Les 51 paires à pose identique permettent d’isoler les changements dus à l’historique du rendu. Entre deux poses différentes, un reflet doit se déplacer. Les écarts incluent donc aussi les mouvements physiques et les changements de couverture. Les variations modérées augmentent sur la course de 32 cm, surtout en gros plan. Les tests ne couvrent pas les longues rotations, toutes les distances ou les performances d’un GPU physique.

## Reproduire les mesures

Extraire l’artefact de comparaison dans un dossier contenant les sous-dossiers `0` et `1`. Depuis le dépôt, avec Python 3, NumPy et Pillow disponibles, définir SCENE sur le dossier benchmark-civic du paquet et MOTION sur le dossier extrait.

```sh
python v17/tests/ze2_motion.py "$MOTION"
python v17/tools/ze2_compare_motion.py "$SCENE" "$MOTION"
```

Le workflow Windows lance le diagnostic avec `B --ci-smoke --atlas --temporal-route` pour chaque variante. Le contrôle automatique vérifie le plafond de 120 000 triangles et 768 sondes, les doublons, la présence de miroirs et le taux de changement des blocs pour chaque trajet. Le tableau RVB est une analyse séparée des PNG.
