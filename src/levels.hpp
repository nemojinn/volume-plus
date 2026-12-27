// The rules, without the game: which level counts, how the wheel's three
// steps map to it, and the settings file. tests/rules.cpp checks them.
#pragma once

#include <array>
#include <cstdint>
#include <cstdio>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace volume_plus {

// A level is a number on the game's own Media slider, 0 to 10.
constexpr int kMost = 10;

// The steps of our button: very low, low, medium, high and max, as levels and,
// for a radio that stands somewhere, as volumes of that radio.
constexpr int kSteps = 5;
constexpr std::array<int, kSteps> kStepLevel{1, 3, 5, 8, 10};
constexpr std::array<float, kSteps> kStepVolume{0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
constexpr std::array<std::string_view, kSteps> kStepName{"Very low", "Low", "Medium", "High", "Max"};

// The wheel itself knows three volumes. That's what its script gets to hear,
// and what a car's own radio is set to.
constexpr int kTiers = 3;
constexpr std::array<float, kTiers> kTierVolume{0.25f, 0.75f, 1.0f};
constexpr std::array<int, kTiers> kTierLevel{3, 8, 10};

constexpr int tier_of_volume(float volume)
{
    return volume < 0.5f ? 0 : volume < 0.875f ? 1 : 2;
}

constexpr int tier_of_level(int level)
{
    return level <= 3 ? 0 : level < kMost ? 1 : 2;
}

// The step a level is called by: the last one it reaches.
constexpr int step_of_level(int level)
{
    int step = 0;
    while (step + 1 < kSteps && level >= kStepLevel[static_cast<size_t>(step + 1)])
        ++step;
    return step;
}

constexpr int step_of_volume(float volume)
{
    int step = 0;
    while (step + 1 < kSteps && volume > (kStepVolume[static_cast<size_t>(step)] + kStepVolume[static_cast<size_t>(step + 1)]) / 2)
        ++step;
    return step;
}

// The button goes up, and from max back to very low.
constexpr int next_step(int step)
{
    return (step + 1) % kSteps;
}

// The keys go to the next step in either direction and stop at the ends.
constexpr int move_level(int level, int steps)
{
    for (; steps > 0; --steps)
        for (const int l : kStepLevel)
            if (l > level) {
                level = l;
                break;
            }
    for (; steps < 0; ++steps)
        for (int i = kSteps - 1; i >= 0; --i)
            if (kStepLevel[static_cast<size_t>(i)] < level) {
                level = kStepLevel[static_cast<size_t>(i)];
                break;
            }
    return level;
}

constexpr int clamp_level(int level)
{
    return level < 0 ? 0 : level > kMost ? kMost : level;
}

constexpr uint32_t joaat(std::string_view name)
{
    uint32_t h = 0;
    for (const char c : name) {
        h += static_cast<uint8_t>(c);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

// The station behind the wheel's On Demand tab. Podcasts play on no other.
constexpr uint32_t kOnDemand = joaat("radio_media_player");
// The stations that play talk shows and no music: WKTT Talk Radio and The Wipe.
constexpr uint32_t kTalkStations[] = {joaat("radio_wktt"), joaat("radio_the_wipe")};

enum class Kind { Music, Podcast, Talk };

constexpr Kind kind_of(uint32_t station)
{
    for (const uint32_t talk : kTalkStations)
        if (station == talk)
            return Kind::Talk;
    return station == kOnDemand ? Kind::Podcast : Kind::Music;
}

struct Entity {
    uint64_t low = 0;
    uint64_t high = 0;
    bool operator==(const Entity&) const = default;
};

// Every car keeps its own level, as long as the game doesn't change its volume.
class Cars {
public:
    int level(const Entity& car, int game_tier)
    {
        for (Car& c : cars_) {
            if (c.car == car) {
                if (c.game_tier != game_tier) {
                    c.game_tier = game_tier;
                    c.level = kTierLevel[static_cast<size_t>(game_tier)];
                }
                return c.level;
            }
        }
        if (cars_.size() >= kKept)
            cars_.erase(cars_.begin());
        cars_.push_back({car, game_tier, kTierLevel[static_cast<size_t>(game_tier)]});
        return cars_.back().level;
    }

    void set(const Entity& car, int game_tier, int level)
    {
        (void)this->level(car, game_tier);
        for (Car& c : cars_)
            if (c.car == car)
                c.level = clamp_level(level);
    }

private:
    struct Car {
        Entity car;
        int game_tier;
        int level;
    };
    static constexpr size_t kKept = 64;
    std::vector<Car> cars_;
};

// Puts our level in the place of the player's Media setting while they listen,
// and theirs back afterwards.
class Media {
public:
    // What the game's setting should be now. level < 0: nobody is listening.
    int32_t turn(int32_t live, int level)
    {
        if (level < 0) {
            const bool ours = swapped_ && live == written_;
            swapped_ = false;
            return ours ? theirs_ : live;
        }
        // Not what we wrote: they changed the setting in the meantime.
        if (!swapped_ || live != written_)
            theirs_ = live;
        swapped_ = true;
        written_ = level;
        return written_;
    }

private:
    bool swapped_ = false;
    int32_t theirs_ = 0;
    int32_t written_ = 0;
};

// The levels that the settings file remembers.
struct Levels {
    int podcast = 10;
    int talk = 10;
    int headphones = 8;
    bool operator==(const Levels&) const = default;
};

inline constexpr struct {
    std::string_view name;
    int Levels::*level;
} kLevels[] = {{"podcast", &Levels::podcast}, {"talk_shows", &Levels::talk}, {"headphones", &Levels::headphones}};

struct Settings {
    Levels levels;
    uint32_t louder = 0x21;  // Page Up
    uint32_t quieter = 0x22; // Page Down
    bool show_level = true;
    bool operator==(const Settings&) const = default;
};

inline constexpr std::string_view kDefaultFile =
    "; Volume Plus: a volume for podcasts, one for talk shows and one for the radio.\n"
    "; Lines that start with ; are notes. Changes count from the next start of the game.\n"
    "\n"
    "; Levels go from 0 (silent) to 10, like the Media slider in the game's settings.\n"
    "; In the game: very low is 1, low 3, medium 5, high 8 and max 10.\n"
    "; The mod updates these when you change the volume in the game.\n"
    "; talk_shows is for WKTT Talk Radio and The Wipe, headphones for all other stations\n"
    "; on foot. In a car those start at the car's own volume.\n"
    "podcast = 10\n"
    "talk_shows = 10\n"
    "headphones = 8\n"
    "\n"
    "; Keys for one step louder and one step quieter. They change what you're listening to:\n"
    "; the podcast, the talk show or the music. A letter, a digit, F1 to F24, Num0 to Num9, NumPlus,\n"
    "; NumMinus, PageUp, PageDown, Home, End, Insert, Delete, a Windows key code such as\n"
    "; 0x21, or none.\n"
    "louder_key = PageUp\n"
    "quieter_key = PageDown\n"
    "\n"
    "; Show the game's message with the level when you use the keys: yes or no.\n"
    "show_level = yes\n";

inline std::string lower(std::string_view s)
{
    std::string out(s);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c + 32);
    return out;
}

inline std::string_view trim(std::string_view s)
{
    const auto from = s.find_first_not_of(" \t\r\n");
    return from == s.npos ? std::string_view{} : s.substr(from, s.find_last_not_of(" \t\r\n") - from + 1);
}

// Digits only, so "8x" and "" are mistakes.
inline bool number(std::string_view s, int base, int most, int& out)
{
    int n = 0;
    if (s.empty())
        return false;
    for (const char c : s) {
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 99;
        if (d >= base || (n = n * base + d) > most)
            return false;
    }
    out = n;
    return true;
}

inline bool key_code(std::string_view name, uint32_t& out)
{
    struct Named {
        std::string_view name;
        uint32_t code;
    };
    static constexpr Named names[] = {{"none", 0},      {"pageup", 0x21}, {"pagedown", 0x22}, {"end", 0x23},
                                      {"home", 0x24},   {"insert", 0x2D}, {"delete", 0x2E},   {"numplus", 0x6B},
                                      {"numminus", 0x6D}};
    for (const Named& n : names) {
        if (n.name == name) {
            out = n.code;
            return true;
        }
    }
    int n = 0;
    if (name.size() == 1 && ((name[0] >= 'a' && name[0] <= 'z') || (name[0] >= '0' && name[0] <= '9')))
        out = static_cast<uint32_t>(name[0] >= 'a' ? name[0] - 32 : name[0]);
    else if (name.starts_with("0x") && number(name.substr(2), 16, 254, n) && n > 0)
        out = static_cast<uint32_t>(n);
    else if (name.starts_with("num") && number(name.substr(3), 10, 9, n))
        out = 0x60u + static_cast<uint32_t>(n);
    else if (name.starts_with("f") && number(name.substr(1), 10, 24, n) && n > 0)
        out = 0x6Fu + static_cast<uint32_t>(n);
    else
        return false;
    return true;
}

// Calls line(number, key, value) for every setting, with "" for a line that isn't one.
template <typename F>
void each_line(std::string_view file, F&& line)
{
    if (file.starts_with("\xEF\xBB\xBF"))
        file.remove_prefix(3);
    for (int n = 1; !file.empty(); ++n) {
        const auto end = file.find('\n');
        const std::string_view whole = file.substr(0, end);
        file.remove_prefix(end == file.npos ? file.size() : end + 1);
        const std::string_view text = trim(whole);
        const auto equals = text.find('=');
        const bool setting = !text.empty() && text[0] != ';' && text[0] != '#' && text[0] != '[';
        line(n, whole, setting, setting && equals != text.npos ? lower(trim(text.substr(0, equals))) : std::string{},
             setting && equals != text.npos ? lower(trim(text.substr(equals + 1))) : std::string{});
    }
}

// A line it can't make sense of keeps the default and ends up in wrong.
inline Settings read_settings(std::string_view file, std::vector<std::string>& wrong)
{
    Settings s;
    each_line(file, [&](int n, std::string_view, bool setting, const std::string& key, const std::string& value) {
        if (!setting)
            return;
        const auto complain = [&](std::string_view what) {
            wrong.push_back("line " + std::to_string(n) + ": " + std::string(what));
        };
        for (const auto& l : kLevels) {
            if (key == l.name) {
                if (!number(value, 10, kMost, s.levels.*l.level))
                    complain(key + " goes from 0 to 10");
                return;
            }
        }
        if (key == "louder_key" || key == "quieter_key") {
            if (!key_code(value, key == "louder_key" ? s.louder : s.quieter))
                complain("there is no key called " + value);
        } else if (key == "show_level") {
            if (value == "yes" || value == "no")
                s.show_level = value == "yes";
            else
                complain("show_level is yes or no");
        } else {
            complain(key.empty() ? "expected name = value" : "there is no setting called " + key);
        }
    });
    return s;
}

// The same file with the levels brought up to date and nothing else touched.
inline std::string write_levels(std::string_view file, const Levels& levels)
{
    std::string out;
    bool done[std::size(kLevels)] = {};
    const auto put = [&](size_t which, std::string_view end) {
        out += std::string(kLevels[which].name) + " = " + std::to_string(levels.*kLevels[which].level);
        out += end;
        done[which] = true;
    };
    each_line(file, [&](int, std::string_view whole, bool, const std::string& key, const std::string&) {
        for (size_t which = 0; which < std::size(kLevels); ++which) {
            if (key == kLevels[which].name) {
                put(which, whole.ends_with('\r') ? "\r\n" : "\n");
                return;
            }
        }
        out += whole;
        out += '\n';
    });
    for (size_t which = 0; which < std::size(kLevels); ++which)
        if (!done[which])
            put(which, "\n");
    return out;
}

} // namespace volume_plus
