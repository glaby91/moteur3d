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

## Configuration matérielle de référence et découpage temporel
Hypothèse utilisateur : CPU 16 cœurs physiques, accélérateur temporel de classe GTX 1060, et GPU de rendu DX12 de classe GeForce RTX 30 ou Radeon RX 6000 ou supérieure. La désignation « GTX 1060 Ti » n'est pas une référence commerciale officielle : GTX 1060 6 Go ou GTX 1660 Ti comme candidates à confirmer. Le scénario à deux GPU est une interprétation à tester, non une obligation arrêtée ; comparer au scénario mono-GPU (GPU principal assurant rendu et reconstruction) et conserver le plus efficace. DX12 Ultimate est une capacité matérielle cible, pas une affirmation de disponibilité d'un backend DX12 dans WARP. [NVIDIA RTX 30](https://www.nvidia.com/fr-fr/geforce/graphics-cards/30-series/) ; [AMD RX 6000](https://www.amd.com/fr/products/graphics/desktops/radeon/6000-series.html).

- Z Intent (nom provisoire) : historique N-x + image réelle N + commandes horodatées ; estime trajectoire, confiance et validité. Les changements brusques doivent, autant que possible, déclencher la réduction ou l'arrêt de l'intercalage AVANT présentation. Ne pas retarder les commandes utilisateur pour stabiliser la prédiction.
- Z Temporal Buffer (nom provisoire) : continue la reconstruction suivant le mouvement enregistré entre deux vraies images, recalibration sur chaque nouvelle référence ; fenêtre temporelle bornée, pas de dérive cumulative ; invalidation des candidats périmés.
- Z Present (nom provisoire) : sélection adaptative des images intermédiaires, cadence cible 5–10 ms, respect du frame pacing et de la latence.
- CPU : logique, intention, préparation et ordonnancement, réserves pour le rendu principal ; GPU principal : vraies images et buffers auxiliaires ; GPU temporel éventuel : reprojection/reconstruction et corrections locales. Ne pas figer la répartition des 16 cœurs avant profilage.
- Vérifier les coûts de transfert inter-GPU (couleur, profondeur, mouvements, synchronisation, topologie PCIe) et les capacités de partage selon API et pilotes. Comparer les temps de bout en bout, pas seulement le temps du shader ; fallback mono-GPU. Aucune hypothèse de mémoire vidéo partagée ou accès direct garanti.
- 100–200 FPS présentés restent une cible non démontrée ; tester sur la configuration cible et mesurer les images réellement affichées, la latence et le taux de rejet. Aucun portage DX12 ou multi-GPU réalisé à ce stade.

## Configuration de référence révisée — mémoire et coprocesseur
Décision utilisateur : **64 Go de RAM système** (PC), CPU 16 cœurs. GPU principal de classe RTX série 3000 ou AMD équivalente, compatible DX12. Rendu réel, reconstruction temporelle et présentation restent de préférence sur le même GPU afin d'éviter les transferts d'images inter-GPU. Un GPU secondaire éventuel de classe GTX 1060/1660 Ti est un coprocesseur facultatif pour physique, collisions complexes, préparation/refit BVH, maillages/LOD ou autres tâches non critiques. Le bénéfice doit être mesuré en intégrant les transferts et synchronisations ; ne pas déplacer automatiquement les BVH ou la physique sur GPU. La RAM système n'est pas la VRAM. Les 64 Go sont la configuration cible de développement, non un minimum obligatoire pour tous les backends. Objectif LT3 inchangé : 100–200 FPS présentés, non validé. Aucun changement de code moteur.


## Politique Z Escargot — profils LumaTrace (21 décembre 2026)
- LT1 : Z Escargot indisponible, afin de conserver le profil historique de référence.
- LT2 et LT2.5 : Z Escargot actif par défaut, désactivable par F8 / case à cocher ou explicitement dans les campagnes de benchmark. Les deux profils gardent séparément la préférence ON/OFF pendant la session.
- Futur LT3 : même politique par défaut, y compris pour les images de référence. Les images intermédiaires devront tenir compte de la validité des reflets (pas de réutilisation aveugle en cas de déplacement, occultation ou changement d'éclairage). Benchmark ON/OFF obligatoire. Cela ne signifie pas que LT3 est déjà un backend exécutable.
