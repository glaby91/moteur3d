# NRU 015 • Acquisition radiale 360°

Prototype CPU indépendant de LT2 et LT3, issu de NRU 014. Prérequis Linux, g++, OpenMP, Python 3, NumPy et zstd. Depuis la racine du dépôt, avec la scène extraite dans civic/benchmark-civic, exécuter

```sh
p=v17/nru/ray360
s=civic/benchmark-civic/scene.json
g++ -std=c++17 -O3 -fopenmp "$p/bake.cpp" -o bake
python3 "$p/check.py"
python3 "$p/scene.py" "$s" bank --width 128
python3 "$p/rebuild.py" bank proxy --columns 32
python3 "$p/scene.py" "$s" master --outer-orb
python3 "$p/rebuild.py" master proxy16 --columns 16
python3 "$p/scene.py" "$s" box16 --only unit_box
python3 "$p/lossless.py" "$s" geometry.tar.zst
```

Pour la conversion intégrale, utiliser un dossier distinct et prévoir de l'espace disque. La commande suivante prend par défaut 16 384 × 8 192 directions et 8 × 8 sous-échantillons. Chaque fichier brut temporaire occupe 1 Gio plus 16 octets. Les banques terminées sont réutilisées à la reprise. Ne pas lancer deux conversions dans le même dossier.

```sh
python3 v17/nru/ray360/scene.py civic/benchmark-civic/scene.json full16
```

## Lecture des données

index.json associe chaque géométrie à son origine locale et à son fichier Zstandard. Les instances conservent leurs transformations et leurs références de matériaux. En mode outer-orb, les 310 panneaux extérieurs sont réunis dans le repère commun de la géode. Placer ce groupe une seule fois. La banque de contrôle les conserve individuellement.

Après décompression, lire NR15, puis largeur, hauteur, nombre de sous-échantillons (3 uint32 little endian). Chaque pixel contient un rayon float32, trois composantes de normale int8 divisées par 127, une couverture uint8 divisée par 255. Longitude de −π à π, latitude de +π/2 à −π/2. Axe avant +Z. Position locale = origine + rayon × direction. Les rayons entrent depuis l'extérieur vers l'origine, la première surface rencontrée est conservée. Le rayon moyen concerne les seuls sous-échantillons touchés. Les normales sont orientées vers l'extérieur du repère radial.

## Mesures locales V17.650

- 6 576 instances, 1 086 géométries, 1 038 banques distinctes à 128 × 64 ×64. Aucun pattern vide. 28,08 s pour la passe de contrôle.
- 98 candidats low poly. Les 988 autres géométries gardent la source. Les triangles cumulés par instance passent théoriquement de 1 574 365 à 514 965 si tous les candidats sont retenus.
- Z-ORB extérieure, 353 triangles, 8 589 934 592 échantillons, 8,49 s de calcul puis 1,65 s de compression lors du premier essai CPU. Données décompressées identiques après nouvelle acquisition depuis la scène officielle. Le proxy à 16 colonnes donne 155 triangles.
- unit_box en 16K ×64 pour 2 393 instances. Les dimensions et matériaux restent propres à chaque instance.
- geometry.tar.zst conserve sans perte les fichiers de géométrie, instances, matériaux et manifeste. Extraction avec tar --zstd -xf geometry.tar.zst dans un dossier vide. Les textures et le reste de la scène demeurent dans l'archive officielle.

## Limites

Le supersampling concerne l'acquisition géométrique. Il ne calcule ni les couleurs PBR ni les réflexions. Les surfaces cachées derrière le premier impact et les plans passant exactement par l'origine ne peuvent pas être reconstruits en général. Les proxies OBJ sont des essais locaux ouverts aux pôles, sans UV ni matériaux, à valider avant toute substitution. Des trous ou des raccords incorrects restent possibles. Le rendu WARP ne charge pas encore ce format. Les temps de précalcul ne mesurent aucun gain de FPS.
