# Campagne visuelle du 28 décembre 2026

[Exécution et artefact GitHub Actions](https://github.com/glaby91/moteur3d/actions/runs/52280546193)

Le paquet Windows V18.019 du run 52275272332 a été réutilisé sans compilation. Les captures sont en 960 × 540, avec un FOV horizontal de 100°. Le moteur utilise un adaptateur logiciel. Quatre parcours de cinq poses couvrent la piscine, le miroir et les deux géodes. DX11 et LumaTrace ont été exécutés pour quatre variantes, soit 160 images.

## Observations

La piscine présente une grille et de fortes bandes horizontales dans la vue LumaTrace. Les géodes présentent des panneaux clairs avec des reflets partiels. La scène du miroir reste distincte. Les images et journaux sont disponibles dans l’artefact de la campagne.

Les 32 comparaisons entre première et dernière pose donnent une différence RGB moyenne nulle. Cela confirme la répétabilité de ces captures aux poses comparées. Le test ne reproduit pas une navigation continue sur le GPU de l’utilisateur et ne permet pas d’exclure un clignotement entre les poses.

## Effet des variantes

Différence absolue moyenne RGB sur 255 à la première pose, par rapport à la référence. Les variantes sont demandées via les réglages persistants du paquet existant.

| Backend | Parcours | Sans Z-Escargot | Sans temporel | Sans éclairage partagé |
| --- | --- | ---: | ---: | ---: |
| dx11_raster | pool | 1.229 | 0.000 | 0.000 |
| dx11_raster | mirror | 2.380 | 0.000 | 0.000 |
| dx11_raster | zorb_left | 4.843 | 0.000 | 0.000 |
| dx11_raster | zorb_right | 5.333 | 0.000 | 0.000 |
| lumatrace | pool | 0.740 | 0.000 | 0.000 |
| lumatrace | mirror | 2.595 | 0.000 | 0.000 |
| lumatrace | zorb_left | 3.146 | 0.000 | 0.000 |
| lumatrace | zorb_right | 3.598 | 0.000 | 0.000 |

Les variations Z-Escargot modifient les captures. Les deux autres variantes donnent ici des images identiques à la référence pour ces poses. Les journaux disponibles ne suffisent pas à confirmer que chaque fonctionnalité a été appliquée par chaque backend. Vérifier les diagnostics effectifs avant toute attribution causale.

## Suite de validation

Reproduire le déplacement continu sur le GPU cible avec diagnostics d’options effectives et captures de trames successives. Comparer séparément les surfaces de l’eau, les reflets des panneaux de la géode et les transitions de l’éclairage. Les timings logiciels ne prédisent pas les performances sur Intel HD620.
