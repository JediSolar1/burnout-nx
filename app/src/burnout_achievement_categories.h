// burnout-nx (2026-12-02, release 0.5.0): which tab of the ACHIEVEMENTS page each of the game's achievements is on
// (burnout_mod_pages.cpp). Keyed by the achievement's own id (the game's XDBF, ids 58 to 93: 36 achievements,
// 1000 G). The page only sorts by this table: ids, save bits, unlock conditions and G values are the game's and are
// not touched. An id that is not here (another build of the game) is shown on the EVENTS tab and named in the log.
//
// Four tabs since 0.2.0 (the owner's sorting): RANKS (a rank's events all perfect), EVENTS (an event type all perfect,
// and every event), TAKEDOWNS, ONLINE (the requirement names the online service: an online event, an online rival,
// Burnout Clips). docs/achievements-page.md has the reason for each id and the cases that are not certain.
// tools/check_achievement_categories.py checks this table (every id once) against a local copy of the game.
#pragma once

#include <cstdint>

namespace burnout::achievements {

enum Category : int { kRanks = 0, kEvents, kTakedowns, kOnline, kCategoryCount };

struct CategoryEntry {
  uint32_t id;
  Category category;
};

// clang-format off
inline constexpr CategoryEntry kCategories[] = {
    {58, kOnline},     // take part in an online event
    {59, kOnline},     // a takedown online (makes an online rival)
    {60, kRanks},      // a rank's events all perfect
    {61, kRanks},      // a rank's events all perfect
    {62, kOnline},     // settle a score online
    {63, kOnline},     // recommend a Burnout Clip
    {64, kOnline},     // share a Burnout Clip
    {65, kTakedowns},  // three revenge takedowns in one event (the text names no online play; see the doc)
    {66, kOnline},     // five in a row on one online rival
    {67, kTakedowns},  // five rivals in one crashbreaker (the text names no online play; see the doc)
    {68, kTakedowns},  // two vertical takedowns in a race
    {69, kRanks},      // a rank's events all perfect
    {70, kOnline},     // 30 wins for one team in online Road Rage
    {71, kRanks},      // a rank's events all perfect
    {72, kOnline},     // 40 crash events won online
    {73, kOnline},     // 50 takedowns online
    {74, kTakedowns},  // 250 takedowns (the text names no online play)
    {75, kRanks},      // a rank's events all perfect
    {76, kTakedowns},  // 1,000 takedowns (the text names no online play)
    {77, kEvents},     // an event type all perfect
    {78, kEvents},     // an event type all perfect
    {79, kOnline},     // 50 races won online
    {80, kRanks},      // a rank's events all perfect
    {81, kTakedowns},  // all signature takedowns
    {82, kEvents},     // an event type all perfect
    {83, kEvents},     // an event type all perfect
    {84, kRanks},      // a rank's events all perfect
    {85, kEvents},     // an event type all perfect
    {86, kEvents},     // an event type all perfect
    {87, kOnline},     // 100 scores settled with one online rival
    {88, kRanks},      // a rank's events all perfect
    {89, kOnline},     // ahead of all five rivals in an online lobby
    {90, kRanks},      // a rank's events all perfect
    {91, kRanks},      // a rank's events all perfect
    {92, kOnline},     // a clip in the top downloads
    {93, kEvents},     // every event perfect
};
// clang-format on

// The tab of this id, -1 when the table does not have it.
constexpr int CategoryOf(uint32_t id) {
  for (const CategoryEntry& e : kCategories)
    if (e.id == id) return int(e.category);
  return -1;
}

}  // namespace burnout::achievements
