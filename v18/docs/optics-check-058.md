# Contrôle des reflets et du rendu V18.058

Le scénario « Contrôle des reflets et de leur stabilité » compare les modes
sur les vues des géodes et de la piscine. Il enregistre les empreintes des
images, leurs différences échantillonnées et les temps disponibles. Les
différences d’image restent à examiner visuellement.

Une seconde passe mesure les pixels éligibles, les contributions SSR et des
sondes locales, ainsi que l’acceptation de l’historique temporel. Les lectures
GPU synchrones sont réservées à cette passe et ne sont pas incluses dans
les mesures de performance. Un résultat sans contribution SSR ou sans
contribution des sondes sur les vues choisies signale un contrôle en échec.
La présence de pixels ne garantit pas la qualité visuelle du reflet.

Le rendu DX11 peut instancier les maillages compatibles avec leurs identifiants
optiques. Son plafond de sommets développés passe de 12 à 24 millions au
maximum lorsque les budgets mémoire CPU et GPU le permettent. Les maillages
non compatibles restent dans le chemin de rendu habituel. Le test sur la
scène 18.002 et le matériel réel reste nécessaire.

Le filtrage des ombres projetées est plus contrasté sur DX11 et Vulkan.
Définir `CSE_WARP_SHADOW_SHARP_GLOBAL_052=0` rétablit le filtrage précédent
pour comparer. Le rendu peut varier avec la résolution et l’angle du soleil.

Sur DX11, les textures protégées sont associées aux niveaux de mip selon
leur taille réelle. Un léger biais de détail conserve la lisibilité des
fresques à distance oblique. Vulkan conserve son échantillonnage protégé
au niveau de détail maximal. La résolution disponible dépend de la texture
fournie par la scène.
