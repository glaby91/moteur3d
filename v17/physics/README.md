# WARP PhysicsCore v0.2

Première implémentation utilisable du moteur physique indépendant du rendu.

## Fourni

- corps statiques, dynamiques et cinématiques ;
- gravité et forces ;
- contrainte coulissante ;
- moteur avec cible, vitesse et force ;
- butées min/max ;
- résistance et état bloqué ;
- événements vers ScriptRuntime ;
- transformation publiée vers le moteur de scène.

## Verrière

La verrière est représentée par un corps et une contrainte `SliderConstraint`. Le script active le moteur et fixe la cible. PhysicsCore déplace réellement le corps et publie `TransformChanged`, `LimitReached` ou `Blocked`.

## Limite volontaire

Cette version ne prétend pas être un moteur général complet : les collisions volumétriques sont encore à brancher. Elle fournit d'abord le contrat stable dont les scripts et le rendu ont besoin.
