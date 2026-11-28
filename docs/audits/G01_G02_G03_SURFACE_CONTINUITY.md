# G01–G03 B — LumaTrace 1 : un seul barycentre

Base officielle V17.031 master e3420a4, Escargot 008B. Révision B remplace l'essai systématique des trois sommets de la révision A (73688db). Pas de modification de scène, de BVH ni du planificateur Escargot.

## G01 — corrections fondamentales
- Lecture brute 36 octets par sommet, offsets vérifiés en C++, VS spécifique décodant UNORM10 signé. Les sommets transparents restent dans leur format float.
- Un seul point d'évaluation du diffus local par triangle (barycentre), moyenne normalisée des normales, repli sur normale géométrique en cas d'annulation. Retour au tampon float4 de 16 octets. Aucun masque par sommet, aucune interpolation barycentrique de visibilité, aucune boucle diffuse LumaTrace par pixel.
- Les sondes GI existantes restent inchangées dans leur principe. Le spéculaire raster historique est conservé. Rejet des lumières d'énergie nulle avant rayons.
- Clés de cache séparées : paramètres du diffus local uniquement pour la radiance ; paramètres solaires, sondes et couches pour GI. Les changements d'intensité locale, y compris ceux du jour/nuit, invalident toujours la radiance : pas de cache de visibilité séparé introduit.
- Limite de 64 lumières du compute conservée, pas d'ajout de rayons. LumaTrace 2 (affinage sélectif des sommets et partage d'arêtes) reste un futur projet séparé. Aucun lissage inter-triangles actif : risque de fuite lumineuse.

## G02
- Normales optionnelles par sommet, inverse-transposée calculée en double avant normalisation, anciennes scènes sans normales inchangées.
- Repères tangents relatifs et gradients explicites conservés pour CPU, Compute, DX11 et Vulkan. DX11 : gradients calculés avant clip/discard.
- La moyenne des normales ne résout pas la variation de radiance de deux faces coplanaires éclairées différemment.

## G03
- Groupes coplanaires connectés et tri déterministe par centre conservés. Les cas de vitres décalées ou croisées restent approximatifs ; résolution par recouvrement de plans/OIT non implémentée. Pas de modification du blend ou d'Escargot.

## Validation
- Précontrôle `node v17/tests/g01_g02_g03_preflight.mjs` : modèles indépendants, pas une exécution native.
- Compiler et comparer ultérieurement Windows, Linux et macOS, rendu fixe/mouvement sur HD620 et changement d'heure. Vérifier normals/ABI, ombres locales, textures et vitrages. Ne pas promouvoir sur master sans ces contrôles.
