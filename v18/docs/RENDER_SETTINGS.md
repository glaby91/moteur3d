# Réglages et présentation V18.012

Le panneau Modules sépare la qualité raster, l'éclairage, l'optique et la GI.
Les réglages raster sont transmis aux modules par l'extension
`org.cse.warp.raster.quality`. Les préréglages règlent l'anisotropie, la
distance des détails, le culling et le LOD dynamique. Le MSAA reste indépendant
dans la barre d'outils. Les options non applicables au backend sont désactivées.

Sous Windows, le visualiseur interactif présente DX11 raster, Vulkan et
LumaTrace sur une fenêtre native. Le rendu CPU et le Compute historique
produisent une image en mémoire qui est envoyée à une chaîne DX11 pour affichage.
Cette voie effectue encore une lecture GPU pour Compute. Snail Vision utilise
également la voie de diagnostic avec lecture des pixels. En cas d'échec de la
présentation native, le visualiseur tente la voie d'envoi DX11 et indique le
repli dans Debug. Le champ `presentation` vaut `native_gpu`, `gpu_upload` ou
`offscreen`. Les captures et campagnes automatisées restent hors écran.
Les autres plateformes conservent leur affichage Qt.

Le cycle jour/nuit est facultatif. L'éclairage extérieur automatique utilise
deux seuils solaires pour limiter les clignotements au crépuscule.

Le test de politique de présentation vérifie le choix des routes. La validation
sur GPU physique, notamment les changements de backend, le plein écran, la
résolution et les captures, reste nécessaire. Les fonctions de construction
et de mise à jour BVH restent gérées par LumaTrace. Aucun sélecteur manuel
de structure BVH n'est ajouté.
