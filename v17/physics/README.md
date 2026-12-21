# WARP Physics — première intégration

Branche : `feature/physics-core-verriere`

Cette première brique isole la physique du rendu. Elle fournit un monde léger avec corps dynamiques et contrainte coulissante. La verrière est la première cible : son déplacement est piloté par une position cible bornée, avec vitesse et amortissement.

## Principe

`World::step(deltaSeconds)` met à jour les corps puis applique les contraintes. Les backends DX11, Vulkan, Compute et LT ne dépendent pas de ce module : ils lisent seulement la transformation résultante.

## Intégration verrière

- créer un corps dont l'identifiant est stable, par exemple `verriere.panel.0` ;
- ajouter une `SlidingConstraint` orientée selon le rail existant ;
- envoyer la position de la verrière au renderer après `step()` ;
- conserver la transformation dans l'état de scène lors d'un changement de backend ;
- brancher ensuite souris/manette sur `setTargetOffset()`.

La prochaine étape est de relier cette brique à l'objet de verrière existant et d'ajouter un test de trajectoire avec butées.
