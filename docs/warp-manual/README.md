# Manuel de WARP

Site documentaire statique consacré à WARP V18 et à l’étude d’OGRE. Ouvrir
`index.html` dans un navigateur. Aucun serveur ni paquet supplémentaire
n’est nécessaire pour consulter le site.

## Modifier le contenu

- Les chapitres sont dans `source/pages/`, sous forme de fragments HTML.
- `source/catalog.json` décrit la navigation et la version étudiée.
- `source/references.json` contient les liens vers la documentation et les
  lignes des sources examinées. La notation `[[N1]]` crée un lien vers la
  référence correspondante.
- `assets/site.css` et `assets/site.js` fournissent la présentation, la
  recherche et le choix du thème.

Depuis la racine du dépôt, régénérer les pages après modification avec

```sh
python3 docs/warp-manual/source/build.py
python3 docs/warp-manual/source/build.py --check
```

Le générateur utilise uniquement la bibliothèque standard de Python.
Les fichiers HTML générés et l’index de recherche sont versionnés pour que
la consultation fonctionne aussi hors ligne.

## Consulter avec un serveur local

```sh
python3 -m http.server 8000 --directory docs/warp-manual
```

Ouvrir http://localhost:8000. Le fichier `etude-ogre.html` rassemble l’étude
comparative dans une présentation imprimable.

Pour générer le PDF avec les références cliquables, installer `reportlab`
dans l’environnement Python, puis exécuter

```sh
python3 docs/warp-manual/source/export_pdf.py WARP-etude-OGRE.pdf
```

## Hébergement

Le dossier est prêt pour un hébergement statique. Pour GitHub Pages, choisir
une publication par GitHub Actions et déposer le contenu de ce dossier dans
l’artefact Pages. Vérifier les réglages et l’existence éventuelle d’un site
Pages avant d’activer un déploiement. Aucun déploiement ni changement de
configuration du dépôt n’est effectué par ce manuel.
