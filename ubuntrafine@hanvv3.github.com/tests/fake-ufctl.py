#!/usr/bin/python3
"""Real child-process fixture; state/log are beside this copied executable."""
import json
import os
from pathlib import Path
import signal
import sys
import time

root = Path(__file__).parent
state_file = root / 'state.json'

def state():
    return json.loads(state_file.read_text())

def event(kind, **extra):
    with (root / 'events.jsonl').open('a') as log:
        log.write(json.dumps(dict(event=kind, command=sys.argv[1], pid=os.getpid(),
                                 time=time.monotonic(), argv=sys.argv[1:], **extra)) + '\n')

def terminate(_signal, _frame):
    event('term')
    if not state().get('ignoreTerm'):
        delay = state().get('termDelay', 0)
        time.sleep(delay)
        sys.exit(143)

signal.signal(signal.SIGTERM, terminate)
guard_pid = state().get('guardPid')
event('start', guardAlive=bool(guard_pid and Path(f'/proc/{guard_pid}').exists()))
try:
    config = state()
    command = sys.argv[1]
    time.sleep(config.get(command + 'Delay', 0))
    if config.get('signal'):
        os.kill(os.getpid(), signal.SIGKILL)
    if config.get('exitCode'):
        print(config.get('stdout', ''), end='')
        print('fixture failure', file=sys.stderr)
        sys.exit(config['exitCode'])
    if 'stdout' in config:
        print(config['stdout'], end='')
        sys.exit(0)
    current = state()
    if '--connection' in sys.argv:
        token = sys.argv[sys.argv.index('--connection') + 1]
        if token != current.get('token', 'connection-A'):
            print('connection changed', file=sys.stderr)
            sys.exit(8)
    if command == 'probe':
        print(f"{config.get('percent', 40)}\t{config.get('token', 'connection-A')}")
    elif command == 'get':
        print(config.get('percent', 40))
    elif command == 'set':
        current['percent'] = int(sys.argv[2])
        temporary = state_file.with_suffix('.tmp')
        temporary.write_text(json.dumps(current))
        temporary.replace(state_file)
    else:
        sys.exit(2)
finally:
    event('end')
