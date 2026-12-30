#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

// Small pieces of data that survive a restart, kept in the NVS flash partition.
// Keys can be up to 15 characters.
namespace storage {

bool save(const char *key, std::span<const uint8_t> data);
std::vector<uint8_t> load(const char *key);  // empty if there is nothing stored
void erase(const char *key);

// Whether `size` more bytes fit while leaving room for settings and Wi-Fi data.
bool has_room_for(size_t size);

}  // namespace storage
