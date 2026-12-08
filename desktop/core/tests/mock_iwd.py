#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# A stand-in for iwd and systemd-networkd on a PRIVATE bus, for the network tests and nested test shells: never the
# system bus (refused). One Wi-Fi device (wlan0) whose networks, passwords and signal the test sets through the control
# object org.oblio.MockNetwork at /mock. Behaves like iwd 3.x where the client can see it: ObjectManager signals,
# PropertiesChanged, the agent asked for a new network's passphrase (the agent of the caller, else the first one),
# Failed after a wrong passphrase, InvalidFormat for a malformed one, NotConfigured for an enterprise network,
# agents dropped when their connection goes, one signal-level agent per station.
#   mock_iwd.py ADDRESS [--no-iwd]      exits when the bus goes away
import sys

from gi.repository import Gio, GLib

ADDRESS = sys.argv[1]
if "/run/dbus" in ADDRESS or "system_bus_socket" in ADDRESS:
    sys.exit("mock_iwd: refusing the system bus")

IWD = "net.connman.iwd"
ND = "org.freedesktop.network1"
ROOT = "/net/connman/iwd"
ADAPTER = ROOT + "/0"
DEV = ADAPTER + "/4"
AGENT_IF = IWD + ".Agent"
SIGNAL_IF = IWD + ".SignalLevelAgent"
PROPS = "org.freedesktop.DBus.Properties"

XML = f"""
<node>
 <interface name="org.freedesktop.DBus.ObjectManager">
  <method name="GetManagedObjects"><arg type="a{{oa{{sa{{sv}}}}}}" direction="out"/></method>
  <signal name="InterfacesAdded"><arg type="o"/><arg type="a{{sa{{sv}}}}"/></signal>
  <signal name="InterfacesRemoved"><arg type="o"/><arg type="as"/></signal>
 </interface>
 <interface name="{IWD}.AgentManager">
  <method name="RegisterAgent"><arg type="o" direction="in"/></method>
  <method name="UnregisterAgent"><arg type="o" direction="in"/></method>
 </interface>
 <interface name="{IWD}.Adapter">
  <property name="Powered" type="b" access="readwrite"/><property name="Name" type="s" access="read"/>
 </interface>
 <interface name="{IWD}.Device">
  <property name="Name" type="s" access="read"/><property name="Address" type="s" access="read"/>
  <property name="Powered" type="b" access="readwrite"/><property name="Adapter" type="o" access="read"/>
  <property name="Mode" type="s" access="readwrite"/>
 </interface>
 <interface name="{IWD}.Station">
  <method name="Scan"/>
  <method name="Disconnect"/>
  <method name="GetOrderedNetworks"><arg type="a(on)" direction="out"/></method>
  <method name="ConnectHiddenNetwork"><arg type="s" direction="in"/></method>
  <method name="RegisterSignalLevelAgent"><arg type="o" direction="in"/><arg type="an" direction="in"/></method>
  <method name="UnregisterSignalLevelAgent"><arg type="o" direction="in"/></method>
  <property name="State" type="s" access="read"/><property name="ConnectedNetwork" type="o" access="read"/>
  <property name="Scanning" type="b" access="read"/>
 </interface>
 <interface name="{IWD}.Network">
  <method name="Connect"/>
  <property name="Name" type="s" access="read"/><property name="Connected" type="b" access="read"/>
  <property name="Device" type="o" access="read"/><property name="Type" type="s" access="read"/>
  <property name="KnownNetwork" type="o" access="read"/>
 </interface>
 <interface name="{IWD}.KnownNetwork">
  <method name="Forget"/>
  <property name="Name" type="s" access="read"/><property name="Type" type="s" access="read"/>
  <property name="Hidden" type="b" access="read"/><property name="AutoConnect" type="b" access="readwrite"/>
 </interface>
 <interface name="{ND}.Manager">
  <method name="ListLinks"><arg type="a(iso)" direction="out"/></method>
  <property name="OperationalState" type="s" access="read"/>
 </interface>
 <interface name="{ND}.Link">
  <method name="Describe"><arg type="s" direction="out"/></method>
  <property name="OperationalState" type="s" access="read"/><property name="CarrierState" type="s" access="read"/>
  <property name="AddressState" type="s" access="read"/>
 </interface>
 <interface name="org.oblio.MockNetwork">
  <method name="AddNetwork"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="i" direction="in"/>
   <arg type="s" direction="in"/><arg type="b" direction="in"/><arg type="b" direction="in"/></method>
  <method name="RemoveNetwork"><arg type="s" direction="in"/></method>
  <method name="Rename"><arg type="s" direction="in"/><arg type="s" direction="in"/></method>
  <method name="SetSignal"><arg type="s" direction="in"/><arg type="i" direction="in"/></method>
  <method name="SendLevel"><arg type="y" direction="in"/></method>
  <method name="AskAgain"><arg type="s" direction="in"/></method>
  <method name="CancelAgent"><arg type="s" direction="in"/></method>
  <method name="SetHang"><arg type="b" direction="in"/></method>
  <method name="SetPresent"><arg type="b" direction="in"/></method>
  <method name="Restart"/>
  <method name="Agents"><arg type="as" direction="out"/></method>
  <method name="SignalAgents"><arg type="as" direction="out"/></method>
  <method name="LastPassphrase"><arg type="s" direction="out"/></method>
  <method name="Calls"><arg type="as" direction="out"/></method>
  <method name="SetLink"><arg type="s" direction="in"/><arg type="s" direction="in"/><arg type="s" direction="in"/></method>
  <method name="RemoveLink"><arg type="s" direction="in"/></method>
  <method name="Quit"/>
 </interface>
</node>"""
INFO = Gio.DBusNodeInfo.new_for_xml(XML)
IFACE = {i.name: i for i in INFO.interfaces}
TYPES = {i.name: {p.name: p.signature for p in i.properties} for i in INFO.interfaces}

conn = Gio.DBusConnection.new_for_address_sync(
    ADDRESS, Gio.DBusConnectionFlags.AUTHENTICATION_CLIENT | Gio.DBusConnectionFlags.MESSAGE_BUS_CONNECTION, None, None)
loop = GLib.MainLoop()
conn.connect("closed", lambda *a: loop.quit())


class Net:
    def __init__(self, ssid, kind, dbm, password, hidden, known):
        self.ssid, self.name, self.kind, self.dbm, self.password = ssid, ssid, kind, dbm, password
        self.hidden, self.known, self.connected, self.ask_again, self.shown = hidden, known, False, False, False
        tag = ssid.encode().hex() + "_" + kind
        self.path, self.known_path = f"{DEV}/{tag}", f"{ROOT}/{tag}"


s = {"present": False, "powered": True, "state": "disconnected", "connected": None, "scanning": False,
     "hang": False, "last": "", "pending_agent": None}
nets = {}            # ssid -> Net
agents = {}          # unique name -> agent path
signal_agent = {}    # "owner", "path", "levels"
calls = []
links = {}           # name -> {"index", "name", "oper", "carrier", "reg"}
regs = []


def var(iface, name, value):
    return GLib.Variant(TYPES[iface][name], value)


def props(path, iface):
    v = {}
    if iface == IWD + ".Adapter":
        v = {"Powered": s["powered"], "Name": "phy0"}
    elif iface == IWD + ".Device":
        v = {"Name": "wlan0", "Address": "02:00:00:00:00:01", "Powered": s["powered"], "Adapter": ADAPTER,
             "Mode": "station"}
    elif iface == IWD + ".Station":
        v = {"State": s["state"], "Scanning": s["scanning"]}
        if s["connected"]:
            v["ConnectedNetwork"] = s["connected"].path
    elif iface == IWD + ".Network":
        n = by_path(path)
        v = {"Name": n.name, "Connected": n.connected, "Device": DEV, "Type": n.kind}
        if n.known:
            v["KnownNetwork"] = n.known_path
    elif iface == IWD + ".KnownNetwork":
        n = by_known(path)
        v = {"Name": n.name, "Type": n.kind, "Hidden": n.hidden, "AutoConnect": True}
    elif iface == ND + ".Manager":
        v = {"OperationalState": "routable"}
    elif iface == ND + ".Link":
        lk = link_by_path(path)
        v = {"OperationalState": lk["oper"], "CarrierState": lk["carrier"], "AddressState": "off"}
    return {k: var(iface, k, x) for k, x in v.items()}


def by_path(path):
    return next((n for n in nets.values() if n.path == path), None)


def by_known(path):
    return next((n for n in nets.values() if n.known_path == path and n.known), None)


def link_path(index):
    return "/org/freedesktop/network1/link/_3" + str(index)


def link_by_path(path):
    return next((lk for lk in links.values() if link_path(lk["index"]) == path), None)


def tree():
    t = {ROOT: [IWD + ".AgentManager"], ADAPTER: [IWD + ".Adapter"], DEV: [IWD + ".Device"]}
    if s["powered"]:
        t[DEV].append(IWD + ".Station")
        for n in nets.values():
            if n.shown:
                t[n.path] = [IWD + ".Network"]
    for n in nets.values():
        if n.known:
            t[n.known_path] = [IWD + ".KnownNetwork"]
    return t


def emit(path, iface, name, args):
    conn.emit_signal(None, path, iface, name, args)


def changed(path, iface, values, invalidated=()):
    if not s["present"]:
        return
    v = {k: var(iface, k, x) for k, x in values.items()}
    emit(path, PROPS, "PropertiesChanged", GLib.Variant("(sa{sv}as)", (iface, v, list(invalidated))))


def added(path, ifaces):
    if s["present"]:
        emit("/", "org.freedesktop.DBus.ObjectManager", "InterfacesAdded",
             GLib.Variant("(oa{sa{sv}})", (path, {i: props(path, i) for i in ifaces})))


def removed(path, ifaces):
    if s["present"]:
        emit("/", "org.freedesktop.DBus.ObjectManager", "InterfacesRemoved", GLib.Variant("(oas)", (path, ifaces)))


def station(**values):
    for k, x in values.items():
        s[{"State": "state", "Scanning": "scanning"}[k]] = x
    changed(DEV, IWD + ".Station", values)


def level_of(dbm):
    levels = signal_agent.get("levels", [])
    return next((i for i, t in enumerate(levels) if dbm >= t * 100), len(levels))


def send_level(level):
    if signal_agent:
        conn.call(signal_agent["owner"], signal_agent["path"], SIGNAL_IF, "Changed",
                  GLib.Variant("(oy)", (DEV, level)), None, Gio.DBusCallFlags.NONE, -1, None, None)


def show(n):
    if not n.shown and s["powered"] and not n.hidden:
        n.shown = True
        n.reg = conn.register_object(n.path, IFACE[IWD + ".Network"], on_call)
        added(n.path, [IWD + ".Network"])


def unshow(n):
    if n.shown:
        if n.connected:
            drop_connection()
        n.shown = False
        conn.unregister_object(n.reg)
        removed(n.path, [IWD + ".Network"])


def set_known(n, known):
    if n.known == known:
        return
    n.known = known
    if known:
        n.known_reg = conn.register_object(n.known_path, IFACE[IWD + ".KnownNetwork"], on_call)
        added(n.known_path, [IWD + ".KnownNetwork"])
        if n.shown:
            changed(n.path, IWD + ".Network", {"KnownNetwork": n.known_path})
    else:
        conn.unregister_object(n.known_reg)
        removed(n.known_path, [IWD + ".KnownNetwork"])
        if n.shown:
            changed(n.path, IWD + ".Network", {}, ["KnownNetwork"])


def drop_connection():
    n = s["connected"]
    if not n:
        return
    s["connected"] = None
    n.connected = False
    changed(n.path, IWD + ".Network", {"Connected": False})
    s["state"] = "disconnected"
    changed(DEV, IWD + ".Station", {"State": "disconnected"}, ["ConnectedNetwork"])


def join(n):
    if s["connected"] and s["connected"] is not n:
        drop_connection()
    s["connected"] = n
    n.connected = True
    changed(n.path, IWD + ".Network", {"Connected": True})
    s["state"] = "connected"
    changed(DEV, IWD + ".Station", {"State": "connected", "ConnectedNetwork": n.path})
    send_level(level_of(n.dbm))


def error(inv, name, text="mock"):
    inv.return_dbus_error(name, text)


def later(ms, fn):
    def run():
        fn()
        return False
    GLib.timeout_add(ms, run)


def ask_agent(inv, sender, n, done):
    owner = sender if sender in agents else next(iter(agents), None)
    if owner is None:
        return error(inv, IWD + ".NoAgent")
    request = {"owner": owner, "inv": inv, "canceled": False}
    s["pending_agent"] = request
    s["state"] = "connecting"
    changed(DEV, IWD + ".Station", {"State": "connecting"})

    def answered(c, res):
        if request["canceled"]:
            return
        s["pending_agent"] = None
        try:
            pw = c.call_finish(res).unpack()[0]
        except GLib.Error:
            s["state"] = "connected" if s["connected"] else "disconnected"
            changed(DEV, IWD + ".Station", {"State": s["state"]})
            return error(inv, IWD + ".Aborted")
        s["last"] = pw
        if not 8 <= len(pw) <= 63:
            s["state"] = "connected" if s["connected"] else "disconnected"
            changed(DEV, IWD + ".Station", {"State": s["state"]})
            return error(inv, IWD + ".InvalidFormat")
        done(pw)
    conn.call(owner, agents[owner], AGENT_IF, "RequestPassphrase", GLib.Variant("(o)", (n.path,)),
              GLib.VariantType("(s)"), Gio.DBusCallFlags.NONE, 120000, None, answered)


def connect(inv, sender, n):
    calls.append("Connect " + n.ssid)
    if s["hang"]:
        return
    if n.kind == "8021x" and not n.known:
        return error(inv, IWD + ".NotConfigured")
    if n.kind == "open" or (n.known and not n.ask_again):
        def ok():
            join(n)
            inv.return_value(None)
        return later(50, ok)

    def check(pw):
        if pw == n.password:
            n.ask_again = False
            set_known(n, True)
            join(n)
            inv.return_value(None)
        else:
            def fail():
                if n.known:
                    n.ask_again = True
                s["state"] = "connected" if s["connected"] else "disconnected"
                changed(DEV, IWD + ".Station", {"State": s["state"]})
                error(inv, IWD + ".Failed", "Operation failed")
            later(150, fail)
    ask_agent(inv, sender, n, check)


def scan_done():
    station(Scanning=False)


def on_call(c, sender, path, iface, method, params, inv):
    a = params.unpack()
    if iface == PROPS:
        target, name = a[0], (a[1] if len(a) > 1 else None)
        if method == "GetAll":
            return inv.return_value(GLib.Variant("(a{sv})", (props(path, target),)))
        if method == "Get":
            p = props(path, target)
            if name not in p:
                return error(inv, "org.freedesktop.DBus.Error.InvalidArgs")
            return inv.return_value(GLib.Variant("(v)", (p[name],)))
        if method == "Set" and target == IWD + ".Device" and name == "Powered":
            calls.append("Powered " + str(a[2]))
            power(bool(a[2]))
            return inv.return_value(None)
        return error(inv, "org.freedesktop.DBus.Error.PropertyReadOnly")
    if iface == "org.freedesktop.DBus.ObjectManager":
        objs = {p: {i: props(p, i) for i in ifs} for p, ifs in tree().items()}
        return inv.return_value(GLib.Variant("(a{oa{sa{sv}}})", (objs,)))
    if iface == IWD + ".AgentManager":
        if method == "RegisterAgent":
            if sender in agents:
                return error(inv, IWD + ".AlreadyExists")
            agents[sender] = a[0]
        elif agents.pop(sender, None) is None:
            return error(inv, IWD + ".NotFound")
        calls.append(method)
        return inv.return_value(None)
    if iface == IWD + ".Station":
        if method == "Scan":
            calls.append("Scan")
            if s["scanning"]:
                return error(inv, IWD + ".Busy")
            station(Scanning=True)
            later(150, scan_done)
            return inv.return_value(None)
        if method == "GetOrderedNetworks":
            shown = sorted((n for n in nets.values() if n.shown), key=lambda n: -n.dbm)
            return inv.return_value(GLib.Variant("(a(on))", ([(n.path, n.dbm) for n in shown],)))
        if method == "Disconnect":
            calls.append("Disconnect")
            if not s["connected"]:
                return error(inv, IWD + ".NotConnected")
            s["state"] = "disconnecting"
            changed(DEV, IWD + ".Station", {"State": "disconnecting"})

            def done():
                drop_connection()
                inv.return_value(None)
            return later(50, done)
        if method == "ConnectHiddenNetwork":
            calls.append("ConnectHidden " + a[0])
            n = nets.get(a[0])
            if n is None:
                return error(inv, IWD + ".NotFound")
            if not n.hidden:
                return error(inv, IWD + ".NotHidden")
            n.hidden = False
            show(n)
            return connect(inv, sender, n)
        if method == "RegisterSignalLevelAgent":
            if signal_agent:
                return error(inv, IWD + ".AlreadyExists")
            signal_agent.update(owner=sender, path=a[0], levels=list(a[1]))
            calls.append("RegisterSignalLevelAgent " + ",".join(map(str, a[1])))
            inv.return_value(None)
            if s["connected"]:
                send_level(level_of(s["connected"].dbm))
            return
        if method == "UnregisterSignalLevelAgent":
            if signal_agent.get("owner") != sender:
                return error(inv, IWD + ".NotFound")
            signal_agent.clear()
            return inv.return_value(None)
    if iface == IWD + ".Network":
        return connect(inv, sender, by_path(path))
    if iface == IWD + ".KnownNetwork":
        n = by_known(path)
        calls.append("Forget " + n.ssid)
        if n.connected:
            drop_connection()
        set_known(n, False)
        return inv.return_value(None)
    if iface == ND + ".Manager":
        return inv.return_value(GLib.Variant("(a(iso))", ([(lk["index"], name, link_path(lk["index"]))
                                                            for name, lk in sorted(links.items(),
                                                                                   key=lambda x: x[1]["index"])],)))
    if iface == ND + ".Link":
        lk = link_by_path(path)
        kind = "wlan" if lk["name"].startswith("wl") else "loopback" if lk["name"] == "lo" else "ether"
        return inv.return_value(GLib.Variant("(s)", ('{"Index": %d, "Name": "%s", "Type": "%s"}'
                                                      % (lk["index"], lk["name"], kind),)))
    return control(method, a, inv)


def power(on):
    if s["powered"] == on:
        return
    if not on:
        drop_connection()
        for n in nets.values():
            unshow(n)
        s["powered"] = False
        # like iwd: the signal agent goes with the station, told by Release
        if signal_agent:
            conn.call(signal_agent["owner"], signal_agent["path"], SIGNAL_IF, "Release", GLib.Variant("(o)", (DEV,)),
                      None, Gio.DBusCallFlags.NONE, -1, None, None)
            signal_agent.clear()
        removed(DEV, [IWD + ".Station"])
        changed(DEV, IWD + ".Device", {"Powered": False})
    else:
        s["powered"] = True
        changed(DEV, IWD + ".Device", {"Powered": True})
        added(DEV, [IWD + ".Station"])
        for n in nets.values():
            show(n)


def own(present):
    if present == s["present"]:
        return
    s["present"] = present
    if present:
        conn.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
                       GLib.Variant("(su)", (IWD, 4)), None, Gio.DBusCallFlags.NONE, -1, None)
    else:
        agents.clear()
        signal_agent.clear()
        conn.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "ReleaseName",
                       GLib.Variant("(s)", (IWD,)), None, Gio.DBusCallFlags.NONE, -1, None)


def control(method, a, inv):
    out = None
    if method == "AddNetwork":
        n = Net(*a)
        nets[n.ssid] = n
        if n.known:
            n.known = False
            set_known(n, True)
        show(n)
    elif method == "RemoveNetwork":
        unshow(nets[a[0]])
        if nets[a[0]].known:
            set_known(nets[a[0]], False)
        del nets[a[0]]
    elif method == "Rename":
        n = nets[a[0]]
        n.name = a[1]
        if n.shown:
            changed(n.path, IWD + ".Network", {"Name": a[1]})
    elif method == "SetSignal":
        nets[a[0]].dbm = a[1]
    elif method == "SendLevel":
        send_level(a[0])
    elif method == "AskAgain":
        nets[a[0]].ask_again = True
    elif method == "CancelAgent":
        # like iwd giving up on the agent: Cancel to the agent, Aborted to the Connect
        request = s["pending_agent"]
        if request:
            request["canceled"] = True
            s["pending_agent"] = None
            conn.call(request["owner"], agents[request["owner"]], AGENT_IF, "Cancel", GLib.Variant("(s)", (a[0],)),
                      None, Gio.DBusCallFlags.NONE, -1, None, None)
            s["state"] = "connected" if s["connected"] else "disconnected"
            changed(DEV, IWD + ".Station", {"State": s["state"]})
            error(request["inv"], IWD + ".Aborted")
    elif method == "SetHang":
        s["hang"] = a[0]
    elif method == "SetPresent":
        own(a[0])
    elif method == "Restart":
        own(False)
        later(200, lambda: own(True))
    elif method == "Agents":
        out = GLib.Variant("(as)", ([k + " " + v for k, v in agents.items()],))
    elif method == "SignalAgents":
        out = GLib.Variant("(as)", ([signal_agent["owner"] + " " + signal_agent["path"]] if signal_agent else [],))
    elif method == "LastPassphrase":
        out = GLib.Variant("(s)", (s["last"],))
    elif method == "Calls":
        out = GLib.Variant("(as)", (calls[:],))
        calls.clear()
    elif method == "SetLink":
        name, carrier, oper = a
        if name not in links:
            links[name] = {"index": len(links) + 1, "name": name, "oper": oper, "carrier": carrier}
            links[name]["reg"] = conn.register_object(link_path(links[name]["index"]), IFACE[ND + ".Link"], on_call)
            changed("/org/freedesktop/network1", ND + ".Manager", {"OperationalState": "routable"})
        else:
            links[name].update(oper=oper, carrier=carrier)
            changed(link_path(links[name]["index"]), ND + ".Link", {"OperationalState": oper, "CarrierState": carrier})
    elif method == "RemoveLink":
        lk = links.pop(a[0])
        changed("/org/freedesktop/network1", ND + ".Manager", {"OperationalState": "degraded"})
        conn.unregister_object(lk["reg"])
    elif method == "Quit":
        later(10, loop.quit)
    inv.return_value(out)


def owner_changed(c, sender, path, iface, signal, params):
    name, old, new = params.unpack()
    if new == "" and name.startswith(":"):
        agents.pop(name, None)
        if signal_agent.get("owner") == name:
            signal_agent.clear()


conn.signal_subscribe("org.freedesktop.DBus", "org.freedesktop.DBus", "NameOwnerChanged", "/org/freedesktop/DBus",
                      None, Gio.DBusSignalFlags.NONE, owner_changed)
for p, ifs in {"/": ["org.freedesktop.DBus.ObjectManager"], ROOT: [IWD + ".AgentManager"],
               ADAPTER: [IWD + ".Adapter"], DEV: [IWD + ".Device", IWD + ".Station"],
               "/org/freedesktop/network1": [ND + ".Manager"], "/mock": ["org.oblio.MockNetwork"]}.items():
    for i in ifs:
        regs.append(conn.register_object(p, IFACE[i], on_call))
for name in (ND, "org.oblio.MockNetwork"):
    conn.call_sync("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
                   GLib.Variant("(su)", (name, 4)), None, Gio.DBusCallFlags.NONE, -1, None)
links["lo"] = {"index": 1, "name": "lo", "oper": "carrier", "carrier": "carrier"}
links["lo"]["reg"] = conn.register_object(link_path(1), IFACE[ND + ".Link"], on_call)
if "--no-iwd" not in sys.argv:
    own(True)
print("mock ready", flush=True)
loop.run()
