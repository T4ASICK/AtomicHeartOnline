#include <cmath>
#include <iostream>
#include <stdexcept>
#include "ghost/core/dash_trail.hpp"

void check(bool value, const char* message)
{
    if (!value)
        throw std::runtime_error(message);
}

int main()
{
    try
    {
        using namespace ghost;
        CombatState dodge;
        dodge.flags = Casting;
        dodge.ability = 7;
        check(dash_active(dodge), "existing AHG3 Dodge state triggers the trail");
        CombatState sprint;
        sprint.flags = Sprinting;
        check(!dash_active(sprint), "ordinary sprinting is not a dodge");
        for (int fps : {20, 30, 60, 120})
        {
            DashTrail trail;
            Vec3 position{};
            int captures = 0;
            for (int frame = 0; frame <= fps; ++frame)
            {
                const double now = 10 + frame / double(fps);
                const bool active = frame >= fps / 5 && frame < fps / 2;
                const auto state = active ? dodge : sprint;
                position.x += (active ? 1300.0f : 600.0f) / fps;
                if (const auto slot = trail.update(position, state, now))
                {
                    ++captures;
                    check(active && *slot < DashTrail::capacity,
                          "only dodge captures bounded slots");
                    const auto snapshot = trail.snapshots[*slot];
                    check(std::abs(trail.opacity(*slot, now) - .46f) < .001f,
                          "fresh snapshots are translucent");
                    check(trail.opacity(*slot, now + .16) < .2f &&
                              trail.opacity(*slot, now + .33) == 0,
                          "copies fade monotonically and expire");
                    check(snapshot.position.x == position.x, "capture freezes its world position");
                }
                check(!trail.update(position, state, now),
                      "duplicate render ticks cannot capture again");
            }
            check(captures >= 3 && captures <= 6,
                  "short dodge emits a limited visible trail at all tick rates");
            for (std::size_t slot = 0; slot < DashTrail::capacity; ++slot)
                check(trail.opacity(slot, 11) == 0, "no remnants after the dodge has finished");
        }
        DashTrail stationary;
        stationary.update({}, {}, 10);
        for (int tick = 1; tick < 60; ++tick)
            check(!stationary.update({}, dodge, 10 + tick / 60.0),
                  "a blocked or stationary dodge cannot stack copies inside the player");

        DashTrail bounded;
        bounded.update({}, {}, 10);
        int captures = 0;
        for (int tick = 1; tick <= 180; ++tick)
            captures +=
                bounded.update({float(tick * 25), 0, 0}, dodge, 10 + tick / 60.0).has_value();
        check(captures >= 4 && captures <= 9, "a stuck network flag cannot emit forever");
        bounded.update({4500, 0, 0}, {}, 13.02);
        check(bounded.update({4550, 0, 0}, dodge, 13.09).has_value(),
              "a second dodge starts its own trail");
        bounded.update({10000, 0, 0}, dodge, 13.1);
        for (std::size_t slot = 0; slot < DashTrail::capacity; ++slot)
            check(bounded.opacity(slot, 13.1) == 0,
                  "teleports clear old copies without drawing a bridge");
        check(!bounded.update({10030, 0, 0}, dodge, 13.12),
              "a teleport does not restart a held dodge");
        bounded.update({}, {}, 9);
        for (std::size_t slot = 0; slot < DashTrail::capacity; ++slot)
            check(bounded.opacity(slot, 9) == 0, "clock rollback clears the effect");
        std::cout << "Dash-only afterimage timing, fading, bounded capacity and discontinuity "
                     "tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
