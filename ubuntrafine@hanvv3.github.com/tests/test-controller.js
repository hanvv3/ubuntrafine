// Run: gjs -m ubuntrafine@hanvv3.github.com/tests/test-controller.js
// These assertions catch stale read application, write reordering/replay,
// malformed output acceptance, and returning from stop before child reaping.
import Gio from 'gi://Gio';
import GLib from 'gi://GLib';

function assert(value, message) {
    if (!value)
        throw new Error(message);
}
import {UfctlClient} from '../ufctlClient.js';
import {BrightnessController} from '../brightnessController.js';
const decoder = new TextDecoder();
const encoder = new TextEncoder();
const sleep = ms => new Promise(resolve => GLib.timeout_add(GLib.PRIORITY_DEFAULT, ms, () => {
    resolve();
    return GLib.SOURCE_REMOVE;
}));
const read = path => decoder.decode(GLib.file_get_contents(path)[1]);
const write = (path, value) => GLib.file_set_contents(path, encoder.encode(JSON.stringify(value)));
const fakePath = Gio.File.new_for_uri(import.meta.url).get_parent().get_child('fake-ufctl.py').get_path();
const fixtures = [];
function fixture(settings = {}, options = {}) {
    const dir = GLib.dir_make_tmp('ubuntrafine-test-XXXXXX');
    const helper = `${dir}/fake-ufctl.py`;
    Gio.File.new_for_path(fakePath).copy(Gio.File.new_for_path(helper), Gio.FileCopyFlags.NONE, null, null);
    Gio.File.new_for_path(helper).set_attribute_uint32('unix::mode', 0o700, Gio.FileQueryInfoFlags.NONE, null);
    write(`${dir}/state.json`, {percent: 40, token: 'connection-A', ...settings});
    const result = {
        dir, helper,
        client: new UfctlClient(helper, {timeoutMs: 1000, graceMs: 100, ...options}),
        state: () => JSON.parse(read(`${dir}/state.json`)),
        update(changes) { write(`${dir}/state.json`, {...this.state(), ...changes}); },
        events: () => GLib.file_test(`${dir}/events.jsonl`, GLib.FileTest.EXISTS)
            ? read(`${dir}/events.jsonl`).trim().split('\n').filter(Boolean).map(JSON.parse) : [],
    };
    fixtures.push(result);
    return result;
}
async function eventually(predicate, label, timeout = 2500) {
    const deadline = GLib.get_monotonic_time() + timeout * 1000;
    while (!predicate()) {
        assert(GLib.get_monotonic_time() < deadline, `timed out: ${label}`);
        await sleep(10);
    }
}
async function rejects(promise, predicate, label) {
    let error;
    try { await promise; } catch (caught) { error = caught; }
    assert(error && predicate(error), `${label}: ${error?.message ?? 'unexpected success'}`);
}
const tests = [];
const test = (name, fn) => tests.push([name, fn]);
function controller(f, extra = {}) {
    const values = [];
    const states = [];
    const errors = [];
    const object = new BrightnessController(f.client, {
        intervalMs: 30,
        onValue: percent => values.push(percent),
        onState: status => states.push(status),
        onError: error => errors.push(error),
        ...extra,
    });
    return {object, values, states, errors};
}

test('client preserves strict raw/probe contracts and argv token', async () => {
    const f = fixture();
    const found = await f.client.probe();
    assert(found.percent === 40 && found.connectionToken === 'connection-A', 'probe value/token');
    assert(await f.client.getBrightness(found.connectionToken) === 40, 'get value');
    await f.client.setBrightness(65, found.connectionToken);
    assert(f.state().percent === 65, 'set reached helper');
    const argv = f.events().find(e => e.event === 'start' && e.command === 'set').argv;
    assert(JSON.stringify(argv) === '["set","65","--connection","connection-A"]', 'protected argv');
});

test('invalid writes and connection tokens are rejected before spawning', async () => {
    const f = fixture();
    for (const percent of [-1, 101, 40.5, NaN, '40'])
        await rejects(f.client.setBrightness(percent, 'connection-A'), e => e.kind === 'arguments', 'invalid percentage');
    for (const token of ['', 'bad token', 'bad\nvalue', '$(touch /tmp/never-execute)', null])
        await rejects(f.client.getBrightness(token), e => e.kind === 'arguments', 'invalid token');
    assert(f.events().length === 0, 'invalid input never starts helper');
});

test('client rejects malformed successful stdout and failure stdout', async () => {
    const f = fixture();
    for (const stdout of ['40 extra\n', '40\n41\n', '-1\n', '101\n', '', ' 40\n', '40.0\n']) {
        f.update({stdout});
        await rejects(f.client.getBrightness('connection-A'), e => e.kind === 'protocol', `get ${JSON.stringify(stdout)}`);
    }
    for (const stdout of ['40\t\n', '40\tbad token\n', '40\ta\tb\n', '101\ta\n']) {
        f.update({stdout});
        await rejects(f.client.probe(), e => e.kind === 'protocol', 'probe malformed');
    }
    f.update({stdout: '40\n', exitCode: 4});
    await rejects(f.client.getBrightness('connection-A'), e => e.exitCode === 4 && e.kind === 'exit', 'exit code preserved');
});

test('client timeout sends TERM, force kills ignored TERM, and reaps', async () => {
    const f = fixture({getDelay: 3, ignoreTerm: true}, {timeoutMs: 250, graceMs: 60});
    await rejects(f.client.getBrightness('connection-A'), e => e.kind === 'timeout', 'watchdog');
    const events = f.events();
    assert(events.some(e => e.event === 'term'), 'TERM first');
    const pid = events.find(e => e.event === 'start').pid;
    assert(!GLib.file_test(`/proc/${pid}`, GLib.FileTest.EXISTS), 'child reaped before rejection');
    await f.client.stop();
});

test('client cancellation and signaled child retain error types', async () => {
    const f = fixture({getDelay: 3});
    const cancel = new Gio.Cancellable();
    const operation = f.client.getBrightness('connection-A', cancel);
    const handled = rejects(operation, e => e.kind === 'cancelled', 'cancelled');
    await eventually(() => f.events().some(e => e.event === 'start'), 'child start');
    cancel.cancel();
    await handled;
    f.update({getDelay: 0, signal: true});
    await rejects(f.client.getBrightness('connection-A'), e => e.kind === 'signal' && e.signal === 9, 'signal preserved');
});

test('100 changes merge to latest, serialize helpers, and deduplicate integers', async () => {
    const f = fixture({setDelay: 0.08});
    const c = controller(f);
    await c.object.refresh();
    for (let n = 1; n <= 100; n++)
        c.object.request(n);
    c.object.flush();
    await eventually(() => f.state().percent === 100, 'last value applied');
    c.object.request(100.1);
    c.object.request(100);
    await sleep(140);
    const starts = f.events().filter(e => e.event === 'start' && e.command === 'set');
    assert(starts.length <= 2, `coalesced writes: ${starts.length}`);
    assert(starts.at(-1).argv[1] === '100', 'final request last');
    let active = 0;
    for (const event of f.events()) {
        if (event.event === 'start') active++;
        if (event.event === 'end') active--;
        assert(active <= 1, 'maximum one subprocess');
    }
    await c.object.stop();
});

test('slow get cannot overwrite newer user input', async () => {
    const f = fixture({getDelay: 0.15});
    const c = controller(f);
    await c.object.refresh();
    const refresh = c.object.refresh();
    await eventually(() => f.events().some(e => e.event === 'start' && e.command === 'get'), 'slow get start');
    c.object.request(77);
    c.object.flush();
    await refresh;
    await eventually(() => f.state().percent === 77, 'write after get');
    assert(JSON.stringify(c.values) === '[40]', `stale read callbacks: ${c.values}`);
    await c.object.stop();
});

test('starting a drag invalidates a slow read before a value changes', async () => {
    const f = fixture({getDelay: 0.15});
    const c = controller(f);
    await c.object.refresh();
    f.update({percent: 60});
    const refresh = c.object.refresh();
    await eventually(() => f.events().some(e => e.event === 'start' && e.command === 'get'), 'drag read start');
    c.object.beginInteraction();
    await refresh;
    assert(JSON.stringify(c.values) === '[40]', 'drag start protects current UI before first movement');
    assert(f.events().filter(e => e.event === 'start' && e.command === 'set').length === 0, 'drag begin alone does not write');
    await c.object.stop();
});

test('stale read updates physical knowledge so returning to the old value still writes', async () => {
    const f = fixture({getDelay: 0.15});
    const c = controller(f);
    await c.object.refresh();
    // The external CLI changed brightness since our last confirmed read.
    f.update({percent: 60});
    const refresh = c.object.refresh();
    await eventually(() => f.events().some(e => e.event === 'start' && e.command === 'get'), 'changed get start');
    c.object.request(40);
    c.object.flush();
    await refresh;
    await eventually(() => f.state().percent === 40, 'latest input restored despite stale confirmed value');
    assert(JSON.stringify(c.values) === '[40]', 'stale external value never applied to UI');
    await c.object.stop();
});

test('transfer failure drops token and pending writes until explicit refresh and new input', async () => {
    const f = fixture({setDelay: 0.1});
    const c = controller(f);
    await c.object.refresh();
    c.object.request(60);
    c.object.flush();
    await eventually(() => f.events().some(e => e.event === 'start' && e.command === 'set'), 'set start');
    c.object.request(90);
    f.update({token: 'connection-B'});
    await eventually(() => c.errors.length === 1, 'token error');
    await sleep(100);
    assert(f.state().percent === 40, 'no old write reached new connection');
    c.object.request(80);
    await sleep(60);
    assert(f.events().filter(e => e.event === 'start' && e.command === 'set').length === 1, 'writes blocked before probe');
    await c.object.refresh();
    await sleep(70);
    assert(f.state().percent === 40, 'probe does not replay dropped write');
    c.object.request(55);
    c.object.flush();
    await eventually(() => f.state().percent === 55, 'new input reaches new token');
    await c.object.stop();
});

test('an undetected connection change cannot replay a pending value', async () => {
    const f = fixture({setDelay: 0.15});
    const c = controller(f);
    await c.object.refresh();
    c.object.request(61);
    c.object.flush();
    await eventually(() => f.events().some(e => e.event === 'start' && e.command === 'set'), 'write in flight');
    c.object.request(88);
    f.update({token: 'connection-B'});
    await eventually(() => c.errors.length > 0, 'connection boundary rejected');
    await c.object.refresh();
    await sleep(200);
    assert(f.state().percent === 40, 'no stale restoration on reconnect');
    await c.object.stop();
});

test('reconnection between successful calls refuses the first stale-token write', async () => {
    const f = fixture();
    const c = controller(f);
    await c.object.refresh();
    // No previous operation observed a failure: the connection silently changed.
    f.update({token: 'connection-B'});
    c.object.request(73);
    c.object.flush();
    await eventually(() => c.errors.length === 1, 'unobserved reconnection detected on protected write');
    assert(c.errors[0].exitCode === 8, 'helper token rejection preserved');
    assert(f.state().percent === 40, 'new connection untouched');
    await c.object.refresh();
    await sleep(100);
    assert(f.state().percent === 40, 'failed old-generation value not replayed after new probe');
    await c.object.stop();
});

test('read failures preserve last value and disconnected state differs from error', async () => {
    const f = fixture();
    const c = controller(f);
    await c.object.refresh();
    f.update({exitCode: 3});
    await c.object.refresh();
    assert(c.states.at(-1) === 'hidden', 'no device hidden');
    f.update({exitCode: 4});
    await c.object.refresh();
    assert(c.states.at(-1) === 'error', 'permission visibly disabled');
    assert(JSON.stringify(c.values) === '[40]', 'no invented read value');
    await c.object.stop();
});

test('idle controller does not poll after explicit refresh', async () => {
    const f = fixture();
    const c = controller(f);
    await c.object.refresh();
    const count = f.events().filter(e => e.event === 'start').length;
    const idleMs = Number(GLib.getenv('UBUNTRAFINE_IDLE_TEST_MS') ?? 100);
    await sleep(idleMs);
    assert(f.events().filter(e => e.event === 'start').length === count, 'no idle helper calls');
    await c.object.stop();
    print(`  idle observation: ${idleMs}ms, extra helper calls: 0`);
});

test('stopping an unstarted request prevents spawning any child', async () => {
    const f = fixture();
    const operation = f.client.probe();
    const handled = rejects(operation, e => e.kind === 'cancelled', 'queued cancellation');
    await f.client.stop();
    await handled;
    assert(f.events().length === 0, 'stopped queued request never spawned');
    await rejects(f.client.probe(), e => e.kind === 'cancelled', 'permanently stopped client');
});

test('stop force-kills an uncooperative child before a replacement client starts', async () => {
    const f = fixture({probeDelay: 3, ignoreTerm: true}, {graceMs: 80});
    const operation = f.client.probe();
    const handled = rejects(operation, e => e.kind === 'cancelled', 'stop cancellation');
    await eventually(() => f.events().some(e => e.event === 'start'), 'uncooperative child start');
    const oldPid = f.events().find(e => e.event === 'start').pid;
    const stopped = f.client.stop();
    f.update({probeDelay: 0, guardPid: oldPid});
    const next = new UfctlClient(f.helper);
    const replacement = next.probe();
    await stopped;
    await handled;
    await replacement;
    const starts = f.events().filter(e => e.event === 'start');
    assert(starts.length === 2 && !starts[1].guardAlive, 'replacement starts only after old child reaped');
    assert(!GLib.file_test(`/proc/${oldPid}`, GLib.FileTest.EXISTS), 'forced child reaped');
    await next.stop();
});

test('stop suppresses delayed read and immediate re-enable awaits old child reap', async () => {
    const f = fixture({probeDelay: 3, termDelay: 0.12}, {graceMs: 400});
    const c = controller(f);
    const oldRead = c.object.refresh();
    await eventually(() => f.events().some(e => e.event === 'start'), 'old probe start');
    const stopped = c.object.stop();
    // Different client instance, same module: replacement starts only after old cleanup.
    f.update({probeDelay: 0, termDelay: 0.12});
    const next = new UfctlClient(f.helper, {timeoutMs: 1000, graceMs: 400});
    const replacement = next.probe();
    await stopped;
    const oldPid = f.events().find(e => e.event === 'start').pid;
    assert(!GLib.file_test(`/proc/${oldPid}`, GLib.FileTest.EXISTS), 'old child reaped');
    await oldRead;
    assert(c.values.length === 0, 'no UI callback after stop');
    await replacement;
    const events = f.events();
    assert(events.findIndex(e => e.event === 'end') < events.findLastIndex(e => e.event === 'start'), 'old end before new start');
    await next.stop();
});

let passed = 0;
try {
    for (const [name, fn] of tests) {
        await fn();
        passed++;
        print(`ok ${passed} - ${name}`);
    }
} finally {
    for (const f of fixtures) {
        await f.client.stop();
        for (const name of ['fake-ufctl.py', 'state.json', 'state.tmp', 'events.jsonl']) {
            const file = Gio.File.new_for_path(`${f.dir}/${name}`);
            if (file.query_exists(null))
                file.delete(null);
        }
        Gio.File.new_for_path(f.dir).delete(null);
    }
}
print(`${passed} tests passed`);
