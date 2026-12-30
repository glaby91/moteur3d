# Z-Escargot, miroirs et fresques · V18.054

## Corrections préparées

- Les faces extérieures des géodes partagées sont autorisées à recevoir les
  reflets. Les autres composants conservent leur exclusion par défaut. Une
  décision explicite de la scène reste prioritaire.
- La reconnaissance des géodes utilise les sémantiques `geode` et
  `reflector` après conversion V18. Les anciens identifiants restent reconnus.
- Les miroirs polis composés de plusieurs triangles participent au suivi
  temporel des sources. Le suivi conserve la géométrie sélectionnée pendant
  les petits déplacements et reprojette avec la caméra courante.
- Sur DX11 et LumaTrace, lorsqu’un grand miroir poli occupe un emplacement
  principal, la projection
  peut utiliser la résolution de la fenêtre. La décision reste active pour la
  session afin d’éviter des réallocations pendant le déplacement. Les autres
  surfaces conservent les limites de l’atlas.
- Le chemin DX11 protège les textures des fresques reconnues et respecte
  `textureDetail` lorsqu’il est fourni par la scène. Les mipmaps restent actives
  et la résolution ne peut pas dépasser celle de la source.
- La composition Genesis utilise désormais l’évaluation de matériau raster
  actuelle avec des dérivées explicites. Le rapport reçu pour Genesis 052
  signalait « GENESIS010 shared shading source changed » sur les quatre essais.

## Contrôle après construction autorisée

Le scénario `mirrors-054` compare la référence, Z-Escargot, SSR et le rendu
hybride sur DX11 et LumaTrace. Il parcourt les mêmes poses dans les deux sens,
enregistre les compteurs des géodes, les temps disponibles et les empreintes
des images. Les images restent locales. Les empreintes identiques à pose
égale sont un indice de reproductibilité, sans garantir l’exactitude des
reflets pendant un déplacement continu.

Vérifier sur la HD620 les trois miroirs hexagonaux, les deux géodes et les
fresques de près, de loin et en biais. Une variation du reflet avec le point
de vue est normale. Les disparitions brusques et les changements de détail
doivent être recherchés sur un trajet continu. Le budget de triangles et le
nombre de récepteurs restent bornés. Les compteurs ne garantissent pas que
tous les objets visibles sont retenus.

Aucune compilation, mesure GPU ni publication de paquet exécutable n’a été
effectuée pour cette préparation. Le coût mémoire des cibles à pleine
résolution et la stabilité visuelle restent à mesurer sur le matériel cible.
