/*
 * burnout-nx plugin interface, ABI 1 (2026-12-02, for beta-0.5.0; additions for 0.5.1 are marked "0.5.1").
 *
 * A plugin is native code built apart from the main program and loaded at start from a mod's folder
 * (mods/<folder>/, manifest mod.ini with kind = plugin). This header is the whole contract between the two. It is C,
 * so that neither side depends on the other's compiler, C++ library or object layouts.
 *
 * What a plugin is NOT: it is not sandboxed. It runs inside the game's process with the game's rights; a faulty
 * plugin can crash the game and a hostile one can do anything the game can. Install only plugins you trust.
 *
 * Rules of the interface
 *  - Loading: once, at start. Nothing is unloaded while the game runs; switching a plugin on or off needs a restart.
 *  - The module exports ONE function, bnx_plugin_main (on the Switch it is the module's entry point). It returns the
 *    plugin's descriptor and must do nothing else: no allocation, no host call (it has no host yet).
 *  - The host then checks the descriptor (ABI, sizes, id against the manifest) and calls init(host). init returns 0
 *    for success. Anything else, and the host drops everything the plugin registered and goes on without it.
 *  - Strings are UTF-8, NUL terminated. A pointer passed across the interface is valid only during the call it is
 *    passed in, unless a comment says otherwise: the receiver copies what it keeps.
 *  - Memory: whoever allocates frees. The one exception is file_read, whose buffer the plugin gives back with
 *    host->free. A plugin never frees a host pointer with its own allocator, nor the reverse.
 *  - Threads: a plugin makes none of its own. It asks the host (task_run) and uses the host's mutexes. Callbacks may
 *    arrive on any host thread; each group below says which. A plugin protects its own state.
 *  - Callbacks must not block for long and must not call back into the same service from inside one of its
 *    callbacks unless the comment allows it.
 *  - Compatibility: abi must match exactly. Within one ABI the host structure only grows at its end; a plugin checks
 *    host->size before it uses a function added later (BNX_HOST_HAS).
 *  - 0.5.1 added the music player's status and controls (music_status, music_control) and, at the end of
 *    BnxPageView, the plate's art and a media area (card_art, player). BnxPageView has no size word: the host hands
 *    view() its own zeroed structure, so a plugin built for 0.5.0 leaves the new fields empty, and a plugin that
 *    writes them must not run on a 0.5.0 host. Such a plugin says host_min = 0.5.1 in its manifest.
 *  - 0.5.2 added, at the end of BnxPageView, the panel layout (layout, row_action, alt_button, alt_action, panel) and
 *    two events (BNX_PAGE_HIGHLIGHT, BNX_PAGE_ALT). The same rule: a plugin that writes them says host_min = 0.5.2;
 *    a 0.5.1 plugin on a 0.5.2 host leaves them zero and gets the 0.5.1 picture. A plugin page is no longer a row of
 *    the game's menus: it opens from MODS > the mod > A (MOD OPTIONS); menu_label is kept for older hosts.
 */
#ifndef BNX_PLUGIN_H
#define BNX_PLUGIN_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BNX_PLUGIN_ABI 1u

/* ---- Small fixed types ------------------------------------------------------------------------------------------ */

enum { BNX_LOG_INFO = 0, BNX_LOG_WARN = 1, BNX_LOG_ERROR = 2 };

typedef struct BnxMutex BnxMutex; /* the host's; opaque */

/* A music file's tags, as the host's decoder reads them. Empty strings where the file has none. */
typedef struct BnxTrackTags {
  char title[256];
  char artist[256];
  char album[256];
} BnxTrackTags;

/* What to play when the game starts a song (music.choose). */
typedef struct BnxSongChoice {
  uint32_t as_asked;  /* 1: play the game's own song, exactly as without a plugin (the rest is ignored) */
  uint32_t silence;   /* 1: nothing to play: the player idles until music_reevaluate() */
  uint32_t mod_file;  /* 1: path is a file in the plugin's own folder (mod-relative); 0: path is a game path */
  int32_t requested;  /* the game's song number it asked for (filled by the host before choose), -1 if none */
  char path[1024];
  char id[192];       /* the plugin's own stable name for the song; handed back in on_song_failed */
  char title[256];
  char artist[256];
  char album[256];
} BnxSongChoice;

/* The music service's callbacks. All may be called on the game's threads or the audio loader's; none on the audio
 * mixing thread. choose, current_eligible and has_eligible are called with the player's lock held: they must not call
 * music_reevaluate (ask for it from another callback or a task instead). */
typedef struct BnxMusicChooser {
  uint32_t size; /* sizeof(BnxMusicChooser) */
  /* One of the game's own songs, as the game lists it (its number, its file, its names). Called once per song. */
  void (*on_original)(void* user, int32_t number, const char* game_path, const char* title, const char* artist,
                      const char* album);
  /* The game starts a song. Fill *out (it arrives zeroed, with as_asked = 1 and requested set). */
  void (*choose)(void* user, const char* game_path, BnxSongChoice* out);
  /* The song chosen last could not be opened or decoded. */
  void (*on_song_failed)(void* user, const char* id, const char* why);
  /* The player's state after any change. */
  void (*on_player_state)(void* user, uint32_t playing, uint32_t paused, uint32_t parked);
  /* May the song playing go on (after the plugin asked for a re-evaluation)? 0: it is replaced by the next choice. */
  uint32_t (*current_eligible)(void* user);
  /* Is there anything to play at all? 0: the player parks. */
  uint32_t (*has_eligible)(void* user);
  /* A song started (the choice as given, after the host resolved it). */
  void (*on_song_started)(void* user, const BnxSongChoice* song);
  /* The game's own on/off switch of one of its songs changed, or was read for the first time (EA TRAX; see
   * original_enabled). May be NULL. */
  void (*on_original_enabled)(void* user, int32_t number, uint32_t enabled);
} BnxMusicChooser;

/* 0.5.1: the music player as it is now. Set size before the call. Times are of the song as heard. */
typedef struct BnxMusicStatus {
  uint32_t size;        /* sizeof(BnxMusicStatus) */
  uint32_t playing;     /* the game's player is playing (a song may still be loading: see loaded) */
  uint32_t paused;      /* held, by the game (its own pause) or by BNX_MUSIC_PAUSE */
  uint32_t user_paused; /* held by BNX_MUSIC_PAUSE */
  uint32_t loaded;      /* a song is open and decoding */
  uint32_t elapsed_ms;
  uint32_t duration_ms; /* 0: not known */
} BnxMusicStatus;

/* 0.5.1: what music_control can do. The game's player has no seek and no "previous": for "previous" a chooser asks
 * for BNX_MUSIC_NEXT and answers the choose() that follows with the earlier song.
 *  NEXT: the song ends now, as at its own end (the game then starts its next one). 0 when nothing is playing.
 *  PAUSE / RESUME: the sound is held and let go. The game's own player state is not touched, so the game's pause
 *  and continue work over it as before; a hold ends by itself when another song starts. */
enum { BNX_MUSIC_NEXT = 1, BNX_MUSIC_PAUSE = 2, BNX_MUSIC_RESUME = 3 };

/* ---- Pages (the plugin's screen in the game's menus) ----------------------------------------------------------- */

enum {
  BNX_ROW_DIM = 1u << 0,      /* drawn grey (cannot be used) */
  BNX_ROW_MARK = 1u << 1,     /* a "playing now" mark before the text */
  BNX_ROW_SELECTOR = 1u << 2, /* footer rows: drawn with < > (Left / Right change it) */
};

typedef struct BnxPageRow {
  const char* text;  /* the row's name */
  const char* tag;   /* a short grey word in the middle column, or NULL */
  const char* value; /* the right column, or NULL */
  uint32_t flags;
} BnxPageRow;

typedef struct BnxPageCard { /* the small "now playing" plate at the bottom left */
  uint32_t show;
  const char* heading; /* above the plate */
  const char* badge;   /* two or three letters in the disc */
  const char* line[3];
  const char* corner;  /* a small word in the corner, or NULL */
} BnxPageCard;

/* 0.5.1: the media area beside the plate: a state word, the song's time with a bar when its length is known, and
 * up to three buttons of the pad with their prompts. A press arrives as BNX_PAGE_BUTTON with the button's index. */
typedef struct BnxPagePlayer {
  uint32_t show;
  uint32_t paused;       /* draws the pause mark, else the play mark */
  uint32_t elapsed_ms;
  uint32_t duration_ms;  /* 0: not known: the elapsed time alone, no bar */
  const char* state;     /* "PLAYING", "PAUSED", ... or NULL */
  const char* button[3]; /* game button names ("X", "Y", "LB", "RB", "LT", "RT"); NULL: unused */
  const char* action[3]; /* their prompts ("PAUSE", "PREVIOUS", "NEXT") */
  uint32_t dim[3];       /* 1: shown grey (it would do nothing now) */
} BnxPagePlayer;

enum { BNX_CARD_ART_PLAIN = 0, BNX_CARD_ART_TRAX = 1 };

/* 0.5.2: the right-hand panel of BNX_PAGE_LAYOUT_PANEL: a heading strip, a picture, a source word and three lines,
 * the player (BnxPagePlayer) under them, and one line of note.
 * The picture: art_key names it (0: no picture: the host draws its placeholder, the game's EA disc). When the host
 * has no texture for a key yet it reads art_rgba (art_width x art_height x 4 bytes, RGBA, 512 x 512 at most) during
 * this view() call only, and keeps the texture under that key; a key is never read twice, so a plugin hands the
 * same pixels under the same key every time. art_badge: the small EA badge at the picture's bottom left. */
enum { BNX_PAGE_LAYOUT_LIST = 0, BNX_PAGE_LAYOUT_PANEL = 1 };
typedef struct BnxPagePanel {
  uint32_t show;
  const char* heading;  /* "NOW PLAYING", "SELECTED" */
  const char* source;   /* "EA TRAX", "CUSTOM" */
  const char* line[3];  /* artist, song, album */
  const char* note;     /* one line under the player ("NOW PLAYING: ..."), or NULL */
  uint64_t art_key;
  uint32_t art_width, art_height;
  const uint8_t* art_rgba;
  uint32_t art_badge;
} BnxPagePanel;

typedef struct BnxPageView {
  const char* heading_text; /* the three column headings (NULL: none) */
  const char* heading_tag;
  const char* heading_value;
  uint32_t rows;            /* the scrolling list */
  uint32_t footers;         /* fixed rows under the list (their indexes follow the list's: rows, rows + 1, ...) */
  const char* empty_text;   /* shown when rows is 0 */
  const char* note;         /* one line under the footers, or NULL */
  BnxPageCard card;
  const char* shortcut_button; /* a game button name ("LT") the page takes as BNX_PAGE_SHORTCUT, or NULL */
  const char* shortcut_action; /* its prompt ("PLAYBACK") */
  /* -- 0.5.1 (see the rules at the top: host_min = 0.5.1 for a plugin that writes these) -- */
  uint32_t card_art;     /* BNX_CARD_ART_TRAX: the plate is drawn with the game's own EA TRAX plate where the
                            player's game files give it (else the plain plate, as BNX_CARD_ART_PLAIN) */
  BnxPagePlayer player;
  /* -- 0.5.2 (host_min = 0.5.2 for a plugin that writes these) -- */
  uint32_t layout;          /* BNX_PAGE_LAYOUT_PANEL: the list in a frame on the left, the panel (BnxPagePanel) on the
                               right, the prompts in a bar at the bottom. 0: the 0.5.1 picture (plate bottom left). */
  const char* row_action;   /* A's prompt on a list row ("PLAY SONG"); NULL: "CHANGE" */
  const char* alt_button;   /* a second action on the chosen list row ("Y"), sent as BNX_PAGE_ALT; NULL: none */
  const char* alt_action;   /* its prompt ("ON / OFF") */
  BnxPagePanel panel;
} BnxPageView;

enum { BNX_PAGE_ACTIVATE = 1, BNX_PAGE_LEFT = 2, BNX_PAGE_RIGHT = 3, BNX_PAGE_SHORTCUT = 4, BNX_PAGE_OPENED = 5,
       BNX_PAGE_CLOSED = 6,
       BNX_PAGE_BUTTON = 7, /* 0.5.1: index is the BnxPagePlayer button's (0 to 2), not a row */
       BNX_PAGE_HIGHLIGHT = 8, /* 0.5.2: the chosen row is now `index` (sent at the opening and at every move) */
       BNX_PAGE_ALT = 9        /* 0.5.2: alt_button on the chosen row */ };

/* A page. The host draws it and owns the pad while it is open; the plugin only describes it. All three callbacks
 * come on the host's drawing thread. The strings a callback hands out must stay valid until the next call of any
 * callback of the same page (the host copies them at once). */
typedef struct BnxPage {
  uint32_t size;          /* sizeof(BnxPage) */
  const char* id;         /* stable, lower case */
  const char* menu_label; /* the row in the game's Pause > Options, upper case, 14 characters at most */
  const char* title;      /* under PAUSED, e.g. "[JUKEBOX]" */
  void* user;
  void (*view)(void* user, BnxPageView* out);                 /* a few times a second while open */
  void (*row)(void* user, uint32_t index, BnxPageRow* out);   /* list rows 0..rows-1, then the footers */
  void (*event)(void* user, uint32_t event, uint32_t index);  /* index: the chosen row (list or footer) */
} BnxPage;

/* ---- The host ---------------------------------------------------------------------------------------------------- */

typedef void (*BnxTaskFn)(void* user);
typedef void (*BnxDirFn)(void* user, const char* relative_path, uint64_t size, uint32_t is_dir);

typedef struct BnxHost {
  uint32_t abi;  /* BNX_PLUGIN_ABI */
  uint32_t size; /* sizeof(BnxHost) as the host was built */
  const char* host_name;    /* "burnout-nx" */
  const char* host_version; /* "0.5.0" */
  const char* platform;     /* "switch" or "windows" */

  /* Every function below takes the BnxHost it was read from as its first argument: that is how the host knows which
   * plugin is calling (each plugin is handed its own BnxHost). */

  /* -- Core (any thread) -- */
  void (*log)(const struct BnxHost* host, int level, const char* text);
  void* (*alloc)(const struct BnxHost* host, size_t size); /* 16-byte aligned; NULL when out of memory */
  void (*free)(const struct BnxHost* host, void* p);
  uint64_t (*time_ms)(const struct BnxHost* host);   /* a steady clock */
  uint64_t (*random)(const struct BnxHost* host);    /* 64 random bits (for seeds) */

  /* -- Threads -- */
  BnxMutex* (*mutex_create)(const struct BnxHost* host);
  void (*mutex_destroy)(const struct BnxHost* host, BnxMutex* m);
  void (*mutex_lock)(const struct BnxHost* host, BnxMutex* m);
  void (*mutex_unlock)(const struct BnxHost* host, BnxMutex* m);
  /* Runs fn(user) once on a host worker thread. 0 when the task could not be queued. Tasks of one plugin run one
   * at a time, in the order asked. */
  uint32_t (*task_run)(const struct BnxHost* host, BnxTaskFn fn, void* user);

  /* -- The plugin's own folder (mods/<folder>/). Paths are relative to it, with '/', no "..", no drive or root. -- */
  /* The whole file. *data is the host's (give it back with free), *size its length. 0 on failure. */
  uint32_t (*file_read)(const struct BnxHost* host, const char* relative_path, void** data, size_t* size);
  /* Written beside and renamed over, so a power cut leaves the old file or the new one. Folders are made. */
  uint32_t (*file_write)(const struct BnxHost* host, const char* relative_path, const void* data, size_t size);
  /* Every entry under a folder (recursive: 1 = all depths), one call of fn each. 0 when the folder cannot be read. */
  uint32_t (*dir_list)(const struct BnxHost* host, const char* relative_path, uint32_t recursive, BnxDirFn fn, void* user);
  uint32_t (*dir_make)(const struct BnxHost* host, const char* relative_path);
  /* The folder as the player sees it ("sdmc:/switch/burnout-nx/mods/jukebox"), for messages. Valid for the run. */
  const char* (*folder_display)(const struct BnxHost* host);

  /* -- Music (the console's music player, which plays the game's soundtrack) -- */
  /* Can the host play this file of the plugin's folder (FLAC, WAV)? Fills its tags. 0 with a reason in error. */
  uint32_t (*track_probe)(const struct BnxHost* host, const char* relative_path, BnxTrackTags* tags, char* error, size_t error_size);
  /* One chooser for the run; chooser and user must stay valid for the run. 0 when another plugin holds it. */
  uint32_t (*music_set_chooser)(const struct BnxHost* host, const BnxMusicChooser* chooser, void* user);
  /* Something changed (a mode, a switch, the library): the host asks current_eligible / has_eligible and replaces
   * or restarts the song as needed. Any thread except inside choose / current_eligible / has_eligible. */
  void (*music_reevaluate)(const struct BnxHost* host);
  /* The game's own on/off switch of its song `number` (EA TRAX). get: 1 on, 0 off, -1 not known yet. set: 1 when
   * the game took it. The game saves it with the player's profile as it always has. */
  int32_t (*original_enabled)(const struct BnxHost* host, int32_t number);
  uint32_t (*set_original_enabled)(const struct BnxHost* host, int32_t number, uint32_t enabled);

  /* -- The game's memory (for game-specific plugins; addresses are the game's own) -- */
  uint32_t (*guest_read)(const struct BnxHost* host, uint32_t address, void* dst, uint32_t size);        /* 0: not a readable range */
  uint32_t (*guest_write)(const struct BnxHost* host, uint32_t address, const void* src, uint32_t size); /* 0: not a writable range */
  uint32_t (*guest_alloc)(const struct BnxHost* host, uint32_t size);                                    /* the address, 0 on failure; never freed */

  /* -- Pages -- */
  /* page and everything it points to must stay valid for the run. 0 when the page cannot be added. */
  uint32_t (*page_register)(const struct BnxHost* host, const BnxPage* page);

  /* -- 0.5.1: the music player's state and controls (check with BNX_HOST_HAS) -- */
  /* Fills *out (out->size set by the caller). 0 when there is no player. Any thread; cheap (no lock, no file). */
  uint32_t (*music_status)(const struct BnxHost* host, BnxMusicStatus* out);
  /* One of BNX_MUSIC_*. 1 when it was done. Any thread except inside choose / current_eligible / has_eligible. */
  uint32_t (*music_control)(const struct BnxHost* host, uint32_t action);
} BnxHost;

#define BNX_HOST_HAS(host, member) \
  ((host)->size >= offsetof(BnxHost, member) + sizeof((host)->member) && (host)->member != NULL)

/* ---- The plugin -------------------------------------------------------------------------------------------------- */

typedef struct BnxPluginInfo {
  uint32_t abi;  /* BNX_PLUGIN_ABI the plugin was built for */
  uint32_t size; /* sizeof(BnxPluginInfo) */
  const char* id;      /* must equal the manifest's id */
  const char* name;
  const char* version; /* the plugin's own */
  uint32_t host_size_min; /* the smallest BnxHost.size the plugin can work with */
  uint32_t reserved;
  int32_t (*init)(const BnxHost* host); /* 0: running */
  void (*shutdown)(void);               /* at the game's exit; may be NULL; not called after a failed init */
} BnxPluginInfo;

/* The one export. `host_abi` is the host's BNX_PLUGIN_ABI: a plugin that cannot serve it returns NULL. */
typedef const BnxPluginInfo* (*BnxPluginMainFn)(uint32_t host_abi);
#define BNX_PLUGIN_MAIN_NAME "bnx_plugin_main"

#if defined(_WIN32)
#define BNX_PLUGIN_EXPORT __declspec(dllexport)
#else
#define BNX_PLUGIN_EXPORT __attribute__((visibility("default"), used))
#endif

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* BNX_PLUGIN_H */
