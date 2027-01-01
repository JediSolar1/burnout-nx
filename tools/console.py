#!/usr/bin/env python3
"""A whole test session on a Switch: nx-autodev's swkit before and after the game, the Agent control mod during it.

    python tools/console.py --swkit PATH/swkit.py --host IP [--out DIR] COMMAND ...

Commands (one or more, in order; anything that fails ends the program and leaves the console as it is):
    lease=NAME[:MINUTES]     take swkit's lease (30 minutes), release: give it back. A lease is known on this PC only:
    release                  agree with whoever drives the console from another one
    install[=DIR]            the mod's files onto the card (DIR: a folder with agent.bnx and mod.ini; else this tree's)
    put=LOCAL>REMOTE         a file into the game's folder, read back and compared; the old one is kept once as REMOTE.before
    set="KEY=VALUE ..."      these settings in the game's renut.toml, over the ones it had before the first "set"
    set=                     those back, exactly as they were
    start=3  start=4         start the game from sphaira (three cores), or from its own HOME tile (four)
    file                     from the game's start to its main menu, by way of the player files
    steps="split=1 ..."      the mod carries these steps out by itself (tools/agent.py, "run"); a FILE of steps too.
                             Meanwhile: the run's log, a picture every --shots seconds, and network.csv: how long swkit's
                             connection and the mod's take to answer, or that they do not
    close                    end the game (HOME, X, A) and make sure of it
    collect[=REMOTE]         the game's logs, its settings and the run's log (or REMOTE, a file or folder of the game's)
    shot                     a picture
    seen=NAME                you have looked at the picture the program stopped with, and it is right: go on from there and
                             know that screen from now on

Two screens are never confirmed blind: the entry chosen in sphaira, and the player file (a wrong one would be saved to).
The first time, the program stops there with a picture; look at it and go on with seen=sphaira or seen=file. After that it
compares the screen with the one you confirmed. Pictures, logs and those references are kept in --out.
"""
import argparse, csv, glob, hashlib, json, os, subprocess, sys, tempfile, threading, time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import agent

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GAME = 'switch/burnout-nx/'
SPHAIRA, TILE = '05446530ACA7E000', '0536F1C0981F2000'  # sphaira's own title, and the game's forwarder on the HOME menu
OURS = (SPHAIRA, TILE)


class Stop(RuntimeError):
    pass


class Console:
    def __init__(self, args):
        self.args, self.out = args, os.path.abspath(args.out)
        os.makedirs(self.out, exist_ok=True)
        self.agent = None

    def kit(self, *a, timeout=60, must=True):
        """One swkit command: its answer. must: a failure ends the session."""
        cmd = [sys.executable, self.args.swkit, '--host', self.args.host, *(['--port', str(self.args.port)] if self.args.port else []), *map(str, a)]
        try:
            r = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, stdin=subprocess.DEVNULL)
            answer = json.loads(r.stdout.strip().splitlines()[-1])
        except subprocess.TimeoutExpired:
            answer = {'ok': False, 'error': f'no answer in {timeout} s'}
        except (ValueError, IndexError):
            answer = {'ok': False, 'error': (r.stdout + r.stderr).strip()[-300:] or 'no answer'}
        if must and not answer.get('ok'): raise Stop(f'swkit {a[0]}: {answer.get("error", answer)}')
        return answer

    def title(self):
        return self.kit('info').get('title_id')

    def say(self, *text):
        print(time.strftime('%H:%M:%S'), *text, flush=True)

    def closed(self, what):
        if t := self.title(): raise Stop(f'{what}: title {t} is running; the card is only touched while none is')

    def shot(self, name):
        path = os.path.join(self.out, f'{name}.jpg')
        self.kit('shot', path)
        return path

    # -- screens a person (or an agent that can see) confirms once --
    def known(self, name):
        ref = os.path.join(self.out, f'seen-{name}.png')
        if os.path.exists(ref):
            r = self.kit('diff', ref, '--threshold', 16, '--max-changed', 0.3, must=False)  # (strict: another slot chosen is a small change)
            if r.get('ok') and r.get('match'): return
            why = f'is not the one confirmed before ({r.get("changed_pct", "?")} % differs)'
        else:
            why = 'was not confirmed yet'
        path = self.shot(f'look-{name}')
        raise Stop(f'the screen "{name}" {why}. Look at {path}; if it is right, go on with seen={name}, else close')

    def seen(self, name):
        if name not in ('sphaira', 'file'): raise Stop('seen=sphaira or seen=file')
        if self.title() not in OURS: raise Stop('our program is not running')
        self.kit('grid', os.path.join(self.out, f'seen-{name}.png'))
        if name == 'sphaira': self.begin()
        else: self.mod().file()

    # -- files --
    def send(self, local, remote):
        want = hashlib.sha256(open(local, 'rb').read()).hexdigest()
        fd, back = tempfile.mkstemp(dir=self.out)
        os.close(fd)
        try:
            folder, _, name = (GAME + remote).rpartition('/')
            have = {e.get('name') for e in self.kit('ls', folder, must=False).get('entries', [])}
            if name in have and name + '.before' not in have:
                self.kit('get', GAME + remote, back, timeout=600)
                self.kit('put', back, GAME + remote + '.before', timeout=600)
            self.kit('put', local, GAME + remote, timeout=600)
            self.kit('get', GAME + remote, back, timeout=600)
            if hashlib.sha256(open(back, 'rb').read()).hexdigest() != want: raise Stop(f'{remote}: what came back differs')
        finally:
            os.remove(back)
        self.say(remote, 'is on the card, read back:', want[:12])

    def settings(self, text):
        """For one run against another. The console's own file is kept in --out, and a file somebody else changed is left alone."""
        self.closed('set')
        first, mine, now = (os.path.join(self.out, n) for n in ('settings-original.toml', 'settings-mine.toml', 'settings-now.toml'))
        read = lambda p: open(p, 'rb').read()
        self.kit('get', GAME + 'renut.toml', now)
        if not os.path.exists(first):
            if not text: raise Stop('nothing was set: there is nothing to put back')
            os.replace(now, first)
        elif read(now) != read(mine):
            raise Stop(f'renut.toml on the card is not the one this program wrote. Look at it, then delete {first} to begin again')
        if not text:
            self.send(first, 'renut.toml')
            os.remove(first)
            return
        lines = read(first).decode('utf-8').splitlines()
        for pair in text.split():
            key, eq, value = pair.partition('=')
            if not eq or not key.isidentifier(): raise Stop(f'set: {pair} is not KEY=VALUE')
            lines = [l for l in lines if l.split('=')[0].strip() != key]
            at = next((i for i, l in enumerate(lines) if l.startswith('[')), len(lines))  # before any [section]
            lines.insert(at, f'{key} = {value}')
        with open(mine, 'w', encoding='utf-8', newline='\n') as f: f.write('\n'.join(lines) + '\n')
        self.send(mine, 'renut.toml')

    def install(self, folder):
        self.closed('install')
        module = os.path.join(folder, 'agent.bnx') if folder else os.path.join(ROOT, 'out', 'plugins', 'agent', 'agent.bnx')
        self.send(module, 'mods/agent/agent.bnx')
        self.send(os.path.join(folder or os.path.join(ROOT, 'mods', 'agent'), 'mod.ini'), 'mods/agent/mod.ini')
        # "agent = on" in mods.ini, whatever else is there left as it is
        path = os.path.join(self.out, 'mods.ini')
        text = open(path, encoding='utf-8').read() if self.kit('get', GAME + 'mods/mods.ini', path, must=False).get('ok') else ''
        lines = [l for l in text.splitlines() if l.split('=')[0].strip() != 'agent']
        if (new := '\n'.join(lines + ['agent = on']) + '\n') != '\n'.join(text.splitlines()) + '\n':
            open(path, 'w', encoding='utf-8', newline='\n').write(new)
            self.send(path, 'mods/mods.ini')

    def collect(self, what):
        self.closed('collect')
        folder = os.path.join(self.out, time.strftime('card-%H%M%S'))
        os.makedirs(folder)
        for name in [what] if what else ['logs', 'renut.toml', 'mods/agent']:
            r = self.kit('get', GAME + name, os.path.join(folder, os.path.basename(name.rstrip('/'))), timeout=1800, must=bool(what))
            self.say('collected' if r.get('ok') else 'NOT collected:', name, '' if r.get('ok') else r.get('error'))
        for ini in glob.glob(os.path.join(folder, '**', 'agent.ini'), recursive=True):
            os.replace(ini, os.path.join(self.out, 'agent.ini'))  # (the key: kept out of what is passed on)
        cores = None  # the profile's own words, of its last report
        for log in glob.glob(os.path.join(folder, '**', '*.log'), recursive=True):
            for line in open(log, encoding='utf-8', errors='replace'):
                if 'process cores' in line: cores = line.split('process cores', 1)[1].split('|')[0].strip()
        self.say('in', folder, f'(process cores {cores})' if cores else '')

    # -- the game --
    def start(self, cores):
        self.closed('start')
        if not os.path.exists(os.path.join(self.out, 'agent.ini')):  # the key: there after the mod's first start
            self.kit('get', GAME + 'mods/agent/agent.ini', os.path.join(self.out, 'agent.ini'), must=False)
        if (s := self.kit('screen')).get('screen') != 'home': raise Stop(f'the console is not at its HOME menu: {s}')
        self.kit('launch', '--title', SPHAIRA if cores == 3 else TILE, '--no-override')
        if cores == 4: return self.up(4)
        time.sleep(self.args.settle)
        self.press('DRIGHT', 120)  # the game is the second entry
        time.sleep(1.5)
        self.known('sphaira')
        self.begin()

    def press(self, button, ms):
        if self.title() not in OURS: raise Stop('our program is not running: nothing was pressed')
        self.kit('press', button, '--hold', ms)

    def begin(self):
        self.press('A', 150)
        self.up(3)

    def mod(self):
        if self.agent is None:
            ini = self.args.ini or os.path.join(self.out, 'agent.ini')
            if not os.path.exists(ini):
                raise Stop('there is no agent.ini yet: the mod makes one at its first start. close, collect, and start again')
            self.agent = agent.connect(ini, self.args.agent_host or self.args.host)
        return self.agent

    def up(self, cores, timeout=120):
        end = time.time() + timeout
        while True:
            try:
                s = self.mod().state()
                break
            except (OSError, RuntimeError) as e:
                self.agent = None
                if 'wrong key' in str(e): raise Stop('the key in agent.ini is not the console\'s: collect gets the right one')
                if time.time() > end: raise Stop(f'the game\'s mod does not answer: {e}')
                time.sleep(2)
        have = bin(int(s.get('cores', '0'), 16)).count('1')
        self.say('the game is up', f'on {have} cores' if have else '')
        if have and have != cores: raise Stop(f'{cores} cores were asked for, it has {have}')

    def file(self):
        try:
            self.mod().to_main()
        except RuntimeError as e:
            if 'player files' not in str(e): raise
            time.sleep(1.5)
            self.known('file')
            self.mod().file()

    def close(self):
        self.agent = self.agent and self.agent.close()
        for _ in range(4):
            i = self.kit('info', must=False)
            if not i.get('ok'):  # no answer is not "closed"
                time.sleep(5)
                continue
            if not i.get('title_id'): return self.say('closed')
            if i['title_id'] not in OURS: raise Stop(f'title {i["title_id"]} is not ours: left alone')
            if self.kit('screen', must=False).get('screen') != 'home':
                self.kit('press', 'HOME', '--hold', 120, must=False)
                time.sleep(3)
            if self.kit('screen', must=False).get('screen') != 'home': continue
            self.kit('press', 'X', '--hold', 150, must=False)
            time.sleep(2)
            self.kit('press', 'A', '--hold', 150, must=False)
            time.sleep(4)
        raise Stop('STILL OPEN' if self.kit('info', must=False).get('title_id') else 'no answer: it is not known whether the game is closed')

    # -- a run --
    def steps(self, text):
        folder = os.path.join(self.out, time.strftime('run-%H%M%S'))
        os.makedirs(folder)
        a, stop = self.mod(), threading.Event()
        a.run(agent.steps_of(text))
        watcher = threading.Thread(target=self.watch_network, args=(folder, stop), daemon=True)
        watcher.start()
        log = open(os.path.join(folder, 'run.txt'), 'w', encoding='utf-8')

        def show(*words, flush=True):
            print(*words, flush=True)
            print(*words, file=log, flush=True)
        try:
            last = a.follow(silence=self.args.silence, show=show, spent=self.mod_times)
        finally:
            stop.set()
            watcher.join(30)
            log.close()
        self.say('in', folder)
        if not last.endswith(' done'): raise Stop('the run: ' + (last or 'nothing was heard of it'))

    def mod_times(self, ms):
        self.rows.append((time.time(), 'mod', ms))

    def watch_network(self, folder, stop):
        """swkit's port every 2 s with a connection of its own, as every swkit command makes one; now and then a picture."""
        import socket
        self.rows, next_shot, n, quiet = [], time.time() + 5, 0, None
        with open(os.path.join(folder, 'network.csv'), 'w', newline='') as f:
            w = csv.writer(f)
            w.writerow(['time', 'who', 'ms (empty: no answer)'])
            while not stop.is_set():
                t = time.time()
                try:
                    with socket.create_connection((self.args.host, self.args.port or 6000), 5) as s:
                        s.settimeout(5)
                        s.sendall(b'getVersion\r\n')
                        ok = bool(s.recv(64))
                except OSError:
                    ok = False
                self.rows.append((t, 'swkit', round((time.time() - t) * 1000) if ok else ''))
                if not ok and quiet is None: quiet = t
                if ok and quiet is not None:
                    self.say(f'swkit answers again after {time.time() - quiet:.0f} s')
                    quiet = None
                if ok and self.args.shots and time.time() >= next_shot:
                    n, next_shot = n + 1, time.time() + self.args.shots
                    self.kit('shot', os.path.join(folder, f'{n:03}.jpg'), must=False, timeout=20)
                rows, self.rows = self.rows, []
                w.writerows((time.strftime('%H:%M:%S', time.localtime(at)), who, ms) for at, who, ms in rows)
                f.flush()
                stop.wait(2)

    def do(self, command):
        head, _, rest = command.partition('=')
        if head == 'lease':
            name, _, minutes = rest.partition(':')
            self.kit('lease', 'take', '--tag', name or 'burnout', '--minutes', minutes or 30)
        elif head == 'release': self.kit('lease', 'release')
        elif head == 'install': self.install(rest)
        elif head == 'put' and '>' in rest:
            self.closed('put')
            self.send(*rest.split('>', 1))
        elif head == 'set': self.settings(rest)
        elif command in ('start=3', 'start=4'): self.start(int(rest))
        elif head == 'file': self.file()
        elif head == 'steps' and rest: self.steps(rest)
        elif head == 'close': self.close()
        elif head == 'collect': self.collect(rest)
        elif head == 'shot': self.say(self.shot(time.strftime('shot-%H%M%S')))
        elif head == 'seen': self.seen(rest)
        else: raise Stop(f'unknown command {command}')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--swkit', default=os.environ.get('SWKIT'), help='nx-autodev\'s tools/swkit.py (or $SWKIT)')
    ap.add_argument('--host', default=os.environ.get('SWITCH_HOST'), help='the console (or $SWITCH_HOST)')
    ap.add_argument('--port', type=int, help='swkit\'s port, when it is not 6000')
    ap.add_argument('--agent-host', help='where the mod is, when that is another address (tests)')
    ap.add_argument('--ini', help='the mod\'s agent.ini (else the console\'s, fetched into --out)')
    ap.add_argument('--out', default=os.path.join(ROOT, 'out', 'console'))
    ap.add_argument('--shots', type=float, default=30, help='seconds between pictures during steps (0: none)')
    ap.add_argument('--silence', type=float, default=1800, help='seconds a run may go unheard')
    ap.add_argument('--settle', type=float, default=8, help='seconds sphaira gets to come up')
    ap.add_argument('commands', nargs='+')
    args = ap.parse_args()
    if not args.swkit or not args.host: ap.error('--swkit and --host are needed')
    c = Console(args)
    for command in args.commands:
        c.say(command)
        c.do(command)


if __name__ == '__main__':
    try:
        main()
    except (Stop, OSError, RuntimeError) as e:
        sys.exit(f'console: {e}')
