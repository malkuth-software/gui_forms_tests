"""The GUI.Forms AT-SPI bridge's wire contract against the bus's own.

Registered with ctest as ``gui_forms_atspi_introspection_tests``:

    atspi_introspection_client.py FIXTURE

FIXTURE is ``gui_forms_linux_accessibility_atspi_fixture``. Inside a private
session bus with the AT-SPI bus launcher and registry (the session of
tests/linux_accessibility_client.py), it checks the one signature table the
bridge answers, calls and emits from (src/host/linux/accessibility/
atspi_mapping.hpp; the fixture prints it with ``--signatures``):

1. Against the bus. Every interface of the table that the session bus's
   launcher (org.a11y.Bus), the registry (Registry, DeviceEventController,
   and the desktop's Accessible, Component and Socket) or an installed
   at-spi2-core interface XML file publishes, compared member by member
   through org.freedesktop.DBus.Introspectable: a method's in and out
   signatures, a signal's signature, a property's type. A difference fails;
   a member the oracle lacks is listed, not failed (a newer member than the
   installed at-spi2-core). Interfaces no oracle publishes are listed as
   unchecked.
2. Against the bridge. With the fixture running (``--events``), every
   object it publishes: Introspect names the interfaces GetInterfaces does,
   with the table's members; every read-only method of each interface
   answers with the table's out signature, called with default arguments
   (an UnknownMethod or org.a11y.atspi.Error.Signature fails); GetAll gives
   each table property in its table type.
3. Events and keys, the ones Orca follows. Through libatspi listeners: an
   Event.Window activate (the fixture toggles activation) and an Event.Focus
   after Component.GrabFocus on the button, which libatspi only delivers when
   the event's signature parses. Through a bus monitor: the fixture's
   DeviceEventController.NotifyListenersSync calls carry the table's
   signature and the registry answers them without an error.

Results: 0 when every check passes, 1 on a mismatch. A missing prerequisite
(no display, no session bus tools, no AT-SPI daemons, no PyGObject) skips
with 77, or fails on CI as linux_accessibility_client.py does.

Standard library and PyGObject only; Python 3.10+.
"""

from __future__ import annotations

import os
from pathlib import Path
import subprocess
import sys
import threading
import time
import traceback
from types import ModuleType
import xml.etree.ElementTree as ElementTree

sys.path.insert(0, str(Path(__file__).resolve().parent))

import linux_accessibility_client as client  # noqa: E402

REGISTRY: str = 'org.a11y.atspi.Registry'
ROOT_PATH: str = '/org/a11y/atspi/accessible/root'
CACHE_PATH: str = '/org/a11y/atspi/cache'
PROPERTIES: str = 'org.freedesktop.DBus.Properties'
INTROSPECTABLE: str = 'org.freedesktop.DBus.Introspectable'
DEVICE_CONTROLLER: str = 'org.a11y.atspi.DeviceEventController'
# Where distributions put at-spi2-core's interface XML, when they install it.
XML_DIRECTORIES: tuple[str, ...] = (
    '/usr/share/dbus-1/interfaces',
    '/usr/share/at-spi2-core',
    '/usr/share/at-spi2-core/xml',
)
# Methods the bridge answers that change state; never called with default
# arguments.
READ_PREFIXES: tuple[str, ...] = ('Get', 'Is', 'Contains')
CALL_TIMEOUT_MS: int = 5000

Members = dict[str, tuple[str, ...]]


class Contract:
    """The bridge's table, as the fixture prints it."""

    def __init__(self, text: str) -> None:
        self.served: dict[str, Members] = {}
        self.called: dict[str, Members] = {}
        self.signals: dict[str, Members] = {}
        self.properties: dict[str, Members] = {}
        line: str
        for line in text.splitlines():
            fields: list[str] = line.split('\t')
            kind: str = fields[0]
            table: dict[str, Members] | None = {
                'served': self.served, 'called': self.called,
                'signal': self.signals, 'property': self.properties}.get(kind)
            client.check(table is not None and len(fields) >= 4, 'signature line parses: ' + repr(line))
            table.setdefault(fields[1], {})[fields[2]] = tuple(fields[3:])

    def interfaces(self) -> set[str]:
        names: set[str] = set()
        table: dict[str, Members]
        for table in (self.served, self.called, self.signals, self.properties):
            names.update(table.keys())
        return names


class Published:
    """One introspection document's interfaces, member by member, in the
    Contract's shapes: a method as (in, out), a signal as (signature,), a
    property as (type, access)."""

    def __init__(self) -> None:
        self.methods: dict[str, Members] = {}
        self.signals: dict[str, Members] = {}
        self.properties: dict[str, Members] = {}

    def add(self, document: str) -> None:
        root: ElementTree.Element = ElementTree.fromstring(document)
        interface: ElementTree.Element
        for interface in root.iter('interface'):
            name: str = interface.get('name', '')
            methods: Members = self.methods.setdefault(name, {})
            signals: Members = self.signals.setdefault(name, {})
            properties: Members = self.properties.setdefault(name, {})
            member: ElementTree.Element
            for member in interface.findall('method'):
                inputs: str = ''.join(argument.get('type', '') for argument in member.findall('arg')
                                      if argument.get('direction', 'in') == 'in')
                outputs: str = ''.join(argument.get('type', '') for argument in member.findall('arg')
                                       if argument.get('direction', 'in') == 'out')
                methods[member.get('name', '')] = (inputs, outputs)
            for member in interface.findall('signal'):
                signals[member.get('name', '')] = (''.join(argument.get('type', '')
                                                           for argument in member.findall('arg')),)
            for member in interface.findall('property'):
                properties[member.get('name', '')] = (member.get('type', ''), member.get('access', ''))

    def interfaces(self) -> set[str]:
        names: set[str] = set(self.methods.keys())
        return names


def introspect(gio: ModuleType, glib: ModuleType, bus: object, name: str, path: str) -> str | None:
    """The introspection document of name's object at path; None when it
    has none (the name or the object is absent)."""
    try:
        reply: object = bus.call_sync(name, path, INTROSPECTABLE, 'Introspect', None,
                                      glib.VariantType.new('(s)'), gio.DBusCallFlags.NO_AUTO_START,
                                      CALL_TIMEOUT_MS, None)
    except glib.Error:
        return None
    document: str = reply.unpack()[0]
    return document


# The registry's objects that answer the methods the bridge calls on them,
# so a declared signature can be tried against what the registry takes.
CALLED_OBJECTS: dict[str, str] = {
    DEVICE_CONTROLLER: '/org/a11y/atspi/registry/deviceeventcontroller',
    REGISTRY: '/org/a11y/atspi/registry',
}


class Callee:
    """Tries a method the bridge calls with default arguments of a given
    signature on the registry: whether the registry takes that signature."""

    def __init__(self, gio: ModuleType, glib: ModuleType, connection: object) -> None:
        self.gio: ModuleType = gio
        self.glib: ModuleType = glib
        self.connection: object = connection

    def takes(self, interface: str, member: str, signature: str) -> bool | None:
        """True or False when the registry answers; None when it has no
        object for the interface."""
        path: str | None = CALLED_OBJECTS.get(interface)
        if path is None:
            return None
        arguments: object = self.glib.Variant('(' + signature + ')', tuple(
            default_value(self.glib, part) for part in split_types(signature)))
        try:
            self.connection.call_sync(REGISTRY, path, interface, member, arguments, None,
                                      self.gio.DBusCallFlags.NONE, CALL_TIMEOUT_MS, None)
        except self.glib.Error as error:
            remote: str = self.gio.DBusError.get_remote_error(error) or ''
            return remote not in ('org.freedesktop.DBus.Error.InvalidArgs', 'org.a11y.atspi.Error.Signature')
        return True


def compare(contract: Contract, oracle: Published, source: str, notes: list[str], callee: Callee) -> set[str]:
    """Compares every table interface the oracle publishes; returns them.

    A method the bridge calls whose declared in signature differs from the
    table's is tried on the registry in both forms: the registry's answer,
    not its declaration, is the oracle when it refuses what it declares and
    takes the table's form (at-spi2-core declares NotifyListenersSync
    (uiuuisb) and takes only (uiiiisb) or (uinnisb))."""
    checked: set[str] = set()
    interface: str
    for interface in contract.interfaces() & oracle.interfaces():
        checked.add(interface)
        member: str
        ours: tuple[str, ...]
        table: dict[str, Members]
        for table in (contract.served, contract.called):
            for member, ours in table.get(interface, {}).items():
                theirs: tuple[str, ...] | None = oracle.methods[interface].get(member)
                if theirs is None:
                    notes.append(source + ' has no ' + interface + '.' + member)
                    continue
                if (table is contract.called and theirs[1] == ours[1] and theirs[0] != ours[0]
                        and callee.takes(interface, member, theirs[0]) is False
                        and callee.takes(interface, member, ours[0]) is True):
                    notes.append(source + ' declares ' + interface + '.' + member + ' (' + theirs[0]
                                 + '); the registry refuses it and takes the bridge\'s (' + ours[0] + ')')
                    continue
                client.check(theirs == ours[:2], interface + '.' + member + ' is (' + ours[0] + ') -> (' + ours[1]
                             + ') in the bridge but (' + theirs[0] + ') -> (' + theirs[1] + ') in ' + source)
        for member, ours in contract.signals.get(interface, {}).items():
            theirs = oracle.signals[interface].get(member)
            if theirs is None:
                notes.append(source + ' has no signal ' + interface + '.' + member)
                continue
            client.check(theirs[0] == ours[0], 'signal ' + interface + '.' + member + ' is ' + ours[0]
                         + ' in the bridge but ' + theirs[0] + ' in ' + source)
        for member, ours in contract.properties.get(interface, {}).items():
            theirs = oracle.properties[interface].get(member)
            if theirs is None:
                notes.append(source + ' has no property ' + interface + '.' + member)
                continue
            client.check(theirs[0] == ours[0], 'property ' + interface + '.' + member + ' is ' + ours[0]
                         + ' in the bridge but ' + theirs[0] + ' in ' + source)
    return checked


def check_against_bus(gio: ModuleType, glib: ModuleType, contract: Contract, address: str) -> None:
    session_bus: object = gio.bus_get_sync(gio.BusType.SESSION, None)
    accessibility: object = client.connect_accessibility_bus(gio, glib, address, time.monotonic() + 15.0)
    callee: Callee = Callee(gio, glib, accessibility)
    sources: list[tuple[str, str | None]] = [
        ('the launcher', introspect(gio, glib, session_bus, 'org.a11y.Bus', '/org/a11y/bus')),
        ('the registry', introspect(gio, glib, accessibility, REGISTRY, '/org/a11y/atspi/registry')),
        ('the registry\'s device event controller',
         introspect(gio, glib, accessibility, REGISTRY, '/org/a11y/atspi/registry/deviceeventcontroller')),
        ('the registry\'s desktop', introspect(gio, glib, accessibility, REGISTRY, ROOT_PATH)),
    ]
    directory: str
    for directory in XML_DIRECTORIES:
        folder: Path = Path(directory)
        if folder.is_dir():
            file: Path
            for file in sorted(folder.glob('*.xml')):
                text: str = file.read_text(encoding='utf-8', errors='replace')
                if 'org.a11y' in text:
                    sources.append((str(file), text))
    checked: set[str] = set()
    notes: list[str] = []
    source: str
    document: str | None
    for source, document in sources:
        if document is None:
            continue
        oracle: Published = Published()
        oracle.add(document)
        checked |= compare(contract, oracle, source, notes, callee)
    accessibility.close_sync(None)
    client.check(DEVICE_CONTROLLER in checked and REGISTRY in checked,
                 'the registry publishes Registry and DeviceEventController through Introspect; checked: '
                 + ', '.join(sorted(checked)))
    note: str
    for note in notes:
        print('note: ' + note)
    print('checked against the bus: ' + ', '.join(sorted(checked)))
    print('no oracle on this system: ' + ', '.join(sorted(contract.interfaces() - checked)))


def default_value(glib: ModuleType, signature: str) -> object:
    """The default argument of one complete type, as GLib.Variant takes it."""
    first: str = signature[0]
    if first in 'ynqiuxth':
        return 0
    if first == 'b':
        return False
    if first == 'd':
        return 0.0
    if first in 'sg':
        return ''
    if first == 'o':
        return '/'
    if first == 'v':
        return glib.Variant('s', '')
    if first == 'a':
        return {} if signature.startswith('a{') else []
    if first == '(':
        return tuple(default_value(glib, part) for part in split_types(signature[1:-1]))
    raise client.Mismatch('no default for type ' + signature)


def split_types(signature: str) -> list[str]:
    """signature cut into its single complete types."""
    types: list[str] = []
    at: int = 0
    while at < len(signature):
        end: int = type_end(signature, at)
        types.append(signature[at:end])
        at = end
    return types


def type_end(signature: str, at: int) -> int:
    first: str = signature[at]
    if first == 'a':
        return type_end(signature, at + 1)
    if first in '({':
        close: str = ')' if first == '(' else '}'
        at += 1
        while signature[at] != close:
            at = type_end(signature, at)
        return at + 1
    return at + 1


def published_objects(gio: ModuleType, glib: ModuleType, bus: object, name: str) -> list[str]:
    """Every object path the application at name publishes, from its root."""
    paths: list[str] = []
    pending: list[str] = [ROOT_PATH]
    seen: set[str] = set()
    while pending:
        path: str = pending.pop()
        if path in seen:
            continue
        seen.add(path)
        paths.append(path)
        reply: object = bus.call_sync(name, path, 'org.a11y.atspi.Accessible', 'GetChildren', None,
                                      glib.VariantType.new('(a(so))'), gio.DBusCallFlags.NONE, CALL_TIMEOUT_MS,
                                      None)
        child: tuple[str, str]
        for child in reply.unpack()[0]:
            if child[0] == name:
                pending.append(child[1])
    return paths


def find_application_name(gio: ModuleType, glib: ModuleType, bus: object, fixture: subprocess.Popen[str]) -> str:
    """The unique name of the fixture's application under the desktop."""
    deadline: float = time.monotonic() + client.STARTUP_SECONDS
    while time.monotonic() < deadline and fixture.poll() is None:
        reply: object = bus.call_sync(REGISTRY, ROOT_PATH, 'org.a11y.atspi.Accessible', 'GetChildren', None,
                                      glib.VariantType.new('(a(so))'), gio.DBusCallFlags.NONE, CALL_TIMEOUT_MS,
                                      None)
        child: tuple[str, str]
        for child in reply.unpack()[0]:
            try:
                named: object = bus.call_sync(child[0], child[1], PROPERTIES, 'Get',
                                              glib.Variant('(ss)', ('org.a11y.atspi.Accessible', 'Name')),
                                              glib.VariantType.new('(v)'), gio.DBusCallFlags.NONE,
                                              CALL_TIMEOUT_MS, None)
            except glib.Error:
                continue
            if named.unpack()[0] == client.APPLICATION_NAME:
                return child[0]
        time.sleep(client.POLL_SECONDS)
    raise client.Mismatch('application "' + client.APPLICATION_NAME + '" registered under the desktop')


def check_object(gio: ModuleType, glib: ModuleType, bus: object, name: str, path: str,
                 contract: Contract) -> None:
    """Introspect, GetInterfaces, the read-only methods and GetAll of one
    published object, against the table."""
    document: str | None = introspect(gio, glib, bus, name, path)
    client.check(document is not None, path + ' answers Introspect')
    published: Published = Published()
    published.add(str(document))
    interfaces: set[str]
    if path == CACHE_PATH:
        interfaces = {'org.a11y.atspi.Cache'}
    else:
        reply: object = bus.call_sync(name, path, 'org.a11y.atspi.Accessible', 'GetInterfaces', None,
                                      glib.VariantType.new('(as)'), gio.DBusCallFlags.NONE, CALL_TIMEOUT_MS, None)
        interfaces = set(reply.unpack()[0])
    client.check(published.interfaces() == interfaces | {PROPERTIES, INTROSPECTABLE},
                 path + ' introspects as ' + ', '.join(sorted(published.interfaces())) + ' and lists '
                 + ', '.join(sorted(interfaces)))
    interface: str
    for interface in sorted(interfaces):
        member: str
        ours: tuple[str, ...]
        for member, ours in contract.served.get(interface, {}).items():
            client.check(published.methods[interface].get(member) == ours[:2],
                         path + ' introspects ' + interface + '.' + member + ' as in the table')
            if not member.startswith(READ_PREFIXES):
                continue
            arguments: object | None = None
            if ours[0] != '':
                arguments = glib.Variant('(' + ours[0] + ')',
                                         tuple(default_value(glib, part) for part in split_types(ours[0])))
            try:
                answered: object = bus.call_sync(name, path, interface, member, arguments, None,
                                                 gio.DBusCallFlags.NONE, CALL_TIMEOUT_MS, None)
            except glib.Error as error:
                remote: str | None = gio.DBusError.get_remote_error(error)
                client.check(remote not in ('org.freedesktop.DBus.Error.UnknownMethod',
                                            'org.a11y.atspi.Error.Signature'),
                             path + ' answers ' + interface + '.' + member + ': ' + str(error))
                continue
            client.check(answered.get_type_string() == '(' + ours[1] + ')',
                         path + ' answers ' + interface + '.' + member + ' as (' + ours[1] + '), got '
                         + answered.get_type_string())
        if path == CACHE_PATH:
            continue
        everything: object = bus.call_sync(name, path, PROPERTIES, 'GetAll', glib.Variant('(s)', (interface,)),
                                           glib.VariantType.new('(a{sv})'), gio.DBusCallFlags.NONE,
                                           CALL_TIMEOUT_MS, None)
        values: object = everything.get_child_value(0)
        types: dict[str, str] = {}
        index: int
        for index in range(values.n_children()):
            entry: object = values.get_child_value(index)
            types[entry.get_child_value(0).get_string()] = entry.get_child_value(1).get_variant().get_type_string()
        wanted: dict[str, str] = {member: ours[0] for member, ours in contract.properties.get(interface, {}).items()}
        client.check(types == wanted, path + ' GetAll(' + interface + ') gives ' + repr(types) + ', the table '
                     + repr(wanted))


class Monitor:
    """A bus monitor of the accessibility bus that records each
    NotifyListenersSync call and each reply."""

    def __init__(self, gio: ModuleType, glib: ModuleType, address: str) -> None:
        self.lock: threading.Lock = threading.Lock()
        self.calls: list[tuple[str, int, str]] = []
        self.replies: dict[tuple[str, int], tuple[str, str]] = {}
        self.gio: ModuleType = gio
        self.connection: object = client.connect_accessibility_bus(gio, glib, address, time.monotonic() + 15.0)
        self.unique_name: str = self.connection.get_unique_name() or ''
        # A monitor must never answer: the filter takes every message but the
        # bus's own replies to this connection (BecomeMonitor's among them),
        # which call_sync waits for.
        self.filter: int = self.connection.add_filter(self.seen)
        rules: list[str] = [
            "type='method_call',interface='" + DEVICE_CONTROLLER + "',member='NotifyListenersSync'",
            "type='method_return'", "type='error'"]
        self.connection.call_sync('org.freedesktop.DBus', '/org/freedesktop/DBus',
                                  'org.freedesktop.DBus.Monitoring', 'BecomeMonitor',
                                  glib.Variant('(asu)', (rules, 0)), None, gio.DBusCallFlags.NONE,
                                  CALL_TIMEOUT_MS, None)

    def seen(self, _connection: object, message: object, incoming: bool) -> object | None:
        if not incoming:
            return message
        kind: object = message.get_message_type()
        replies: tuple[object, object] = (self.gio.DBusMessageType.METHOD_RETURN, self.gio.DBusMessageType.ERROR)
        if (kind in replies and message.get_sender() == 'org.freedesktop.DBus'
                and message.get_destination() == self.unique_name):
            return message
        with self.lock:
            if kind == self.gio.DBusMessageType.METHOD_CALL and message.get_member() == 'NotifyListenersSync':
                self.calls.append((message.get_sender() or '', message.get_serial(), message.get_signature()))
            elif kind == self.gio.DBusMessageType.METHOD_RETURN:
                self.replies[(message.get_destination() or '', message.get_reply_serial())] = (
                    'return', message.get_signature())
            elif kind == self.gio.DBusMessageType.ERROR:
                self.replies[(message.get_destination() or '', message.get_reply_serial())] = (
                    'error', message.get_error_name() or '')
        return None

    def answered_call(self) -> tuple[str, str, str] | None:
        """The first call that has its reply: (call signature, reply kind,
        reply signature or error name)."""
        with self.lock:
            call: tuple[str, int, str]
            for call in self.calls:
                reply: tuple[str, str] | None = self.replies.get((call[0], call[1]))
                if reply is not None:
                    return (call[2], reply[0], reply[1])
        return None

    def close(self) -> None:
        self.connection.remove_filter(self.filter)
        self.connection.close_sync(None)


class Heard:
    """libatspi listeners for the events Orca follows, registered before the
    fixture starts, so the bridge knows a client listens (it keeps its tree
    current only then) and the first events are not missed."""

    def __init__(self, atspi: ModuleType) -> None:
        self.arrived: dict[str, int] = {'window:activate': 0, 'focus:': 0}
        self.listener: object = atspi.EventListener.new(self.heard)
        event_type: str
        for event_type in self.arrived:
            client.check(self.listener.register(event_type), 'libatspi registers a listener for ' + event_type)

    def heard(self, event: object) -> None:
        kind: str = str(event.type)
        key: str
        for key in self.arrived:
            if kind.startswith(key.rstrip(':')):
                self.arrived[key] += 1

    def close(self) -> None:
        event_type: str
        for event_type in self.arrived:
            self.listener.deregister(event_type)


def check_events_and_keys(gio: ModuleType, glib: ModuleType, bus: object, name: str, contract: Contract,
                          heard: Heard, monitor: Monitor, button_path: str) -> None:
    arrived: dict[str, int] = heard.arrived
    focused: object = bus.call_sync(name, button_path, 'org.a11y.atspi.Component', 'GrabFocus', None,
                                    glib.VariantType.new('(b)'), gio.DBusCallFlags.NONE, CALL_TIMEOUT_MS, None)
    client.check(focused.unpack()[0], 'GrabFocus on the button is taken')
    deadline: float = time.monotonic() + client.PUBLISH_SECONDS
    context: object = glib.MainContext.default()
    while time.monotonic() < deadline and (min(arrived.values()) == 0 or monitor.answered_call() is None):
        context.iteration(False)
        time.sleep(client.POLL_SECONDS)
    client.check(arrived['window:activate'] > 0, 'libatspi heard Event.Window Activate from the fixture')
    client.check(arrived['focus:'] > 0, 'libatspi heard Event.Focus after GrabFocus')
    answered: tuple[str, str, str] | None = monitor.answered_call()
    client.check(answered is not None, 'the fixture forwards keys through NotifyListenersSync and is answered')
    declared: str = contract.called[DEVICE_CONTROLLER]['NotifyListenersSync'][0]
    client.check(answered[0] == declared, 'NotifyListenersSync is sent as ' + answered[0] + ', the table says '
                 + declared)
    client.check(answered[1] == 'return', 'the registry answers NotifyListenersSync without an error, got '
                 + answered[2])


def run(fixture_path: str) -> int:
    import gi
    gi.require_version('Atspi', '2.0')
    gi.require_version('Gio', '2.0')
    from gi.repository import Gio, GLib
    session: client.Session = client.Session()
    fixture: subprocess.Popen[str] | None = None
    monitor: Monitor | None = None
    heard: Heard | None = None
    try:
        printed: subprocess.CompletedProcess[str] = subprocess.run([fixture_path, '--signatures'],
                                                                   capture_output=True, text=True, check=False)
        client.check(printed.returncode == 0, 'the fixture prints its signatures\n' + printed.stderr)
        contract: Contract = Contract(printed.stdout)
        session.start(Gio, GLib)
        from gi.repository import Atspi
        check_against_bus(Gio, GLib, contract, session.address)
        monitor = Monitor(Gio, GLib, session.address)
        heard = Heard(Atspi)
        fixture = subprocess.Popen([fixture_path, '--events'], stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                   text=True)
        bus: object = client.connect_accessibility_bus(Gio, GLib, session.address, time.monotonic() + 15.0)
        name: str = find_application_name(Gio, GLib, bus, fixture)
        paths: list[str] = published_objects(Gio, GLib, bus, name)
        button_path: str = ''
        path: str
        for path in paths + [CACHE_PATH]:
            check_object(Gio, GLib, bus, name, path, contract)
            if path != CACHE_PATH:
                named: object = bus.call_sync(name, path, PROPERTIES, 'Get',
                                              GLib.Variant('(ss)', ('org.a11y.atspi.Accessible', 'Name')),
                                              GLib.VariantType.new('(v)'), Gio.DBusCallFlags.NONE,
                                              CALL_TIMEOUT_MS, None)
                if named.unpack()[0] == 'Draw mark':
                    button_path = path
        client.check(button_path != '', 'the fixture publishes the "Draw mark" button')
        print('checked ' + str(len(paths) + 1) + ' published objects against the table')
        check_events_and_keys(Gio, GLib, bus, name, contract, heard, monitor, button_path)
        bus.close_sync(None)
        print('atspi introspection: passed')
        return 0
    except client.Mismatch as error:
        print('atspi introspection: FAILED: ' + str(error), file=sys.stderr)
        return 1
    except Exception:
        print('atspi introspection: FAILED with an exception', file=sys.stderr)
        traceback.print_exc()
        return 1
    finally:
        if heard is not None:
            heard.close()
        if monitor is not None:
            monitor.close()
        if fixture is not None:
            client.stop_fixture(fixture)
        session.stop()


def main(arguments: list[str]) -> int:
    if len(arguments) != 1:
        print('usage: atspi_introspection_client.py FIXTURE', file=sys.stderr)
        return 2
    if os.environ.get(client.SESSION_MARKER) == '1':
        return run(arguments[0])
    missing: str | None = client.missing_prerequisite()
    if missing is not None:
        return client.unsupported(missing)
    return client.run_in_session(arguments, str(Path(__file__).resolve()))


if __name__ == '__main__':
    sys.exit(main(sys.argv[1:]))
