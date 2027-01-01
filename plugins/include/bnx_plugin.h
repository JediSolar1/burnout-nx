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
  /* -- MP-B 0.3.1 (styled pages, BnxPageView.style; host_min = 0.5.8 for a plugin that writes these) -- */
  BNX_ROW_HEADING = 1u << 3,  /* a section's heading: text, and tag / value as its column titles; never chosen */
  BNX_ROW_CENTER = 1u << 4,   /* the text centred across the row (GAME OPTIONS, BACK) */
  BNX_ROW_GOOD = 1u << 5,     /* the status is good (a green dot or badge) */
  BNX_ROW_WARN = 1u << 6,     /* ... or in between (amber) */
  BNX_ROW_BAD = 1u << 7,      /* ... or bad (red) */
  BNX_ROW_INFO = 1u << 8,     /* a small grey line of information; never chosen */
  BNX_ROW_BUTTON = 1u << 9,   /* MP-B 0.3.2: a centred row drawn as a framed band whether chosen or not */
};
typedef struct BnxPageRow {
  const char* text;  /* the row's name */
  const char* tag;   /* a short grey word in the middle column, or NULL */
  const char* value; /* the right column, or NULL */
  uint32_t flags;
  /* -- MP-B 0.3.1 (the host hands row() its own zeroed structure: an older plugin leaves these NULL) -- */
  const char* sub;   /* a second, smaller line under the text ("Host: NAME"), or NULL */
  const char* extra; /* a fourth column (BNX_PAGE_STYLE_TABLE: session, players, ping, status), or NULL */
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
  /* -- MP-B 0.1.0 (host_min = 0.5.3 for a plugin that writes these) -- */
  uint32_t back_event;    /* 1: B is sent as BNX_PAGE_BACK and the page stays open (a page with levels goes up
                             one itself; page_close ends it). 0: B closes the page, as before. */
  uint32_t select_serial; /* when it changes, the host moves the cursor to select_row (focus after a level) */
  uint32_t select_row;
  /* -- MP-B 0.3.1 (host_min = 0.5.8 for a plugin that writes these) -- */
  uint32_t style;          /* BNX_PAGE_STYLE_*: the page is drawn in one of the online menus' own layouts, with
                              the rows, the panel (BROWSER) and the buttons described as before. 0: as before. */
  const char* title;       /* the large title ("ONLINE PLAY"); NULL: the opener's */
  const char* subtitle;    /* the yellow line under it ("[ONLINE SETTINGS]"); NULL: none */
  const char* help;        /* one line of help for the chosen row, in the strip above the buttons; NULL: none */
  uint32_t credits;        /* 1: the port's credits line is shown on this page */
  uint32_t action_serial;  /* when it changes, the host does `action` once (a plugin asks the game for something) */
  uint32_t action;         /* BNX_ACTION_* */
  const char* panel_extra[2]; /* BROWSER: two more lines of the panel under line[2], or NULL */
  /* -- 0.2.0 of the Switch port (host_min = 0.5.12 for a plugin that writes these) -- */
  const char* badge[3];       /* styled pages: three short lines at the top right, beside the badge of the player's rank; NULL: none */
} BnxPageView;
enum { BNX_PAGE_STYLE_PLAIN = 0,
       BNX_PAGE_STYLE_BROWSER = 1, /* sections of rows (text, tag, value) on the left, the panel as DETAILS on the right */
       BNX_PAGE_STYLE_MENU = 2,    /* the game's own centred menu: one row a line, the chosen one large */
       BNX_PAGE_STYLE_TABLE = 3,   /* a table: text + sub, tag, value, extra (a status badge) */
       BNX_PAGE_STYLE_OPTIONS = 4, /* the game's options screens: sections, rows with < value >, centred rows */
       /* 0.2.0. A host older than these draws them as OPTIONS. */
       BNX_PAGE_STYLE_NOTICE = 5,  /* a message on a torn board: help, a HEADING with INFO rows (text, value), and CENTER
                                      rows as the buttons under it */
       BNX_PAGE_STYLE_ROUTE = 6,   /* steps in a row, one wheel each (text, value, GOOD / WARN / BAD); the chosen step's
                                      details below: panel.heading, help, panel.line, panel.note */
       BNX_PAGE_STYLE_CLIPS = 7    /* the clip servers under a strip of photos: rows as in BROWSER, CENTER rows as buttons,
                                      the panel at the right (heading, help, line "NAME: VALUE") */ };
/* What a page may ask the host for (BnxPageView.action). The page closes first where the game takes over.
 *  GAME_MENU + n: item n of the game's own online main menu, as if the player had chosen it there (0 QUICK MATCH,
 *  1 CUSTOM MATCH, 2 CREATE MATCH, 3 SCOREBOARDS, 4 OPTIONS). Only while that menu is the game's screen.
 *  GAME_BACK: the game's own Back on that menu (leaving the online menus).
 *  CONFIGURATION: the port's CONFIGURATION page (the game options). */
enum { BNX_ACTION_NONE = 0, BNX_ACTION_GAME_MENU = 0x100, BNX_ACTION_GAME_BACK = 0x200, BNX_ACTION_CONFIGURATION = 0x300,
       /* MP-B 0.3.2: the port's OPTIONS menu (MODS, CONFIGURATION, ACHIEVEMENTS, CONTROLS; + 1: also the game's own
        * online options and INFORMATION, for the online main menu). B there comes back to this page. */
       BNX_ACTION_OPTIONS = 0x400 };

enum { BNX_PAGE_ACTIVATE = 1, BNX_PAGE_LEFT = 2, BNX_PAGE_RIGHT = 3, BNX_PAGE_SHORTCUT = 4, BNX_PAGE_OPENED = 5,
       BNX_PAGE_CLOSED = 6,
       BNX_PAGE_BUTTON = 7, /* 0.5.1: index is the BnxPagePlayer button's (0 to 2), not a row */
       BNX_PAGE_HIGHLIGHT = 8, /* 0.5.2: the chosen row is now `index` (sent at the opening and at every move) */
       BNX_PAGE_ALT = 9,       /* 0.5.2: alt_button on the chosen row */
       BNX_PAGE_BACK = 10      /* MP-B 0.1.0: B, when the view asks for it (back_event) */ };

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

/* ---- MP-B 0.1.0: network, online, mods ------------------------------------------------------------------------- */

enum { BNX_NET_TCP = 1, BNX_NET_UDP = 2 };
enum { BNX_NET_REUSE = 1, BNX_NET_BROADCAST = 2 };
enum { BNX_NET_READ = 1, BNX_NET_WRITE = 2, BNX_NET_HUP = 4 }; /* BnxNetPoll.want / .ready */
enum { BNX_NET_EAGAIN = -1, BNX_NET_EINPROGRESS = -2, BNX_NET_ECONNREFUSED = -3, BNX_NET_ETIMEDOUT = -4,
       BNX_NET_EUNREACH = -5, BNX_NET_ERESET = -6, BNX_NET_EINUSE = -7, BNX_NET_EDOWN = -8, BNX_NET_EOTHER = -9,
       BNX_NET_EBADF = -10 };

typedef struct BnxNetPoll {
  int32_t socket;
  uint32_t want;  /* BNX_NET_READ | BNX_NET_WRITE */
  uint32_t ready; /* filled by net_poll */
} BnxNetPoll;

typedef struct BnxNetStatus {
  uint32_t size;      /* sizeof(BnxNetStatus), set by the caller */
  uint32_t link;      /* 1: the console is on a network with an address */
  uint32_t address;   /* its IPv4 (network order), 0 when none */
  uint32_t netmask;   /* network order, 0 when unknown */
  char error[96];     /* why there is no link, when link is 0 */
} BnxNetStatus;

/* What the game's Xbox Live calls answer while online play is active. The callbacks come on game threads and
 * must answer at once (no network waits). */
typedef struct BnxOnline {
  uint32_t size; /* sizeof(BnxOnline) */
  void* user;
  uint32_t (*active)(void* user);                         /* 0: offline answers (as without the plugin) */
  uint32_t (*service_address)(void* user, uint32_t service_id); /* the lobby server's IPv4 (network order), 0: none */
  uint32_t (*local_address)(void* user);                  /* this console's IPv4 for the game, 0: unknown */
  uint32_t (*online_name)(void* user, char* out, size_t size); /* the online name; 0: the profile's stands */
  /* The game's login went back to its start while online play was active. how: 0, it failed or timed out (the
   * server did not answer); 1, the player left the online menus; 2, the title asked this player to sign in (the
   * player is on a controller the title does not see as signed in). Comes on a game thread: set flags only. A
   * plugin that then answers active = 0 gets its page again at the next XBOX LIVE. May be NULL. */
  void (*login_ended)(void* user, uint32_t how);
  /* -- MP-B 0.2.0 (a host of MP-B 0.1.0 reads only the fields above; check BnxOnline::size on both sides) -- */
  /* The lobby directory's TCP port when it is not the game's own (31860); 0 or NULL: 31860. */
  uint32_t (*service_port)(void* user);
  /* A number that stays the same for this installation's online identity; 0 or NULL: none (the identity is made
   * from the name and the local address). It is never shown and never an address. */
  uint64_t (*identity)(void* user);
  /* -- MP-B 0.3.0 (a host or plugin of 0.2.x reads only the fields above; check BnxOnline::size on both sides) -- */
  /* BURNOUT CLIPS was chosen while online play is off: start connecting, without a page, to the clip server the
   * player chose (its Friends, Recent Players and Top 20 clips live on that server's Locker). 1: started. Comes on a
   * game thread: start a task, never wait. A connection that is not made within give_up_ms is dropped (the game has
   * gone on offline by then). May be NULL. */
  uint32_t (*clips_connect)(void* user, uint32_t give_up_ms);
  /* That connection: 0 none (or it failed), 1 under way, 2 connected (active() answers 1 from then on). */
  uint32_t (*clips_state)(void* user);
  /* The page the next page_open of this plugin shows: 0 its own first screen, 1 the clip server chooser.
   * MP-B 0.3.1: 2 the online main menu (the game's online main menu is up), 3 the online settings. */
  void (*page_mode)(void* user, uint32_t mode);
  /* The Locker's (Burnout Clips') HTTP port on the active server, 0: none (the game skips the Locker). */
  uint32_t (*locker_port)(void* user);
} BnxOnline;
/* The size of BnxOnline in MP-B 0.1.0 (up to login_ended). */
#define BNX_ONLINE_SIZE_V1 ((uint32_t)offsetof(BnxOnline, service_port))

/* One mod folder (mods_list). Strings valid during the call. */
typedef struct BnxModInfo {
  const char* folder;
  const char* id;      /* "" when the manifest has none */
  const char* name;
  const char* version;
  uint32_t enabled;    /* on in mods.ini at this start */
  uint32_t plugin;     /* kind = plugin */
  uint32_t running;    /* a plugin that loaded and runs */
} BnxModInfo;
typedef void (*BnxModFn)(void* user, const BnxModInfo* mod);

/* ---- The host ---------------------------------------------------------------------------------------------------- */

/* 2026-12-29: a controller a plugin drives (pad_connect, pad_set). buttons are XInput's bits. */
typedef struct BnxPad {
  uint16_t buttons;
  uint8_t left_trigger, right_trigger;
  int16_t lx, ly, rx, ry;
} BnxPad;
/* 2026-12-29: what the game shows (game_state). */
typedef struct BnxGameState {
  uint32_t size;          /* sizeof(BnxGameState), set by the caller */
  uint32_t screen;        /* the game's own screen id (4: the main menu) */
  uint32_t popup;         /* one of the game's message boxes is up */
  uint32_t input_blocked; /* a menu of the port has the controllers: pad_set does not reach the game */
  uint32_t pads;          /* bits 0-3: driven controllers that are on; bits 4-7: their input is still held */
} BnxGameState;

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

  /* -- MP-B 0.1.0 (host 0.5.3): the network, text entry, the online provider, the player's name, the mods.
   *    Check each with BNX_HOST_HAS; a plugin that needs them says host_min = 0.5.3. -- */
  /* Sockets. Handles are the host's, >= 0; every socket is non-blocking. Addresses are IPv4 in network byte order,
   * ports in host order. Any thread except a page callback (the drawing thread must not wait on the network). */
  int32_t (*net_open)(const struct BnxHost* host, uint32_t kind);  /* BNX_NET_TCP / BNX_NET_UDP; -1 on failure */
  /* flags: BNX_NET_REUSE, BNX_NET_BROADCAST. 0 on success, else a BNX_NET_E* code. */
  int32_t (*net_bind)(const struct BnxHost* host, int32_t s, uint32_t address, uint16_t port, uint32_t flags);
  int32_t (*net_listen)(const struct BnxHost* host, int32_t s, int32_t backlog);
  /* A waiting connection's new handle, or BNX_NET_EAGAIN when none waits. */
  int32_t (*net_accept)(const struct BnxHost* host, int32_t s, uint32_t* address, uint16_t* port);
  /* 0 connected, BNX_NET_EINPROGRESS (poll for writable to finish), else an error. */
  int32_t (*net_connect)(const struct BnxHost* host, int32_t s, uint32_t address, uint16_t port);
  /* Bytes moved (>= 0; recv 0 = the peer closed), or a negative BNX_NET_E* (BNX_NET_EAGAIN: try later). */
  int32_t (*net_send)(const struct BnxHost* host, int32_t s, const void* data, uint32_t size);
  int32_t (*net_recv)(const struct BnxHost* host, int32_t s, void* data, uint32_t size);
  int32_t (*net_sendto)(const struct BnxHost* host, int32_t s, const void* data, uint32_t size, uint32_t address, uint16_t port);
  int32_t (*net_recvfrom)(const struct BnxHost* host, int32_t s, void* data, uint32_t size, uint32_t* address, uint16_t* port);
  /* Waits up to timeout_ms (0: just look) for any of the items; fills each item's `ready`. Returns how many are ready,
   * or a negative error. */
  int32_t (*net_poll)(const struct BnxHost* host, BnxNetPoll* items, uint32_t count, uint32_t timeout_ms);
  /* Joins (or with join 0 leaves) an IPv4 multicast group on a UDP socket. 0 on success. */
  int32_t (*net_multicast)(const struct BnxHost* host, int32_t s, uint32_t group, uint32_t join);
  /* The error a connecting socket ended with (0: connected). */
  int32_t (*net_error)(const struct BnxHost* host, int32_t s);
  void (*net_close)(const struct BnxHost* host, int32_t s);
  /* The console's network: starts the platform's socket service when needed. 0 when it cannot be started. */
  uint32_t (*net_status)(const struct BnxHost* host, BnxNetStatus* out);
  /* A host name or dotted address as IPv4 (network order). Blocks a few seconds at most: call it from a task. */
  uint32_t (*net_resolve)(const struct BnxHost* host, const char* name, uint32_t* address);

  /* Text entry with the system keyboard (the Switch's software keyboard). Blocks until the player confirms (1,
   * `out` filled, UTF-8) or cancels (0, `out` untouched); 2 when this platform has no keyboard for plugins (the
   * PC build). Call it from a task, never from a page callback. */
  uint32_t (*text_input)(const struct BnxHost* host, const char* header, const char* guide, const char* initial,
                         uint32_t max_chars, char* out, size_t out_size);

  /* Registers the online provider (NULL clears it: back to offline). Only one plugin can hold it. 1 on success. */
  uint32_t (*online_set)(const struct BnxHost* host, const BnxOnline* online);

  /* The active player file's name as the game shows it (UTF-8). 0 when no player file is loaded. */
  uint32_t (*player_name)(const struct BnxHost* host, char* out, size_t size);

  /* Every mod folder in mods/, one call of fn each, in load order. 0 when the list cannot be read. */
  uint32_t (*mods_list)(const struct BnxHost* host, BnxModFn fn, void* user);

  /* Opens one of the plugin's registered pages now (by its id), over whatever the game shows. 1 when it opened. */
  uint32_t (*page_open)(const struct BnxHost* host, const char* page_id);
  /* Closes the plugin's open page, as B on its first level would. */
  void (*page_close)(const struct BnxHost* host);
  /* 1 once the game is closing: a task that loops (a server) returns soon after. */
  uint32_t (*stopping)(const struct BnxHost* host);

  /* -- 2026-12-29: driven controllers, for tests (mods/agent). Check each with BNX_HOST_HAS. Any thread. -- */
  /* Plugs controller `user` (0 to 3) in or out. A real one of that player goes on working beside it. */
  uint32_t (*pad_connect)(const struct BnxHost* host, uint32_t user, uint32_t on);
  /* Holds this state for hold_ms (60000 at most), then lets go; a new state replaces it. 0: the pad is not on. */
  uint32_t (*pad_set)(const struct BnxHost* host, uint32_t user, const BnxPad* pad, uint32_t hold_ms);
  /* Fills *out (out->size set by the caller). 0: not known. */
  uint32_t (*game_state)(const struct BnxHost* host, BnxGameState* out);

  /* -- 2026-12-29: a server inside a plugin (Burnout Clips on this console). Check each with BNX_HOST_HAS. Any thread. -- */
  /* Deletes one file of the plugin's folder. 1 when it is gone (also when it was not there). */
  uint32_t (*file_remove)(const struct BnxHost* host, const char* relative_path);
  /* What is free where the plugin's folder is, in bytes. 0 when it is not known. */
  uint64_t (*disk_free)(const struct BnxHost* host);
  /* The time of day: seconds since 1970, UTC. */
  uint64_t (*unix_time)(const struct BnxHost* host);
  /* Runs fn(user) on a thread of its own, beside the tasks: one at a time in a plugin. fn returns once stopping() says 1.
   * 0: one runs already, or no thread. */
  uint32_t (*service_run)(const struct BnxHost* host, BnxTaskFn fn, void* user);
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
