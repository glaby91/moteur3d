# Organisation des échanges WARP V18

## Responsabilités

| Composant | Données et responsabilité |
|---|---|
| Physique de scène | Le thread physique avance les articulations selon le temps écoulé. La présentation publie les dernières poses cohérentes. |
| Runtime de scène | Il applique les commandes, met à jour les transformations et les bornes, puis expose une révision de la liste de dessin. Les ressources restent partagées. |
| Worker de rendu | Il capture une base immuable et les éléments modifiés. Le dernier travail interactif en attente peut remplacer le précédent. Le worker confirme la révision qu’il a appliquée. |
| Hôte des backends | Il charge le backend choisi, prépare le contrat C et transmet les transformations compatibles. Un changement de ressources, de politique optique ou de points de mise au point des ombres peut imposer une recréation de la scène du backend. |
| Backend | Il adapte les objets, met à jour les structures de visibilité et les ombres, puis exécute le rendu DX11, Vulkan, LT, Compute ou CPU. Les temps GPU dépendent des horodatages disponibles. |
| Présentation et laboratoire | La présentation affiche le résultat natif ou la sortie transférée. Le laboratoire mesure le temps écoulé et conserve les diagnostics par cas. |

Une image interactive peut ignorer des demandes intermédiaires. Le prochain travail inclut toutes les modifications depuis la dernière révision appliquée par le worker. Lorsqu’aucune révision compatible n’est disponible, il repart de la base immuable. Le backend peut demander une mise à jour complète si son propre état est plus ancien que la base du delta.

## Mesures

Ouvrir **Profilage**, puis l’onglet **Échanges** pour voir les temps moyens et maximaux des liaisons. Le temps physique est présenté séparément, en millisecondes par pas. Il couvre le travail du thread physique depuis la publication précédente. Les mesures commencent lorsque le profilage est activé.

Le laboratoire exporte `pipeline_handoffs` dans chaque résultat JSON. Les étapes comprennent la capture, l’attente du worker, la préparation, l’encodage, les appels au backend et la résolution de sortie. Les compteurs indiquent les éléments capturés ou copiés. Les campagnes qui soumettent directement une scène au worker ne produisent pas de mesure de publication physique.

Les durées sont des temps écoulés côté CPU. Un appel de backend peut attendre le GPU. Les temps du thread physique et les attentes peuvent chevaucher d’autres travaux. Les durées GPU horodatées restent dans `function_profile.gpu` quand le backend les fournit. La somme des échanges ne représente donc pas le temps total d’une image. Les mesures de bout en bout du laboratoire restent la référence pour comparer à 33,3 ms.

## Vérifications

Le modèle Python `v18/tests/pipeline_handoffs_simulation.py` vérifie les révisions et les images remplacées sur 100 scénarios déterministes. Il ne lance aucun backend. Le test CTest `warp_v18_pipeline_handoffs_test` couvre la sélection de révision et les chronomètres lors d’une prochaine compilation.
