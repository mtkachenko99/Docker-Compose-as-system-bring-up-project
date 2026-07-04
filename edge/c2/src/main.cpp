#include "c2_controller.hpp"
#include <nlohmann/json.hpp>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

int main() {
    nlohmann::json cfg;
    {
        std::ifstream f("/etc/c2/c2_config.json");
        if (!f.is_open()) {
            std::cerr << "[C2] error: cannot open /etc/c2/c2_config.json\n";
            return 1;
        }
        try {
            f >> cfg;
        } catch (const nlohmann::json::exception& e) {
            std::cerr << "[C2] error: invalid config: " << e.what() << "\n";
            return 1;
        }
    }

    const uint16_t fc_port = cfg.at("fc_port").get<uint16_t>();
    // TTL для вiдкидання застарiлих команд; за замовчуванням 2000 ms.
    const std::int64_t command_ttl_ms = cfg.value("command_ttl_ms", std::int64_t{2000});

    std::cout << "[C2] config: fc_port=" << fc_port
              << " command_ttl_ms=" << command_ttl_ms << "\n";

    C2Controller controller(fc_port, command_ttl_ms);

    constexpr auto tick_interval = std::chrono::milliseconds(100);
    while (true) {
        controller.tick();
        std::this_thread::sleep_for(tick_interval);
    }
}
