# ZE2 — spécialisation des techniques de réflexion

Décision de recherche du 15 décembre 2026, après l'essai matériel Build 37. Le but de LumaTrace est la cohérence qualité/temps de restitution, pas la reconstruction d'un path tracer complet.

## Constat
La géode est un test de contrainte utile pour les petites surfaces planes orientées différemment. La multiplication des récepteurs, des recherches de sources et des triangles projetés peut annuler le bénéfice de ZE2. La capture Build 37 indique 7,8 FPS, 60,2 ms de rendu, 96 951 triangles ZE2, RAM 91 %, culling caméra désactivé ; ce n'est pas un A/B apparié. Les correctifs de qualité et de coût du planificateur et de l'atlas (cef5849, cf415a9) sont une étape, pas la solution architecturale.

## Hypothèse hybride à évaluer
- ZE2 : réserver le balayage spiralé et la reconstruction des groupes aux petits récepteurs nets, notamment facettes de la géode, pour lesquels cette méthode est réellement économique.
- Grandes surfaces planes (eau, façade, grand miroir) : comparer une vue raster réfléchie recadrée, partagée entre surfaces réellement coplanaires et compatibles. Réutiliser la profondeur et le rendu GPU résident ; ne pas relancer une vue complète par objet. Le module Z Reflect historique sert de témoin, pas de réactivation automatique.
- Surfaces rugueuses : comparer une approximation d'environnement ou sonde filtrée ; la proximité d'objets dynamiques peut nécessiter un traitement local. Eau ondulée : distorsion de la réflexion planaire, non garantie exacte pour courbure forte.
- Géode : ne pas partager une texture miroir entre facettes non coplanaires comme si les plans étaient identiques. Une approximation angulaire est une piste distincte à qualifier.
- Choix par empreinte projetée, rugosité, planéité, nombre de plans et coût observé, non par nom d'objet ou seuil fixe universel. Hystérésis et transitions à valider. Ne pas couper les reflets hors du champ principal.

## Validation
Comparer ZE2 seul, raster miroir partagé et politique hybride sur poses appariées, mêmes réglages et même scène V17.650, jour/nuit, déplacement et gros plans. Mesurer coût CPU de planification, temps GPU, RAM/VRAM, P50/P95/P99, couverture, netteté et clignotements. Conserver plafond absolu ZE2 400000 triangles soumis et 768 rayons ; ce sont des limites et non des objectifs de remplissage. Aucun gain ni qualité validés pour la politique hybride. Ne pas fusionner automatiquement dans le moteur officiel.
