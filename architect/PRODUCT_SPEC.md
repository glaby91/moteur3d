# ARCH001 — Cahier des charges produit

## Finalité validée
Transformer les plans 2D et les informations vérifiées d'un projet de construction en un dossier de demande de permis prêt au dépôt après contrôles et revue applicables. Générer également une synthèse, le modèle et des images 3D, une visite interactive dans l'environnement réel, et des variantes de matériaux avec estimation énergétique et environnementale. L'autorisation elle-même relève de l'administration ; les analyses et qualifications officielles ne sont pas remplacées par une estimation interne.

## Produits séparés
- Architect : application métier, données, géométrie paramétrique, règles, dossier, comptes et abonnements.
- CSE WARP : moteur d'affichage substituable. Ni règles d'urbanisme, ni calcul énergétique réglementaire, ni production des métrés de référence dans le renderer.
- WARP Research : GENESIS/Genesys, LumaTrace, Z Escargot, NRU, ZGPU et benchmarks. Aucun résultat de performance ne vaut preuve réglementaire. Les versions sont indépendantes.
- WARP Studio et Photo2Scene : sources de composants à évaluer, sans duplication des fonctions déjà éprouvées.

## Parcours et livrables
1. Créer le projet, choisir le type de travaux, importer plan/scan/PDF/DXF ; confirmer échelle, dimensions et ambiguïtés.
2. Sélectionner la parcelle, récupérer les textes, cartes, servitudes, relief et contexte ; consigner origine, version, date, incertitude et couverture.
3. Construire le modèle métier : murs, ouvertures, niveaux, toiture, terrain avant/après, limites, accès, réseaux, plantations et matériaux.
4. Analyser les règles applicables ; distinguer écarts, conformité vérifiée, non-applicabilité motivée et points indéterminés. Chaque résultat cite une preuve et la révision du projet.
5. Proposer des variantes réversibles (implantation, hauteurs, toiture, matériaux, isolation, équipements), recalculer les métrés, impacts énergétiques, environnementaux et les contrôles affectés. Comparaison avant/après ; validation par l'utilisateur.
6. Visualiser via WARP : plan, perspectives, insertion paysagère, visite libre, ombres et cycle jour/nuit ; distinguer contexte réel, données approximatives et éléments projetés. Le rendu n'est pas une preuve énergétique.
7. Générer la synthèse, les plans vectoriels cotés et pièces PCMI1 à PCMI8, sélectionner le formulaire en vigueur et les pièces complémentaires selon les règles sourcées. Les véritables photos requises, attestations et signatures sont importées ou obtenues par le canal autorisé ; aucun substitut fictif.
8. Effectuer une revue de complétude, cohérence et conformité documentée ; signaler les professionnels et validations nécessaires. Export PDF et ZIP avec sommaire, version, sources et pièces, sans dépôt automatique non autorisé. Les documents incomplets restent identifiés comme brouillons.
9. Conserver les révisions pour répondre aux demandes de correction de l'administration ; exporter une nouvelle version du dossier, sans écraser les preuves précédentes.

## Clients et service
- Web responsive : ordinateur, tablette, mobile. Sur petit écran, navigation guidée, saisie et consultation ; éditeur avancé sur grand écran. Prévisualisation serveur et adaptation progressive au matériel.
- Desktop : Windows, Linux et macOS envisagés, connexion au même serveur et rendu local WARP lorsque compatible. Mode hors ligne limité et synchronisation explicite ; pas de validation sur règles obsolètes.
- Cloud : API commune, authentification, espaces privés par utilisateur/organisation, stockage, tâches de calcul, export, quotas, facturation, journalisation, récupération de compte et sauvegarde.
- Ne jamais publier les dossiers, adresses, documents, photos clients ni clés sur GitHub ou dans les dépôts de télémétrie. Seules fixtures synthétiques ou données expressément autorisées.

## Modèle économique (hypothèses, non validées)
Abonnement Web et/ou Desktop connecté ; possibilité d'achat par dossier ou crédits de rendu/calcul. Propositions initiales à étudier, pas des tarifs publics : découverte gratuite, particulier 19 EUR/mois, professionnel 69 EUR/mois, entreprise 199 EUR/mois. Le cœur documentaire ne doit pas varier selon le backend graphique. Les abonnements pilotent droits d'usage, crédits, quotas et collaboration, jamais le résultat d'une règle de conformité. Aucun encaissement en ARCH001.

## Critères d'acceptation
- Un même snapshot produit les mêmes calculs métier, indépendamment du GPU et du backend.
- Un changement métier invalide les dérivés concernés, y compris les pièces réglementaires.
- Aucune dimension inconnue, règle ambigüe, attestation manquante ou source périmée ne devient conforme par défaut.
- Un rendu absent ne détruit pas le projet ; il laisse la pièce concernée en attente.
- Les plans vectoriels et le modèle affiché utilisent les mêmes cotes de référence ; tests d'échelle, axes, références de coordonnées et orientation.
- Revue documentaire obligatoire avant tout statut prêt au dépôt ; aucun statut de permis accordé sans décision officielle.
- Tests avec des praticiens de l'urbanisme et des cas de référence avant commercialisation.
- Compatibilité des contrats versionnés entre API, frontends, adaptateur WARP, données et migrations. Aucun backend expérimental imposé.
- Séparation stricte des clients, contrôle des droits et vérification de l'absence de fuite dans logs et captures.

## État
ARCH001 = cadrage et prototype minimal de revue, pas une application compilée ni un permis valide produit. Voir [architecture, audit et jalons](README.md) et [prototype de revue](review_gate.py).
Test indépendant du moteur : python3 architect/review_gate.py (six cas synthétiques lors de l'initialisation).
