// Loads the finished mod into a stand-in for VISE and the game and plays through
// an evening of radio: fakegame.exe <VolumePlus.asi>. See run.sh.
#include <vise.hpp>
#include <vise_natives.hpp>
#include <vise_game_ui.hpp>

#include <windows.h>

#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace n = vise::natives;

#define CHECK(x) \
    do { \
        ++checks; \
        if (!(x)) { \
            std::printf("FAILED line %d: %s\n", __LINE__, #x); \
            std::fflush(stdout); \
            ExitProcess(1); \
        } \
    } while (0)

struct Frame {
    uint64_t* args;
    uint64_t* result;
    int32_t count;
};
using Handler = void(Frame*);

static int checks = 0;
static char* image;
static constexpr size_t kSize = 0x0B06D000;
static std::map<uint64_t, Handler*> detours;
static std::vector<std::string> logs;
static vise_tick_fn tick;
static vise_key_fn key;
static bool left_held, triangle, gets_out;
// While the wheel is open its scripts can't see the buttons, only the controller itself has them.
static uint32_t* pad;
static bool game_uses_button;
static std::vector<std::string> notices;
static uint32_t refuse_hook = 0;
static uint32_t stamp = 0x6AF783D4;

// The world.
static uint32_t on_demand, wktt, wipe, some_station = 0x1234;
static uint64_t ped[2] = {0x11, 0x22}, car[2] = {0, 0};
static bool wearing, car_on;
static uint32_t ped_station, car_station, player_station;
static float car_volume = 0.75f;
static int sets = 0;
static uint32_t label_text;

static uint32_t hash(const char* s)
{
    uint32_t h = 0;
    for (; *s; ++s) { h += (uint8_t)*s; h += h << 10; h ^= h >> 6; }
    h += h << 3; h ^= h >> 11; return h + (h << 15);
}

static int32_t& media() { return *reinterpret_cast<int32_t*>(image + 0x09F15E98); }

// The game's own functions behind the hooks.
static void nothing(Frame*) {}
static void get_loudness(Frame* f) { *f->result = 0; std::memcpy(f->result, &car_volume, 4); }
static void set_volume(Frame* f) { std::memcpy(&car_volume, &f->args[2], 4); ++sets; *f->result = 1; }
static void create_text(Frame* f) { label_text = (uint32_t)f->args[1]; *f->result = 0x77; }
static bool wearing_headphones() { return wearing; }

static void jump(uint64_t at, void* to)
{
    unsigned char code[12] = {0x48, 0xB8};
    std::memcpy(code + 2, &to, 8);
    code[10] = 0xFF; code[11] = 0xE0;
    std::memcpy(image + at, code, 12);
}

static void call(uint64_t rva, std::vector<uint64_t> args, uint64_t* result = nullptr)
{
    uint64_t r = 0;
    Frame f{args.data(), &r, (int32_t)args.size()};
    detours.at(rva)(&f);
    if (result) *result = r;
}

// The script that is running, as the game notes it down for each thread.
static uint64_t slots[128], block[0x300], thread_[2], program[0x60];
static void run_script(uint32_t name)
{
    thread_[0] = (uint64_t)(image + 0x1000);
    thread_[1] = (uint64_t)program;
    std::memcpy((char*)program + 0x2B8, &name, 4);
    block[0x1478 / 8] = (uint64_t)thread_;
    slots[5] = (uint64_t)block;
    volatile uint64_t where = (uint64_t)slots; // as a constant it wouldn't link
    __writegsqword(0x58, where);
}

static vise_host_api_v1 host{};
static vise_status_t VISE_CALL invoke(void*, uint64_t h, vise_native_ctx_v1* c)
{
    auto give = [&](std::initializer_list<uint64_t> v) { c->return_count = 0; for (auto x : v) c->returns[c->return_count++] = x; };
    if (h == n::PLAYER::PLAYER_PED_ID) give({ped[0], ped[1]});
    else if (h == n::PED::GET_VEHICLE_PED_IS_USING) give({car[0], car[1]});
    else if (h == n::AUDIO::_GET_ENTITY_RADIO_IS_ON) give({(uint64_t)car_on});
    else if (h == n::AUDIO::_GET_PLAYER_RADIO_STATION_HASH) give({player_station});
    else if (h == n::AUDIO::_GET_ENTITY_RADIO_STATION) give({c->args[0] == ped[0] ? ped_station : car_station});
    else if (h == n::PAD::IS_CONTROL_PRESSED)
        give({c->args[1] == hash("input_veh_exit") && triangle && gets_out});
    else { std::printf("unexpected native %llx\n", (unsigned long long)h); return VISE_ERR_NOT_FOUND; }
    return VISE_OK;
}

static void frames(double seconds = 0.5)
{
    *pad = (left_held ? 1u << 13 : 0u) | (triangle ? 1u << 3 : 0u);
    for (double t = 0; t < seconds; t += 0.05) tick(nullptr, 0.05);
}
static void press(uint32_t k, int times = 1, uint32_t mods = 0)
{
    for (int i = 0; i < times; ++i) { key(nullptr, k, 1, mods); key(nullptr, k, 0, mods); }
    frames(0.1);
}

// The wheel, as its script drives it.
static uint64_t wheel[64];
static const uint32_t VERYLOW = 0x4C414201, MAXIMUM = 0x4C414202;
static const uint64_t MODEL = 0xAAE9639C;
static const uint64_t PLAY = 0x504C4159; // the words next to X, which are the game's
static uint64_t at(int offset) { return (uint64_t)wheel + offset; }
static void open_wheel(uint64_t* who, bool left = true, int early_tab = -1);
static void tab(int number);
static void open_wheel(uint64_t* who, bool left, int early_tab)
{
    std::memset(wheel, 0, sizeof wheel);
    wheel[0x78 / 8] = PLAY;
    label_text = 0;
    left_held = left;
    run_script(0x5B5EEFFE);
    call(0x044CC810, {MODEL, at(0)});
    for (int i = 0; i < 4; ++i) call(0x044CC770, {MODEL, at(0)});
    if (early_tab >= 0) tab(early_tab); // before it says whose radio this is
    call(0x04BF0D50, {who[0], who[1], 0});
}
static void tab(int number)
{
    std::memcpy((char*)wheel + 8, &number, 4);
    call(0x044CC950, {MODEL, at(8)});
    if (number == 3 && game_uses_button) {
        ((char*)wheel)[0x80] = 1;
        call(0x044CC950, {MODEL, at(0x80)});
    }
    call(0x044CC950, {MODEL, at(0x78)});
}
static void button(uint64_t* who)
{
    uint64_t r = 0;
    call(0x04BF4060, {who[0], who[1]}, &r);
    float v; std::memcpy(&v, &r, 4);
    const float next = v < 0.5f ? 0.75f : v < 0.875f ? 1.0f : 0.25f;
    uint64_t cell = 0; std::memcpy(&cell, &next, 4);
    call(0x04BF8A10, {who[0], who[1], cell, 0}, &r);
    CHECK(r == 1);
    call(0x044CC950, {MODEL, at(0x78)});
}
static const uint32_t LOW = 0xD1B837AB, MEDIUM = 0xBEC691C8, HIGH = 0xEC91ED5E;

static std::string file(const std::string& path)
{
    std::string s; char b[4096];
    if (FILE* f = std::fopen(path.c_str(), "rb")) { size_t k; while ((k = std::fread(b, 1, sizeof b, f))) s.append(b, k); std::fclose(f); }
    return s;
}
static bool x_is_the_games() { return wheel[0x78 / 8] == PLAY; }
static bool logged(const char* text) { for (auto& l : logs) if (l.find(text) != l.npos) return true; return false; }

// What VISE's own library offers for the game's texts and messages.
static vise_gameui_api_v1 ui{};
static void make_ui()
{
    ui.size = sizeof ui; ui.version = 1; ui.available = 1;
    ui.text_key = [](void*, const char* t, uint32_t* h) {
        const std::string s = t;
        *h = s == "Very low" ? VERYLOW : s == "Max" ? MAXIMUM : 0;
        return *h ? VISE_OK : VISE_ERR_INVALID_ARG;
    };
    ui.notice_show = [](void*, int32_t kind, const char* t, const char* b, uint64_t, float, const char* const*, uint32_t, uint32_t* id) {
        CHECK(kind == VISE_GAMEUI_NOTICE_TIP);
        notices.push_back(std::string(t) + ": " + b); *id = (uint32_t)notices.size(); return VISE_OK;
    };
    ui.notice_cancel = [](void*, uint32_t) { return VISE_OK; };
}

int main(int, char** argv)
{
    make_ui();
    on_demand = hash("radio_media_player");
    wktt = hash("radio_wktt");
    wipe = hash("radio_the_wipe");
    image = (char*)VirtualAlloc(nullptr, kSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    CHECK(image);
    jump(0x037589B0, (void*)create_text);
    jump(0x043DD7F0, (void*)wearing_headphones);

    host.size = sizeof host; host.abi_major = 1; host.abi_minor = VISE_ABI_MINOR;
    host.log = [](void*, vise_log_level_t, vise_str_view_t m) { logs.emplace_back(m.data, m.len); };
    host.register_tick = [](void*, vise_tick_fn f, void*, vise_handle_t* h) { tick = f; h->id = 1; return VISE_OK; };
    host.unregister_tick = [](void*, vise_handle_t) { tick = nullptr; return VISE_OK; };
    host.query_capability = [](void*, vise_str_view_t, int32_t* p) { *p = 1; return VISE_OK; };
    host.invoke_native = invoke;
    host.is_menu_open = [](void*, int32_t* o) { *o = 0; return VISE_OK; };
    host.target_image = [](void*, vise_target_image_info_v1* i) { i->coff_timestamp = stamp; i->base_address = (uint64_t)image; i->image_size = kSize; return VISE_OK; };
    host.register_key = [](void*, vise_key_fn f, void*, vise_handle_t* h) { key = f; h->id = 3; return VISE_OK; };
    host.unregister_key = [](void*, vise_handle_t) { key = nullptr; return VISE_OK; };
    host.register_hook = [](void*, const vise_hook_desc_v1* d, vise_handle_t* h) {
        if (d->target_rva == refuse_hook) return VISE_ERR_ALREADY_REGISTERED;
        detours[d->target_rva] = (Handler*)d->detour;
        *d->original = (void*)(d->target_rva == 0x04BF4060 ? get_loudness : d->target_rva == 0x04BF8A10 ? set_volume : nothing);
        h->id = (uint32_t)d->target_rva; return VISE_OK;
    };
    host.unregister_hook = [](void*, vise_handle_t h) { detours.erase(h.id); return VISE_OK; };

    std::string dir = argv[1];
    dir = dir.substr(0, dir.find_last_of("\\/") + 1);
    const std::string ini = dir + "VolumePlus.ini";
    std::remove(ini.c_str());
    // vise_core.dll: hands out the table above.
    HMODULE core = LoadLibraryA((dir + "vise_core.dll").c_str());
    CHECK(core);
    *(void**)(void*)GetProcAddress(core, "table") = &ui;
    HMODULE sdl = LoadLibraryA((dir + "SDL3.dll").c_str());
    CHECK(sdl);
    pad = (uint32_t*)(void*)GetProcAddress(sdl, "buttons");
    HMODULE mod = LoadLibraryA(argv[1]);
    CHECK(mod);
    auto init = (vise_plugin_entry_fn)(void*)GetProcAddress(mod, "vise_plugin_init");
    auto shutdown = (vise_plugin_shutdown_fn)(void*)GetProcAddress(mod, "vise_plugin_shutdown");
    CHECK(init && shutdown);
    vise_plugin_info_v1 info{};
    // VISE runs its plugins inside this script of the game.
    run_script(0x5B5EEFFE);

    // Things that must keep it out.
    stamp = 1;
    CHECK(init(&host, &info) == VISE_OK && detours.empty() && !tick && logged("isn't build"));
    shutdown(&host);
    stamp = 0x6AF783D4; refuse_hook = 0x04BF8A10;
    CHECK(init(&host, &info) == VISE_OK && detours.empty() && !tick && logged("VolumeTiers"));
    shutdown(&host);
    refuse_hook = 0;
    CHECK(init(&host, &info) == VISE_OK && detours.size() == 7 && tick && key && logged("ready"));
    CHECK(file(ini).find("podcast = 10\r\n") != std::string::npos);

    // Nobody listens: the player's own setting stays.
    media() = 7;
    frames(); CHECK(media() == 7);
    press(VK_NEXT, 3); CHECK(media() == 7 && notices.empty());

    // Before VISE has our words, the button makes do with the game's three.
    car[0] = 0x33; car[1] = 0x44; car_on = true; car_station = on_demand; player_station = some_station;
    frames(0.2); CHECK(media() == 10);
    open_wheel(car); tab(2); CHECK(label_text == HIGH);
    frames(1.2); CHECK(logged("words for all five steps"));

    // The Triangle button with a podcast on: all five steps and round.
    open_wheel(car); tab(2);
    CHECK(((char*)wheel)[0x80] == 1 && ((char*)wheel)[0x81] == 1 && label_text == MAXIMUM && wheel[0x88 / 8] == 0x77);
    const uint32_t names[] = {VERYLOW, LOW, MEDIUM, HIGH, MAXIMUM};
    const int levels[] = {1, 3, 5, 8, 10};
    for (int round = 0; round < 2; ++round)
        for (int i = 0; i < 5; ++i) {
            button(car); CHECK(label_text == names[i]); frames(0.1); CHECK(media() == levels[i]);
        }
    CHECK(sets == 0 && car_volume == 0.75f && notices.empty()); // the car's radio didn't notice
    tab(1); CHECK(((char*)wheel)[0x80] == 0 && ((char*)wheel)[0x81] == 0);
    left_held = false; frames();

    // The very first wheel in a car: the tab is set up before the game says whose radio it is.
    {
        uint64_t other[2] = {0x35, 0x44};
        open_wheel(other); left_held = false; frames(); // somebody else's
        open_wheel(car, true, 2); CHECK(((char*)wheel)[0x80] == 0);
        frames(0.1); CHECK(((char*)wheel)[0x80] == 1 && ((char*)wheel)[0x81] == 1 && label_text == MAXIMUM);
        button(car); CHECK(label_text == VERYLOW); button(car); button(car); button(car); button(car);
        CHECK(label_text == MAXIMUM); frames(0.1); CHECK(media() == 10);
        left_held = false; frames();
    }

    // Straight into another car and onto the wheel, before the mod has noticed the car.
    car[0] = 0x36; open_wheel(car); tab(2); CHECK(((char*)wheel)[0x80] == 0);
    frames(0.3); CHECK(((char*)wheel)[0x80] == 1 && label_text == MAXIMUM);
    left_held = false; frames(); car[0] = 0x33; frames();

    // Music has the car's own volume, and a level next to it.
    car_station = some_station; frames(); CHECK(media() == 8);
    open_wheel(car); tab(2); CHECK(label_text == HIGH);
    const float volumes[] = {0.25f, 0.25f, 0.75f, 0.75f, 1.0f};
    for (int i : {4, 0, 1, 2, 3, 4, 0}) {
        button(car); CHECK(label_text == names[i] && car_volume == volumes[i]); frames(0.3); CHECK(media() == levels[i]);
    }
    CHECK(sets == 7);
    // The same volume again isn't a press.
    { uint64_t cell = 0, r = 0; const float same = 0.25f; std::memcpy(&cell, &same, 4); call(0x04BF8A10, {car[0], car[1], cell, 0}, &r); }
    frames(0.1); CHECK(media() == 1 && car_volume == 0.25f);

    // The On Demand tab: ours if the game leaves the button alone.
    tab(3); CHECK(((char*)wheel)[0x80] == 0);
    frames(0.1); CHECK(((char*)wheel)[0x80] == 1 && ((char*)wheel)[0x81] == 1 && label_text == MAXIMUM);
    triangle = true; frames(0.04); triangle = false; CHECK(label_text == VERYLOW);
    frames(0.3); CHECK(media() == 1); // still music, at its own level
    car_station = on_demand; frames(); CHECK(media() == 1);
    // The game sees the same press: counts once.
    triangle = true; frames(0.04); triangle = false; button(car); CHECK(label_text == LOW); frames(); CHECK(media() == 3);
    // Two presses that only the game sees count twice.
    button(car); button(car); CHECK(label_text == HIGH); frames(); CHECK(media() == 8 && sets == 8);
    // Back on the Radio tab, and closed: Triangle gets the player out of the car, no more.
    tab(2); frames(); tab(3); frames();
    left_held = false; frames(); triangle = true; frames(0.04); triangle = false; frames(); CHECK(media() == 8);
    // The game uses the button itself after all.
    game_uses_button = true;
    open_wheel(car); label_text = 0; tab(3); frames(); CHECK(((char*)wheel)[0x80] == 1 && label_text == 0 && logged("uses the button itself"));
    triangle = true; frames(0.04); triangle = false; frames(); CHECK(media() == 8);
    game_uses_button = false; left_held = false; frames();

    // A pad whose Left we can't see: the podcast button works all the same.
    const int before = media();
    open_wheel(car, false); tab(3); frames(1.0);
    CHECK(((char*)wheel)[0x80] == 1 && label_text == HIGH);
    triangle = true; frames(0.3); triangle = false; frames(); // held for a while: one press
    CHECK(label_text == MAXIMUM && media() == 10);
    triangle = true; frames(0.04); triangle = false; frames(); CHECK(label_text == VERYLOW && media() == 1);
    // The wheel is closed. Triangle gets the player out, and that's it, also the next time.
    gets_out = true; triangle = true; frames(0.1); triangle = false; frames(); CHECK(media() == 1);
    gets_out = false; triangle = true; frames(0.1); triangle = false; frames(); CHECK(media() == 1);
    // Where Left is seen, getting out doesn't matter as long as the wheel is open.
    gets_out = true; open_wheel(car); tab(3); frames();
    for (int i = 0; i < 3; ++i) { triangle = true; frames(0.1); triangle = false; frames(0.3); }
    CHECK(media() == before); gets_out = false; left_held = false; frames();

    CHECK(x_is_the_games());

    // To the podcasts, back to the radio and to the podcasts again: X keeps its own words.
    open_wheel(car); tab(3); frames(); tab(2); frames(); tab(3); frames(); CHECK(x_is_the_games());
    // A wheel that stays open when Left is let go: another tab shows that it's there.
    left_held = false; frames(1.0); triangle = true; frames(0.1); triangle = false; frames(); const int still = media();
    tab(2); tab(3); frames(); triangle = true; frames(0.1); triangle = false; frames(); CHECK(media() != still);
    for (int i = 0; i < 4; ++i) { triangle = true; frames(0.1); triangle = false; frames(0.3); }
    CHECK(media() == still && x_is_the_games());
    gets_out = true; triangle = true; frames(0.1); triangle = false; gets_out = false; frames(); CHECK(media() == still);

    // The keys: a step up or down, with a message of the game.
    press(VK_NEXT); CHECK(media() == 5 && notices.size() == 1 && notices[0] == "Podcast volume: Medium");
    press(VK_PRIOR, 1, VISE_KEY_MOD_CTRL); CHECK(media() == 5);
    press(VK_PRIOR, 20); CHECK(media() == 10 && notices.back() == "Podcast volume: Max");
    press(VK_NEXT, 20); CHECK(media() == 1 && notices.back() == "Podcast volume: Very low");
    car_station = some_station; frames(); CHECK(media() == 1);
    press(VK_PRIOR, 2); CHECK(media() == 5 && notices.back() == "Radio volume: Medium");

    // Talk radio: one more level, the same for both stations.
    car_station = wktt; frames(); CHECK(media() == 10);
    press(VK_NEXT); CHECK(media() == 8 && notices.back() == "Talk show volume: High");
    car_station = some_station; frames(); CHECK(media() == 5);
    car_station = wipe; frames(); CHECK(media() == 8);
    open_wheel(car); tab(2); CHECK(label_text == HIGH);
    button(car); frames(0.1); CHECK(label_text == MAXIMUM && media() == 10 && sets == 8);
    press(VK_NEXT, 2); CHECK(media() == 5);

    // The player moves the Media slider meanwhile, then gets out.
    media() = 9; frames(); CHECK(media() == 5);
    car[0] = car[1] = 0; car_on = false; left_held = false; frames(); CHECK(media() == 9);

    // On foot with headphones. The podcast sounds the same as in the car.
    wearing = true; ped_station = some_station; frames(); CHECK(media() == 8);
    press(VK_NEXT); CHECK(media() == 5);
    ped_station = on_demand; frames(); CHECK(media() == 1);
    open_wheel(ped); tab(2); CHECK(label_text == VERYLOW);
    button(ped); frames(0.1); CHECK(label_text == LOW && media() == 3 && sets == 8);
    ped_station = wktt; frames(); CHECK(media() == 5);
    ped_station = 0; player_station = on_demand; frames(); CHECK(media() == 3);
    player_station = some_station; frames(); CHECK(media() == 5);

    // Other scripts get the game's own answer.
    uint64_t other[2] = {0x99, 1}, r = 0; float v;
    car_volume = 0.25f;
    run_script(0xABCD);
    call(0x04BF4060, {ped[0], ped[1]}, &r); std::memcpy(&v, &r, 4); CHECK(v == 0.25f);
    // A radio that stands somewhere: the game's own button, five steps, its own volume. Media has nothing to do with it.
    wearing = false; frames(); CHECK(media() == 9);
    open_wheel(other); label_text = 0; tab(2); CHECK(((char*)wheel)[0x80] == 0 && label_text == LOW);
    const float standing[] = {0.1f, 0.25f, 0.5f, 0.75f, 1.0f};
    for (int i : {2, 3, 4, 0, 1, 2}) { button(other); CHECK(label_text == names[i] && car_volume == standing[i]); }
    CHECK(media() == 9);

    // TVs are only watched.
    { uint64_t cell = 0; const float quiet = 0.125f; std::memcpy(&cell, &quiet, 4);
      call(0x03C13210, {1, 2, 3, cell, 1}); call(0x03C13210, {1, 2, 3, cell, 1}); }
    CHECK(logged("a TV's volume is 0.125"));
    wearing = true; frames(); left_held = false; frames();

    // Remembered, in the file and after a restart.
    frames(4.0);
    CHECK(file(ini).find("podcast = 3\r\ntalk_shows = 5\r\nheadphones = 5\r\n") != std::string::npos);
    CHECK(file(ini).find("louder_key = PageUp\r\n") != std::string::npos);
    press(VK_PRIOR); CHECK(media() == 8);
    shutdown(&host);
    CHECK(media() == 9 && detours.empty() && !tick && !key);
    CHECK(file(ini).find("headphones = 8\r\n") != std::string::npos);
    CHECK(init(&host, &info) == VISE_OK && logged("podcasts at 3, talk shows at 5, headphones at 8"));
    ped_station = on_demand; frames(); CHECK(media() == 3);
    shutdown(&host); CHECK(media() == 9);

    for (auto& l : logs) std::printf("  %s\n", l.c_str());
    std::printf("fakegame: %d checks passed\n", checks);
    std::fflush(stdout);
    ExitProcess(0);
}
