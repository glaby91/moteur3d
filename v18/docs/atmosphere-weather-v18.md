# V18.015 — Atmosphère et pluie

## Réglages

Les panneaux Environnement et Atmosphère conservent leurs réglages. La pluie peut être arrêtée, manuelle ou pilotée par les nuages et la nuit. Z-Atmosphere garde son gain indépendant.

DX11 et Vulkan disposent d’une composition GPU utilisant la profondeur de scène. La pluie est composée de deux couches de traits animés en espace écran. Les objets proches masquent les traits situés derrière eux selon la profondeur. Les toits ne sont pas testés contre une direction de pluie dans le monde. Les éclaboussures, ondulations et accumulations sur les surfaces restent à développer.

Les chemins sans passe GPU compatible utilisent l’aperçu CPU de pluie après lecture de l’image. Ce chemin peut désactiver la présentation native directe et augmenter le coût de transfert. Z-Atmosphere n’a pas de repli CPU. Les diagnostics indiquent les effets réellement appliqués dans `weather`, `rain` et `z_atmosphere`.

## Vérification

Sur DX11 et Vulkan, comparer la même caméra sous un toit puis en extérieur, avec pluie arrêtée et active. Contrôler les diagnostics de présentation et les temps de rendu. Vérifier également les scènes sous-marines, pour lesquelles les passes sont désactivées. Aucun essai GPU ni aucune compilation n’a été effectué pour V18.015.
