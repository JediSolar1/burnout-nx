#!/usr/bin/env python3
"""Drives the game through the Agent control mod (mods/agent/README.md).

    python tools/agent.py [--host IP] --ini <mods/agent/agent.ini> STEP ...

Steps, in order:
    state                       print the game's state
    on=2  off=2                 plug controller 2 in / out
    2:START  1:A:250            player:buttons[:ms], then wait until it is released
    1:drive:20000:-0.2          throttle for 20 s with the left stick at -0.2 (boost: 1:boost:...)
    both:drive:20000            the same for controllers 1 and 2 together
    sleep=2.5                   seconds
    screen=4[:60]               wait (up to 60 s) for a game screen id
    auto=1  auto=2  auto=both   the game's own AI drives that player's car (keep the program connected)
    noauto=both                 the controller drives again
    car=1                       print that car's state
    rivals=hard  rivals=normal  the most aggressive and fastest rivals the game can make, and back (keep connected)
    rivals                      print what the rivals are doing
    watch=600                   print both cars every 5 s for 600 s, or until every car has finished
    resume                      plug controllers 1 and 2 in and close the pause menu, whichever of them owns it
    run="split=1 auto=both"     the mod carries these steps out by itself: a lost connection does not stop it. The steps are
    run=FILE                    the ones above that need no answer here (not state, car, rivals, both:...), and again=N: from
                                the first one N times more. Then follow
    follow                      print the run's log until it ends, connecting again as often as needed; fails if the run did
    stop                        end the run
    quit                        leave the running event through its pause menu (nothing if it has ended)
    main                        from the start of the game to its main menu
                                (on a console it stops at the player files: a wrong one would be saved to)
    file                        confirm the player file under the cursor (look at a picture first)
    split  split=1              from there, or from an event's results, into a split-screen event (0 race, 1 road rage,
                                2 traffic attack), at the wheel
"""
import argparse, os, re, socket, sys, time


class Agent:
    def __init__(self, host, port, key):
        self.where, self.key = (host, port), key
        self.wanted = {}  # what a new connection must ask for again: controllers, AI drivers, rivals
        self.open()

    def open(self):
        self.s = socket.create_connection(self.where, 5)
        self.s.settimeout(10)
        self.f = self.s.makefile('rw', encoding='ascii', newline='\n')
        self.ask('hello ' + self.key)

    def close(self):
        for x in (self.f, self.s):
            try: x.close()
            except OSError: pass

    def ask(self, line):
        self.f.write(line + '\n')
        self.f.flush()
        answer = self.f.readline().strip()
        if not answer:
            raise ConnectionError(f'{line.split()[0]}: the connection was closed')
        if not answer.startswith('ok'):
            raise RuntimeError(f'{line.split()[0]}: {answer}')
        w = line.split()
        if w[0] in ('pad', 'auto') and len(w) == 3: self.wanted[' '.join(w[:2])] = w[2]
        if w[0] == 'rivals' and len(w) == 2: self.wanted['rivals'] = w[1]
        return answer[3:]

    def again(self, timeout=330):
        """A new connection after a lost one, with everything as it was. (The mod lets go of a silent client after 5 minutes.)"""
        wanted, end = dict(self.wanted), time.time() + timeout
        while True:
            self.close()
            try:
                self.open()
                for what in sorted(wanted, key=lambda w: not w.startswith('pad')): self.ask(f'{what} {wanted[what]}')
                self.resume()
                return
            except OSError:
                if time.time() > end: raise
                time.sleep(2)

    def paused(self):
        """In an event whose clock stands still (the game's own, a float at 82AB6FA4)."""
        try: self.car(1)
        except RuntimeError: return False
        clock = self.ask('peek 82ab6fa4 4')
        time.sleep(.3)
        return self.ask('peek 82ab6fa4 4') == clock

    def resume(self):
        # The game pauses when a controller goes away, and its pause menu then belongs to one player: the other one's
        # buttons do nothing there. So each in turn, until the clock runs.
        for p in (1, 2):
            if self.wanted.get(f'pad {p}') != 'on': self.ask(f'pad {p} on')
        time.sleep(.8)
        for _ in range(3):
            for p in (2, 1):
                if not self.paused(): return
                self.press(p, 'START', 200)
                time.sleep(1)
        if self.paused(): raise RuntimeError('the pause menu did not close')

    def run(self, steps):
        """Hands a run over to the mod (0.4.0)."""
        self.ask('run clear')
        for step in steps: self.ask('run add ' + step)
        self.ask('run go')
        self.wanted = {}  # (the run has the controllers now)

    def follow(self, silence=1800, show=print, spent=None):
        """The run's log until it ends: its last line. A connection lost meanwhile is made again, for `silence` seconds."""
        at, last, heard = 0, '', time.time()
        lost = False
        while True:
            try:
                if lost:
                    self.close()
                    self.open()
                    show(time.strftime('%H:%M:%S'), f'connected again after {time.time() - heard:.0f} s', flush=True)
                    lost = False
                began = time.time()
                running = 'running=1' in self.ask('run state')
                if spent: spent(round((time.time() - began) * 1000))
                while True:
                    number, _, text = self.ask(f'run log {at}').partition(' ')
                    if not text: break
                    at, last = int(number), text
                    show(text, flush=True)
                heard = time.time()
                if not running: return last
            except (OSError, RuntimeError) as e:
                if isinstance(e, RuntimeError) and 'another program' not in str(e): raise
                if time.time() - heard > silence: raise ConnectionError(f'nothing heard for {silence} s ({e})')
                if not lost: show(time.strftime('%H:%M:%S'), f'the connection is lost ({e}); the run goes on by itself', flush=True)
                lost = True
                if spent: spent('')
            time.sleep(2)

    def state(self):
        return dict(p.split('=') for p in self.ask('state').split())

    def released(self, player, timeout=65):
        end = time.time() + timeout
        while self.state()['holding'][player - 1] == '1':
            if time.time() > end:
                raise RuntimeError('still held')
            time.sleep(.02)
        time.sleep(.12)  # the game sees the pad at rest before the next press

    def press(self, player, buttons, ms=150):
        self.ask(f'press {player} {buttons} {ms}')
        self.released(player)

    def drive(self, player, ms, steer=0.0, boost=False):
        self.ask(f'set {player} {"A" if boost else "0"} {int(max(-1, min(1, steer)) * 32767)} 0 0 0 0 255 {ms}')

    def auto(self, player, on=True):
        self.ask(f'auto {player} {"on" if on else "off"}')

    def car(self, player):
        return {k: int(v) for k, v in (p.split('=') for p in self.ask(f'car {player}').split())}

    def watch(self, seconds, every=5):
        end = time.time() + seconds
        while time.time() < end:
            cars = []
            try:
                for p in (1, 2):
                    try: cars.append(self.car(p))
                    except RuntimeError: pass
                print(time.strftime('%H:%M:%S'), 'screen', self.state()['screen'], *cars, flush=True)
            except OSError as e:
                print(time.strftime('%H:%M:%S'), f'the connection was lost ({e}); connecting again', flush=True)
                self.again()
                continue
            if cars and all(c['finished'] for c in cars): return True
            time.sleep(every)
        return False

    def quit(self):
        if int(self.state()['screen'], 16) not in (0x20, 0x21): return
        self.resume()  # (a pause menu that is open already may be the other player's)
        self.press(1, 'START', 200)
        time.sleep(1.5)
        for _ in range(3): self.press(1, 'DOWN', 120), time.sleep(.35)  # RESUME, OPTIONS, RETRY, QUIT
        self.press(1, 'A')
        time.sleep(1.5)
        self.press(1, 'A')  # "are you sure": yes
        self.wait_screen(0x45, 30)
        time.sleep(1.5)

    def wait_screen(self, screen, timeout=60):
        end = time.time() + timeout
        while int(self.state()['screen'], 16) != screen:
            if time.time() > end:
                raise RuntimeError(f'screen {screen:x} did not come: {self.state()}')
            time.sleep(.1)

    # The routes below go by the game's own screen ids, read in PC runs (2026-12-29): 7 and 8 the opening, 9 the start
    # screen, 0x44 the player file, 4 the main menu, 0x45 multiplayer, 0x46 a race's track page and 0x47
    # a road rage's (0x48: taken to be a traffic attack's), 0xc the cars, 0x20 the
    # event's rules over the split screen, 0x4e the results.
    def to_main(self, timeout=90):
        self.ask('pad 1 on')
        end = time.time() + timeout
        while (screen := int(self.state()['screen'], 16)) != 4:
            if time.time() > end:
                raise RuntimeError(f'the main menu did not come: {self.state()}')
            if screen in (7, 8, 9): self.press(1, 'START', 200)
            elif screen == 0x44:
                # The file under the cursor may be somebody's career, and the game saves to it by itself.
                if self.where[0] not in ('127.0.0.1', 'localhost'):
                    raise RuntimeError('at the player files: look at a picture which one is chosen, then the step file')
                self.press(1, 'A')
            time.sleep(.8)
        time.sleep(1.5)

    def file(self):
        """The player file under the cursor is the right one: on to the main menu."""
        self.ask('pad 1 on')
        if int(self.state()['screen'], 16) != 0x44: raise RuntimeError(f'not at the player files: {self.state()}')
        time.sleep(.8)
        for _ in range(6):  # (the game asks for more than one A here: the file, then its messages)
            self.press(1, 'A')
            end = time.time() + 5
            while time.time() < end and int(self.state()['screen'], 16) == 0x44: time.sleep(.1)
            if int(self.state()['screen'], 16) != 0x44: break
        self.wait_screen(4, 60)
        time.sleep(1.5)

    def to_split(self, mode=0, timeout=90):
        self.ask('pad 1 on')
        self.ask('pad 2 on')
        end = time.time() + 30
        while int(self.state()['screen'], 16) == 0x4e:  # an event's results: on to the multiplayer menu
            if time.time() > end:
                raise RuntimeError(f'the results did not close: {self.state()}')
            self.press(1, 'A')
            time.sleep(1.5)
        if int(self.state()['screen'], 16) != 0x45:
            self.to_main()
            for _ in range(3): self.press(1, 'DOWN', 120), time.sleep(.35)
            self.press(1, 'A')
            self.wait_screen(0x45, 10)
        time.sleep(1.5)
        for _ in range(mode): self.press(1, 'DOWN', 120), time.sleep(.35)
        self.press(1, 'A')
        time.sleep(1.5)
        end = time.time() + timeout
        while (screen := int(self.state()['screen'], 16)) != 0x20:
            if time.time() > end:
                raise RuntimeError(f'the race did not come: {self.state()}')
            if screen == 0x45: self.press(2, 'START')
            elif screen in (0x46, 0x47, 0x48): self.press(1, 'A')
            elif screen == 0xc: self.press(1, 'A'), time.sleep(.8), self.press(2, 'A')
            time.sleep(1.2)
        time.sleep(1)
        self.press(1, 'A')


def steps_of(text):
    """A run's steps: words, or the name of a file with them (# starts a remark)."""
    if os.path.isfile(text): text = open(text, encoding='utf-8').read()
    return [w for line in text.splitlines() for w in line.split('#')[0].split()]


def connect(ini, host='127.0.0.1'):
    values = dict(re.findall(r'^\s*(\w+)\s*=\s*(\S+)', open(ini, encoding='utf-8').read(), re.M))
    return Agent(host, int(values.get('port', 31870)), values['key'])


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('--host', default='127.0.0.1')
    ap.add_argument('--ini', required=True)
    ap.add_argument('steps', nargs='+')
    args = ap.parse_args()
    a = connect(args.ini, args.host)
    for step in args.steps:
        head, _, rest = step.partition('=')
        if step == 'state': print(a.state(), flush=True)
        elif head in ('on', 'off'): a.ask(f'pad {int(rest)} {head}')
        elif head in ('auto', 'noauto'):
            for p in ([1, 2] if rest == 'both' else [int(rest)]): a.auto(p, head == 'auto')
        elif head == 'car': print(a.car(int(rest)), flush=True)
        elif step == 'rivals': print(a.ask('rivals'), flush=True)
        elif head == 'rivals': a.ask('rivals ' + rest)
        elif head == 'watch': a.watch(float(rest))
        elif head == 'sleep': time.sleep(float(rest))
        elif head in ('run', 'follow') and (rest or step == 'follow'):
            if head == 'run': a.run(steps_of(rest))
            last = a.follow()
            if not last.endswith(' done'): raise RuntimeError('the run: ' + (last or 'there was none'))
        elif step == 'stop': a.ask('run stop')
        elif step == 'quit': a.quit()
        elif step == 'resume': a.resume()
        elif step == 'main': a.to_main()
        elif step == 'file': a.file()
        elif head == 'split': a.to_split(int(rest or 0))
        elif head == 'screen':
            screen, _, limit = rest.partition(':')
            a.wait_screen(int(screen, 16), float(limit or 60))
        else:
            who, what, *more = step.split(':')
            players = [1, 2] if who == 'both' else [int(who)]
            if what in ('drive', 'boost'):
                for p in players: a.drive(p, int(more[0]), float(more[1]) if len(more) > 1 else 0.0, what == 'boost')
                for p in players: a.released(p)
            else:
                for p in players: a.press(p, what, int(more[0]) if more else 150)


if __name__ == '__main__':
    try:
        main()
    except (OSError, RuntimeError, KeyError, ValueError) as e:
        sys.exit(f'agent: {e}')
