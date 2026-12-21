# Architect 001 — dossier de permis de construire
Date : 2026-12-21. Statut : cadrage et contrats initiaux, pas un service opérationnel.
Décision produit : CSE WARP est exclusivement le moteur d'affichage. Architect est l'application métier indépendante. Aucun calcul réglementaire ne dépend d'un GPU, du renderer ou d'une scène de démonstration.

## Audit de réutilisation
Inventaire des 11 dépôts visibles du compte glaby91 et 308 branches de moteur3d ; inspection des arbres de master, release/genesis017-windows-complete, feature/zgpu004-warp-full-benchmark, docs/warp-studio-specification, design/z-scene-compiler, feature/v17-scene-editor-live-preview-material-mesh, feature/photo2scene-energetik-photo-projection-261110, feature/v17-realtime-architecture-roadmap-261110. Lecture ciblée des contrats et README. Ce n'est pas un audit ligne par ligne ni une validation native. Base : master 6d5e29485c6135000d767487c27eb46ad800d2c5; aucun merge des branches de R&D.
 
| Projet existant | Apport | Limite / décision |
|---|---|---|
| tools/photo2scene/README.md et scripts | Calibration, homographies, ancres métriques, résidus et traçabilité, tests géométriques | Ne déduit pas la 3D complète d'une seule photo ; extraire seulement les calculs utiles dans un adaptateur, pas d'invention de cotes. |
| docs/warp-studio/SPECIFICATION.md (branche dédiée) | Éditeur autonome, document, commandes undo/redo, révisions et séparation moteur/éditeur | Spécification, non produit livré ; réutiliser conception, pas supposer API stable. |
| v17/SCENE_EDITOR.md / scene_editor.cpp | Prototype éditeur indépendant, modes triangles/couleur/texturé, édition objets et matériaux | Editeur de scène, non BIM : pas source de vérité des surfaces réglementaires. |
| tools/z_scene_compiler/README.md | MASTER éditable, profils DX11/Vulkan/LT, manifeste m3d-scene-v16 | Beta, remeshing générique non prêt ; convertir via adaptateur, contrôler objets et axes, pas de calcul légal sur les versions simplifiées. |
| v17/backends/README.md / backend_native_api.h | Rendu nommé, C ABI de prévisualisation, interface C++ privée même build | ABI preview non production ; d'abord processus isolé avec export scene.json, ensuite SDK public versionné. |
| moteur3d-scene | Scènes versionnées, assets, Pripiat, V17.650 publiée selon README | Référence de test, pas stockage de données clients ni terrain cadastral certifié. |
| CSE-WARP-LumaTrace | Prototype DX11/HLSL | R&D d'affichage ; choisir profil stable mesuré. |
| GENESIS017, ZGPU006, LT2.5, NRU, Escargot | Optimisations d'affichage ; ZGPU006 mesures synthétiques HD620 | Ne pas intégrer les branches à Architect ; sélection ultérieure de build WARP épinglé, résultats synthétiques ≠ validation visuelle. |
| moteur3d-telemetry / ZGPU004 | Banc d'essai indépendant | Pas de plans, photos, adresses ni dossiers clients dans GitHub. Bench synthétique distinct. |
| Autres dépôts (lostadventure, symbiose-supervision-demo, qbasic-cpc6128, tsi, symbiose-cofrac-iso17025, bistro52, labosymbiose) | Hors périmètre direct identifié par inventaire | Pas de réutilisation présumée ; README lostadventure indisponible, pas d'audit source de ces dépôts. |

## Architecture cible (indépendante du moteur)
- architect/domain : modèle bâtiment sémantique paramétrique, parcelle, niveaux, murs, ouvrants, toiture, terrain avant/après, réseaux, végétation, matériaux, entités avec UUID, unités SI, géoréférencement EPSG explicite + origine locale. Mesures distinctes (surface de plancher, emprise, habitable, thermique) avec méthodes et preuves versionnées. Révision immutable du projet.
- architect/ingest : PDF vectoriel, DXF, image/OCR ; échelle établie par cotes vérifiées, désambiguïsation humaine. Plan 2D seul ne prouve ni hauteur, toiture, altimétrie ni limites. Aucun défaut implicite ne devient fait.
- architect/geo : recherche parcelle, données cadastral/IGN, terrain, voisinage, risques, servitudes, métadonnées/licences ; limites cadastrales indicatives, géomètre si nécessaire.
- architect/urban : récupération des textes/cartes PLU/PLUi ou régime applicable, OAP/servitudes et versions opposables ; extraction assistée puis règles typées déterministes, article/page/source/date/zone, exception/priorité, contrôle géométrique. Etats conforme, non conforme, indéterminé, non applicable motivé. Aucun vert sans preuve. Archive hash des sources et révalidation avant export.
- architect/energy : catalogue propriétés physiques tracées, variantes de matériaux, pré-estimation énergétique et carbone ; DPE estimatif séparé de RE2020 et étude officielle ; importer attestations et résultats de professionnels/services habilités, ne jamais les simuler comme authentiques.
- architect/permit : sélectionner régime et formulaire applicable (PCMI, PC, DP, etc.), checklist pièces conditionnelles, recours professionnel, calculs en 2D vectorielle, plans PCMI1 situation, PCMI2 masse, PCMI3 coupe avant/après, PCMI4 notice, PCMI5 façades/toitures, PCMI6 insertion graphique, PCMI7/8 photos réelles. CERFA versionné, synthèse sourcée, registre des pièces, ZIP/PDF ; photos réelles géolocalisées/angles confirmés par utilisateur, pas de substitut IA. Le service instructeur décide de l'autorisation.
- architect/render_adapter : seul point de dépendance WARP. Convertir snapshot métier vers scene.json m3d-scene-v16 avec IDs stables, conversion mètres/axes testée et matériaux PBR distincts des propriétés thermiques. Requête render(scene snapshot hash, camera, projection, time, backend, width, height). Retour image/diagnostic/provenance (commit engine, profil, scène, caméra). WARP n'écrit jamais dans le modèle métier. Echec ou GPU absent n'empêche ni édition ni contrôle ni génération vectorielle ; pièce graphique obligatoire reste manquante tant qu'elle n'est pas validée. Pas de fallback silencieux sur scène civique.
- architect/api : API versionnée, authentification, droits par projet, stockage privé, tâches idempotentes, quotas, reprises, journal d'audit, chiffrement et rétention. Export utilisateur et suppression. Sauvegardes/tests de restauration. Abonnements et achats par projet, tarifs à décider. Aucun paiement réel en phase 001.
- architect/web : responsive mobile/tablette/desktop. UI pour parcours guidé, validation cotes, parcelle & règles, éditeur paramétrique, variantes, revue des pièces. Rendu prévisualisé par flux serveur WARP ; mode natif WebGPU/WASM seulement après étude de faisabilité, pas d'affirmation de support navigateur actuel.
- architect/desktop : client Qt séparé, même API métier, cache local chiffré, rendu WARP local si compatible. Hors ligne : pas de déclaration de conformité basée sur règles périmées, synchronisation explicite des conflits de révision.

## Pipeline et critères de blocage
Import → confirmation métrique → parcelle/terrain → modèle métier → contrôle urbanisme → variantes → énergie → pièces → revue et validation → export. Chaque changement crée une nouvelle révision et invalide ses dérivés (plans, règles, attestations, rendu). Trois niveaux distincts : brouillon, prêt pour revue, dossier prêt au dépôt après contrôles et signatures applicables. Jamais de statut permis accordé sans décision officielle. Dossier incomplet peut être exporté comme brouillon marqué. Vérifications manuelles conservées avec identité et preuve ; pas de contournement des règles incompatibles. Pas de télétransmission automatique sans intégration autorisée et consentement explicite. Pour MVP : maison individuelle neuve, particulier, France métropolitaine, jusqu'à 150 m² de surface de plancher, sans supposer que le seuil suffit à exclure tout recours professionnel. Les cas sensibles sont orientés vers revue.

## Sources de départ (à revalider à chaque version de règles)
- https://www.geoportail-urbanisme.gouv.fr/comment-ca-marche/
- https://www.service-public.gouv.fr/particuliers/vosdroits/F1986
- https://www.formulaires.service-public.gouv.fr/cerfas/13406
- Sources à intégrer et vérifier selon projet : cadastre, IGN, Géorisques, INIES, textes consolidés de Légifrance et réglementation RE2020.

## Jalons
001 : cadrage isolé, contrat de séparation, gate de complétude synthétique, pas de compilation WARP requise.
002 (priorité révisée) : [Z Urban 001 — cartes et cache serveur des PLU](urban/README.md), puis parcelle complète, format projet versionné, import DXF/PDF et dessin manuel, métrés vérifiés avec plans de test; référence maison exemple.
003 : parcelle, géoréférencement, règles PLU structurées et sourcées, cas limites et non-applicabilité.
004 : modèle 3D paramétrique, adaptateur WARP, PCMI1/2/3/5 vectoriels, comparaison métrique.
005 : PCMI4/6/7/8 et formulaires, attestations importées, essais de dossier avec praticien, validation de toutes les pièces; jamais d'auto-certification.
006 : catalogue matériaux, variantes thermiques et environnementales, simulation estimative.
007 : application web responsive, desktop synchronisé, comptes et abonnement, tests de confidentialité et charge. Déploiement privé pilote.
008 : extension progressive aux autres régimes et projets, avec validation métier.
 
## Tests minimum
Golden plans cotés, rotations/axes et projections, multilots, pente réelle, limites exactes, règles ambiguës et périmées, refus des entrées inconnues, changement de révision invalide les pièces, contrôle d'accès inter-clients, export lisible avec sources et échelle graphique, rendu WARP facultatif et substituable par mock sans affecter contrôle. Mesurer séparément la perf affichage (ZGPU004) et délai de génération documentaire. Rien ne doit être fusionné dans master sans revue.
