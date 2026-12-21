# WARP Scene Script (WSS) — spécification v0.1

WSS est le langage de comportement de scène de WARP. Il décrit des réactions et des commandes, mais ne modifie jamais directement la position réelle d'un objet. La transformation finale appartient à la physique ou au moteur de scène.

## Principes

1. **Physique autoritaire** : un script demande une action ; PhysicsCore calcule la position, les collisions et l'état réel.
2. **Rendu indépendant** : un script ne connaît ni DX11, ni Vulkan, ni LT.
3. **Événements** : les scripts réagissent à des événements de scène, d'interaction, de physique, de temps ou d'environnement.
4. **Commandes bornées** : les commandes passent par des API typées et vérifiées.
5. **État séparé** : les variables de script sont distinctes de l'état physique.
6. **Extensions tolérantes** : une commande inconnue peut être ignorée avec avertissement, sans rendre la scène illisible.
7. **Déterminisme optionnel** : chaque scène peut fournir une graine aléatoire pour reproduire un scénario.

## Structure minimale

```wss
script verriere_controller version 1

on start:
    physics.motor.enable("verriere.01")

on interact("verriere.01"):
    physics.motor.toggle("verriere.01")

on physics.resistance("verriere.01"):
    physics.motor.disable("verriere.01")
    audio.play("verriere_stop")

on physics.reached_limit("verriere.01", limit):
    audio.play("verriere_stop")
end
```

## Événements standards

- `start`, `stop`, `update`
- `time.at(hh:mm)`, `time.enter(range)`
- `interact(objectId)`, `trigger.enter(name)`
- `physics.contact(objectId, otherId)`
- `physics.resistance(objectId)`
- `physics.reached_limit(objectId, limit)`
- `weather.changed(name)`
- `backend.changed(name)`

## Commandes standards

### Physique

```wss
physics.motor.enable("id")
physics.motor.disable("id")
physics.motor.toggle("id")
physics.motor.set_target("id", value)
physics.motor.set_force("id", value)
physics.body.apply_force("id", x, y, z)
physics.body.set_mode("id", "manual")
```

Les commandes physiques demandent une action. Elles ne peuvent pas écrire `transform.position`.

### Scène et éclairage

```wss
lights.group.enable("exterieur")
lights.group.disable("exterieur")
lights.set_intensity("spot.01", 2.0)
audio.play("rain")
scene.set_state("verriere", "open")
```

### Environnement et météo

```wss
environment.set_time(22.0)
environment.set_weather("rain", intensity=0.7)
environment.set_clouds(0.85)
```

## Variables, conditions et temporisation

```wss
state rain_count = 0
random.seed = 1985

on time.enter("18:00-06:00"):
    lights.group.enable("exterieur")

on time.enter("06:00-18:00"):
    lights.group.disable("exterieur")

every random(30s, 120s):
    weather.set("rain", duration=random(20s, 60s))

if physics.is_blocked("verriere.01"):
    physics.motor.disable("verriere.01")
```

## Contrat avec PhysicsCore

PhysicsCore publie au minimum :

```text
body.transform_changed(id, transform)
body.velocity_changed(id, velocity)
body.contact(id, other)
body.resistance(id, force)
body.limit_reached(id, limit)
body.motor_state_changed(id, enabled)
```

Le moteur de scène reçoit les transformations publiées par PhysicsCore et les transmet aux backends de rendu. Le script ne contourne jamais ce flux.

## Sécurité d'exécution

- budget maximal d'instructions par image ;
- durée maximale d'un événement ;
- aucun accès direct aux pointeurs C++ ;
- commandes validées par registre ;
- journal des commandes refusées ;
- option `strict=true` pour transformer une extension inconnue en erreur.

## Intégration future

Le runtime WSS sera placé entre le descripteur de scène et les systèmes :

```text
WSD → ScriptRuntime → Physics / Environment / Lights / Audio
                                      ↓
                                Scene transforms
                                      ↓
                                   Renderers
```

La version 0.1 ne nécessite pas de langage généraliste : pas de fonctions arbitraires, pas de boucles libres et pas de mutation directe des composants. Elle couvre les comportements de scène sans compromettre la stabilité du moteur.
