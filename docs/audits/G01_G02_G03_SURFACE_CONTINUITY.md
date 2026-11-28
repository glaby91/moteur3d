# G01–G03 — corrections globales, branche de validation

Base : V17.031 master e3420a4 (Escargot 008B). Ne pas fusionner avant tests de non-régression. Aucun changement de scène ni de code du planificateur Escargot.

## G01
- Correctif d'ABI : sommets LumaTrace de 36 octets (et non 32) dans le lecteur ByteAddressBuffer. Décodage UNORM10 vers [-1,1] par VS dédié, distinct des sommets transparents en float.
- Diffuse locale par fragment avec atténuation et Lambert continus ; visibilité par lumière échantillonnée aux trois sommets, interpolée en coordonnées barycentriques. Masques 64 lumières, même ordre compute/raster, centre de triangle conservé pour les sondes GI existantes. L'ancienne limite de 64 lumières diffuses n'est pas levée ici (G04).
- Les ombres ne sont pas désactivées. Cette interpolation est approximative : un obstacle fin entre les sommets peut rester sous-échantillonné ; le coût compute du recalcul des masques au changement lumineux doit être mesuré. Buffer 40 octets/triangle au lieu de 16. Pas de rayon par pixel.
- Les transparents gardent leur éclairage historique hors radiance opaque. Les chemins CPU/Compute/DX11/Vulkan calculent déjà le diffus local par point ou fragment.

## G02
- Normales optionnelles de maillage (`normals`, une par sommet, duplication des sommets pour arêtes dures). Transformation inverse-transposée sous échelle non uniforme puis rotation. Aucun lissage automatique d'anciens assets.
- Test de dégénérescence UV relatif, repère tangent orthogonal, signe de bitangente issu du produit géométrique dans CPU, Compute, DX11 et Vulkan ; gain normal map 1,25 cohérent.
- Ne modifie pas les géométries des scènes publiées.

## G03
- Ordre déterministe par groupe de triangles transparents connectés par arête exacte, coplanaires, de même matériau et orientation, puis profondeur du centre du groupe et identifiant stable.
- Les groupes sont construits au chargement, pas à chaque image. Pas de modification de l'alpha, des états profondeur ou des couches Escargot. Le tri raster reste approximatif pour les surfaces qui se croisent : OIT non implémentée. CPU et Compute conservent leur ordre d'intersection par rayon.

## Tests à exécuter avant promotion
1. WARP et GPU physique : lecture de plusieurs sommets, normales opposées, indexé/non-indexé.
2. Quad à deux diagonales, lampe proche au centre/coin, poteau et obstacle : vérifier continuité du diffus hors discontinuité d'ombre réelle ; comparer CPU et rendu LumaTrace, coût de mise à jour à l'heure fixe et jour/nuit.
3. Maillage importé avec normales et UV miroirs ; échelle non uniforme et zoom, quatre backends ; anciens assets inchangés hors correction d'éclairage.
4. Vitrages coplanaires, superposés, inclinés et caméra mobile ; comparer avec capture Escargot 008B et Z Reflect, conserver le rendu de l'eau.
5. Compilations Windows/Linux/macOS, tests existants, profil HD620 720p mouvement/fixe et RAM. Aucun résultat natif n'est revendiqué avant exécution.

## Précontrôles
Le script `node v17/tests/g01_g02_g03_preflight.mjs` modélise le layout compact, les masques de visibilité et la continuité de la diagonale, les tangentes/UV miroirs, la transformation inverse-transposée et le tri déterministe. Les gradients de texture sont calculés hors des branches de matériaux ; le shader des sommets transparents reste distinct du chemin compact LumaTrace. Aucun test natif exécuté à ce stade.
