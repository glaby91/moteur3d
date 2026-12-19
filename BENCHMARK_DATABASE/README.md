# CSE WARP — registre des expérimentations

Règle validée le 18 décembre 2026 : tout test ou optimisation entrepris doit être référencé avec son code et ses résultats, y compris les échecs, régressions et essais abandonnés.

## Périmètre
DX11, Vulkan, Compute HLSL/SPIR-V, Genesys (Genesis dans le code), LumaTrace, Z-Escargot, NRU, CPU PBR/RT et benchmarks transversaux ZGPU.

## Fiche obligatoire par essai
- Identifiant unique, date, module et version.
- Hypothèse, modification, fichiers et commits exacts de référence et candidat.
- Protocole reproductible, commande, scène, parcours, résolution, réglages, matériel, pilote, environnement et répétitions.
- Résultats bruts et synthétiques : CSV, timings par passe, FPS, frametimes P95/P99, 1% low, compteurs GPU si disponibles, mémoire, contrôles visuels et équivalence.
- Liens vers archives originales et empreintes SHA-256 lorsque disponibles. Conserver les archives lourdes séparément avec référence durable; ne pas les supprimer sans sauvegarde.
- Décision : non testé, en cours, validé, rejeté, conditionnel, abandonné. Motif, limites, conditions de réutilisation.

## Règles de validation
Consulter le registre avant toute nouvelle optimisation. Ne pas confondre simulation, compilation, test logiciel et mesure matérielle. Une hausse d'activité EU sans gain de performance n'est pas une réussite en soi. Préserver la qualité et la stabilité; LT2.5 doit rester simple. Comparer les versions dans des conditions identiques. Ne pas inventer les mesures absentes. Une compilation réussie ne valide pas les performances.

## Organisation cible
Un dossier par backend, fiches Markdown par essai, CSV synthétiques et index historique. Conserver également les optimisations rejetées et les goulots connus. Toute nouvelle expérimentation doit être enregistrée dès sa création, puis complétée à réception des mesures.

## Historique à reconstruire
Les anciens résultats doivent être importés depuis leurs archives originales et vérifiés avant publication. Ce document fixe la politique; il ne constitue pas encore un inventaire exhaustif des essais passés.

## Domaine d'application obligatoire
Pour chaque optimisation, identifier les backends et versions, fonctions et symboles de code, passes du pipeline, ressources ciblées (EU, mémoire, cache, CPU, synchronisation), dépendances et préconditions. Documenter les architectures GPU/CPU, API et pilotes effectivement testés, les plages de résolution, densité, taille de triangles, charge et seuils de rentabilité. Distinguer les domaines validés, rejetés, non testés et seulement supposés transférables. Classer la technique comme générique, spécifique ou adaptative; préciser les incompatibilités, effets secondaires, conditions d'activation et solution de repli. Référencer les mesures qui justifient chaque affirmation. Ne jamais extrapoler automatiquement un gain d'un backend ou matériel à un autre.
