#include "physics_core.h"
#include <cassert>

int main() {
    warp::physics::World world;
    bool reached = false;
    bool blocked = false;
    world.setEventSink([&](const warp::physics::Event& e) {
        reached |= e.type == warp::physics::EventType::LimitReached;
        blocked |= e.type == warp::physics::EventType::Blocked;
    });

    assert(world.addBody({"verriere.01", {}, {}, {}, 1200.0f,
                          warp::physics::BodyMode::Kinematic}));
    assert(world.addSlider({"verriere.rail", "verriere.01", {1,0,0},
                            0.0f, 4.0f, 0.0f, 4.0f, 2.0f, 800.0f, 0.0f, 8.0f}));
    assert(world.enableMotor("verriere.rail", true));

    for (int i = 0; i < 240; ++i) world.step(1.0f / 60.0f);
    const auto* body = world.body("verriere.01");
    assert(body && body->transform.position.x > 3.9f);
    assert(reached && !blocked);
    return 0;
}
