# Mécanisme de la sculpture

## Assemblage

Chaque sculpture comprend un socle minéral de 2,70 m de diamètre, une platine
d’ancrage, un mât fixe et quatre couronnes tournantes. Chaque couronne porte
quatre feuilles sur des pivots tangentiels. Les axes et bagues sont représentés
dans le maillage. La disposition des quatre couronnes est décalée de 22,5°.

| Élément | Par sculpture | Mouvement prévu |
| --- | ---: | --- |
| Mât et socle | 1 | Fixes |
| Couronne | 4 | Rotation autour de l’axe vertical |
| Feuille | 16 | Rotation autour de son pivot local |
| Commande de rotation | 20 | Une piste par couronne ou feuille |

Un entraînement motorisé par couronne et un actionneur par pivot de feuille
permettent les mouvements indépendants. Prévoir des roulements, une butée
mécanique, un capteur de position et un arrêt de sécurité par axe. Le câblage
des pivots tournants nécessite un passage approprié ou une limitation de course.
Le modèle contient les surfaces visibles des liaisons, sans dimensionnement
des roulements, fondations, moteurs ou câbles.

## Mouvement dans WARP

Les amplitudes des couronnes sont de 8°, 7°, 9° et 6°. Les périodes sont de
48, 57, 65 et 73 secondes. Les feuilles ont une excursion maximale de 4° autour
de leur pose de repos, avec des périodes et phases distinctes. Les axes sont
déclarés dans `warp18/scene.json`, dans le registre `actors`. Le bouton
« Sculptures · lecture/pause » commande leur lecture groupée.

Le script produit des transformations cinématiques. Il ne simule pas les couples,
les efforts du vent, la fatigue ni les asservissements électriques. Une étude
de structure et de sécurité est nécessaire avant une fabrication réelle.
