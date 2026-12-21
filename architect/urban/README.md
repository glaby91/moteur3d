# Z Urban 001 / ARCH002 — Cartes et cache PLU côté serveur

Priorité décidée le 21 décembre 2026 : acquisition des cartes et règlements officiels avant l'import des plans 2D. Le cache est commun aux clients Web/desktop ; indépendant de CSE WARP.

## Comportement
A chaque ouverture de projet avec une parcelle/localisation confirmée (et à nouveau avant dépôt), l'application appelle UrbanCache.lookup. Aucun téléchargement national systématique au démarrage. La phase 001 accepte un point en EPSG:4326 (longitude, latitude), pas encore la géométrie complète d'une parcelle. L'interface et l'appel automatisé au démarrage restent à intégrer.
- API Carto IGN : emprises des documents, zones, secteurs de carte communale et commune.
- API GPU : recouper l'identifiant de document et la partition ; vérifier statut production, APPROVED, EN_VIGUEUR, publication et mise à jour. Pas de sélection sur le seul code INSEE (PLUi).
- Télécharger l'archive officielle par identifiant de révision lorsqu'elle manque ou que les métadonnées changent. Le cache conserve le ZIP original (règlement, pièces écrites, données cartographiques selon contenu), SHA-256 et manifeste. Vérifier format, CRC, tailles avant publication atomique. Aucune extraction automatique.
- Si l'archive est déjà présente et valide, la réutiliser ; même archive stockée une seule fois par hash. Conserver anciennes versions et manifestes, sans les confondre avec la version actuelle.
- Chaque appel renvoie les GeoJSON des couches interrogées et les références aux archives ; la CLI enregistre le résultat dans le snapshot privé du projet. Les archives restent partagées, pas les requêtes de localisation. Absence, données incomplètes, divergence ou panne : revue obligatoire, pas de conformité présumée. Ne jamais utiliser un ancien snapshot comme résultat d'une requête ayant échoué.
- Pas de stockage de données clients dans GitHub. Les exports publics massifs ou flux ATOM pourront servir à préchauffer/actualiser le cache suivant la politique officielle; pas de scraping des tuiles ni de téléchargement de toute la France par l'API interne.

## Structure proposée
Cache serveur configurable (répertoire partagé privé, par exemple /srv/architect/urban-cache) :
- archives/<sha256>.zip
- documents/<gpu-id>/<sha256-metadonnees>/manifest.json
- stockage privé du projet (hors cache global) : snapshot des couches GeoJSON, dates/état, référence archive.
En production : travail asynchrone, verrou par version pour éviter downloads simultanés (001 écrit atomiquement mais des téléchargements concurrents redondants restent possibles), budget disque et politique de rétention avec protection des versions citées par les dossiers, HTTPS, contrôle d'accès, backoff/quotas d'appels et audit. Avant extraction ultérieure : sandbox et contrôle des chemins, liens, tailles, types. Ne pas servir directement les chemins locaux ou documents non validés au client.
Les archives sont réutilisées si le hash des métadonnées et le hash du fichier correspondent ; un changement en amont silencieux sans changement de métadonnées reste à couvrir via revalidation périodique du contenu/protocole HTTP.

## Essai
```bash
python3 -m unittest discover -s architect/urban -v
python3 architect/urban/gpu_cache.py --lon 2.424722 --lat 46.763056 --cache /srv/architect/urban-cache --output /srv/architect/projects/demo/urban-001.json
```
Ajouter `--metadata-only` pour une interrogation sans télécharger ZIP. Utiliser un chemin de snapshot inédit par exécution, vérifier le code de sortie. L'état review_required est systématique : ce prototype ne contrôle aucune conformité. Pas de dépendance tierce (Python 3.11+).

Validation du 21/12/2026 : 9 tests synthétiques réussis (cache/revision, panne, opposabilité inconnue, absence, mode metadata, corruption, ZIP invalide, pagination, coordonnées invalides) ; recherches live de métadonnées et GeoJSON réussies à Rennes (document c4ac400c874359294b31afad7f311f28) et au point du lien fourni (PLUi Cœur de France, DU_200036135, 200036135_PLUi_20250618, document eb3372b84180bdce12dc43e8ab5ce91f). L'endpoint ZIP du second document redirige vers le service de téléchargement officiel IGN. Le test HEAD sur le service final retourne HTTP 400 et une requête GET bornée Range retourne HTTP 404 (ressource introuvable). Ne pas assimiler cette archive à un téléchargement réussi. Téléchargement complet réel non validé à ce stade ; aucun ZIP officiel conservé sur le serveur de production, non déployé.

## Etapes suivantes
Polygone cadastral complet, informations RNU et prescriptions/servitudes/OAP/autres documents, cas de chevauchement, récupération fond cadastral/orthophoto/relief selon licences, normalisation vectorielle GeoPackage/PostGIS, extraction contrôlée du règlement et des cartes, API projet et intégration responsive. Le point seul n'établit pas toutes les règles applicables ni les limites foncières. Le zonage renvoyé et le ZIP ne garantissent pas la complétude réglementaire.

Sources officielles :
- https://www.geoportail-urbanisme.gouv.fr/services/
- https://www.geoportail-urbanisme.gouv.fr/api/
- https://apicarto.ign.fr/api/doc/gpu
- https://apicarto.ign.fr/api/doc/pdf/docUser_moduleUrbanisme.pdf
