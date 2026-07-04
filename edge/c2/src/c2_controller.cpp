#include "c2_controller.hpp"

#include "fc_link.hpp"     // MAVSDK обгортка, API описано у fc_link.hpp
#include "udp_socket.hpp"  // UDP прийом, API описано у udp_socket.hpp

#include "edge/c2_policy.hpp"  // спiльна безпекова полiтика (edge_core)
#include "edge/clock.hpp"

#include <nlohmann/json.hpp>  // Розбiр JSON з точками маршруту вiд auto_stub

#include <array>
#include <fstream>
#include <iostream>
#include <string>

static constexpr uint16_t STUB_PORT = 14560;

// Нормалiзувати режим руху FcLink у контракт edge::FlightMode.
static edge::FlightMode to_edge_mode(FcLink::FlightMode m) noexcept {
    switch (m) {
        case FcLink::FlightMode::Guided:  return edge::FlightMode::Guided;
        case FcLink::FlightMode::Hold:    return edge::FlightMode::Hold;
        case FcLink::FlightMode::Manual:  return edge::FlightMode::Manual;
        case FcLink::FlightMode::Unknown: return edge::FlightMode::Unknown;
    }
    return edge::FlightMode::Unknown;
}

struct C2Controller::Impl {
    edge::C2Policy  policy;
    edge::SteadyClock clock;
    edge::C2State   state = edge::C2State::Disarmed;
    FcLink          fc;               // блокується у конструкторi до першого HEARTBEAT
    UdpSocket       stub;             // слухає точки маршруту вiд auto_stub
    std::ofstream   log;              // /var/log/c2/c2.log -> edge/logs/c2.log на хостi
    bool            healthy = false;  // /tmp/c2_healthy вже створено
    std::uint64_t   seq = 0;          // послiдовнiсть команд для трасування

    Impl(uint16_t fc_port, std::int64_t ttl_ms)
        : policy(ttl_ms)
        , fc(fc_port)
        , stub(STUB_PORT)
        , log("/var/log/c2/c2.log", std::ios::app) {}

    // Дублювати рядок логу у stdout (docker logs) та у файл (edge/logs/c2.log).
    void write(const std::string& line) {
        std::cout << line << std::endl;
        if (log.is_open())
            log << line << std::endl;
    }

    // Логувати реальну змiну стану i оновити state; без змiни — нiчого не робити.
    void transition(edge::C2State next) {
        if (next == state)
            return;
        write("[C2] state: " + edge::to_string(state) + " -> " + edge::to_string(next));
        state = next;
    }

    // Зiбрати знiмок телеметрiї FC у контракт edge::FcState.
    edge::FcState snapshot() const {
        return edge::FcState{fc.is_connected(), fc.is_armed(), to_edge_mode(fc.flight_mode())};
    }
};

C2Controller::C2Controller(uint16_t fc_port, std::int64_t command_ttl_ms)
    : impl_(std::make_unique<Impl>(fc_port, command_ttl_ms))
{}

C2Controller::~C2Controller() = default;

void C2Controller::tick() {
    Impl& s = *impl_;
    const edge::FcState fc = s.snapshot();

    // 1. Healthcheck: пiсля першого HEARTBEAT створити маркер для Docker HEALTHCHECK.
    if (!s.healthy && fc.connected) {
        std::ofstream("/tmp/c2_healthy").close();
        s.healthy = true;
    }

    // 2. Оновити стан з телеметрiї FC через спiльну класифiкацiю полiтики.
    const edge::C2State prev = s.state;
    s.transition(edge::C2Policy::classify(fc));

    // ARMED_HOLD: один раз на вхiд у стан надiслати fc.hold().
    if (s.state == edge::C2State::ArmedHold && prev != edge::C2State::ArmedHold)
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

        // Побудувати нормалiзовану команду й делегувати рiшення полiтицi.
        edge::Command cmd;
        cmd.type = edge::CommandType::Move;
        cmd.source = edge::CommandSource::Planner;
        cmd.seq = ++s.seq;
        cmd.monotonic_ms = s.clock.mono_ms();
        cmd.timestamp_ms = s.clock.wall_ms();
        cmd.north_m = j.value("north_m", 0.0);
        cmd.east_m  = j.value("east_m", 0.0);

        const auto d = s.policy.decide(fc, cmd, s.clock.mono_ms());
        if (d.decision == edge::Decision::Forward) {
            s.fc.go_to_ned(static_cast<float>(cmd.north_m), static_cast<float>(cmd.east_m));
            s.write("[C2] fwd: north=" + std::to_string(cmd.north_m)
                    + " east=" + std::to_string(cmd.east_m) + " (" + d.reason + ")");
        } else {
            s.write("[C2] " + edge::to_string(d.decision) + ": " + d.reason);
        }
    }
}

edge::C2State C2Controller::current_state() const {
    return impl_->state;
}
