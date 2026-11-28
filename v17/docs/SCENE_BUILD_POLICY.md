# V17 — compilation indépendante de la scène

La scène de référence benchmark-civic est indépendante du moteur. Localement, CMake accepte une configuration sans cette scène et n'effectue aucun téléchargement. Les petites scènes historiques du dépôt restent inchangées. Un chemin explicite incorrect échoue, sauf ancien chemin par défaut absent, pour récupérer les caches CMake historiques. Utiliser un nouveau répertoire de build ou supprimer le cache si nécessaire.

- Moteur local : `cmake -S v17 -B build-local` (Qt et toolchain requis).
- Moteur seul explicite : `-DV17_BUNDLE_SCENE=OFF`.
- Simulation hors ligne : `-DV17_SCENE_SOURCE_DIR=/path/to/benchmark-civic -DV17_REQUIRE_SCENE=ON -DV17_BUNDLE_SCENE=ON`. L'archive doit avoir été extraite avant CMake. CI conserve les vérifications SHA et de manifeste. Windows reste engine-only en distribution ; Linux et macOS conservent la scène dans les archives de simulation.
- Ne pas réutiliser un ancien répertoire de build pour produire une archive engine-only : la politique ne supprime pas les scènes déjà présentes, afin de ne pas effacer des données utilisateur.

Préflight local de la logique CMake isolée : 7/7 (sans scène, ancien cache, chemin explicite invalide, exigence sans scène, intégration avec assets, désactivation, options incompatibles). Ne constitue pas une compilation native du moteur.
