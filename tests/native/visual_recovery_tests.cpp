#include "ghost/core/interpolation.hpp"
#include "ghost/core/retry_backoff.hpp"
#include <iostream>
#include <stdexcept>

void check(bool result, const char* message)
{
    if (!result)
        throw std::runtime_error(message);
}

int main()
{
    try
    {
        ghost::RetryBackoff retry, other_peer;
        check(retry.ready(100), "first render is immediate");
        double now = 100;
        for (double delay : {0.5, 1.0, 2.0, 4.0, 8.0, 8.0, 8.0})
        {
            retry.failed(now);
            check(!retry.ready(now) && !retry.ready(now + delay - 0.001),
                  "persistent failures cannot respawn every frame");
            check(retry.ready(now + delay), "failed visuals always get another attempt");
            check(other_peer.ready(now), "one visual failure cannot block another peer");
            now += delay;
        }

        retry.failed(now);
        retry.reset();
        check(retry.ready(now), "manual toggle or new session clears the cooldown");
        retry.failed(now);
        check(retry.ready(now + 0.5), "recovery resets the failure backoff");

        // A connected peer keeps sending fresh positions during visual recovery.
        // Recovery must use the current sample, and teleport must remain available.
        ghost::Track track;
        ghost::State state;
        state.id = "peer";
        state.session = "session";
        state.world = "/Game/Test";
        state.seq = 1;
        track.push(state, 10);
        retry.reset();
        retry.failed(10);
        for (int step = 1; step <= 10; ++step)
        {
            const double received = 10 + step * 0.05;
            ++state.seq;
            state.position.x = static_cast<float>(step * 10);
            track.push(state, received);
            check(track.latest(received)->position.x == state.position.x,
                  "teleport coordinates stay fresh during recovery");
        }
        check(retry.ready(10.5) && track.evaluate(10.5)->position.x >= 70,
              "visual resumes automatically from recent samples without reconnecting");
        std::cout << "Visual recovery cooldown and live peer tracking tests passed\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
