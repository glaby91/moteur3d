#include "physics_core.h"
#include <iostream>

namespace {
bool check(bool condition, const char* message) {
    if (!condition) std::cerr << "PhysicsCore smoke failed: " << message << '\n';
    return condition;
}
}

int main() {
    warp::physics::World world;
    bool reached = false;
    bool blocked = false;
    world.setEventSink([&](const warp::physics::Event& e) {
        reached |= e.type == warp::physics::EventType::LimitReached;
        blocked |= e.type == warp::physics::EventType::Blocked;
    });

    if (!check(world.addBody({"verriere.01", {}, {}, {}, 1200.0f,
                              warp::physics::BodyMode::Kinematic}),
               "could not add the skylight body")) return 1;
    if (!check(world.addSlider({"verriere.rail", "verriere.01", {1,0,0},
                                0.0f, 4.0f, 0.0f, 4.0f, 2.0f,
                                800.0f, 0.0f, 8.0f}),
               "could not add the slider constraint")) return 2;
    if (!check(world.enableMotor("verriere.rail", true),
               "could not enable the skylight motor")) return 3;

    for (int i = 0; i < 240; ++i) world.step(1.0f / 60.0f);
    const auto* body = world.body("verriere.01");
    if (!check(body && body->transform.position.x > 3.9f,
               "the motor did not move the skylight to the open limit")) return 4;
    if (!check(reached && !blocked,
               "the open-limit event sequence is wrong")) return 5;

    if (!check(world.setTarget("verriere.rail", 0.0f),
               "could not command the skylight closed")) return 6;
    if (!check(world.enableMotor("verriere.rail", true),
               "could not re-enable the motor for closing")) return 7;
    for (int i = 0; i < 240; ++i) world.step(1.0f / 60.0f);
    body = world.body("verriere.01");
    if (!check(body && body->transform.position.x < 0.01f,
               "the motor did not return the skylight to the closed limit")) return 8;
    if (!check(reached, "no limit event was emitted")) return 9;

    std::cout << "PhysicsCore verriere open/close passed\n";
    return 0;
}
