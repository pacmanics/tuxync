// SPDX-FileCopyrightText: 2026 PacmanicS
// SPDX-License-Identifier: GPL-3.0-or-later

const Gio = imports.gi.Gio;
const AppletManager = imports.ui.appletManager;
const xml = '<node><interface name="org.tuxync.Menu"><method name="CloseIfOpen"/></interface></node>';
let endpoint = null;

function init() {
}

function enable() {
    endpoint = Gio.DBusExportedObject.wrapJSObject(xml, {
        CloseIfOpen() {
            const applets = AppletManager.getRunningInstancesForUuid('menu@cinnamon.org');
            for (const applet of applets) {
                if (applet.menu && applet.menu.isOpen)
                    applet.menu.close(false);
            }
        }
    });
    endpoint.export(Gio.DBus.session, '/org/tuxync/Menu');
}

function disable() {
    if (endpoint)
        endpoint.unexport();
    endpoint = null;
}
