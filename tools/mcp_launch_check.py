"""Starts a GUI.Forms program with --mcp-fcfs and checks that it serves MCP (cp37).

The program (tests/mcp_launch_probe.cpp) must answer initialize with its
server information and tools/list with the built-in tools (snapshot, act,
capture among them) and the probe's own tool probe_ready, registered in its
window's ready callback, then end within the timeout after a hard disconnect
(the end of standard input alone ends only the stdio session, never the
program: MCP 1.0.6). A build whose MCP has no transport (an STXlib
package without stxlib::mcp) answers nothing and fails here.

Before the disconnect, the reply parts: probe_reply, the probe's second
tool, fills every part a ModelToolReply carries, and each must reach the
MCP result: text, an image, structured content as structuredContent (and
as a text item when the reply has no text), and a failure's own text
beside the error's (round 3: structuredContent and a failure's text never
reached the result).

Then the skills (SEP-2640): skills/list names gui-forms-interface and the
program's own skill. probe_register_late binds probe_late after the
session started; the program's tools.md must then name it, and the
interface skill's digests must be unchanged. probe_retitle_command then
retitles a command live (set_text, as "Undo Draw" would): no skill's
digests may move, since a host binds its approval to them.
probe_rename_command changes the command's declaration (text, and
destructive), adding none: commands.md must show the declared text and the
mark (skills are made again at the
settle that records a change and swapped whole; an unchanged skill is
never rebound).

Then the start race: the program is launched again `launches` times, and
each time initialize, initialized and tools/list are written at once, before
the program has a window. Every first tools/list must carry the whole set
(1.0.3 bound its tools one by one while already serving, and a tools/list on
macos-arm64 saw two tools without act and capture).

    python3 -B tools/mcp_launch_check.py <program> [timeout seconds] [launches]

Prints one line per step and exits 0 when every step passed.

The probe shows a window. On Windows it opens on the desktop its parent
process was started on (Popen names none), so a run kept off the interactive
desktop starts ctest under tools/desk_run.ps1, which names its private
desktop at ctest's start.
"""

import json
import queue
import subprocess
import sys
import threading

PROTOCOL_VERSION = '2025-06-18'
REQUIRED_TOOLS = ('snapshot', 'act', 'capture', 'probe_ready', 'probe_reply')
PROBE_OBJECT = {'probe': 'structured', 'count': 2}
DEFAULT_LAUNCHES = 10


def reader(stream, replies):
    for raw in iter(stream.readline, b''):
        try:
            message = json.loads(raw.decode('utf-8'))
        except ValueError:
            continue
        if isinstance(message, dict) and 'id' in message:
            replies.put(message)


def drain(stream, kept):
    """Reads the program's standard error as it comes, keeping its last
    2,000 bytes: a pipe nobody reads fills (4 KiB on Windows) and blocks the
    program's next write, telemetry lines included, so it would stop
    answering."""
    for chunk in iter(lambda: stream.read1(4096), b''):
        kept.extend(chunk)
        del kept[:-2000]


def send(process, message):
    process.stdin.write((json.dumps(message) + '\n').encode('utf-8'))
    process.stdin.flush()


def reply_to(replies, identity, timeout):
    while True:
        message = replies.get(timeout=timeout)
        if message.get('id') == identity:
            return message


def initialize_message(identity):
    return {'jsonrpc': '2.0', 'id': identity, 'method': 'initialize',
            'params': {'protocolVersion': PROTOCOL_VERSION, 'capabilities': {},
                       'clientInfo': {'name': 'gui-forms-mcp-launch-check', 'version': '1'}}}


def disconnect_message(identity):
    return {'jsonrpc': '2.0', 'id': identity, 'method': 'tools/call',
            'params': {'name': 'disconnect', 'arguments': {'mode': 'hard', 'discard_unsaved': True}}}


def end_program(process, replies, timeout):
    """A hard disconnect (an act: --mcp-fcfs takes control at once),
    answered, then the input closed; the exit code, or None."""
    try:
        send(process, disconnect_message(99))
        reply_to(replies, 99, timeout)
    except (queue.Empty, BrokenPipeError, OSError):
        pass
    try:
        process.stdin.close()
    except OSError:
        pass
    try:
        return process.wait(timeout=timeout)
    except subprocess.TimeoutExpired:
        process.kill()
        process.wait()
        return None


def call_probe(process, replies, identity, form, timeout):
    send(process, {'jsonrpc': '2.0', 'id': identity, 'method': 'tools/call',
                   'params': {'name': 'probe_reply', 'arguments': {'form': form}}})
    return reply_to(replies, identity, timeout).get('result', {})


def texts(result):
    return [item.get('text', '') for item in result.get('content', []) if item.get('type') == 'text']


def reply_parts(process, replies, timeout):
    """Every part a tool's reply can carry reaches the MCP result: text,
    structured content (structuredContent, and as text when there is no
    text), an image, and a failure's own text. Failures counted."""
    problems = []
    full = call_probe(process, replies, 10, 'full', timeout)
    if full.get('isError'):
        problems.append('full: isError')
    if full.get('structuredContent') != PROBE_OBJECT:
        problems.append('full: structuredContent %r' % (full.get('structuredContent'),))
    if 'probe text' not in texts(full):
        problems.append('full: no text item')
    if not any(item.get('type') == 'image' for item in full.get('content', [])):
        problems.append('full: no image item')
    structured = call_probe(process, replies, 11, 'structured', timeout)
    if structured.get('structuredContent') != PROBE_OBJECT:
        problems.append('structured: structuredContent %r' % (structured.get('structuredContent'),))
    rendered = [text for text in texts(structured) if text.strip()]
    try:
        as_text = [json.loads(text) for text in rendered]
    except ValueError:
        as_text = []
    if PROBE_OBJECT not in as_text:
        problems.append('structured: the object is not in content as text: %r' % (rendered,))
    failed = call_probe(process, replies, 12, 'failed', timeout)
    failed_texts = texts(failed)
    if not failed.get('isError'):
        problems.append('failed: not isError')
    if 'structuredContent' in failed:
        problems.append('failed: carries structuredContent')
    if not any('probe failure' in text for text in failed_texts):
        problems.append('failed: no error text')
    # ModelToolReply::text appends: the text given before and after fail is
    # one text item after the error's own, in the order given.
    if 'probe text beforeprobe text after' not in failed_texts[1:]:
        problems.append('failed: no item with the text given before and after fail: %r' % (failed_texts,))
    print('reply parts', 'ok' if not problems else 'FAILED', '; '.join(problems))
    return len(problems)


def request(process, replies, identity, method, params, timeout):
    send(process, {'jsonrpc': '2.0', 'id': identity, 'method': method, 'params': params})
    return reply_to(replies, identity, timeout)


def list_skills(process, replies, identity, timeout):
    """Every skills/list entry, following nextCursor."""
    entries = []
    cursor = None
    while True:
        params = {} if cursor is None else {'cursor': cursor}
        result = request(process, replies, identity, 'skills/list', params, timeout).get('result', {})
        entries.extend(result.get('skills', []))
        cursor = result.get('nextCursor')
        identity += 1
        if not cursor:
            return entries


def read_text(process, replies, identity, uri, timeout):
    result = request(process, replies, identity, 'resources/read', {'uri': uri}, timeout).get('result', {})
    contents = result.get('contents', [])
    return contents[0].get('text', '') if contents else ''


def digests(entry):
    return sorted((item.get('uri', ''), item.get('digest', '')) for item in entry.get('resources', []))


def late_tool_in_skill(process, replies, timeout):
    """A tool bound after the session started shows in the program's
    tools.md; the interface skill is not rebound. Failures counted."""
    problems = []
    before = list_skills(process, replies, 20, timeout)
    interface = [entry for entry in before if entry.get('uri', '').startswith('skill://gui-forms/gui-forms-interface')]
    program = [entry for entry in before if not entry.get('uri', '').startswith('skill://gui-forms/')]
    if not interface:
        problems.append('no gui-forms-interface skill')
    if not program:
        problems.append('no program skill')
    if not problems:
        root = program[0]['uri'].rsplit('/SKILL.md', 1)[0]
        tools_uri = root + '/tools.md'
        if '## probe_late' in read_text(process, replies, 40, tools_uri, timeout):
            problems.append('probe_late in tools.md before it was registered')
        called = request(process, replies, 41, 'tools/call',
                         {'name': 'probe_register_late', 'arguments': {}}, timeout).get('result', {})
        if called.get('isError'):
            problems.append('probe_register_late failed')
        if '## probe_late' not in read_text(process, replies, 42, tools_uri, timeout):
            problems.append('probe_late not in %s after it was registered' % tools_uri)
        after = list_skills(process, replies, 50, timeout)
        interface_after = [entry for entry in after if entry.get('uri') == interface[0].get('uri')]
        if not interface_after or digests(interface_after[0]) != digests(interface[0]):
            problems.append('the interface skill changed with an unrelated tool')
        program_after = [entry for entry in after if entry.get('uri') == program[0].get('uri')]
        if not program_after or digests(program_after[0]) == digests(program[0]):
            problems.append('the program skill\'s digests did not change')
        commands_uri = root + '/commands.md'
        if '[probe-rename] Before' not in read_text(process, replies, 60, commands_uri, timeout):
            problems.append('probe-rename is not in commands.md as Before')
        retitled = request(process, replies, 63, 'tools/call',
                           {'name': 'probe_retitle_command', 'arguments': {}}, timeout).get('result', {})
        if retitled.get('isError'):
            problems.append('probe_retitle_command failed')
        live = list_skills(process, replies, 70, timeout)
        if sorted(digests(entry) for entry in live) != sorted(digests(entry) for entry in after):
            problems.append('a live retitle moved the skills\' digests')
        renamed = request(process, replies, 61, 'tools/call',
                          {'name': 'probe_rename_command', 'arguments': {}}, timeout).get('result', {})
        if renamed.get('isError'):
            problems.append('probe_rename_command failed')
        commands = read_text(process, replies, 62, commands_uri, timeout)
        if '[probe-rename] After\n  - destructive' not in commands:
            problems.append('commands.md did not follow the renamed, destructive command')
    print('late tool in skill', 'ok' if not problems else 'FAILED', '; '.join(problems))
    return len(problems)


def start_race(program, timeout, launches):
    """The start race: the requests are written at launch. Failures counted."""
    failures = 0
    counts = set()
    for launch in range(launches):
        process = subprocess.Popen([program, '--mcp-fcfs'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                   stderr=subprocess.DEVNULL)
        replies = queue.Queue()
        threading.Thread(target=reader, args=(process.stdout, replies), daemon=True).start()
        problem = ''
        try:
            burst = [initialize_message(1), {'jsonrpc': '2.0', 'method': 'notifications/initialized'},
                     {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}}]
            process.stdin.write(''.join(json.dumps(message) + '\n' for message in burst).encode('utf-8'))
            process.stdin.flush()
            if 'result' not in reply_to(replies, 1, timeout):
                problem = 'initialize failed'
            else:
                listed = reply_to(replies, 2, timeout)
                names = [tool.get('name', '') for tool in listed.get('result', {}).get('tools', [])]
                missing = [name for name in REQUIRED_TOOLS if name not in names]
                counts.add(len(names))
                if missing:
                    problem = '%d tools, missing %s' % (len(names), ', '.join(missing))
        except queue.Empty:
            problem = 'no reply within %s seconds' % timeout
        except (BrokenPipeError, OSError) as error:
            problem = 'the program closed its input: %s' % error
        code = end_program(process, replies, timeout)
        if not problem and code != 0:
            problem = 'exit %s' % code
        if problem:
            print('start race launch', launch + 1, 'FAILED', problem)
            failures += 1
    if len(counts) > 1:
        print('start race FAILED: the first tools/list differed between launches:', sorted(counts))
        failures += 1
    print('start race', 'ok' if not failures else 'FAILED', launches, 'launches')
    return failures


def main(argv):
    if len(argv) < 2:
        print('usage: mcp_launch_check.py <program> [timeout seconds] [launches]', file=sys.stderr)
        return 2
    # Each step's line reaches ctest as it is printed, so a run cut short
    # still says how far it came.
    sys.stdout.reconfigure(line_buffering=True)
    program = argv[1]
    timeout = float(argv[2]) if len(argv) > 2 else 30.0
    launches = int(argv[3]) if len(argv) > 3 else DEFAULT_LAUNCHES
    process = subprocess.Popen([program, '--mcp-fcfs'], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE)
    replies = queue.Queue()
    threading.Thread(target=reader, args=(process.stdout, replies), daemon=True).start()
    errors = bytearray()
    error_reader = threading.Thread(target=drain, args=(process.stderr, errors), daemon=True)
    error_reader.start()
    failures = 0
    try:
        send(process, initialize_message(1))
        initialized = reply_to(replies, 1, timeout)
        server = initialized.get('result', {}).get('serverInfo', {})
        ok = 'result' in initialized and bool(server.get('name'))
        print('initialize', 'ok' if ok else 'FAILED', json.dumps(server))
        failures += 0 if ok else 1
        send(process, {'jsonrpc': '2.0', 'method': 'notifications/initialized'})
        send(process, {'jsonrpc': '2.0', 'id': 2, 'method': 'tools/list', 'params': {}})
        listed = reply_to(replies, 2, timeout)
        names = sorted(tool.get('name', '') for tool in listed.get('result', {}).get('tools', []))
        missing = [name for name in REQUIRED_TOOLS if name not in names]
        print('tools/list', 'ok' if not missing else 'FAILED', len(names), 'tools',
              ('missing ' + ', '.join(missing)) if missing else '')
        failures += 1 if missing else 0
        failures += reply_parts(process, replies, timeout)
        failures += late_tool_in_skill(process, replies, timeout)
    except queue.Empty:
        print('FAILED: no reply within', timeout, 'seconds (does this build have an MCP transport?)')
        failures += 1
    except (BrokenPipeError, OSError) as error:
        print('FAILED: the program closed its input:', error)
        failures += 1
    code = end_program(process, replies, timeout)
    if code is None:
        print('shutdown FAILED: still running', timeout, 'seconds after a hard disconnect')
        failures += 1
    else:
        print('shutdown', 'ok' if code == 0 else 'FAILED', 'exit', code)
        failures += 0 if code == 0 else 1
    if failures:
        error_reader.join(timeout)
        sys.stderr.write(bytes(errors).decode('utf-8', 'replace'))
        sys.stderr.flush()
    failures += start_race(program, timeout, launches)
    return 1 if failures else 0


if __name__ == '__main__':
    sys.exit(main(sys.argv))
