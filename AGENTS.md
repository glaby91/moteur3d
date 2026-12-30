# Consignes générales du dépôt WARP

## Versions et mises à jour

- Avant de publier une version, identifier la branche, le commit et la build réellement utilisés par l’exécutable installé. Préserver la filiation de cette branche.
- Lorsqu’une compilation Windows est autorisée et réussit, publier aussi le paquet compatible avec le gestionnaire de mises à jour WARP sur la même branche. Une archive GitHub Actions seule ne constitue pas une mise à jour publiée.
- Un exécutable de `main` reçoit uniquement les mises à jour de `main`. Un exécutable de branche reçoit uniquement celles de sa branche. Ne pas modifier artificiellement l’identité d’une build existante.
- Vérifier le résultat du workflow de publication, le manifeste de release, le SHA-256 de l’archive et la filiation du commit. Confirmer que le gestionnaire peut détecter la nouvelle version depuis la version précédente de la branche.
- Conserver les versions déjà publiées. Ne pas remplacer une release ou forcer une branche pour contourner les contrôles.
- Éviter les compilations non demandées. Lorsqu’une build déjà vérifiée peut être publiée avec son identité d’origine, réutiliser son artefact sans relancer la compilation.
