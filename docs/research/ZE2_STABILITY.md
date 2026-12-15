# Stabilité des facettes ZE2 Spirale

La variante Windows s’active via LANCER_ZE2_SPIRALE.bat. La scène V17.650 reste inchangée.

## Sélection et budget

La visibilité des panneaux utilise un masque 480 × 270. Une facette déjà retenue reçoit un facteur 2 au classement, contre 1,35 précédemment. Le seuil de surface du rectangle projeté descend de 16 à 4 pixels. Les sondes restent autorisées quand quatre surfaces ou moins sont admises. Le classement utilise l’historique de l’image précédente, même lors d’un retour à une pose connue.

À partir de huit panneaux métalliques simples admis, chaque panneau dispose au plus de 1 536 triangles, remplissage des blocs compris, et de la même échelle de rendu de 50 % sur les couches principales et dans l’atlas. Les autres surfaces de l’atlas ont la même limite. Les couches principales non métalliques se partagent le solde. Une facette ne perd donc plus la majeure partie de son budget en quittant les quatre premières places. Le plafond de 120 000 triangles et les 768 sondes restent en vigueur.

## Reproduction du test de sélection

Depuis la racine du dépôt, SCENE désigne le répertoire benchmark-civic extrait de V17.650.

```sh
g++ -std=c++17 -O3 -Wall -Wextra -Werror -pedantic v17/tests/ze2_route.cpp -o ze2_route
python3 v17/tests/ze2_scene.py "$SCENE" | ./ze2_route --stability
```

Le test projette uniquement les 620 panneaux miroirs. Chaque trajet comporte 256 poses. Une sortie et une entrée comptent pour deux changements. Le taux de couverture est la part du masque de référence 640 × 360 qui appartient aux panneaux sélectionnés. Il ne garantit pas la présence des objets dans les reflets.

| Trajet | Changements avant | Après | Couverture avant | Après |
|---|---:|---:|---:|---:|
| Proche, mouvement latéral | 148 | 94 | 98,62 % | 98,56 % |
| Proche, petites oscillations | 0 | 0 | 98,65 % | 98,79 % |
| Distance horizontale ×4, mouvement latéral | 210 | 16 | 70,52 % | 70,94 % |
| Distance horizontale ×4, petites oscillations | 28 | 0 | 70,09 % | 72,16 % |

Les tests optimisés et UBSan donnent le même tableau. Le passage au masque plus fin augmente le travail de classement. Il reste à évaluer la fluidité sur GPU physique et le scintillement des sources, notamment du feuillage.

## Concurrence avec les autres matériaux

Sur la scène complète à 36 m, le premier essai ne lançait que 120 sondes au retour sur la vue extérieure. La visibilité des petits panneaux restait dominée par de grands rectangles d’autres matériaux. La révision suivante conserve la priorité de l’eau et des quatre premiers objets, puis réserve des places aux panneaux métalliques qui ont au moins un échantillon dans le masque. À partir de 192 échantillons cumulés, la cible augmente d’une place par tranche de 24 échantillons, avec un maximum de 48 places réservées. Les places libres restent accessibles dans le classement habituel. Aucun nom d’objet ou de scène n’intervient dans ce choix.

La comparaison Windows utilise une copie temporaire de la scène. Les deux positions sont (44, 1,855, 62) et (44,04, 1,855, 62) en mètres, avec un champ horizontal de 61° et la même cible au centre de la géode. Les images font 320 × 180 pixels.

[Comparaison Windows des paquets 12 et 15](https://github.com/glaby91/moteur3d/actions/runs/49406128307). Au retour sur la vue extérieure, les sondes passent de 132 à 576 et les triangles soumis de 119 728 à 117 109. Le reflet couvre davantage de facettes. Les deux PNG de référence piscine sont identiques.

Sur les 2 886 pixels situés à l’intérieur de la même facette sur les deux prises, 36 pixels changent de plus de 20 niveaux en moyenne absolue RVB avec la réservation, contre 26 auparavant. Les pixels plus nombreux à afficher un reflet compliquent cette comparaison. Ces deux prises ne démontrent pas une réduction du scintillement global.

## NoRender Ultimate 012

Le paquet ZE2 doit contenir benchmark-civic/nru012/source012.json et le dictionnaire complet associé. Les 113 empreintes sont celles de la scène V17.650 d’origine. La fabrication Windows récupère le dictionnaire du run 49288923293 et lance v17_nru012_smoke sur la scène distribuée. Si cet artefact expire, il faudra régénérer le dictionnaire avec le workflow NRU 012 et actualiser la référence.
