# WARP Object Script (WOS) — langage de scène v0.2

WOS est un langage léger, orienté objets et événements, inspiré des signaux de Godot et des graphes d'événements d'Unreal, mais écrit en syntaxe proche du C++. Il n'est ni du C++, ni du Lua, ni du HTML : c'est un langage limité aux comportements de scène.

## Modèle

Un descripteur de scène crée les instances :

```wos
Door entrance_door {
    position = (4, 0, 8);
    material = wood;
    state = closed;
    physics = hinge;
    open_angle = 90;
}
```

Le script décrit les comportements :

```wos
script entrance_button_logic {
    on Button entrance_button.press() {
        entrance_door.toggle();
    }
}
```

Le runtime résout les références entre instances. La physique reste propriétaire de la transformation réelle.

## Types d'objets

```wos
class Door {
    state: DoorState = closed;
    locked: bool = false;
    open_angle: float = 90.0;
    motor: Motor;
}

class Button {
    target: ObjectRef;
    action: ActionRef;
}
```

Les classes définissent les propriétés communes. Les instances ont leurs propres valeurs et états.

## Événements

Les événements sont des faits passés, jamais des fonctions cachées :

```wos
on Button entrance_button.press() { ... }
on Character player.enter_zone("entrance_zone") { ... }
on Physics entrance_door.blocked { ... }
on Time enter("18:00-06:00") { ... }
on Action player.jumped_pool { ... }
```

Événements disponibles en v0.2 :

- `press`, `release`, `interact`
- `enter_zone`, `exit_zone`, `near`, `reach`
- `contact`, `blocked`, `limit_reached`, `transform_changed`
- `action`
- `time.enter`, `timer`
- `backend.changed`
- `weather.changed`

## Actions et signaux

Une action nommée peut être consommée par plusieurs objets :

```wos
on Character player.interact("button.entrance") {
    emit action("entrance_button.press", source = player);
}

on action("entrance_button.press") {
    entrance_door.toggle();
}
```

Les actions permettent de chaîner les comportements sans coupler directement les classes. Elles peuvent déclencher physique, audio, animation, lumière, météo, scénario ou un autre script.

## Contrôle

Syntaxe C++-like :

```wos
if (entrance_door.locked) {
    audio.play("door_locked");
} else if (entrance_door.state == closed) {
    entrance_door.open();
} else {
    entrance_door.close();
}
```

Boucles autorisées uniquement sous contrôle du runtime :

```wos
every (0.25s) {
    if (entrance_door.state == opening) {
        audio.loop("door_motor");
    }
}
```

Pas de boucle infinie, pas d'accès pointeur, pas d'appel C++ arbitraire.

## Contrat physique

Les scripts demandent une action :

```wos
entrance_door.open();
physics.motor.enable(entrance_door);
physics.motor.set_target(entrance_door, 90.0);
```

PhysicsCore calcule :

- position ;
- rotation ;
- vitesse ;
- collisions ;
- contraintes ;
- résistance ;
- butées ;
- état moteur.

Le script reçoit ensuite les événements :

```wos
on Physics entrance_door.blocked {
    entrance_door.motor.disable();
    audio.play("door_blocked");
}

on Physics entrance_door.limit_reached(open) {
    entrance_door.state = open;
    entrance_door.motor.disable();
}
```

## Exemple complet : bouton → verrière coulissante

Descripteur :

```wos
SlidingGlassRoof verriere.01 {
    position = (0, 4, 0);
    rail_axis = (1, 0, 0);
    rail_min = 0.0;
    rail_max = 4.0;
    state = closed;
    mass = 1200.0;
    motor_force = 800.0;
}

Button bouton.verriere {
    position = (2, 1, 0);
    target = verriere.01;
    action = toggle;
}
```

Script :

```wos
script verriere_controller {

    on Button bouton.verriere.press() {
        if (verriere.01.state == closed) {
            verriere.01.open();
        } else if (verriere.01.state == open) {
            verriere.01.close();
        }
    }

    on Object verriere.01.open() {
        verriere.01.state = opening;
        physics.motor.enable(verriere.01);
        physics.motor.set_target(verriere.01, 4.0);
        audio.play("verriere_motor");
    }

    on Object verriere.01.close() {
        verriere.01.state = closing;
        physics.motor.enable(verriere.01);
        physics.motor.set_target(verriere.01, 0.0);
        audio.play("verriere_motor");
    }

    on Physics verriere.01.limit_reached(open) {
        verriere.01.state = open;
        physics.motor.disable(verriere.01);
        audio.stop("verriere_motor");
    }

    on Physics verriere.01.limit_reached(closed) {
        verriere.01.state = closed;
        physics.motor.disable(verriere.01);
        audio.stop("verriere_motor");
    }

    on Physics verriere.01.blocked {
        verriere.01.state = blocked;
        physics.motor.disable(verriere.01);
        audio.play("verriere_blocked");
    }
}
```

## Flux d'exécution

```text
entrée utilisateur
  → Button.press
  → action / méthode Door.open
  → demande au PhysicsCore
  → simulation et collision
  → transform_changed / limit_reached / blocked
  → script met à jour l'état
  → WARP transmet la transformation aux backends
```

## Décision

WOS reprend le meilleur des modèles existants : signaux et références d'instances, comme Godot, et logique événementielle, comme les Event Graphs d'Unreal. On ne reprend pas un langage généraliste : le langage reste petit, déterministe, lisible et maintenable pour les scènes WARP.
