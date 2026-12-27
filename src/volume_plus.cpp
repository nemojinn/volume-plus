// Volume Plus: a volume for podcasts and one for talk shows, next to the radio's.
//
// Podcasts and all radio stations go through the same slider of the game, Media.
// So the mod looks at what the player listens to, ten times a second, and puts
// the level for that in the slider's place; their own setting comes back when
// they stop. The Volume button on the radio wheel, and the idea of using the
// slider, come from VolumeTiers by realdegrees (MIT, see credit.txt).
//
// All addresses belong to build 1.0.2.1 and count from the start of the image.

#include "levels.hpp"

#include <vise.hpp>
#include <vise_game.hpp>
#include <vise_game_ui.hpp>
#include <vise_natives.hpp>

#include <input_pad.hpp>

#include <windows.h>
#include <intrin.h>

#include <atomic>
#include <cstring>
#include <mutex>

namespace {

using namespace volume_plus;

constexpr uint32_t kBuild = 0x6AF783D4u;

// Natives of the game that the wheel's script calls.
constexpr uint64_t kFieldChanged = 0x044CC950u;
constexpr uint64_t kArrayCleared = 0x044CC810u;
constexpr uint64_t kArrayAppended = 0x044CC770u;
constexpr uint64_t kTuneCallback = 0x04BF0D50u;
constexpr uint64_t kGetLoudness = 0x04BF4060u;
constexpr uint64_t kSetVolume = 0x04BF8A10u;
constexpr uint64_t kSetScreenAudio = 0x03C13210u;
constexpr uint64_t kCreateText = 0x037589B0u;
constexpr uint64_t kWearingHeadphones = 0x043DD7F0u;
// 0x1453a58c0 multiplies this by the master volume; every station's own update
// (0x1450e5900) asks it for number 1, and so does the one that plays podcasts.
constexpr uint64_t kMedia = 0x09F15E98u;

constexpr uint32_t kWheelScript = 0x5B5EEFFEu;
constexpr uint32_t kWheelModel = 0xAAE9639Cu;
// The wheel's block of data: which tab is open, the words next to X (which are the
// game's, we only watch them), and the button for Triangle.
constexpr uintptr_t kTab = 0x08u;
constexpr uintptr_t kPlayLabel = 0x78u;
constexpr uintptr_t kButtonShown = 0x80u;
constexpr uintptr_t kButtonEnabled = 0x81u;
constexpr uintptr_t kButtonText = 0x88u;
// The game's own words for low, medium and high. For the other two steps VISE
// lends us labels with our words.
constexpr uint32_t kGameLabel[kSteps] = {0u, 0xD1B837ABu, 0xBEC691C8u, 0xEC91ED5Eu, 0u};

constexpr double kPollSeconds = 0.1;
constexpr double kSaveSeconds = 3.0;
constexpr float kShowSeconds = 2.5f;
constexpr double kNotTwiceSeconds = 0.25;
constexpr double kReleasedSeconds = 0.2;
constexpr double kOpeningSeconds = 1.5;
constexpr double kStaysOpenSeconds = 0.5;
// The buttons as the game's scripts call them. Which of the names a button goes
// by depends on what is open, and asking for the others costs nothing.
constexpr uint32_t kHoldsWheel[] = {joaat("input_frontend_left"), joaat("input_script_pad_left"), joaat("input_game_menu_left")};
constexpr uint32_t kTriangle[] = {joaat("input_frontend_y"), joaat("input_script_rup"), joaat("input_context_y"), 0xD596CFB0u};
// What Triangle does when no wheel is open.
constexpr uint32_t kGetsInOrOut[] = {joaat("input_veh_exit"), joaat("input_enter")};

struct Frame {
    uint64_t* args;
    uint64_t* result;
    int32_t count;
};
using Handler = void(Frame*);
using YesNo = bool();

// Standing: a radio in the world. The game gives that one a Volume button itself.
enum class Wheel { Other, Car, Headphones, Standing };
enum class Source { None, Podcast, Talk, Headphones, Car };

// The game's thread and the wheel's script can both be in here.
std::mutex g_lock;

struct Mod {
    vise::Host host{nullptr};
    uintptr_t base = 0;
    uintptr_t size = 0;
    std::wstring file;
    Settings settings;

    vise_handle_t tick{}, key{}, screens{}, hooks[6]{};
    Handler* field_changed = nullptr;
    Handler* array_cleared = nullptr;
    Handler* array_appended = nullptr;
    Handler* tune_callback = nullptr;
    Handler* get_loudness = nullptr;
    Handler* set_volume = nullptr;
    Handler* set_screen_audio = nullptr;

    // Behind g_lock.
    Levels levels;
    Cars cars;
    Entity ped, car, standing;
    bool wearing = false;
    Kind ped_kind = Kind::Music;
    Kind car_kind = Kind::Music;
    int car_tier = 0;
    bool car_on = false;
    bool dirty = false;
    double since_change = 0.0;

    // Only the wheel's script.
    std::atomic<int> tls_slot{-1};
    std::atomic<uintptr_t> block{0};
    std::atomic<int> tabs{0};
    std::atomic<Wheel> wheel{Wheel::Other};
    // The On Demand tab, where the button is ours alone.
    bool wheel_open = false;
    bool demand_due = false;
    bool demand_shown = false;
    // The Radio tab of a wheel that has just opened still has to get its button.
    bool radio_due = false;
    bool step_shown = false;
    double since_open = 0.0;
    double left_up = 0.0;
    double since_press = 1.0;
    bool pressed_on_pad = false;
    // Left was down as the wheel opened, so letting go of it closes the wheel.
    bool left_holds = false;
    bool triangle_down = false;
    bool pad_seen = false;
    // The wheel whose button shows because of us.
    uintptr_t shown_by_us = 0;
    int wheel_lines = 0;
    // Labels with our words, or 0 as long as VISE has none for us.
    uint32_t step_label[kSteps] = {kGameLabel[0], kGameLabel[1], kGameLabel[2], kGameLabel[3], kGameLabel[4]};
    double since_labels = 0.0;
    vise_gameui_api_v1 ui{};
    uint32_t notice = 0;

    // Only the tick.
    double since_poll = kPollSeconds;
    Source source = Source::None;
    Media media;
    int logged_source = -1;

    std::atomic<int> steps{0};
};
Mod g;

void say(vise_log_level_t level, const std::string& text)
{
    g.host.log(level, "Volume Plus: " + text);
}

template <typename T>
bool peek(uintptr_t at, T& out)
{
    SIZE_T got = 0;
    return at >= 0x10000u && ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(at), &out, sizeof(out), &got) &&
           got == sizeof(out);
}

template <typename T>
bool poke(uintptr_t at, T value)
{
    SIZE_T put = 0;
    return at >= 0x10000u && WriteProcessMemory(GetCurrentProcess(), reinterpret_cast<void*>(at), &value, sizeof(value), &put) &&
           put == sizeof(value);
}

// ---- Who is calling -------------------------------------------------------

uintptr_t script_in_slot(uintptr_t slots, int slot)
{
    uintptr_t block = 0, thread = 0, table = 0;
    if (!peek(slots + static_cast<uintptr_t>(slot) * sizeof(uintptr_t), block) || !peek(block + 0x1478u, thread) ||
        !peek(thread, table) || table < g.base || table >= g.base + g.size)
        return 0u;
    return thread;
}

// Name hash of the script that this thread is running.
uint32_t running_script()
{
    const auto slots = static_cast<uintptr_t>(__readgsqword(0x58u));
    const int known = g.tls_slot.load(std::memory_order_relaxed);
    uintptr_t thread = known >= 0 ? script_in_slot(slots, known) : 0u;
    for (int i = 0; thread == 0u && i < 128; ++i) {
        thread = script_in_slot(slots, i);
        if (thread != 0u)
            g.tls_slot.store(i, std::memory_order_relaxed);
    }
    uintptr_t program = 0;
    uint32_t hash = 0;
    if (thread != 0u && peek(thread + 0x08u, program))
        (void)peek(program + 0x2B8u, hash);
    return hash;
}

Entity entity_of(const Frame* frame)
{
    return frame->count >= 2 ? Entity{frame->args[0], frame->args[1]} : Entity{};
}

Source source_of(Kind kind, Source music)
{
    return kind == Kind::Podcast ? Source::Podcast : kind == Kind::Talk ? Source::Talk : music;
}

// What the wheel's Volume button is about when it's opened for this entity.
// Call with g_lock held.
Source wheel_source(const Entity& entity)
{
    if (entity.low == 0u)
        return Source::None;
    if (entity == g.ped)
        return g.wearing ? source_of(g.ped_kind, Source::Headphones) : Source::None;
    if (entity == g.car)
        return source_of(g.car_kind, Source::Car);
    return Source::None;
}

int level_of(Source source)
{
    switch (source) {
    case Source::Podcast: return g.levels.podcast;
    case Source::Talk: return g.levels.talk;
    case Source::Headphones: return g.levels.headphones;
    case Source::Car: return g.cars.level(g.car, g.car_tier);
    case Source::None: break;
    }
    return -1;
}

void set_level(Source source, int level)
{
    level = clamp_level(level);
    if (source == Source::Car) {
        g.cars.set(g.car, g.car_tier, level);
    } else if (source != Source::None) {
        int& ours = source == Source::Podcast ? g.levels.podcast : source == Source::Talk ? g.levels.talk : g.levels.headphones;
        if (ours != level) {
            ours = level;
            g.dirty = true;
            g.since_change = 0.0;
        }
    }
}

// ---- The Volume button on the wheel ---------------------------------------

// The first lines of a session about the wheel and TVs go to vise.log. They
// show what the game does there, which can't be told from its code alone.
void note(const std::string& text)
{
    if (g.wheel_lines < 300) {
        ++g.wheel_lines;
        say(VISE_LOG_INFO, text);
    }
}

void* localized(uint32_t label)
{
    uint64_t args[3] = {0u, label, 0u};
    uint64_t result = 0;
    Frame frame{args, &result, 3};
    reinterpret_cast<Handler*>(g.base + kCreateText)(&frame);
    return reinterpret_cast<void*>(result);
}

void notify(uintptr_t field)
{
    uint64_t args[2] = {kWheelModel, field};
    uint64_t result = 0;
    Frame frame{args, &result, 2};
    g.field_changed(&frame);
}

bool wheel_event(const Frame* frame, uintptr_t& at)
{
    if (frame->count < 2 || static_cast<uint32_t>(frame->args[0]) != kWheelModel)
        return false;
    at = static_cast<uintptr_t>(frame->args[1]);
    return true;
}

// The Radio tab is the last but one. The others put buttons of their own in the same place.
bool on_radio_tab(uintptr_t block)
{
    int32_t tab = -1;
    return peek(block + kTab, tab) && tab == g.tabs.load(std::memory_order_relaxed) - 2;
}

// Podcasts have the last tab.
bool on_demand_tab(uintptr_t block)
{
    int32_t tab = -1;
    const int tabs = g.tabs.load(std::memory_order_relaxed);
    return tabs >= 2 && peek(block + kTab, tab) && tab == tabs - 1;
}

void show_button(uintptr_t block, uint8_t shown)
{
    g.shown_by_us = shown != 0u ? block : 0u;
    (void)poke(block + kButtonShown, shown);
    (void)poke(block + kButtonEnabled, shown);
}

void notify_button(uintptr_t block)
{
    notify(block + kButtonShown);
    notify(block + kButtonEnabled);
}

// The game's own answer. VISE runs us inside the wheel's script, so asking the
// usual way would end up in on_get_loudness and give us our own level back.
float game_loudness(const Entity& radio)
{
    uint64_t args[2] = {radio.low, radio.high};
    uint64_t result = 0;
    Frame frame{args, &result, 2};
    g.get_loudness(&frame);
    float loudness = 0.0f;
    std::memcpy(&loudness, &result, sizeof(loudness));
    return loudness;
}

// What the button changes, and the step that is on. Call with g_lock held.
Source button_source()
{
    const Wheel wheel = g.wheel.load(std::memory_order_relaxed);
    if (wheel != Wheel::Car && wheel != Wheel::Headphones)
        return Source::None;
    if (g.demand_shown)
        return Source::Podcast;
    return wheel_source(wheel == Wheel::Headphones ? g.ped : g.car);
}

int button_step()
{
    const std::lock_guard hold(g_lock);
    if (g.wheel.load(std::memory_order_relaxed) == Wheel::Standing)
        return step_of_volume(game_loudness(g.standing));
    const int level = level_of(button_source());
    return level < 0 ? -1 : step_of_level(level);
}

// Without labels of our own only the game's three words are left.
uint32_t label_of(int step)
{
    if (g.step_label[step] != 0u)
        return g.step_label[step];
    return step == 0 ? kGameLabel[1] : kGameLabel[3];
}

bool write_step(uintptr_t block)
{
    const int step = button_step();
    void* const text = step < 0 ? nullptr : localized(label_of(step));
    return text != nullptr && poke(block + kButtonText, text);
}

void show_step(uintptr_t block)
{
    if (write_step(block))
        notify(block + kButtonText);
}

void on_field_changed(Frame* frame)
{
    const uintptr_t block = g.block.load(std::memory_order_relaxed);
    const Wheel wheel = g.wheel.load(std::memory_order_relaxed);
    uintptr_t field = 0;
    if (block != 0u && wheel_event(frame, field) && field - block == kButtonShown)
        g.shown_by_us = 0u;
    if (block == 0u || wheel == Wheel::Other || !wheel_event(frame, field) ||
        (field - block != kPlayLabel && field - block != kTab && field - block != kButtonText)) {
        g.field_changed(frame);
        return;
    }
    const bool radio_tab = on_radio_tab(block);
    // The game's button, with our five steps in place of its three.
    if (field - block == kButtonText) {
        if (radio_tab || g.demand_shown)
            (void)write_step(block);
        g.field_changed(frame);
        return;
    }
    if (wheel == Wheel::Standing) {
        g.field_changed(frame);
        if (field - block == kPlayLabel && radio_tab)
            show_step(block);
        return;
    }
    if (field - block == kPlayLabel) {
        if (radio_tab)
            show_button(block, 1u);
        g.field_changed(frame);
        if (radio_tab) {
            notify_button(block);
            show_step(block);
        } else if (on_demand_tab(block)) {
            g.demand_due = true;
        }
        return;
    }
    // Another tab after Left was let go: this wheel stays open without it.
    if (!g.wheel_open && g.left_up > kStaysOpenSeconds) {
        note("the wheel is still open without Left");
        g.wheel_open = true;
        g.left_holds = false;
    }
    g.demand_shown = false;
    g.demand_due = on_demand_tab(block);
    if (g.demand_due) {
        uint8_t shown = 0, enabled = 0;
        (void)peek(block + kButtonShown, shown);
        (void)peek(block + kButtonEnabled, enabled);
        note("On Demand tab opens, button " + std::to_string(shown) + "/" + std::to_string(enabled));
    }
    g.field_changed(frame);
    if (!radio_tab) {
        show_button(block, 0u);
        notify_button(block);
    }
}

// Once the game has set up its On Demand tab: if it left the button unused, it's ours.
void show_on_demand()
{
    const uintptr_t block = g.block.load(std::memory_order_relaxed);
    const Wheel wheel = g.wheel.load(std::memory_order_relaxed);
    if (!g.demand_due || !g.wheel_open || block == 0u)
        return;
    g.demand_due = false;
    if ((wheel != Wheel::Car && wheel != Wheel::Headphones) || !on_demand_tab(block))
        return;
    uint8_t shown = 1;
    if (g.shown_by_us != block && (!peek(block + kButtonShown, shown) || shown != 0u)) {
        g.demand_shown = false;
        note("On Demand tab: the game uses the button itself");
        return;
    }
    if (!g.demand_shown) {
        note("On Demand tab: the button is free, so it's the podcast volume now");
        g.triangle_down = true; // one that is down already isn't a press
    }
    g.demand_shown = true;
    show_button(block, 1u);
    notify_button(block);
    show_step(block);
}

Wheel wheel_for(const Entity& radio)
{
    const bool ours = wheel_source(radio) != Source::None;
    if (radio == g.ped)
        return ours ? Wheel::Headphones : Wheel::Other;
    if (radio == g.car)
        return ours ? Wheel::Car : Wheel::Other;
    return Wheel::Standing;
}

// The game may set up the Radio tab before it says whose radio the wheel is for,
// or before we have noticed what the player listens to. Then the button is still
// missing, and comes a moment later.
void show_on_radio()
{
    const uintptr_t block = g.block.load(std::memory_order_relaxed);
    if (!g.radio_due || block == 0u)
        return;
    if (g.since_open > kOpeningSeconds) {
        g.radio_due = false;
        return;
    }
    if (g.standing.low == 0u)
        return;
    const Wheel wheel = [] {
        const std::lock_guard hold(g_lock);
        return wheel_for(g.standing);
    }();
    const bool news = g.wheel.exchange(wheel, std::memory_order_relaxed) != wheel;
    if (wheel == Wheel::Other || !on_radio_tab(block))
        return;
    if (wheel != Wheel::Standing) {
        uint8_t shown = 0;
        if (!peek(block + kButtonShown, shown) || shown != 0u)
            return;
        note("Radio tab: the button was missing, so we put it there");
        show_button(block, 1u);
        notify_button(block);
    } else if (!news && g.step_shown) {
        return;
    }
    g.step_shown = true;
    show_step(block);
}

// Whether the podcast button that we put up is still there.
bool demand_alive()
{
    const uintptr_t block = g.block.load(std::memory_order_relaxed);
    uint8_t shown = 0;
    return block != 0u && on_demand_tab(block) && peek(block + kButtonShown, shown) && shown == 1u;
}

// One press of the button. The wheel's script and our own look at the pad can both see the same one.
void press_button(Source source, bool on_pad)
{
    if (source == Source::None || (g.since_press < kNotTwiceSeconds && on_pad != g.pressed_on_pad))
        return;
    g.pressed_on_pad = on_pad;
    g.since_press = 0.0;
    const std::lock_guard hold(g_lock);
    const int level = kStepLevel[static_cast<size_t>(next_step(step_of_level(level_of(source))))];
    if (source == Source::Car)
        g.car_tier = tier_of_level(level);
    set_level(source, level);
}

void on_array_cleared(Frame* frame)
{
    uintptr_t array = 0;
    if (wheel_event(frame, array)) {
        g.block.store(array, std::memory_order_relaxed);
        g.tabs.store(0, std::memory_order_relaxed);
        g.wheel_open = true;
        g.left_up = g.since_open = 0.0;
        g.left_holds = g.pad_seen = g.demand_shown = g.step_shown = false;
        g.demand_due = g.radio_due = true;
    }
    g.array_cleared(frame);
}

void on_array_appended(Frame* frame)
{
    uintptr_t array = 0;
    if (wheel_event(frame, array) && array == g.block.load(std::memory_order_relaxed))
        g.tabs.fetch_add(1, std::memory_order_relaxed);
    g.array_appended(frame);
}

// The wheel's script asks to hear about the radio it was opened for.
void on_tune_callback(Frame* frame)
{
    const Entity entity = entity_of(frame);
    if (entity.low != 0u && running_script() == kWheelScript) {
        const std::lock_guard hold(g_lock);
        g.standing = entity;
        g.wheel.store(wheel_for(entity), std::memory_order_relaxed);
    }
    g.tune_callback(frame);
}

void answer(Frame* frame, int tier)
{
    uint64_t cell = 0;
    std::memcpy(&cell, &kTierVolume[static_cast<size_t>(tier)], sizeof(float));
    *frame->result = cell;
}

// The button reads the volume here to find out which step comes next. It only
// knows three, so it hears the nearest and on_set_volume does the counting.
void on_get_loudness(Frame* frame)
{
    if (running_script() == kWheelScript) {
        const Entity entity = entity_of(frame);
        const std::lock_guard hold(g_lock);
        const int level = level_of(g.demand_shown && (entity == g.ped || entity == g.car) ? Source::Podcast : wheel_source(entity));
        if (level >= 0) {
            answer(frame, tier_of_level(level));
            return;
        }
        if (entity == g.standing && g.wheel.load(std::memory_order_relaxed) == Wheel::Standing) {
            answer(frame, tier_of_volume(game_loudness(entity)));
            return;
        }
    }
    g.get_loudness(frame);
}

void on_set_volume(Frame* frame)
{
    if (frame->count < 3 || running_script() != kWheelScript) {
        g.set_volume(frame);
        return;
    }
    const Entity entity = entity_of(frame);
    float volume = 0.0f, next = -1.0f;
    std::memcpy(&volume, &frame->args[2], sizeof(volume));
    Source source = Source::None;
    int level = -1;
    {
        const std::lock_guard hold(g_lock);
        source = g.demand_shown && (entity == g.ped || entity == g.car) ? Source::Podcast : wheel_source(entity);
        level = level_of(source);
        if (source == Source::None && entity == g.standing && g.wheel.load(std::memory_order_relaxed) == Wheel::Standing) {
            const float now = game_loudness(entity);
            // The same volume again isn't a press.
            if (tier_of_volume(volume) != tier_of_volume(now))
                next = kStepVolume[static_cast<size_t>(next_step(step_of_volume(now)))];
        }
    }
    if (source != Source::None) {
        if (tier_of_volume(volume) != tier_of_level(level))
            press_button(source, false);
        // The car's own radio volume is only for its music.
        if (source != Source::Car) {
            *frame->result = 1u;
        } else {
            const std::lock_guard hold(g_lock);
            next = kTierVolume[static_cast<size_t>(g.car_tier)];
        }
    }
    if (source == Source::None || source == Source::Car) {
        uint64_t args[4] = {frame->args[0], frame->args[1], frame->args[2], frame->count > 3 ? frame->args[3] : 0u};
        if (next >= 0.0f) {
            args[2] = 0u;
            std::memcpy(&args[2], &next, sizeof(next));
        }
        Frame changed{args, frame->result, frame->count > 4 ? 4 : frame->count};
        g.set_volume(&changed);
    }
    const uintptr_t block = g.block.load(std::memory_order_relaxed);
    if (block != 0u && g.wheel.load(std::memory_order_relaxed) != Wheel::Other && (on_radio_tab(block) || g.demand_shown))
        show_step(block);
}

// Only watches: which volumes the game gives its TVs.
void on_set_screen_audio(Frame* frame)
{
    if (frame->count >= 4) {
        static float seen[12];
        static int count = 0;
        float volume = 0.0f;
        std::memcpy(&volume, &frame->args[3], sizeof(volume));
        bool fresh = count < 12;
        for (int i = 0; i < count; ++i)
            fresh = fresh && seen[i] != volume;
        if (fresh) {
            seen[count++] = volume;
            note("a TV's volume is " + std::to_string(volume));
        }
    }
    g.set_screen_audio(frame);
}

// ---- The settings file ----------------------------------------------------

bool read_file(const std::wstring& path, std::string& out)
{
    const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    char piece[4096];
    DWORD got = 0;
    bool ok = false;
    out.clear();
    while ((ok = ReadFile(file, piece, sizeof(piece), &got, nullptr) != 0) && got != 0 && out.size() < 1u << 20u)
        out.append(piece, got);
    CloseHandle(file);
    return ok;
}

bool write_file(const std::wstring& path, std::string_view text)
{
    const std::wstring fresh = path + L".new";
    const HANDLE file = CreateFileW(fresh.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return false;
    DWORD put = 0;
    const bool ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &put, nullptr) && put == text.size();
    CloseHandle(file);
    return ok && MoveFileExW(fresh.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}

std::string crlf(std::string_view text)
{
    std::string out;
    for (const char c : text) {
        if (c == '\n')
            out += '\r';
        out += c;
    }
    return out;
}

void load_settings()
{
    HMODULE self = nullptr;
    wchar_t path[1024];
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<const wchar_t*>(&g), &self))
        return;
    const DWORD length = GetModuleFileNameW(self, path, 1024);
    if (length == 0 || length >= 1024)
        return;
    g.file.assign(path, length);
    g.file = g.file.substr(0, g.file.find_last_of(L"\\/") + 1) + L"VolumePlus.ini";
    std::string text;
    if (!read_file(g.file, text)) {
        // Never write over a file that is there but can't be read.
        if (GetFileAttributesW(g.file.c_str()) != INVALID_FILE_ATTRIBUTES)
            say(VISE_LOG_WARN, "can't read VolumePlus.ini, going by the defaults");
        else if (!write_file(g.file, crlf(kDefaultFile)))
            say(VISE_LOG_WARN, "can't write VolumePlus.ini, so levels won't be remembered");
        return;
    }
    std::vector<std::string> wrong;
    g.settings = read_settings(text, wrong);
    for (const std::string& line : wrong)
        say(VISE_LOG_WARN, "VolumePlus.ini, " + line);
}

void save_levels(const Levels& levels)
{
    std::string text;
    if (!g.file.empty() && (!read_file(g.file, text) || !write_file(g.file, write_levels(text, levels))))
        say(VISE_LOG_WARN, "can't update VolumePlus.ini, so this level won't be remembered");
}

// ---- Every frame ----------------------------------------------------------

void look_around()
{
    namespace n = vise::natives;
    const vise::game::NativeInvoker call(g.host);
    const auto to_entity = [](vise::NativeHandle h) { return Entity{h.lo, h.hi}; };

    const auto ped = call.call<vise::NativeHandle>(n::PLAYER::PLAYER_PED_ID);
    vise::NativeHandle car{};
    bool wearing = false, car_on = false;
    Kind ped_kind = Kind::Music, car_kind = Kind::Music;
    int car_tier = 0;
    if (ped.valid()) {
        car = call.call<vise::NativeHandle>(n::PED::GET_VEHICLE_PED_IS_USING, ped, false);
        wearing = reinterpret_cast<YesNo*>(g.base + kWearingHeadphones)();
    }
    if (wearing) {
        auto station = call.call<uint32_t>(n::AUDIO::_GET_ENTITY_RADIO_STATION, ped);
        if (station == 0u)
            station = call.call<uint32_t>(n::AUDIO::_GET_PLAYER_RADIO_STATION_HASH);
        ped_kind = kind_of(station);
    }
    if (car.valid()) {
        car_on = call.call<bool>(n::AUDIO::_GET_ENTITY_RADIO_IS_ON, car, false);
        car_kind = kind_of(call.call<uint32_t>(n::AUDIO::_GET_ENTITY_RADIO_STATION, car));
        car_tier = tier_of_volume(game_loudness(to_entity(car)));
    }

    const std::lock_guard hold(g_lock);
    g.ped = to_entity(ped);
    g.car = to_entity(car);
    g.wearing = wearing;
    g.ped_kind = ped_kind;
    g.car_kind = car_kind;
    g.car_on = car_on;
    g.car_tier = car_tier;
    g.source = wearing  ? source_of(ped_kind, Source::Headphones)
               : car_on ? source_of(car_kind, Source::Car)
                        : Source::None;
}

const char* name_of(Source source)
{
    return source == Source::Podcast ? "Podcast volume" : source == Source::Talk ? "Talk show volume" : "Radio volume";
}

bool ui_has(size_t end)
{
    return g.ui.size >= end && g.ui.available != 0u;
}

// VISE hands these out once the game's texts are there.
void get_words(double seconds)
{
    if (g.step_label[0] != 0u || (g.since_labels += seconds) < 1.0)
        return;
    g.since_labels = 0.0;
    if (!ui_has(sizeof(uint32_t) * 3)) {
        using Get = int(VISE_CALL*)(void*, uint32_t);
        const HMODULE core = GetModuleHandleW(L"vise_core.dll");
        const auto get = core == nullptr ? nullptr : reinterpret_cast<Get>(reinterpret_cast<void*>(GetProcAddress(core, "vise_core_get_gameui_api")));
        if (get == nullptr || get(&g.ui, sizeof(g.ui)) == 0)
            return;
    }
    if (!ui_has(offsetof(vise_gameui_api_v1, text_key) + sizeof(void*)) || g.ui.text_key == nullptr)
        return;
    uint32_t lowest = 0, highest = 0;
    if (g.ui.text_key(g.ui.ctx, kStepName[0].data(), &lowest) != VISE_OK ||
        g.ui.text_key(g.ui.ctx, kStepName[kSteps - 1].data(), &highest) != VISE_OK)
        return;
    g.step_label[0] = lowest;
    g.step_label[kSteps - 1] = highest;
    say(VISE_LOG_INFO, "words for all five steps are ready");
}

// The keys work without the wheel, so the game shows a message instead.
void show_notice(Source source, int level)
{
    if (!g.settings.show_level || !ui_has(offsetof(vise_gameui_api_v1, notice_cancel) + sizeof(void*)) ||
        g.ui.notice_show == nullptr || g.ui.notice_cancel == nullptr)
        return;
    if (g.notice != 0u)
        (void)g.ui.notice_cancel(g.ui.ctx, g.notice);
    g.notice = 0u;
    (void)g.ui.notice_show(g.ui.ctx, VISE_GAMEUI_NOTICE_TIP, name_of(source), kStepName[static_cast<size_t>(step_of_level(level))].data(), 0u,
                           kShowSeconds, nullptr, 0u, &g.notice);
}

// The game doesn't tell us about Triangle on the On Demand tab, and while the
// wheel is open its scripts can't ask for the buttons either. So we read the
// controller itself, the way VISE does for its own menu, and only while a wheel is
// open. The game doesn't say when the wheel closes either: if Left was down as it
// opened, it closes when that is let go. If not, Triangle itself tells, since it
// only gets the player in and out of cars while no wheel is open.
void watch_wheel(double seconds)
{
    namespace pad = vise::luau;
    g.since_press += seconds;
    g.left_up += seconds;
    if (!g.wheel_open || !g.host.has_natives())
        return;
    g.since_open += seconds;
    show_on_radio();
    show_on_demand();
    pad::request_pad_polling();
    pad::poll_pad_backend();
    const pad::PadState& now = pad::current_pad_state();

    namespace n = vise::natives;
    const vise::game::NativeInvoker call(g.host);
    const auto down = [&call](const auto& buttons) {
        for (const uint32_t button : buttons)
            if (call.call<bool>(n::PAD::IS_CONTROL_PRESSED, 0, button))
                return true;
        return false;
    };
    const bool held = (now.buttons & pad::pad_dpad_left) != 0u || down(kHoldsWheel);
    // Finding the controller can take a moment.
    const bool first_look = now.connected && !g.pad_seen;
    if (first_look) {
        g.pad_seen = true;
        note("controller: " + std::string(pad::current_pad_type()) + " through " + std::string(pad::current_pad_backend()) +
             (held ? ", Left is down" : ", Left isn't down"));
    }
    if (!now.connected && g.since_open > 1.0 && g.since_open - seconds <= 1.0)
        note("no controller found");
    if (held && (first_look || g.since_open <= kReleasedSeconds))
        g.left_holds = true;
    if (held)
        g.left_up = 0.0;
    if (g.left_holds && g.left_up > kReleasedSeconds) {
        note("Left was let go, so the wheel has closed");
        g.wheel_open = g.demand_due = g.demand_shown = g.radio_due = false;
        return;
    }
    if (!g.demand_shown)
        return;
    const bool on_pad = (now.buttons & pad::pad_y) != 0u;
    const bool leaves = !g.left_holds && down(kGetsInOrOut);
    const bool triangle = on_pad || leaves || down(kTriangle);
    const bool pressed = triangle && !g.triangle_down;
    g.triangle_down = triangle;
    if (!pressed || g.host.is_menu_open())
        return;
    if (leaves || !demand_alive()) {
        note(leaves ? "Triangle gets the player in or out, so the wheel has closed" : "the podcast button is gone, so the wheel has closed");
        g.wheel_open = g.demand_due = g.demand_shown = false;
        return;
    }
    note(on_pad ? "On Demand tab: Triangle on the controller" : "On Demand tab: Triangle, from the game");
    press_button(Source::Podcast, true);
    show_step(g.block.load(std::memory_order_relaxed));
}

void VISE_CALL on_tick(void*, double seconds)
{
    get_words(seconds);
    watch_wheel(seconds);
    g.since_poll += seconds;
    if (g.since_poll >= kPollSeconds && g.host.has_natives()) {
        g.since_poll = 0.0;
        look_around();
    }

    const int steps = g.steps.exchange(0, std::memory_order_relaxed);
    int level = -1;
    Levels levels;
    bool save = false;
    Source noticed = Source::None;
    {
        const std::lock_guard hold(g_lock);
        if (steps != 0 && g.source != Source::None) {
            set_level(g.source, move_level(level_of(g.source), steps));
            noticed = g.source;
        }
        level = level_of(g.source);
        g.since_change += seconds;
        if (g.dirty && g.since_change >= kSaveSeconds) {
            g.dirty = false;
            save = true;
        }
        levels = g.levels;
    }
    if (noticed != Source::None)
        show_notice(noticed, level);
    auto* const live = reinterpret_cast<volatile int32_t*>(g.base + kMedia);
    const int32_t was = *live;
    const int32_t now = g.media.turn(was, level);
    if (now != was)
        *live = now;

    if (const int s = static_cast<int>(g.source); s != g.logged_source) {
        static constexpr const char* names[] = {"nothing", "a podcast", "a talk show", "the radio on headphones", "a car radio"};
        // A few lines tell the story; a whole evening of getting in and out of cars doesn't.
        static int lines = 0;
        if (++lines <= 200)
            say(VISE_LOG_INFO, "listening to " + std::string(names[s]) + ", Media is " + std::to_string(now) +
                                   (level < 0 ? "" : " (was " + std::to_string(was) + ")"));
        g.logged_source = s;
    }
    if (save)
        save_levels(levels);
}

// May be the window's thread, so it only counts.
void VISE_CALL on_key(void*, uint32_t code, int32_t down, uint32_t mods)
{
    if (down == 0 || code == 0u || (mods & (VISE_KEY_MOD_CTRL | VISE_KEY_MOD_ALT)) != 0u)
        return;
    const int step = code == g.settings.louder ? 1 : code == g.settings.quieter ? -1 : 0;
    if (step == 0 || g.host.is_menu_open())
        return;
    g.steps.fetch_add(step, std::memory_order_relaxed);
}

// ---- Start and end --------------------------------------------------------

void unhook()
{
    for (vise_handle_t& handle : g.hooks) {
        if (handle.id != 0u)
            (void)g.host.unregister_hook(handle);
        handle = {};
    }
}

bool hook_all()
{
    struct Wanted {
        uint64_t at;
        Handler* ours;
        Handler** original;
    };
    const Wanted wanted[] = {{kFieldChanged, on_field_changed, &g.field_changed},
                             {kArrayCleared, on_array_cleared, &g.array_cleared},
                             {kArrayAppended, on_array_appended, &g.array_appended},
                             {kTuneCallback, on_tune_callback, &g.tune_callback},
                             {kGetLoudness, on_get_loudness, &g.get_loudness},
                             {kSetVolume, on_set_volume, &g.set_volume}};
    int i = 0;
    for (const Wanted& w : wanted) {
        if (g.host.register_hook(w.at, w.ours, w.original, &g.hooks[i++]) != VISE_OK || *w.original == nullptr) {
            unhook();
            return false;
        }
    }
    return true;
}

} // namespace

VISE_PLUGIN_ENTRY(const vise_host_api_v1* host, vise_plugin_info_v1* info)
{
    // Everything it can't do without is there since ABI 1.6.
    if (host == nullptr || info == nullptr)
        return VISE_ERR_INVALID_ARG;
    if (host->abi_major != VISE_ABI_MAJOR || host->abi_minor < 6 ||
        host->size < offsetof(vise_host_api_v1, unregister_hook) + sizeof(void*))
        return VISE_ERR_ABI_MISMATCH;
    if (g.host)
        return VISE_ERR_ALREADY_REGISTERED;
    if (const auto status = vise::fill_info(info, "Volume Plus", "1.0.2", "nemo and Claude"); status != VISE_OK)
        return status;
    info->abi_minor = 6;
    g.host = vise::Host(host);

    vise_target_image_info_v1 image{};
    image.size = sizeof(image);
    if (!g.host.has_hooks() || !g.host.has_natives() || g.host.target_image(&image) != VISE_OK || image.base_address == 0u) {
        say(VISE_LOG_WARN, "VISE has no hooks, natives or game for us, so the mod stays off");
        return VISE_OK;
    }
    if (image.coff_timestamp != kBuild) {
        say(VISE_LOG_WARN, "this isn't build 1.0.2.1 of the game, so the mod stays off");
        return VISE_OK;
    }
    g.base = static_cast<uintptr_t>(image.base_address);
    vise::luau::set_pad_game_image_base(image.base_address);
    g.size = static_cast<uintptr_t>(image.image_size);
    load_settings();
    g.levels = g.settings.levels;
    if (!hook_all()) {
        say(VISE_LOG_WARN, "the radio wheel is taken, so the mod stays off. If VolumeTiers.asi is in plugins, remove it");
        return VISE_OK;
    }
    if (g.host.register_tick(&on_tick, nullptr, &g.tick) != VISE_OK) {
        unhook();
        say(VISE_LOG_WARN, "VISE gave us no tick, so the mod stays off");
        return VISE_OK;
    }
    if ((g.settings.louder | g.settings.quieter) != 0u && g.host.register_key(&on_key, nullptr, &g.key) != VISE_OK)
        say(VISE_LOG_WARN, "no keyboard, so only the wheel's button changes the volume");
    // Nice to have: without it only the log lines about TVs are missing.
    if (g.host.register_hook(kSetScreenAudio, &on_set_screen_audio, &g.set_screen_audio, &g.screens) != VISE_OK)
        g.screens = {};
    say(VISE_LOG_INFO, "ready, podcasts at " + std::to_string(g.levels.podcast) + ", talk shows at " + std::to_string(g.levels.talk) +
                           ", headphones at " + std::to_string(g.levels.headphones));
    return VISE_OK;
}

VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* host)
{
    if (g.host.get() != host)
        return;
    if (g.screens.id != 0u)
        (void)g.host.unregister_hook(g.screens);
    if (g.key.id != 0u)
        (void)g.host.unregister_key(g.key);
    if (g.tick.id != 0u) {
        (void)g.host.unregister_tick(g.tick);
        unhook();
        vise::luau::shutdown_pad_backend();
        auto* const live = reinterpret_cast<volatile int32_t*>(g.base + kMedia);
        const int32_t was = *live, theirs = g.media.turn(was, -1);
        if (theirs != was)
            *live = theirs;
        if (g.dirty)
            save_levels(g.levels);
    }
    g.tick = g.key = g.screens = {};
    g.dirty = false;
    g.host = vise::Host(nullptr);
}
