# LumaTrace 3 — cadence de présentation temporelle

Décision du 29 novembre 2026 : viser **100 à 200 FPS présentés sur une machine récente**, sans exiger 100 à 200 rendus complets par seconde. L'objectif principal est la fluidité et la réduction des saccades, non un multiplicateur artificiel de vitesse de calcul.

## Principe
Les images N et N+1 sont des images réellement calculées par le moteur (images de référence). Exploiter N-2 et N-1 pour anticiper N+1 et N+2, en conservant les informations de pose, profondeur, visibilité et mouvement. Préparer des images intermédiaires peu coûteuses entre la vraie image N et la vraie image N+1. Modifier le moins possible la candidate N+1 à sa présentation ; corriger seulement les régions dont la validité n'est plus garantie. Ne pas assimiler la réutilisation d'une candidate à un nouveau rendu complet. Une anticipation ne doit pas introduire une dépendance circulaire à une image future non encore disponible : distinguer interpolation avec deux références disponibles (latence possible) et extrapolation causale à partir de l'historique. Tester les deux voies si utiles ; choix algorithmique non arrêté.

Exemple illustratif : 50 images de référence/s + 1 intermédiaire entre deux références donnent 100 images/s ; +3 intermédiaires donnent 200 images/s, si le temps de synthèse, la présentation et l'écran le permettent. Cadence visée 5–10 ms entre présentations. Ce n'est pas un gain mesuré.

## Contraintes
- Priorité à la vraie image N ; les travaux anticipés ne doivent pas dégrader le rendu principal. Réutilisation de buffers GPU résidents, file de présentation bornée, pas de copies CPU/GPU inutiles. Ne pas augmenter la latence en accumulant des images périmées.
- Images intermédiaires distinctes et cohérentes, pas de duplication comptée comme gain. Cadence régulière, validation de pose, visibilité et profondeur, désocclusions, objets mobiles, éclairage, transparence/reflets et changements brusques. Fallback à une vraie image ou reconstruction sûre si confiance insuffisante.
- Préserver la qualité de LumaTrace, qui reste le backend le plus poussé. Optimiser les vrais calculs également, mais mesurer leur débit séparément.
- Télémétrie : FPS rendus réels, FPS intermédiaires, FPS présentés, images uniques, frames abandonnées, latence entrée→affichage, P50/P95/P99 des intervalles de présentation, 1% low, coût synthèse, taux de correction/rejet, CPU/GPU, mémoire, qualité temporelle. Vérifier fréquence de rafraîchissement et mode de présentation ; 200 FPS présentés ne garantissent pas 200 images effectivement affichées sur un écran moins rapide.
- Benchmark avec trajectoires régulières, arrêts, rotations brusques et objets mobiles ; comparaison LT2 sans génération vs LT3, mêmes scènes/paramètres, mesures sur matériel récent. Préserver les bénéfices sur machines modestes par adaptation ou désactivation.

Statut : R&D déjà engagée, cible non validée. Prototypes historiques V9.2/V9.3, aucune preuve de cadence native LT3. Voir [#103](https://github.com/glaby91/moteur3d/issues/103). Cinq passes méthode puis cinq passes code, compilation sur autorisation.
