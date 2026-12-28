# Visibilité des objets et mouvements — V18.016

La scène V18 reste la référence. Les bornes locales sont calculées une fois par maillage partagé. Les bornes monde des parties et de l’objet sont mises à jour lorsque leurs transformations changent, y compris après déplacement d’un parent.

Le test de visibilité commun travaille sur les bornes des objets et les plans du volume de vue. Une borne inconnue ou non fiable reste visible. Ce test concerne la passe couleur. Les ombres, les réflexions et les rayons conservent leurs propres besoins de visibilité.

Le chemin raster DX11 par objets utilise ce test pour compacter les instances visibles. Il conserve les instances nécessaires aux ombres. Il reste à raccorder ce chemin au backend DX11 livré par les modules V18 et à porter la même soumission par instances dans Vulkan et LumaTrace. Les modules actuels utilisent encore l’adaptateur historique.

Dans cet adaptateur, les positions et normales indexées sont préparées une fois par sommet utilisé et par instance. Lors d’un mouvement, les hiérarchies binaires et BVH4 sont ajustées sur les feuilles touchées et leurs ancêtres, sans changer l’ordre des primitives. Les triangles monde historiques sont encore mis à jour pour les backends qui les consomment.

Les ombres restent invalidées à chaque mouvement et reconstruites par le chemin historique. Les transferts GPU et le catalogue optique peuvent encore être globaux. Une mise à jour localisée des ombres, des structures d’accélération par maillage et des transferts reste à réaliser.

## Vérification ciblée

Les tests source `warp_v18_object_visibility_test` et `warp_v18_scene_refit_test` couvrent des bornes transformées et un ajustement de hiérarchie. Les tests GPU et les mesures de temps de trame restent à effectuer sur une scène animée. Comparer les passes couleur, ombres et réflexions avec et sans rejet. Mesurer aussi le nombre d’objets et de triangles soumis.
