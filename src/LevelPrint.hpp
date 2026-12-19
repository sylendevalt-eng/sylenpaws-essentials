#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// Tells if a level changed, from its saved text. Nothing in here touches the game, so tests/ can run it.
//
// The text can't simply be compared. The game sorts all objects by their ID whenever it writes it, and
// objects that share an ID can swap places every time. Two numbers it writes with every object also depend on
// that order. Neither means that anything was edited.
namespace sylen {
    class LevelPrint {
        std::string m_settings;
        std::vector<uint64_t> m_objects; // one number per object, sorted

        static uint64_t objectPrint(std::string_view text) {
            uint64_t hash = 0xcbf29ce484222325ull;
            while (!text.empty()) {
                auto middle = text.find(',');
                auto end = middle == text.npos ? text.npos : text.find(',', middle + 1);
                auto key = text.substr(0, middle), pair = text.substr(0, end);
                if (key != "155" && key != "156") {
                    for (char c : pair) hash = (hash ^ static_cast<unsigned char>(c)) * 0x100000001b3ull;
                    hash = (hash ^ ',') * 0x100000001b3ull;
                }
                if (end == text.npos) break;
                text.remove_prefix(end + 1);
            }
            return hash;
        }

    public:
        LevelPrint() = default;
        explicit LevelPrint(std::string_view text) {
            auto next = [&] {
                auto end = text.find(';');
                auto part = text.substr(0, end);
                text.remove_prefix(end == text.npos ? text.size() : end + 1);
                return part;
            };
            m_settings = next();
            m_objects.reserve(std::ranges::count(text, ';') + 1);
            while (!text.empty()) if (auto part = next(); !part.empty()) m_objects.push_back(objectPrint(part));
            std::ranges::sort(m_objects);
        }

        bool operator==(LevelPrint const&) const = default;
        bool empty() const { return m_settings.empty() && m_objects.empty(); }
        bool sameSettings(LevelPrint const& other) const { return m_settings == other.m_settings; }

        // How many objects are in here but not in the other one
        size_t notIn(LevelPrint const& other) const {
            size_t count = 0, at = 0;
            for (auto mine : m_objects) {
                while (at < other.m_objects.size() && other.m_objects[at] < mine) at++;
                if (at < other.m_objects.size() && other.m_objects[at] == mine) at++;
                else count++;
            }
            return count;
        }
    };
}
