#include "guest_process.h"
#include "memory.h"
#include <cassert>
#include <cstdint>
#include <vector>

static void put32(std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
    for (size_t i = 0; i < 4; ++i)
        bytes[offset + i] = static_cast<uint8_t>(value >> (i * 8U));
}

int main() {
    {
        std::vector<uint8_t> nro(0x48, 0);
        nro[0x10] = 'N'; nro[0x11] = 'R'; nro[0x12] = 'O'; nro[0x13] = '0';
        put32(nro, 0x18, static_cast<uint32_t>(nro.size()));
        put32(nro, 0x20, 0x40); put32(nro, 0x24, 4);
        put32(nro, 0x28, 0x48); put32(nro, 0x2c, 0);
        put32(nro, 0x30, 0x48); put32(nro, 0x34, 0);
        put32(nro, 0x38, 0);
        put32(nro, 0x40, 0xD503201FU); // NOP
        Memory memory(2U * 1024U * 1024U);
        GuestProcess process;
        GuestProcessConfig config;
        config.imageBase = 0x10000;
        config.stackSize = 0x10000;
        assert(process.loadNro(nro, memory, config));
        assert(process.isLoaded());
        assert(process.info().format == GuestExecutableFormat::Nro);
        assert(process.mainThread().getPc() == 0x10040);
        assert(process.mainThread().getSp() == process.info().stackTop);
        assert(memory.read32(0x10040) == 0xD503201FU);
        assert(!process.loadNro(nro, memory, config));
    }

    {
        std::vector<uint8_t> nso(0x70, 0);
        put32(nso, 0x00, 0x304F534EU); // NSO0
        put32(nso, 0x10, 0x6C); put32(nso, 0x14, 0); put32(nso, 0x18, 4);
        put32(nso, 0x20, 0x70); put32(nso, 0x24, 4); put32(nso, 0x28, 0);
        put32(nso, 0x30, 0x70); put32(nso, 0x34, 4); put32(nso, 0x38, 0);
        put32(nso, 0x60, 4);
        put32(nso, 0x6C, 0xD503201FU);
        Memory memory(2U * 1024U * 1024U);
        GuestProcess process;
        GuestProcessConfig config;
        config.imageBase = 0x20000;
        config.stackSize = 0x10000;
        assert(process.loadNso(nso, memory, config));
        assert(process.info().format == GuestExecutableFormat::Nso);
        assert(process.mainThread().getPc() == 0x20000);
        assert(memory.read32(0x20000) == 0xD503201FU);
    }
    {
        std::vector<uint8_t> nro(0x48, 0);
        nro[0x10] = 'N'; nro[0x11] = 'R'; nro[0x12] = 'O'; nro[0x13] = '0';
        put32(nro, 0x18, static_cast<uint32_t>(nro.size()));
        put32(nro, 0x20, 0x40); put32(nro, 0x24, 4);
        put32(nro, 0x28, 0x48); put32(nro, 0x2c, 0);
        put32(nro, 0x30, 0x48); put32(nro, 0x34, 0);
        put32(nro, 0x38, 0);
        put32(nro, 0x40, 0xD503201FU);
        Memory memory(2U * 1024U * 1024U);
        const uint64_t stackBase = memory.size() - 0x10000U;
        assert(memory.mapRegion(stackBase, 0x10000U, "reserved"));
        const size_t before = memory.regions().size();
        GuestProcess process;
        GuestProcessConfig config;
        config.imageBase = 0x30000;
        config.stackSize = 0x10000;
        assert(!process.loadNro(nro, memory, config));
        assert(!process.isLoaded());
        assert(memory.regions().size() == before);
        assert(memory.isRegionAvailable(config.imageBase, 0x44));
        assert(memory.read32(config.imageBase + 0x40) == 0U);
    }
    return 0;
}
