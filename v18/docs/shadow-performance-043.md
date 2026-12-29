# Mesure des ombres V18.043

Utiliser la campagne **Échanges V18.042** dans le laboratoire avec les mêmes résolution, scène, heure, paramètres et positions sur les deux versions. La campagne inclut des passages fixes et des mouvements de la verrière. Conserver les fichiers JSON et CSV de chaque exécution.

Dans le profil de fonctions, comparer les étapes suivantes.

| Étape | Ce qui est mesuré |
| --- | --- |
| Ajustement des ombres | Projection et cadrage de la carte complète |
| Rayons ombres proches / globales | Traversées des cartes de profondeur |
| Classement des profondeurs | Détection des discontinuités et mise à jour des rangs |
| Contours des objets fins | Projection et vérification des boîtes fines |
| Assemblage atlas ombres | Sélection des cellules et organisation de l’atlas |
| Rayons des contours | Traversées des quatre échantillons des cellules à recalculer |
| Attente Map / Conversion pixels | Attente de lecture DX11 et conversion sur le processeur |

Les durées inclusives contiennent les étapes enfants. Pour comparer les coûts additionnables, utiliser les durées exclusives. L’attente Map inclut une synchronisation avec le GPU et n’est pas une mesure de temps shader. Comparer séparément le premier déplacement, les déplacements suivants et le rendu fixe. Une carte neutre est réutilisée tant que les ombres sont coupées.

Les tests déterministes vérifient les rangs incrémentaux, la cohérence des atlas en mode complet et partiel, ainsi que la conversion des pixels. Ils ne mesurent pas le GPU de la machine cible. La réduction des temps réels doit être confirmée par une nouvelle campagne.
