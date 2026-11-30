import * as Main from 'resource:///org/gnome/shell/ui/main.js';

// GNOME 46's volume anchor is private API; keep the dependency in one place.
// The slider is already registered with addExternalIndicator(). Re-registering
// with insertItemBefore() would also register its menu overlay a second time.
export function placeBeforeVolume(slider) {
    const quickSettings = Main.panel.statusArea.quickSettings;
    const anchor = quickSettings?._volumeOutput?.quickSettingsItems?.[0];
    const parent = slider?.get_parent();
    if (!anchor || !parent || anchor.get_parent() !== parent)
        return false;
    parent.set_child_below_sibling(slider, anchor);
    return true;
}
