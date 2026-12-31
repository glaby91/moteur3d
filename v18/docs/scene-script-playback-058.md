# Lecture des rotations de scène · V18.058

La fenêtre **Moteur physique** propose une vitesse de lecture des rotations
de script lorsque la scène contient des pistes de rotation. La valeur initiale
est 1×. La plage de 0,25× à 2× conserve les amplitudes, les axes et la phase
courante. Elle agit sur les rotations cinématiques. La simulation des corps et
les courses des articulations conservent leur vitesse propre.

La scène civique SCENE-18.002 contient trois sculptures, chacune avec quatre
couronnes et seize feuilles animées. Le bouton **Sculptures · lecture/pause**
commande leurs pistes ensemble. Le modèle cinématique décrit le mouvement
sans simuler les efforts mécaniques.

## Vérification

Le test `warp_v18_scene_rotation_script_test` couvre les limites de vitesse,
les valeurs non finies et la progression des rotations. Le test
`warp_v18_physics_smoke` vérifie les 60 transformations de la scène installée,
la pause, la reprise et la publication vers le runtime.

La validation locale couvre le test C++ autonome des rotations. Les tests
Qt et l’affichage Windows restent à exécuter dans la compilation ciblée.
