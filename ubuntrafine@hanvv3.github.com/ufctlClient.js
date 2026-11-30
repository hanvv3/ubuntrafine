import Gio from 'gi://Gio';
import GLib from 'gi://GLib';

// All instances share this barrier. A newly enabled extension cannot touch USB
// until a disabled instance has terminated AND reaped its last helper.
let processTail = Promise.resolve();

export class UfctlError extends Error {
    constructor(kind, message, details = {}) {
        super(message);
        this.name = 'UfctlError';
        this.kind = kind;
        Object.assign(this, details);
    }
}

const tokenPattern = /^[A-Za-z0-9._:-]{1,1024}$/;
const percentPattern = /^(0|[1-9][0-9]?|100)\n$/;

export class UfctlClient {
    constructor(helperPath, {timeoutMs = 3000, graceMs = 1500} = {}) {
        if (typeof helperPath !== 'string' || !GLib.path_is_absolute(helperPath))
            throw new UfctlError('configuration', 'ufctl helperPath must be absolute');
        this._helperPath = helperPath;
        this._timeoutMs = timeoutMs;
        this._graceMs = graceMs;
        this._stopped = false;
        this._pending = new Set();
        this._active = null;
        this._stopPromise = null;
    }

    async probe(cancellable = null) {
        const stdout = await this._enqueue(['probe', '--raw'], cancellable);
        const match = /^(0|[1-9][0-9]?|100)\t([A-Za-z0-9._:-]{1,1024})\n$/.exec(stdout);
        if (!match)
            throw new UfctlError('protocol', 'Invalid ufctl probe output');
        return {percent: Number(match[1]), connectionToken: match[2]};
    }

    async getBrightness(connectionToken, cancellable = null) {
        this._validateToken(connectionToken);
        const stdout = await this._enqueue(['get', '--raw', '--connection', connectionToken], cancellable);
        if (!percentPattern.test(stdout))
            throw new UfctlError('protocol', 'Invalid ufctl brightness output');
        return Number(stdout.trim());
    }

    async setBrightness(percent, connectionToken, cancellable = null) {
        this._validateToken(connectionToken);
        if (!Number.isInteger(percent) || percent < 0 || percent > 100)
            throw new UfctlError('arguments', 'Brightness must be an integer from 0 to 100');
        const stdout = await this._enqueue(['set', `${percent}`, '--connection', connectionToken], cancellable);
        if (stdout !== '')
            throw new UfctlError('protocol', 'Unexpected ufctl set output');
    }

    _validateToken(token) {
        if (typeof token !== 'string' || !tokenPattern.test(token))
            throw new UfctlError('arguments', 'Invalid ufctl connection token');
    }

    _enqueue(argv, cancellable) {
        const operation = processTail.then(() => {
            if (this._stopped || cancellable?.is_cancelled())
                throw new UfctlError('cancelled', 'ufctl request cancelled');
            return this._execute(argv, cancellable);
        });
        // A rejected operation must not poison the next instance's barrier.
        processTail = operation.catch(() => {});
        this._pending.add(operation);
        operation.then(() => this._pending.delete(operation), () => this._pending.delete(operation));
        return operation;
    }

    async _execute(argv, cancellable) {
        let child;
        try {
            child = Gio.Subprocess.new([this._helperPath, ...argv],
                Gio.SubprocessFlags.STDOUT_PIPE | Gio.SubprocessFlags.STDERR_PIPE);
        } catch (error) {
            throw new UfctlError('spawn', `Cannot start ufctl: ${error.message}`);
        }
        let watchdog = 0;
        let killTimer = 0;
        let cancelId = 0;
        let terminated = false;
        let abortError = null;
        const abort = kind => {
            if (terminated || abortError)
                return;
            abortError = new UfctlError(kind, kind === 'timeout'
                ? 'ufctl helper timed out' : 'ufctl request cancelled');
            child.send_signal(15);
            killTimer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, this._graceMs, () => {
                killTimer = 0;
                if (!terminated)
                    child.force_exit();
                return GLib.SOURCE_REMOVE;
            });
        };
        this._active = {abort};
        watchdog = GLib.timeout_add(GLib.PRIORITY_DEFAULT, this._timeoutMs, () => {
            watchdog = 0;
            abort('timeout');
            return GLib.SOURCE_REMOVE;
        });
        if (cancellable)
            cancelId = cancellable.connect(() => abort('cancelled'));

        // Do not cancel these I/O/wait operations: their completion owns reaping.
        // Cancelling communicate alone does not terminate or reap the child.
        const communicated = new Promise((resolve, reject) => {
            child.communicate_utf8_async(null, null, (process, result) => {
                try {
                    const [, stdout, stderr] = process.communicate_utf8_finish(result);
                    resolve({stdout, stderr});
                } catch (error) {
                    reject(new UfctlError('io', `Cannot read ufctl output: ${error.message}`));
                }
            });
        });
        const reaped = new Promise((resolve, reject) => {
            child.wait_async(null, (process, result) => {
                try {
                    process.wait_finish(result);
                    terminated = true;
                    resolve();
                } catch (error) {
                    reject(new UfctlError('io', `Cannot reap ufctl: ${error.message}`));
                }
            });
        });
        try {
            const [communication, wait] = await Promise.allSettled([communicated, reaped]);
            if (abortError)
                throw abortError;
            if (wait.status === 'rejected')
                throw wait.reason;
            if (child.get_if_signaled())
                throw new UfctlError('signal', 'ufctl terminated by signal', {signal: child.get_term_sig()});
            const exitCode = child.get_exit_status();
            if (exitCode !== 0) {
                const stderr = communication.status === 'fulfilled' ? communication.value.stderr.trim() : '';
                throw new UfctlError('exit', stderr || `ufctl exited with status ${exitCode}`, {exitCode});
            }
            if (communication.status === 'rejected')
                throw communication.reason;
            return communication.value.stdout;
        } finally {
            this._active = null;
            if (watchdog)
                GLib.source_remove(watchdog);
            if (killTimer)
                GLib.source_remove(killTimer);
            if (cancelId)
                cancellable.disconnect(cancelId);
        }
    }

    stop() {
        if (!this._stopPromise) {
            this._stopped = true;
            this._active?.abort('cancelled');
            this._stopPromise = Promise.allSettled([...this._pending]).then(() => {});
        }
        return this._stopPromise;
    }
}
