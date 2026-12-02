// burnout-nx-installer: everything the page knows about the Burnout Revenge port (JediSolar1/burnout-nx), taken from
// the port's own tools so the package is the one the port's release and SD-card tools make:
//   - the SD-card layout and the two build variants: tools/make_release.ps1 (-Kind playable / debug) and
//     tools/sd_maker (General Release / Tester): the same NRO, a different renut.toml, and for Tester the stack
//     sampling flag file logs/rex/stacks_profile.flag;
//   - which game files are packed as NAME.lz4b: tools/burnout_media/compress_game_root.py (decide() and its
//     PACK_KINDS, MIN_PACK, MAX_RATIO), LZ4 HC level 9 in 256 KB blocks, format version 1, which the port's SDK
//     reads as NAME (sdk/include/rex/filesystem/lz4_blocks.h). The port's docs/media-compression-burnout.md has the
//     measurements behind these rules and the console runs that checked them.
// Keep this file in step with those tools: a change there that changes what lands on the SD card changes it here.

export const PACKAGE = 'burnout-nx';             // sdmc:/switch/burnout-nx/
export const NRO_NAME = 'burnout-nx.nro';
export const ROOT = `switch/${PACKAGE}`;         // the folder made at the root of the SD card
export const TITLE = 'Burnout Revenge';
export const TITLE_ID = '454107DC';

// The variants. `toml` is the text of renut.toml for a release labelled `label` (tools/make_release.ps1's, line for
// line); `files` are extra files under ROOT.
export const VARIANTS = {
  general: {
    name: 'General Release',
    short: 'general',
    kind: 'playable',
    summary: 'For playing. No log files, no frame-rate counter, no profiling.',
    toml: (label) => [
      `# Burnout Revenge, ${label}. Player settings; delete a line to get its default back.`,
      'frame_cap = "Off"',
      'language = "System"',
      'banjo_renut_render_height_handheld = 720',
      'banjo_renut_render_height_docked = 720',
      'banjo_show_fps = false',
      'log_file_writer = false',
      '',
    ].join('\n'),
    files: [],
  },
  tester: {
    name: 'Tester',
    short: 'tester',
    kind: 'debug',
    summary: 'For testers who send logs back. Shows the frame-rate counter, writes log files and turns on the ' +
      'profiler\'s stack sampling, which costs a little speed.',
    toml: (label) => [
      `# Burnout Revenge, ${label} (tester build). Player settings; delete a line to get its default back.`,
      'frame_cap = "Off"',
      'language = "System"',
      'banjo_renut_render_height_handheld = 720',
      'banjo_renut_render_height_docked = 720',
      '# Tester settings: the frame-rate counter, and the log and profile files this build is for.',
      'banjo_show_fps = true',
      'log_file_writer = true',
      '',
    ].join('\n'),
    // stack sampling for the profiler (tools/make_release.ps1 writes "1" without a line end)
    files: [{ path: 'logs/rex/stacks_profile.flag', text: '1' }],
  },
};

// compress_game_root.py decide(): never packed: default.xex, any .xex/.xexp, $systemupdate; packed: these kinds,
// 4 KB and up, when the packed file is under 95 % of the original. Movies (.xmv) are not re-encoded here (see
// docs/compression.md in this repository): they are copied as they are, which every NRO of the port plays.
export const PACK_KINDS = new Set(['.dat', '.bgd', '.bin', '.txd', '.obj', '.loc', '.xbx']);
export const MIN_PACK = 4096;
export const MAX_RATIO = 0.95;

export function packable(path, size) {
  const name = path.slice(path.lastIndexOf('/') + 1).toLowerCase();
  const dot = name.lastIndexOf('.');
  const ext = dot >= 0 ? name.slice(dot) : '';
  if (name === 'default.xex' || ext === '.xex' || ext === '.xexp') return false;
  if (path.toLowerCase().startsWith('$systemupdate')) return false;
  return PACK_KINDS.has(ext) && size >= MIN_PACK;
}

// The compression settings the page offers. Only what the port's runtime is known to read is offered.
export const COMPRESSION = {
  off: { name: 'No compression', pack: false },
  lz4: { name: 'Pack game data (LZ4)', pack: true },
};

// A file name the port reads as a stand-in for another (NAME.lz4b): a copy that already holds these is a folder a
// tool made for the console, not the disc, and cannot be checked against the disc's file list.
export const STAND_IN = /\.lz4b$/i;
