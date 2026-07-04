#pragma once
#include <cstdint>
#include <memory>

#include "edge/schema.hpp"  // edge::C2State та контракти платформи

// C2-сервiс для арбiтражу команд.
// Читає MAVLink-телеметрiю з fc_sim через MAVSDK та точки маршруту
// вiд auto_stub у JSON через UDP. Рiшення "передати/блокувати" делеговано
// у edge::C2Policy (edge_core), тому та сама полiтика покрита юніт-тестами.
class C2Controller {
public:
    explicit C2Controller(uint16_t fc_port, std::int64_t command_ttl_ms = 2000);
    ~C2Controller();

    // Обробити одну iтерацiю: передати або блокувати команди
    // залежно вiд поточного стану. Викликати з main loop приблизно на 10 Hz.
    void tick();

    // Read-only доступ до поточного стану C2.
    // Корисно для перевiрок, тестiв або майбутньої дiагностики.
    edge::C2State current_state() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
