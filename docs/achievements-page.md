# The ACHIEVEMENTS page (0.5.0)

The game's 36 achievements on a page in the game's own manner, with two tabs: REGULAR and ONLINE ONLY. It replaces
the green list of the overlay menu that the ACHIEVEMENTS rows opened up to 0.4.2.

## Where it is

| What | File |
| --- | --- |
| The page (drawing, input, the lists) | `app/src/burnout_mod_pages.cpp`, `Page::kAchievements` |
| The category of each achievement id | `app/src/burnout_achievement_categories.h` |
| The rows that open it | `app/src/burnout_menu_patch.cpp`: Pause > Options > ACHIEVEMENTS (option 19013), Driver Details > Settings > ACHIEVEMENTS (option 19015, new in 0.5.0 so the page knows its heading; menu patch version 5) |
| The overlay menu's Achievements tab | `app/src/game_menu.cpp`: it shows the count and opens the same page with the confirm button. It has no list of its own any more. |
| The check of the table | `tools/check_achievement_categories.py` |

## What it reuses

Nothing about the achievements themselves is new. The page reads:

- the definitions (id, name, both descriptions, G value, image id) from the SDK's `AchievementManager::ListAchievements()`,
  which reads them from the game's own data;
- the unlock state from `AchievementManager::IsUnlocked(id)`, the same store the notifications and the tracking hooks
  write;
- the pictures from `rex::ui::AchievementIconCache`, the cache the overlay used.

The list is read when the page opens and again when the manager reports an unlock (its unlock callback sets a flag).
Nothing is read from disk per frame, nothing is written, and the save format is unchanged. Ids, save bits, unlock
conditions and G values are not touched: the page only sorts.

## Controls

L and R change the tab (two tabs, so both go to the other one). Up and down (d-pad or left stick) move the selection
with the menus' key repeat and stop at the first and the last row. B goes back to the menu the page was opened
from, its row still chosen. The game's input is held while the page is open. Each tab keeps its own selection and
scroll position while the page stays open.

The whole game's progress (unlocked count of the total, earned G of the total, and a bar of count over total) is at
the top right and is the same on both tabs. Each tab's own count is in its subtitle.

## The categories

REGULAR holds the achievements whose requirement can be met without the online service. ONLINE ONLY holds those whose
requirement names it: an online event, an online rival, or Burnout Clips. The sorting was made by reading the
requirement text of all 36 definitions, not from the six rows of the concept picture.

| Ids | Tab | Why |
| --- | --- | --- |
| 60, 61, 69, 71, 75, 80, 84, 88, 90, 91 | REGULAR | All events of one rank with the best rating (World Tour). |
| 77, 78, 82, 83, 85, 86 | REGULAR | All events of one type with the best rating. |
| 93 | REGULAR | Every event with the best rating. |
| 81 | REGULAR | All signature takedowns (World Tour tracks). |
| 68 | REGULAR | Two vertical takedowns in a race. |
| 65, 67 | REGULAR | See "Not certain" below. |
| 74, 76 | REGULAR | Takedown totals (250 and 1,000). See "Not certain" below. |
| 58 | ONLINE ONLY | Take part in an online event. |
| 59, 62, 66, 87 | ONLINE ONLY | Online rivals: the first takedown online, a score settled online, five in a row on one rival, 100 scores settled with one rival. |
| 70, 72, 73, 79 | ONLINE ONLY | Totals counted online: team Road Rage wins, crash events won, takedowns, races won. |
| 89 | ONLINE ONLY | Ahead of all rivals in an online lobby. |
| 63, 64, 92 | ONLINE ONLY | Burnout Clips: recommend one, share one, have one among the most downloaded. |

Totals, checked against the game by `tools/check_achievement_categories.py --game <image>`: 23 REGULAR (700 G) and
13 ONLINE ONLY (300 G), 36 achievements and 1000 G, every id in exactly one category.

### Not certain

These are on the REGULAR tab because their requirement text names no online play. The code that awards them was not
traced, so the tab is a reading of the text, not proof that they can be earned offline:

- **65** (three revenge takedowns in one event) and **67** (five rivals caught by one crashbreaker). Revenge takedowns
  and crashbreaker races exist offline, but the wording is close to the online rival achievements'.
- **74** and **76** (250 and 1,000 takedowns). The text does not say where they are counted; 73 (50 takedowns) says
  online, these do not.
- **66** (five in a row on one rival) is on ONLINE ONLY because it names the rival system, which is the online one.

If an award is traced later and one of these turns out wrong, change its line in
`burnout_achievement_categories.h`; nothing else depends on it.

An id that is not in the table (another build of the game) is shown on the REGULAR tab and named in the log line
`[pages] achievements: ...`.

## Online

The port has no online service, so the ONLINE ONLY achievements cannot be earned in it. The page says so in one line
under that tab's list. The list stays whole, nothing is unlocked for the player, and an unlock that is already in the
profile is shown as unlocked.

## Testing

Test runs open the page without a menu: `mod_pages_test_open = "achievements"` opens it 20 s after the start (or at
the second `mod_pages_test_open_at` gives), and
`mod_pages_test_keys` presses keys on it (`U D` up and down, `Q E` for L and R, `B` back). Unlock states for
screenshots come from a profile folder made for the test (the run's own user data folder), never from the player's.

The PC build cannot show the port's pages (docs/burnout-notes.md, "The port's pages cannot be seen in the PC
build"): on PC the page is tested by its log lines, and its look in the emulator or on the console.

State on 2026-12-02: see `docs/burnout-progress.md` for what was built and run.
