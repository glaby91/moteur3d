# Z Grain Light — recherche de finition lumineuse photographique

Décision du 15 décembre 2026. **Statut : recherche ouverte, aucun algorithme retenu ni gain mesuré.**

## Intention artistique
Donner davantage de vie à la lumière en évoquant les fines poussières perceptibles dans un rayon de soleil. L'effet est localisé, très léger, principalement près des zones réellement éclairées. Il ne doit ni produire un brouillard global, ni blanchir les noirs, ni masquer les détails des textures. La qualité des matériaux et de l'éclairage reste un chantier indépendant. Ce projet n'est pas une simulation complète d'aérosols ni un remplacement de Z Atmosphere.

## Contraintes
- Priorité absolue au coût minimal sur Intel HD620 ; aucun calcul volumétrique complet ni recalcul de carte lumineuse pour cet effet.
- Réutiliser autant que possible les données lumineuses, de profondeur et d'ombre déjà disponibles ; vérifier leur disponibilité par backend.
- Préserver netteté, contrastes, chromaticité, transparences et lisibilité ; éviter scintillement, répétition visible, bruit coloré et traînées.
- Intensité réglable, désactivation complète ; pas d'activation par défaut avant validation.
- Ne pas reproduire les ralentissements de Z Atmosphere ni les saccades du cycle jour/nuit.

## Hypothèses à comparer
A. Référence sans effet.
B. Petite texture de bruit précalculée, modulation par luminance locale dans le shader final existant.
C. Bruit procédural peu coûteux dans la même passe.
D. Masque d'éclairage direct et d'ombre existant, si accessible sans coût significatif, pour mieux localiser la contribution près des rayons lumineux.

La luminance écran seule ne distingue pas une surface claire d'un rayon lumineux dans l'air. Un effet écran est une approximation artistique, pas une preuve de diffusion volumétrique. Ne pas imposer une méthode avant comparaison. Évaluer une contribution très faible et bornée, en préservant les hautes lumières ; éviter de créer un voile uniforme. Distinguer grain photographique du capteur et particules éclairées dans la scène.

## Protocole
Comparer A/B/C/D sur mêmes poses, exposition, résolution, backend et scène : intérieur avec soleil rasant, extérieur de jour, nuit avec spots, zones ombragées, déplacement et transition jour/nuit. Tester 720p et 1080p sur HD620 puis GPU récent. Mesurer temps GPU incrémental, temps de trame P50/P95/P99, mémoire et stabilité temporelle ; inspecter crops et séquences en mouvement. Refuser toute variante produisant un voile ou une baisse de qualité visible. Cible qualitative : coût marginal, non démontré. Seuil chiffré à définir après mesure du bruit de benchmark.

## Intégration
Expérimentation isolée ; aucune modification du moteur dans cette décision. Compatibilité DX11, Vulkan, LumaTrace et autres chemins à étudier, sans supposer la parité. Conserver les résultats négatifs et documenter le choix final. La recherche d'une technique optimale reste ouverte.
