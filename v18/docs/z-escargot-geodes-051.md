# Z-Escargot et géodes · V18.051

## Sélection

La scène SCENE-18.001 dérive de V17.653. Ses géodes sont constituées de
faces planes indépendantes. Les faces extérieures Z-ORB des révisions 650,
652 et 653 sont reconnues par leur identifiant. Le planificateur réutilise
leurs triangles et leur matériau existants. Un petit index spatial permet
de les retrouver même après une coupure par distance.

Le test du côté du plan et du champ réfléchi reste appliqué. Jusqu’au tiers
du budget, plafonné à 48 000 triangles rembourrés, peut être réservé aux
sources de géodes. Les récepteurs principaux sont prioritaires. Les autres
sources utilisent le budget restant. Les faces déjà autorisées comme
récepteurs peuvent aussi obtenir jusqu’à 12 emplacements supplémentaires
dans l’ordre de sélection de l’atlas. Les limites de capacité et de
visibilité restent en vigueur. Aucune réflexion récursive n’est ajoutée.

## Plafond

Le plafond initial est de 120 000 triangles rembourrés. En présentation
native DX11, trois mesures coûteuses peuvent le réduire par paliers jusqu’à
60 000. Huit échantillons GPU avec marge, un coût CPU faible et une demande
suffisante permettent de passer à 250 000 puis à 400 000. La cible de temps GPU
est 22,2 ms, avec croissance sous 17 ms et un coût CPU de planification inférieur
à 2,5 ms. Le plafond ne réserve pas de géométrie à lui seul.

Les horodatages GPU sont asynchrones et associés au plan qui les a produits.
Sans mesure GPU valide, le plafond ne monte pas. Le CPU peut encore le réduire.
Le chemin Vulkan garde le plafond de 120 000. Les plans dépassant le budget
historique de 120 000 utilisent l’éclairage résident ordinaire, car le tampon
d’éclairage partagé conserve sa taille actuelle.

## Vérification

Sur la HD620, comparer les vues des deux géodes et de la piscine, de face,
de loin et en biais, puis refaire le parcours de nuit. Vérifier l’absence de
clignotement et la continuité des faces en avançant et en reculant. Comparer
avec Z-Escargot désactivé sur le même trajet.

Les métriques du backend donnent `optical_triangle_limit`,
`optical_submitted_triangles`, `geode_receivers`, ainsi que
`geode_source_candidates`, `geode_source_selected` et
`geode_source_not_selected`. Les compteurs de sources sont des couples
récepteur et objet, issus des tests géométriques conservateurs. Ils ne
mesurent pas les pixels effectivement visibles.

Le test C++ couvre la reconnaissance des faces, les réservations et les
changements de plafond. Le rendu réel et les performances de la HD620
nécessitent un essai sur cette machine.
