import GLib from 'gi://GLib';

import {Extension} from 'resource:///org/gnome/shell/extensions/extension.js';
import * as Main from 'resource:///org/gnome/shell/ui/main.js';
import * as QuickSettings from 'resource:///org/gnome/shell/ui/quickSettings.js';
import {getLoginManager} from 'resource:///org/gnome/shell/misc/loginManager.js';

import {BrightnessController} from './brightnessController.js';
import {UfctlClient} from './ufctlClient.js';
import {placeBeforeVolume} from './quickSettingsLayout.js';

export default class UbuntrafineExtension extends Extension {
    enable() {
        const lifecycle = (this._lifecycle ?? 0) + 1;
        this._lifecycle = lifecycle;
        this._enabled = true;
        this._diagnostics = new Set();
        this._hasValue = false;
        this._placementTimer = 0;
        this._placementAttempts = 0;
        this._controller = null;

        this._quickSettings = Main.panel.statusArea.quickSettings;
        this._indicator = new QuickSettings.SystemIndicator();
        // SystemIndicator has no panel icon unless _addIndicator() is called.
        this._slider = new QuickSettings.QuickSlider({
            iconName: 'display-brightness-symbolic',
            iconLabel: 'UltraFine Brightness',
            menuEnabled: false,
            visible: false,
        });
        this._slider.slider.accessible_name = 'UltraFine Brightness';
        this._indicator.quickSettingsItems.push(this._slider);
        this._quickSettings.addExternalIndicator(this._indicator, 2);
        this._valueChangedId = this._slider.slider.connect('notify::value', () => {
            this._controller?.request(this._slider.slider.value * 100);
        });
        this._dragBeginId = this._slider.slider.connect('drag-begin', () => this._controller?.beginInteraction());
        this._dragEndId = this._slider.slider.connect('drag-end', () => this._controller?.flush());
        this._menuId = this._quickSettings.menu.connect('open-state-changed', (_menu, open) => {
            if (!open)
                return;
            this._ensurePlacement();
            this._controller?.refresh();
        });
        this._loginManager = getLoginManager();
        this._sleepId = this._loginManager.connect('prepare-for-sleep', (_manager, sleeping) => {
            // Closed menus refresh when next opened. No idle polling is needed.
            if (!sleeping && this._quickSettings.menu.isOpen)
                this._controller?.refresh();
        });
        this._ensurePlacement();

        // disable() is synchronous for actors. Hardware startup waits for its
        // asynchronous cleanup, and the client also has a module-wide barrier.
        Promise.resolve(this._cleanup).then(() => {
            if (!this._enabled || lifecycle !== this._lifecycle)
                return;
            try {
                const [, bytes] = GLib.file_get_contents(this.dir.get_child('install.json').get_path());
                const manifest = JSON.parse(new TextDecoder().decode(bytes));
                if (manifest.version !== 1)
                    throw new Error('Unsupported Ubuntrafine install manifest');
                const client = new UfctlClient(manifest.helperPath);
                this._controller = new BrightnessController(client, {
                    onValue: percent => {
                        if (!this._enabled || lifecycle !== this._lifecycle)
                            return;
                        this._hasValue = true;
                        this._slider.slider.show();
                        this._slider.slider.block_signal_handler(this._valueChangedId);
                        try {
                            this._slider.slider.value = percent / 100;
                        } finally {
                            this._slider.slider.unblock_signal_handler(this._valueChangedId);
                        }
                    },
                    onState: state => {
                        if (this._enabled && lifecycle === this._lifecycle)
                            this._setState(state);
                    },
                    onError: error => {
                        if (this._enabled && lifecycle === this._lifecycle && error.exitCode !== 3)
                            this._diagnose(`${error.kind}:${error.exitCode ?? ''}:${error.message}`, error.message);
                    },
                });
                this._controller.refresh();
            } catch (error) {
                this._setState('error');
                this._diagnose('configuration', error.message);
            }
        });
    }

    _setState(state) {
        const ready = state === 'ready';
        this._slider.visible = state !== 'hidden';
        this._slider.slider.reactive = ready;
        this._slider.slider.can_focus = ready;
        // QuickSlider's native focus/event forwarding lives on its slider bin.
        const bin = this._slider.slider.get_parent();
        bin.reactive = ready;
        bin.can_focus = ready;
        this._slider.slider.visible = ready || this._hasValue;
        this._slider.slider.accessible_name = ready
            ? 'UltraFine Brightness' : 'UltraFine Brightness unavailable';
        if (ready)
            this._slider.remove_style_pseudo_class('insensitive');
        else
            this._slider.add_style_pseudo_class('insensitive');
    }

    _diagnose(key, message) {
        if (this._diagnostics.has(key))
            return;
        this._diagnostics.add(key);
        console.error(`Ubuntrafine: ${message}`);
    }

    _ensurePlacement() {
        if (placeBeforeVolume(this._slider)) {
            this._cancelPlacement();
            return;
        }
        if (this._placementTimer)
            return;
        this._placementAttempts = 0;
        this._placementTimer = GLib.timeout_add(GLib.PRIORITY_DEFAULT, 250, () => {
            this._placementAttempts++;
            if (placeBeforeVolume(this._slider)) {
                this._placementTimer = 0;
                return GLib.SOURCE_REMOVE;
            }
            if (this._placementAttempts >= 8) {
                this._placementTimer = 0;
                this._diagnose('volume-anchor', 'GNOME 46 volume anchor unavailable; slider placement could not be verified');
                return GLib.SOURCE_REMOVE;
            }
            return GLib.SOURCE_CONTINUE;
        });
    }

    _cancelPlacement() {
        if (this._placementTimer) {
            GLib.source_remove(this._placementTimer);
            this._placementTimer = 0;
        }
    }

    disable() {
        this._enabled = false;
        this._lifecycle = (this._lifecycle ?? 0) + 1;
        this._cancelPlacement();
        if (this._menuId)
            this._quickSettings.menu.disconnect(this._menuId);
        this._menuId = 0;
        if (this._sleepId)
            this._loginManager.disconnect(this._sleepId);
        this._sleepId = 0;
        this._loginManager = null;
        if (this._controller)
            this._cleanup = this._controller.stop();
        this._controller = null;
        if (this._slider) {
            this._slider.slider.disconnect(this._valueChangedId);
            this._slider.slider.disconnect(this._dragBeginId);
            this._slider.slider.disconnect(this._dragEndId);
            // On installed Shell 46 QuickSettingsItem has no destroy handler
            // for this separate overlay menu. Its manager observes menu.destroy.
            this._slider.menu.destroy();
            this._slider.destroy();
        }
        if (this._indicator) {
            this._indicator.quickSettingsItems.length = 0;
            this._indicator.destroy();
        }
        this._slider = null;
        this._indicator = null;
        this._quickSettings = null;
        this._valueChangedId = 0;
        this._dragBeginId = 0;
        this._dragEndId = 0;
    }
}
