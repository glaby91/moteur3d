# Rendu mixte V18.055

## Répartition des effets

Sur DX11 et LumaTrace, le bouton « Appliquer le rendu mixte » active
Z-Escargot, SSR, les sondes locales, SSAO, le bloom HDR et le filtrage
temporel. Les options restent indépendantes après cette sélection.

Z-Escargot conserve la priorité sur les plans admis par la scène. L’eau
est traitée en premier, puis les miroirs et les métaux lisses. Les métaux
sont candidats à partir d’une métallicité de 0,50 et d’une rugosité au plus
égale à 0,35. Les permissions explicites de la scène restent prioritaires.
Les surfaces courbes sont limitées par les plans disponibles et le budget.

Les pixels servis par Z-Escargot sont exclus du passage SSR. Pour les autres,
SSR utilise les intersections fiables à l’écran et les sondes complètent la
couverture. La composition conserve la couleur de base et partage le poids
de réflexion entre les deux sources.

## Historique et composition

Le filtre SSR reprojette le point courant dans la caméra précédente. Il
vérifie la profondeur, la normale et la rugosité avant de réutiliser une
contribution bornée. Un changement important de pose ou de projection,
d’éclairage, de scène ou de sondes remet l’historique à zéro. Deux images
supplémentaires de métadonnées RGBA16F accompagnent les historiques couleur,
soit environ 16 octets supplémentaires par pixel.

L’occlusion de contact est appliquée avant SSR. Son intensité est modulée
par une estimation de la part diffuse ambiante. Les reflets déjà composés
par Z-Escargot sont préservés. Le bloom est ajouté en dernier à partir du
tampon HDR de la scène opaque. Les reflets calculés après ce tampon ne
contribuent pas encore directement à l’extraction du bloom.

## Piscine et mesures

L’archive source de la scène contient une surface `cse_pool_water` de
rugosité 0,045, avec un objet d’eau de dimensions 49,96 × 0,025 × 24,94 m.
La détection du matériau, le plan supérieur, l’admission et la résolution
sont à vérifier dans le rendu final. Le scénario `mixed-effects-055`
enregistre `water_projected_candidates` et `water_receivers`. Un candidat
dans les limites de l’image ne garantit pas sa visibilité après occultation.

Le scénario compare DX11 et LumaTrace, de jour et de nuit, et enchaîne
12 poses déplacées pour tester le filtre temporel. Les images et leurs
empreintes restent locales. Les mesures GPU dépendent de la disponibilité
des requêtes de l’API et peuvent arriver avec un décalage. Un compteur
positif confirme la sélection d’un récepteur, sans certifier la qualité
visuelle du reflet.

La révision a été contrôlée au niveau des sources. Le rendu sur GPU et les
performances restent à valider après compilation sur la machine cible.
