import GLib from 'gi://GLib';

export class BrightnessController {
    constructor(client, {intervalMs = 75, onValue = () => {}, onState = () => {}, onError = () => {}} = {}) {
        this._client = client;
        this._intervalMs = intervalMs;
        this._onValue = onValue;
        this._onState = onState;
        this._onError = onError;
        this._token = null;
        this._confirmedPercent = null;
        this._pendingPercent = null;
        this._generation = 0;
        this._lastWriteStart = 0;
        this._timer = 0;
        this._busy = false;
        this._stopped = false;
        this._flushRequested = false;
        this._refreshRequested = false;
        this._refreshWaiters = [];
        this._stopPromise = null;
    }

    refresh() {
        if (this._stopped)
            return Promise.resolve();
        this._refreshRequested = true;
        const promise = new Promise(resolve => this._refreshWaiters.push(resolve));
        this._dispatch();
        return promise;
    }

    beginInteraction() {
        if (!this._stopped)
            this._generation++;
    }

    request(value) {
        if (this._stopped || !this._token || !Number.isFinite(value))
            return;
        const percent = Math.max(0, Math.min(100, Math.round(value)));
        // Every user event invalidates an in-flight read, even a duplicate.
        this._generation++;
        this._pendingPercent = percent;
        this._dispatch();
    }

    flush() {
        if (this._stopped)
            return;
        this._flushRequested = true;
        this._clearTimer();
        this._dispatch();
    }

    _clearTimer() {
        if (this._timer) {
            GLib.source_remove(this._timer);
            this._timer = 0;
        }
    }

    async _dispatch() {
        if (this._stopped || this._busy || this._timer)
            return;
        if (this._pendingPercent === this._confirmedPercent)
            this._pendingPercent = null;
        const writing = this._pendingPercent !== null && this._token !== null;
        if (!writing && !this._refreshRequested) {
            this._flushRequested = false;
            return;
        }
        if (writing && !this._flushRequested) {
            const elapsedMs = (GLib.get_monotonic_time() - this._lastWriteStart) / 1000;
            const remaining = this._intervalMs - elapsedMs;
            if (remaining > 0) {
                this._timer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, Math.ceil(remaining), () => {
                    this._timer = 0;
                    this._dispatch();
                    return GLib.SOURCE_REMOVE;
                });
                return;
            }
        }
        this._busy = true;
        const generation = this._generation;
        const percent = this._pendingPercent;
        const token = this._token;
        let waiters = [];
        if (writing) {
            this._pendingPercent = null;
            this._flushRequested = false;
            this._lastWriteStart = GLib.get_monotonic_time();
        } else {
            this._refreshRequested = false;
            waiters = this._refreshWaiters.splice(0);
        }
        try {
            if (writing) {
                await this._client.setBrightness(percent, token);
                if (!this._stopped)
                    this._confirmedPercent = percent;
            } else {
                const result = token
                    ? {percent: await this._client.getBrightness(token), connectionToken: token}
                    : await this._client.probe();
                if (!this._stopped) {
                    this._token = result.connectionToken;
                    // Even a UI-stale read is our latest physical observation.
                    // Keep it for deduplication of the user's queued value.
                    this._confirmedPercent = result.percent;
                    this._onState('ready');
                    if (generation === this._generation) {
                        this._onValue(result.percent);
                    }
                }
            }
        } catch (error) {
            if (!this._stopped) {
                this._token = null;
                this._confirmedPercent = null;
                this._pendingPercent = null;
                this._flushRequested = false;
                this._generation++;
                this._onState(error.exitCode === 3 ? 'hidden' : 'error');
                this._onError(error);
            }
        } finally {
            for (const resolve of waiters)
                resolve();
            this._busy = false;
            this._dispatch();
        }
    }

    stop() {
        if (!this._stopPromise) {
            this._stopped = true;
            this._generation++;
            this._clearTimer();
            this._token = null;
            this._pendingPercent = null;
            this._refreshRequested = false;
            for (const resolve of this._refreshWaiters.splice(0))
                resolve();
            this._stopPromise = this._client.stop();
        }
        return this._stopPromise;
    }
}
