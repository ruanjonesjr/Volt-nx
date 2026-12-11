#include "scheduler.h"
#include <cassert>
#include <cstdint>

int main() {
    HleScheduler scheduler;
    CpuContext first;
    first.reset(0x1000U, 0x8000U);
    first.setX(0, 0x1111U);
    CpuContext second;
    second.reset(0x2000U, 0x9000U);
    second.setX(0, 0x2222U);

    const uint32_t a = scheduler.spawnThread("first", first, 10);
    const uint32_t b = scheduler.spawnThread("second", second, 10);
    assert(a != 0U && b != 0U);
    assert(scheduler.startThread(a));
    assert(scheduler.startThread(b));

    scheduler.tick();
    assert(scheduler.activeThreadId() == b);
    CpuContext* active = scheduler.activeContext();
    assert(active != nullptr && active->getPc() == 0x2000U);
    active->setX(1, 0xBBBBU);

    scheduler.tick();
    assert(scheduler.activeThreadId() == a);
    active = scheduler.activeContext();
    assert(active != nullptr && active->getPc() == 0x1000U);
    assert(active->getX(0) == 0x1111U);
    active->setX(1, 0xAAAAU);

    scheduler.tick();
    assert(scheduler.activeThreadId() == b);
    active = scheduler.activeContext();
    assert(active != nullptr && active->getX(1) == 0xBBBBU);

    assert(scheduler.terminateThread(b));
    scheduler.tick();
    assert(scheduler.activeThreadId() == a);
    active = scheduler.activeContext();
    assert(active != nullptr && active->getX(1) == 0xAAAAU);
    return 0;
}
