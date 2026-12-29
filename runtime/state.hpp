#pragma once
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>

// Writes the state of the runtime into bytes, or reads it back. Each module
// lists its variables once, in a function that works in both directions.
class State {
public:
    State() = default;
    explicit State(std::vector<std::uint8_t> saved) : loading_(true), bytes_(std::move(saved)) {}

    bool loading() const { return loading_; }
    bool at_end() const { return at_ == bytes_.size(); } // when loading: whether nothing is left
    const std::vector<std::uint8_t>& bytes() const { return bytes_; }

    void block(void* data, std::size_t size) {
        auto* p = static_cast<std::uint8_t*>(data);
        if (!loading_) {
            bytes_.insert(bytes_.end(), p, p + size);
            return;
        }
        if (size > bytes_.size() - at_) throw std::runtime_error("The saved state is cut short");
        if (size) std::memcpy(p, &bytes_[at_], size);
        at_ += size;
    }

    template <class... T>
    void values(T&... each) {
        static_assert((std::is_trivially_copyable_v<T> && ...));
        (block(&each, sizeof each), ...);
    }

    std::uint32_t count(std::size_t current) {
        auto n = static_cast<std::uint32_t>(current);
        values(n);
        if (loading_ && n > bytes_.size() - at_) throw std::runtime_error("The saved state is damaged");
        return n;
    }

    void text(std::string& s) {
        s.resize(count(s.size()));
        block(s.data(), s.size());
    }

private:
    bool loading_ = false;
    std::vector<std::uint8_t> bytes_;
    std::size_t at_ = 0;
};
