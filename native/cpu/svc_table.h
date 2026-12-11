#pragma once
#include <cstddef>
#include <cstdint>

struct SvcDescriptor {
    uint16_t id;
    const char* name;
    bool implemented;
};

const SvcDescriptor* findSvcDescriptor(uint16_t svcId);
size_t getSvcDescriptorCount();
