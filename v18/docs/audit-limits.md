# Audit des limites WARP V18.031

## Contrat et contrôles

| Domaine | Limites et comportement |
| --- | --- |
| Sortie | Dimensions de 1 à 32 768 pixels par axe dans le contrat neutre. Le laboratoire accepte 16 à 7 680 × 16 à 4 320. Les limites GPU effectives dépendent du périphérique. Le pas CPU doit couvrir une ligne et ne pas déborder en taille totale. |
| Caméra | FOV strictement entre 1° et 179°, plans finis avec 0 < proche < lointain. Les axes de visée et de verticale doivent être non nuls et indépendants. |
| Rendu | MSAA 1, 2, 4 ou 8. Échantillons 1 à 65 536 et rebonds au plus 64 dans le contrat neutre. Les variantes du laboratoire limitent les échantillons à 256 et les rebonds à 1–8. |
| Environnement | Heure dans [0, 24[, pluie d’intensité [0, 1], mode 0–2 et gain Z-Atmosphere [0, 0,0066]. Les projecteurs exigent une direction valide et un cosinus dans [−1, 1]. |
| Physique | Pas de simulation positif et fini, plafonné à 50 ms. Les cibles des glissières sont limitées aux butées. Le contrôleur borne le pas temporel à 100 ms et le déplacement horizontal à 5 m par appel. Le sous-pas horizontal est compris entre 0,01 et 1 m. |
| Collisions | Transformations affines finies et inversibles. Une mise à jour refusée conserve la transformation précédente. Recalculer les bornes après une série de déplacements. |
| Scène et BVH | Les identifiants de transformation doivent être uniques. Le refit conserve la topologie et refuse les plages hors limites. Une modification de ressources impose de recréer la scène du backend. |
| Laboratoire | Configuration JSON ≤ 1 Mio, 1 à 64 variantes. Scénarios JSON ≤ 4 Mio, 1 à 10 000 étapes. Délai de rendu par défaut de 300 s, désactivable par zéro. |

## Algorithmes et coûts

- Les changements de transformation ne refont que les bornes BVH des feuilles touchées et de leurs ancêtres. Le coût augmente avec le nombre de triangles modifiés et de nœuds concernés. Les rayons et les ombres restent dépendants de la géométrie.
- Les boîtes analytiques sont mises à jour en un parcours du catalogue. Une rotation ou un cisaillement peut imposer le chemin triangles.
- Les ombres régionales réutilisent la carte précédente lorsque la projection et la lumière le permettent. Une copie de carte et des allocations temporaires restent nécessaires. Jusqu’à huit workers peuvent traiter les régions. Une reconstruction complète reste possible.
- Le laboratoire sépare transformations, refit, visibilité, catalogue optique et passes d’ombre. Les temps CPU de soumission ne donnent pas à eux seuls le temps GPU. Les mesures GPU indisponibles restent absentes.
- Le contrôleur effectue des raycasts de support et d’obstacle par sous-pas. Les grands déplacements sont plafonnés pour éviter les traversées dues aux longues pauses.

## Limites de validation

Les tests ciblés couvrent les entrées invalides, les bornes de physique et le refit. Ils ne remplacent pas une campagne sur les GPU réels. La compilation Windows et les tests automatisés sont suivis dans le workflow ciblé. Aucun gain de performances chiffré n’est affirmé sans mesure sur le matériel.
