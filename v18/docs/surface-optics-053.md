# Reflets et effets de surface V18.053

Cette révision prépare des essais sur DirectX 11 et LumaTrace 2/2.5. Les options sont désactivées par défaut. Vulkan, le rendu CPU et LT1 ne disposent pas de ces nouvelles passes.

## Réglages

- **SSR** utilise la couleur, la profondeur et la rugosité du premier rendu. Le filtre de matériau réduit les reflets nets sur les surfaces rugueuses. Une surface dans l’ombre peut toujours réfléchir un objet éclairé.
- **Sondes locales** ajoute jusqu’à trois captures de la scène, sélectionnées à partir des plans optiques et des points de vue de la scène. Les faces font 24 × 24 pixels. La projection dans une boîte et le fondu aux limites réduisent les transitions. Les sondes complètent les rayons SSR sans intersection visible.
- **Coordination des reflets** autorise SSR ou les sondes avec Z-Escargot. Les récepteurs optiques identifiés et assez lisses gardent Z-Escargot lorsque son échantillon est disponible. Les autres pixels peuvent utiliser SSR et les sondes. Le tampon de matériau évite de superposer les deux contributions. Z-Reflect reste exclusif.
- **SSAO** calcule l’occlusion de contact à demi-résolution à partir de la profondeur. La recomposition tient compte des écarts de profondeur. L’approximation assombrit la couleur finale, y compris les composantes directes.
- **Bloom HDR** capture la radiance des objets opaques avant la compression tonale. Le seuil et le flou sont appliqués à demi-résolution. Le ciel et les surfaces transparentes ne fournissent pas de radiance dédiée à cette passe.
- **Stabilité SSR** conserve uniquement la contribution des reflets. L’historique est rejeté si la caméra, la projection, la scène, la lumière ou la profondeur changent. Il n’y a pas de reprojection lors des déplacements. La stabilité est suspendue lorsque les nuages ou la pluie sont actifs.

Les captures locales utilisent des rayons CPU et une approximation de l’éclairage. Le soleil est testé pour l’ombre, les lumières locales ne projettent pas d’ombre dans la capture. Une scène sans identité suivie ne produit pas de sonde. Une modification de scène ou de lumière déclenche une nouvelle capture après un délai minimal de deux secondes. Cette opération peut bloquer une image et les objets animés peuvent apparaître en retard.

## Mesures

Le scénario **Reflets et effets de surface · V18.053** compare la référence, Z-Escargot, SSR, les sondes, leur coordination, SSAO, le bloom et la stabilité sur les mêmes vues de jour et de nuit. Il produit les rapports CSV et JSON et peut conserver les images localement. Le script se trouve dans `v18/tools/scenarios/warp-v18-053-optics.ps1`. Il utilise un exécutable déjà construit et ne lance aucune compilation.

Avec le profilage activé, des requêtes GPU non bloquantes mesurent les passes de réflexion, SSAO, bloom et composition. Le numéro de trame et le masque indiquent les mesures disponibles. Les résultats peuvent arriver plusieurs trames plus tard. Le temps de capture des sondes est un temps CPU de la dernière capture. Les mesures des passes excluent le surcoût de la capture des matériaux pendant le rendu principal. Le temps complet du moteur reste nécessaire pour comparer ce surcoût.

Les tests de compilation des shaders sont définis dans `v18/tests/ssr_genesis_shader_test.cpp`. Aucun build, test compilé ou benchmark n’a été exécuté pour cette révision. La qualité et le coût sur HD620 restent à vérifier.
