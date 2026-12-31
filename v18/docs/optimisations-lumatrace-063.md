# WARP V18.063 — géométrie, ombres et profilage

## Changements

- **LumaTrace et DX11 R048, LumaTrace R029**. Les mises à jour de
  transformation réutilisent une validation de disposition réussie tant que la
  révision de structure, les flux et leurs tailles sont inchangés. Le cache
  contient au maximum 64 objets. Toute reconstruction réinitialise le cache.
  Les bornes des plages sont calculées pendant l’écriture des sommets. Les
  données de transfert sont réservées dans la limite existante de 8 190 sommets.
- **Ombres V18 R012**. Pour une modification clairsemée, l’atlas est mis à
  jour sur place si tous les en-têtes et indices sont inchangés. Si un en-tête
  change, si le nombre de cellules dépasse la limite ou si la zone modifiée
  dépasse un huitième des tuiles, le chemin de reconstruction existant reste
  utilisé. La qualité et le nombre de sous-échantillons ne changent pas.
- **Profilage R006, rendu V18 R008**. Le profilage demande les horodatages
  DX11 asynchrones, y compris pour le rendu raster natif. Le graphique GPU
  affiche le dernier échantillon récent et son ancienneté. Les durées CPU
  restent distinctes des durées GPU. Les pilotes peuvent refuser les requêtes.
  La désactivation explicite des horodatages reste respectée.

## Vérification

Les tests C++ couvrent 5 000 dispositions de géométrie et 5 000 mises à jour
d’ombres, avec cas invalides, tuiles partielles, changements de contours,
limite d’atlas et exécution multithread. Le test d’ombres compare l’atlas et
les compteurs au chemin de reconstruction. Un banc CPU synthétique facultatif
est disponible en lançant `warp_v18_shadow_atlas_reuse_test --bench`. Il
utilise des rayons simulés et ne mesure pas les performances de la carte
graphique.

Sur la machine Linux de développement, avec GCC en mode optimisé, la médiane
du test synthétique 1 024 × 1 024 était de 3,234 ms par mise à jour pour la
référence et 2,471 ms avec réutilisation, sur cinq séries de 50 mises à jour.
Ces mesures dépendent de la machine et ne prédisent pas le débit du rendu.

Pour vérifier sur la machine cible, ouvrir **Profilage**, activer les mesures
et comparer la scène de référence à caméra et heure identiques. Mesurer
séparément une scène immobile et une scène avec la verrière en mouvement.
Relever les temps Géométrie DX11, Assemblage atlas ombres et le graphique GPU.
Le gain global sur Intel HD 620 reste à mesurer.
