// burnout-nx (2026-12-02, release 0.5.0): which tab of the ACHIEVEMENTS page each of the game's achievements is on
// (burnout_mod_pages.cpp). Keyed by the achievement's own id (the game's XDBF, ids 58 to 93: 36 achievements,
// 1000 G). The page only sorts by this table: ids, save bits, unlock conditions and G values are the game's and are
// not touched. An id that is not here (another build of the game) is shown on the REGULAR tab and named in the log.
//
// REGULAR: the requirement can be met without the online service. ONLINE ONLY: the requirement names the online
// service (an online event, an online rival, Burnout Clips). Sorted by reading every definition's requirement text;
// docs/achievements-page.md has the reason for each id and the cases that are not certain.
// tools/check_achievement_categories.py checks this table (every id once) against a local copy of the game.
#pragma once

#include <cstdint>

namespace burnout::achievements {

enum Category : int { kRegular = 0, kOnlineOnly = 1 };

struct CategoryEntry {
  uint32_t id;
  Category category;
};

// clang-format off
inline constexpr CategoryEntry kCategories[] = {
    {58, kOnlineOnly},  // take part in an online event
    {59, kOnlineOnly},  // a takedown online (makes an online rival)
    {60, kRegular},     // a rank's events all perfect
    {61, kRegular},     // a rank's events all perfect
    {62, kOnlineOnly},  // settle a score online
    {63, kOnlineOnly},  // recommend a Burnout Clip
    {64, kOnlineOnly},  // share a Burnout Clip
    {65, kRegular},     // three revenge takedowns in one event (the text names no online play; see the doc)
    {66, kOnlineOnly},  // five in a row on one online rival
    {67, kRegular},     // five rivals in one crashbreaker (the text names no online play; see the doc)
    {68, kRegular},     // two vertical takedowns in a race
    {69, kRegular},     // a rank's events all perfect
    {70, kOnlineOnly},  // 30 wins for one team in online Road Rage
    {71, kRegular},     // a rank's events all perfect
    {72, kOnlineOnly},  // 40 crash events won online
    {73, kOnlineOnly},  // 50 takedowns online
    {74, kRegular},     // 250 takedowns (the text names no online play)
    {75, kRegular},     // a rank's events all perfect
    {76, kRegular},     // 1,000 takedowns (the text names no online play)
    {77, kRegular},     // an event type all perfect
    {78, kRegular},     // an event type all perfect
    {79, kOnlineOnly},  // 50 races won online
    {80, kRegular},     // a rank's events all perfect
    {81, kRegular},     // all signature takedowns
    {82, kRegular},     // an event type all perfect
    {83, kRegular},     // an event type all perfect
    {84, kRegular},     // a rank's events all perfect
    {85, kRegular},     // an event type all perfect
    {86, kRegular},     // an event type all perfect
    {87, kOnlineOnly},  // 100 scores settled with one online rival
    {88, kRegular},     // a rank's events all perfect
    {89, kOnlineOnly},  // ahead of all five rivals in an online lobby
    {90, kRegular},     // a rank's events all perfect
    {91, kRegular},     // a rank's events all perfect
    {92, kOnlineOnly},  // a clip in the top downloads
    {93, kRegular},     // every event perfect
};
// clang-format on

// The tab of this id, -1 when the table does not have it.
constexpr int CategoryOf(uint32_t id) {
  for (const CategoryEntry& e : kCategories)
    if (e.id == id) return int(e.category);
  return -1;
}

}  // namespace burnout::achievements
