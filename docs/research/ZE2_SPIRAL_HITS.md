# ZE2 Spirale sur la géode V17.650

[Paquet Windows 12](https://github.com/glaby91/moteur3d/actions/runs/49398330105/artifacts/16811988521) construit depuis 7ebea873. Lancer LANCER_ZE2_SPIRALE.bat pour le test et LANCER_WARP.bat pour le témoin. LANCER_ZE2_GPU.bat isole la mutualisation de l’éclairage.

Le classement par proximité pouvait laisser le ciel occuper des facettes qui devaient refléter le sol. La variante interroge le BVH4 depuis les panneaux métalliques peu transmissifs en spirale du centre vers les bords. Elle privilégie les objets rencontrés dans la direction du reflet. Limites de 12 sondes par panneau, 64 panneaux et 120 000 triangles pour les sources.

## Contrôles sous Windows avec rendu logiciel

- [Jour et nuit](https://github.com/glaby91/moteur3d/actions/runs/49398330105/artifacts/16811993465). Comparaison des versions 11 et 12 avec ze2_compare_shared.py sur les modes de référence. Les 33 plans et 9 PNG concordent. Les PNG de la fresque piscine sont identiques en direct et en spirale de jour et de nuit.
- Vue libre 1000 × 680, position (32.356, 1.855, 41.826), cap 24.9°, inclinaison 14.1°, champ 61°. Sur 99 040 pixels intérieurs aux facettes, l’écart absolu moyen de luma avec une référence CPU PBR GI 16 spp passe de 57,95 à 34,83 sur 255. Pondération RVB (0,2126, 0,7152, 0,0722). Référence externe non incluse. Ce résultat dépend du cadrage et de la colorimétrie.
- [Vue rapprochée](https://github.com/glaby91/moteur3d/actions/runs/49399562801/artifacts/16813032681). Comparer direct et spiral dans v650_zorb_facade.png. Le sol et une partie du feuillage réapparaissent. Les contours des arbres restent grossiers.

Les captures fixes ne mesurent ni la stabilité temporelle ni les performances sur GPU physique.
