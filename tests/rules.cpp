// g++ -std=c++20 -Wall -Wextra -o rules tests/rules.cpp && ./rules
#include "../src/levels.hpp"

#include <cstdlib>

using namespace volume_plus;

#define CHECK(...) \
    do { \
        ++checks; \
        if (!(__VA_ARGS__)) { \
            std::printf("line %d: %s\n", __LINE__, #__VA_ARGS__); \
            std::exit(1); \
        } \
    } while (0)

int main()
{
    int checks = 0;

    // The wheel's button goes round, whatever level the keys left behind.
    for (int level = 0; level <= kMost; ++level) {
        const int tier = tier_of_level(level);
        CHECK(tier_of_volume(kTierVolume[tier]) == tier);
        CHECK(level == 0 || tier_of_level(level) >= tier_of_level(level - 1));
    }
    for (int tier = 0; tier < kTiers; ++tier)
        CHECK(tier_of_level(kTierLevel[tier]) == tier);
    int level = 1;
    for (const int next : {3, 5, 8, 10, 1}) { // all the way round
        level = kStepLevel[next_step(step_of_level(level))];
        CHECK(level == next);
    }
    CHECK(step_of_level(0) == 0 && step_of_level(4) == 1 && step_of_level(9) == 3);
    for (int step = 0; step < kSteps; ++step)
        CHECK(step_of_volume(kStepVolume[step]) == step);
    CHECK(move_level(10, 1) == 10 && move_level(1, -1) == 1 && move_level(0, -1) == 0 && move_level(0, 1) == 1);
    CHECK(move_level(6, 1) == 8 && move_level(6, -1) == 5 && move_level(10, -2) == 5 && move_level(1, 20) == 10);
    CHECK(joaat("adder") == 0xB779A091u);

    CHECK(kind_of(joaat("radio_media_player")) == Kind::Podcast && kind_of(joaat("radio_wktt")) == Kind::Talk);
    CHECK(kind_of(joaat("radio_the_wipe")) == Kind::Talk && kind_of(joaat("radio_flash_fm")) == Kind::Music && kind_of(0) == Kind::Music);

    // Cars.
    Cars cars;
    const Entity a{1, 2}, b{3, 4};
    CHECK(cars.level(a, 1) == 8);
    cars.set(a, 1, 6);
    CHECK(cars.level(a, 1) == 6 && cars.level(b, 2) == 10);
    CHECK(cars.level(a, 0) == 3 && cars.level(a, 1) == 8); // the game changed it
    cars.set(b, 2, 14);
    CHECK(cars.level(b, 2) == 10);
    cars.set(b, 2, -1);
    CHECK(cars.level(b, 2) == 0);
    for (uint64_t i = 10; i < 200; ++i)
        CHECK(cars.level({i, 0}, 1) == 8);
    CHECK(cars.level(b, 2) == 10); // long forgotten

    // The player's own setting always comes back.
    Media m;
    CHECK(m.turn(7, -1) == 7);
    CHECK(m.turn(7, 3) == 3 && m.turn(3, 3) == 3 && m.turn(3, 10) == 10 && m.turn(10, -1) == 7);
    CHECK(m.turn(7, -1) == 7);
    CHECK(m.turn(7, 3) == 3 && m.turn(5, 3) == 3 && m.turn(3, -1) == 5); // changed while listening
    CHECK(m.turn(5, 3) == 3 && m.turn(9, -1) == 9);                       // ... and stopped in the same moment

    // The file.
    std::vector<std::string> wrong;
    CHECK(read_settings(kDefaultFile, wrong) == Settings{} && wrong.empty());
    Settings s = read_settings("\xEF\xBB\xBF[x]\r\nPodcast=4\r\nheadphones = 11\r\nlouder_key = num5\r\nquieter_key = "
                               "Hello\r\nshow_level = No\r\nfoo = 1\r\nbar\r\n",
                               wrong);
    CHECK(s.levels == Levels{4, 10, 8} && s.louder == 0x65 && s.quieter == 0x22 && !s.show_level);
    CHECK(wrong.size() == 4 && wrong[0] == "line 3: headphones goes from 0 to 10" &&
          wrong[1] == "line 5: there is no key called hello" && wrong[2] == "line 7: there is no setting called foo" &&
          wrong[3] == "line 8: expected name = value");
    uint32_t key = 0;
    CHECK(key_code("f12", key) && key == 0x7B && key_code("f", key) && key == 'F' && key_code("7", key) && key == '7');
    CHECK(key_code("0xdb", key) && key == 0xDB && key_code("none", key) && key == 0);
    CHECK(!key_code("f25", key) && !key_code("f0", key) && !key_code("0x", key) && !key_code("num10", key) && !key_code("", key));

    const std::string mine = "; my notes\r\npodcast = 1\r\nlouder_key = F9\r\nTalk_Shows = 3\r\nheadphones=2";
    const std::string after = write_levels(mine, {7, 5, 0});
    CHECK(after == "; my notes\r\npodcast = 7\r\nlouder_key = F9\r\ntalk_shows = 5\r\nheadphones = 0\n");
    CHECK(write_levels(after, {7, 5, 0}) == after);
    CHECK(write_levels("", {1, 4, 2}) == "podcast = 1\ntalk_shows = 4\nheadphones = 2\n");
    wrong.clear();
    s = read_settings(write_levels(kDefaultFile, {0, 6, 9}), wrong);
    CHECK(s.levels == Levels{0, 6, 9} && wrong.empty());

    std::printf("rules: %d checks passed\n", checks);
}
