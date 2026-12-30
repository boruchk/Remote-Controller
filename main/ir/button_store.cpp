#include "button_store.hpp"

#include <algorithm>
#include <cstring>
#include <numeric>

#include "storage.hpp"

namespace {

constexpr int kMaxButtons = 24;
constexpr size_t kMaxNameSize = 96;  // 24 characters of up to 4 bytes
constexpr size_t kMaxWaiting = 8;

// Longer signals come from holding the button down, which repeats the message.
constexpr size_t kMaxTimings = 600;
constexpr int64_t kMaxDurationUs = 1000 * 1000;

std::string storage_key(int id)
{
    return "button" + std::to_string(id);
}

// Stored as the length of the name, the name, and the timings.
std::vector<uint8_t> pack(const std::string &name, std::span<const uint16_t> timings)
{
    std::vector<uint8_t> data(1 + name.size() + timings.size_bytes());
    data[0] = name.size();
    memcpy(&data[1], name.data(), name.size());
    memcpy(&data[1 + name.size()], timings.data(), timings.size_bytes());
    return data;
}

std::string unpack_name(const std::vector<uint8_t> &data)
{
    if (data.empty() || data.size() < 1u + data[0]) {
        return "";
    }
    return {data.begin() + 1, data.begin() + 1 + data[0]};
}

std::vector<uint16_t> unpack_timings(const std::vector<uint8_t> &data)
{
    if (data.empty() || data.size() < 1u + data[0]) {
        return {};
    }
    const size_t offset = 1 + data[0];
    std::vector<uint16_t> timings((data.size() - offset) / sizeof(uint16_t));
    memcpy(timings.data(), data.data() + offset, timings.size() * sizeof(uint16_t));
    return timings;
}

}  // namespace

void ButtonStore::load()
{
    const std::lock_guard lock(mutex_);
    for (int id = 0; id < kMaxButtons; id++) {
        const auto name = unpack_name(storage::load(storage_key(id).c_str()));
        if (!name.empty()) {
            current_.buttons.push_back({id, name});
        }
    }
}

ButtonStore::Snapshot ButtonStore::snapshot() const
{
    const std::lock_guard lock(mutex_);
    return current_;
}

ButtonStore::SaveResult ButtonStore::save(const std::string &name, std::span<const uint16_t> timings)
{
    if (name.empty() || name.size() > kMaxNameSize) {
        return SaveResult::BadName;
    }
    if (timings.size() > kMaxTimings ||
        std::accumulate(timings.begin(), timings.end(), int64_t{0}) > kMaxDurationUs) {
        return SaveResult::SignalTooLong;
    }

    const std::lock_guard lock(mutex_);
    int id = 0;
    while (exists(id)) {
        id++;
    }
    const auto data = pack(name, timings);
    if (id >= kMaxButtons || !storage::has_room_for(data.size()) ||
        !storage::save(storage_key(id).c_str(), data)) {
        return SaveResult::Full;
    }
    const auto position = std::find_if(current_.buttons.begin(), current_.buttons.end(),
                                       [id](const Button &button) { return button.id > id; });
    current_.buttons.insert(position, {id, name});
    return SaveResult::Saved;
}

bool ButtonStore::remove(int id)
{
    const std::lock_guard lock(mutex_);
    if (!exists(id)) {
        return false;
    }
    storage::erase(storage_key(id).c_str());
    std::erase_if(current_.buttons, [id](const Button &button) { return button.id == id; });
    std::erase(pressed_, id);
    return true;
}

bool ButtonStore::press(int id)
{
    const std::lock_guard lock(mutex_);
    if (!exists(id) || pressed_.size() >= kMaxWaiting) {
        return false;
    }
    pressed_.push_back(id);
    current_.check = SignalCheck::None;
    return true;
}

std::optional<std::vector<uint16_t>> ButtonStore::take_pressed()
{
    const std::lock_guard lock(mutex_);
    if (pressed_.empty()) {
        return std::nullopt;
    }
    const int id = pressed_.front();
    pressed_.pop_front();
    return unpack_timings(storage::load(storage_key(id).c_str()));
}

void ButtonStore::set_check(SignalCheck check)
{
    const std::lock_guard lock(mutex_);
    current_.check = check;
}

bool ButtonStore::exists(int id) const
{
    return std::any_of(current_.buttons.begin(), current_.buttons.end(),
                       [id](const Button &button) { return button.id == id; });
}
