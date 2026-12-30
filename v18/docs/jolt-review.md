# Jolt Physics — examen pour WARP V18

Étude du 30 décembre 2026. **Jolt reste une référence technique et un candidat pour un prototype isolé.** Il n’est pas intégré au moteur physique de WARP dans cette passe.

## Périmètre et méthode

| Source | Révision examinée | Couverture |
| --- | --- | --- |
| [Jolt Physics](https://github.com/jrouwe/JoltPhysics/tree/294d99a680c085d9afcd398a8e38c84854e249eb) | `294d99a` | 1 342 fichiers suivis. Analyse textuelle des 1 145 fichiers de code C/C++ et assimilés, 50 fichiers de shaders, 11 Markdown et 24 autres fichiers texte. Environ 210 000 lignes de code. |
| [Documentation API archivée](https://github.com/jrouwe/JoltPhysicsDocs/tree/2a67ba896a52271797e26f9c0a0c5bfa1b7ed72f) | `2a67ba8` | 19 305 pages HTML réparties sur dix versions, de 3.0.1 à 5.7.0. Les pages sont indexées par termes. L’index du site s’y ajoute. |

L’index relève les chemins, lignes et occurrences concernant les phases de collision, formes, contacts, contraintes, tâches, déterminisme et mémoire. La lecture détaillée concerne le [guide d’architecture][architecture], la boucle de simulation, les arbres, les moteurs de contraintes, les personnages et les tests cités ici. L’API archivée 5.7.0 peut différer du code étudié. L’analyse textuelle ne correspond pas à une lecture manuelle de toutes les lignes. Aucun benchmark Jolt n’a été exécuté sur la machine cible.

## Ce que fait Jolt

Le [guide d’architecture][architecture] décrit une simulation en plusieurs étapes. La phase large élimine les paires éloignées avec des boîtes englobantes. La phase étroite teste les formes pertinentes. Les contacts et contraintes sont regroupés en îlots et résolus par impulsions. Les tâches sont ordonnancées avec des dépendances dans [PhysicsSystem.cpp][system].

Le [quadtree][broad] accepte plusieurs couches. Les bornes de la branche d’un corps déplacé peuvent être agrandies, puis un arbre plus serré est préparé en arrière-plan. La solution répond aux accès concurrents de Jolt et nécessite sa propre gestion des mises à jour. WARP possède déjà un [BVH à deux niveaux](../../engine/physics/collision_world.h) avec mise à jour des branches modifiées.

## Comparaison et décisions

| Sujet | Jolt | WARP et piste proposée |
| --- | --- | --- |
| Phase large | [Quadtree][broad] à quatre enfants, couches et mise à jour de bornes. | Le [BVH WARP](../../engine/physics/collision_world.cpp) possède déjà un refit clairsemé et un chemin complet pour les changements denses. Les [tests](../tests/collision_refit_test.cpp) comparent les rayons après refit à une reconstruction. Mesurer les nœuds visités, le temps de synchronisation et la qualité de l’arbre avant d’essayer un autre découpage. |
| Formes et contacts | [Formes][shapes] et phase étroite couvrent notamment boîtes, capsules, enveloppes convexes et maillages. Le guide décrit GJK/EPA pour les requêtes concernées. | Le solveur [World](../../engine/physics/physics_core.cpp) traite actuellement les contacts sphère/sphère et sphère/plan. Le BVH de collision fournit des rayons sur maillage, séparément de ce solveur. Pour des objets mobiles non sphériques, définir d’abord les formes utiles et les contacts attendus. |
| Collisions rapides | [LinearCast][architecture] effectue une recherche supplémentaire pour les corps concernés. Une rotation rapide d’un objet long peut encore traverser un obstacle. | Le chemin de contacts actuel est discret. Tester des vitesses élevées et une vitre mince. Une détection balayée ciblée pourrait éviter des traversées, avec un coût mesuré uniquement sur les corps concernés. |
| Contraintes et verrière | Les [glissières][slider] possèdent limites, moteur et cibles. Les contraintes de charnière couvrent la rotation. | La [scène physique](../app/scene_physics.cpp) anime déjà les panneaux cinématiques avec une glissière et une durée d’environ 30 s. Le blocage par seuil de force n’est pas une résolution complète de contact avec les obstacles. Comparer fin de course, obstacle, vitesse et reprise avant de changer le comportement. |
| Contact et stabilité | [PhysicsSystem][system] finalise un cache de contacts avec versions lecture/écriture. Le solveur réutilise des informations entre pas. | Le solveur actuel applique impulsions et correction de position. Si les empilements deviennent nécessaires, mesurer pénétration et stabilité avant d’ajouter un cache de contacts ciblé. WARP privilégie les caches dont l’utilité est démontrée. |
| Tâches et mémoire | [JobSystem][jobs] ordonne des tâches dépendantes. Les allocations temporaires servent au pas. Les accès et callbacks multithreads ont des règles strictes. | Le [runner physique](../app/scene_physics_runner.cpp) possède déjà son thread et regroupe les notifications. Profilage d’abord. Des tâches par îlot peuvent aider une grande scène, mais les petites verrières peuvent coûter davantage en synchronisation. |
| Personnage | [CharacterVirtual][character] gère notamment les déplacements avec requêtes de collision et les obstacles. | Comparer au [contrôleur WARP](../../engine/physics/character_controller.cpp) sur escaliers, pente, plafond et objet mobile. Un contrôleur virtuel n’est pas équivalent à un corps rigide dynamique. |
| Sommeil | Les corps inactifs peuvent être désactivés et réveillés. Les îlots évitent de résoudre inutilement le monde entier. | WARP a déjà un seuil de repos. Mesurer corps actifs et endormis, puis vérifier le réveil après force et contact. Ne pas ajouter des structures d’îlots si les scènes courantes n’en tirent pas profit. |
| Déterminisme | [Architecture][architecture] et [configuration CMake][cmake] décrivent les conditions de déterminisme. L’ordre des opérations et les options numériques comptent. La sauvegarde ne couvre pas automatiquement les changements externes. | Pour comparer deux révisions, utiliser des entrées horodatées, un pas maîtrisé et des identifiants stables. Vérifier positions, vitesses et événements à chaque pas. Tester entre machines avant de promettre une reproduction identique. |
| Mesure | Le [PerformanceTest][perf] propose scènes de maillages, corps rapides, empilements et personnages. Il compare notamment modes discret et balayé, nombre de threads et état de sommeil. | Étendre les [scénarios WARP](physics-and-benchmark.md) uniquement pour les cas utiles. Exporter temps de pas et nombre de contacts, avec médiane, p95 et maximum. Séparer temps de préparation et temps de simulation. |

## Expérience proposée

1. Conserver un scénario de référence de la verrière avec deux panneaux, mêmes positions, mêmes cibles et mêmes limites. Relever durée, événements, écarts de position et coût du BVH.
2. Ajouter des scénarios isolés de rayons, corps rapides et contacts avec un obstacle. Pour le BVH, comparer zéro, quelques et beaucoup d’instances déplacées à chaque pas. Vérifier les résultats contre une reconstruction indépendante.
3. Si les tests révèlent un besoin, construire un adaptateur Jolt expérimental derrière une option de compilation. Garder les types Jolt hors du contrat public WARP. Convertir unités, axes, poses et identifiants explicitement.
4. Comparer sur le même matériel un pas fixe, les temps CPU p50/p95/max, la mémoire et les résultats physiques. Vérifier l’arrêt, le changement de scène, la reprise et les événements. Réserver les callbacks concurrents à une file d’événements sûre.
5. Conserver le moteur actuel par défaut tant que le prototype n’a pas démontré son intérêt. Mesurer aussi la durée de compilation ciblée et le poids du paquet si une intégration est envisagée.

## Limites d’une éventuelle intégration

Un maillage mobile Jolt a des restrictions de collision et exige des propriétés de masse explicites. Le [guide][architecture] recommande d’éviter les maillages dynamiques coûteux lorsque des formes simples suffisent. Pour une verrière, distinguer la glissière motorisée physiquement et le mouvement cinématique imposé. Choisir selon le comportement voulu.

Jolt est distribué sous [licence MIT][license]. Aucun code n’est copié et aucune dépendance n’est ajoutée ici. Si un prototype est créé, vérifier les notices des composants et les paramètres de compilation. Voir aussi l’[étude O3DE](o3de-review.md) et l’[index des références](README-techniques.md).

[architecture]: https://github.com/jrouwe/JoltPhysics/blob/294d99a680c085d9afcd398a8e38c84854e249eb/Docs/Architecture.md
[system]: https://github.com/jrouwe/JoltPhysics/blob/294d99a680c085d9afcd398a8e38c84854e249eb/Jolt/Physics/PhysicsSystem.cpp
[broad]: https://github.com/jrouwe/JoltPhysics/blob/294d99a680c085d9afcd398a8e38c84854e249eb/Jolt/Physics/Collision/BroadPhase/BroadPhaseQuadTree.cpp
[shapes]: https://github.com/jrouwe/JoltPhysics/tree/294d99a680c085d9afcd398a8e38c84854e249eb/Jolt/Physics/Collision/Shape
[slider]: https://github.com/jrouwe/JoltPhysics/blob/294d99a680c085d9afcd398a8e38c84854e249eb/Jolt/Physics/Constraints/SliderConstraint.h
[jobs]: https://github.com/jrouwe/JoltPhysics/blob/294d99a680c085d9afcd398a8e38c84854e249eb/Jolt/Core/JobSystem.h
[character]: https://github.com/jrouwe/JoltPhysics/blob/294d99a680c085d9afcd398a8e38c84854e249eb/Jolt/Physics/Character/CharacterVirtual.h
[cmake]: https://github.com/jrouwe/JoltPhysics/blob/294d99a680c085d9afcd398a8e38c84854e249eb/Build/CMakeLists.txt
[perf]: https://github.com/jrouwe/JoltPhysics/blob/294d99a680c085d9afcd398a8e38c84854e249eb/Docs/PerformanceTest.md
[license]: https://github.com/jrouwe/JoltPhysics/blob/294d99a680c085d9afcd398a8e38c84854e249eb/LICENSE
