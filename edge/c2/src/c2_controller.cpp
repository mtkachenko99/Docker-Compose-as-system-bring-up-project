#include "c2_controller.hpp"
#include "fc_link.hpp"     // MAVSDK обгортка, API описано у fc_link.hpp
#include "udp_socket.hpp"  // UDP прийом, API описано у udp_socket.hpp

#include <nlohmann/json.hpp>  // Розбiр JSON з точками маршруту вiд auto_stub

#include <array>
#include <fstream>
#include <iostream>
#include <string>

static constexpr uint16_t STUB_PORT = 14560;

// Людиночитабельна назва стану для логiв [C2] state: PREV -> NEW.
static const char* to_string(C2State s) noexcept {
    switch (s) {
        case C2State::DISARMED:     return "DISARMED";
        case C2State::ARMED_HOLD:   return "ARMED_HOLD";
        case C2State::ARMED_GUIDED: return "ARMED_GUIDED";
        case C2State::ARMED_MANUAL: return "ARMED_MANUAL";
    }
    return "UNKNOWN";
}

struct C2Controller::Impl {
    C2State  state = C2State::DISARMED;
    FcLink   fc;               // блокується у конструкторi до першого HEARTBEAT
    UdpSocket stub;            // слухає точки маршруту вiд auto_stub
    std::ofstream log;         // /var/log/c2/c2.log -> edge/logs/c2.log на хостi
    bool     healthy = false;  // /tmp/c2_healthy вже створено

    explicit Impl(uint16_t fc_port)
        : fc(fc_port)
        , stub(STUB_PORT)
        , log("/var/log/c2/c2.log", std::ios::app) {}

    // Дублювати рядок логу у stdout (docker logs) та у файл (edge/logs/c2.log).
    void write(const std::string& line) {
        std::cout << line << std::endl;
        if (log.is_open())
            log << line << std::endl;
    }

    // Логувати реальну змiну стану i оновити state; без змiни — нiчого не робити.
    void transition(C2State next) {
        if (next == state)
            return;
        write(std::string("[C2] state: ") + to_string(state) + " -> " + to_string(next));
        state = next;
    }
};

C2Controller::C2Controller(uint16_t fc_port)
    : impl_(std::make_unique<Impl>(fc_port))
{}

C2Controller::~C2Controller() = default;

void C2Controller::tick() {
    Impl& s = *impl_;

    // 1. Healthcheck: пiсля першого HEARTBEAT створити маркер для Docker HEALTHCHECK.
    if (!s.healthy && s.fc.is_connected()) {
        std::ofstream("/tmp/c2_healthy").close();
        s.healthy = true;
    }

    // 2. Оновити стан з телеметрiї FC: disarmed має прiоритет над режимом руху.
    C2State target = s.state;
    if (!s.fc.is_armed()) {
        target = C2State::DISARMED;
    } else {
        switch (s.fc.flight_mode()) {
            case FcLink::FlightMode::Guided: target = C2State::ARMED_GUIDED; break;
            case FcLink::FlightMode::Hold:   target = C2State::ARMED_HOLD;   break;
            case FcLink::FlightMode::Manual: target = C2State::ARMED_MANUAL; break;
            case FcLink::FlightMode::Unknown: break;  // тимчасовий стан: тримати поточний
        }
    }

    const C2State prev = s.state;
    s.transition(target);

    // ARMED_HOLD: один раз на вхiд у стан надiслати fc.hold().
    if (s.state == C2State::ARMED_HOLD && prev != C2State::ARMED_HOLD)
        s.fc.hold();

    // 3. Розiбрати всi точки маршруту вiд auto_stub за цей tick.
    std::array<char, 512> buf;
    for (ssize_t n; (n = s.stub.recv(buf.data(), buf.size())) > 0;) {
        nlohmann::json j;
        try {
            j = nlohmann::json::parse(buf.data(), buf.data() + n);
        } catch (const nlohmann::json::exception& e) {
            s.write(std::string("[C2] error: bad waypoint json: ") + e.what());
            continue;
        }

        // Передавати тiльки у ARMED_GUIDED; iнакше блокувати.
        if (s.state == C2State::ARMED_GUIDED) {
            const double north = j.value("north_m", 0.0);
            const double east  = j.value("east_m", 0.0);
            s.fc.go_to_ned(static_cast<float>(north), static_cast<float>(east));
            s.write("[C2] fwd: north=" + std::to_string(north) + " east=" + std::to_string(east));
        } else {
            s.write(std::string("[C2] blocked: waypoint in ") + to_string(s.state));
        }
    }
}

C2State C2Controller::current_state() const {
    return impl_->state;
}
