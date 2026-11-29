"""Black-box C++ session tests. Python only drives fixtures and checks wire bytes.

All clients and the LAN relay run in native test processes using loopback UDP.
"""
import hashlib
import hmac
import json
import os
import socket
import subprocess
import tempfile
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
EXE = ROOT / 'local/native-build/native_network_tests.exe'
GOLDEN = ROOT / 'tests/native/fixtures/ahg6-wire.txt'
KEY = b'fixture-room'
GRIP = [10, 2, -3, 0, 0, 0, 1, 15, -25, 0, 0, 0, 0, 1, 0, 0, 0, 1]


def atomic_write(path, value):
    temporary = path.with_name(path.name + '.test-tmp')
    temporary.write_bytes(value.encode('utf-8'))
    # Windows may briefly deny replacement while another process closes a handle.
    deadline = time.monotonic()+1
    while True:
        try:
            os.replace(temporary, path)
            return
        except PermissionError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(.005)


def checked_json(raw, key):
    digest, separator, body = raw.partition(b'\n')
    if separator != b'\n' or not hmac.compare_digest(digest, hmac.new(key, body, hashlib.sha256).hexdigest().encode()):
        raise AssertionError('Invalid native HMAC or packet separator')
    return json.loads(body)


class NativeProcessTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not EXE.is_file():
            if os.environ.get('AHG_REQUIRE_NATIVE_TESTS'):
                raise RuntimeError('Build the native harness before running process tests')
            raise unittest.SkipTest('Native process tests run after the MSVC build')

    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix='AHGhostCoop-process-')
        self.addCleanup(self.temp.cleanup)
        # Exercise wide Windows arguments, including paths with spaces and Cyrillic.
        self.root = Path(self.temp.name) / '\u0422\u0435\u0441\u0442 \u0441\u0435\u0442\u0438'
        self.root.mkdir()
        self.clients = {}
        self.processes = []
        self.sequence = 0
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as probe:
            probe.bind(('127.0.0.1', 0))
            self.port = probe.getsockname()[1]
        self.addCleanup(self.close_processes)

    def close_processes(self):
        for process in self.processes:
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=3)
            process.stderr.close()

    def spawn(self, index, *, host=False, name='SameName'):
        directory = self.root / str(index)
        directory.mkdir(exist_ok=True)
        for filename in ('harness.stop', 'gui_command.tsv'):
            (directory / filename).unlink(missing_ok=True)
        client = dict(directory=directory, skin='rafik' if index % 2 == 0 else 'larisa',
                      weapon=14 + index % 2, producing=True, active=True)
        process = subprocess.Popen([str(EXE), '--lan-host' if host else '--lan-join',
            str(directory), str(self.port), KEY.decode(), name, '60'],
            stdout=subprocess.DEVNULL, stderr=subprocess.PIPE)
        client['process'] = process
        self.clients[index] = client
        self.processes.append(process)
        return client

    def publish(self):
        self.sequence += 1
        for index, client in self.clients.items():
            if not client['active'] or not client['producing']:
                continue
            fields = ['AHG6', f'game{index}', self.sequence, '/Game/Test', 10, 20, 90, 359,
                      1, 0, 0, client['weapon'], -89, 255, 8, 4294967295, 7, 1, *GRIP, client['skin']]
            atomic_write(client['directory'] / 'local.tsv', '\t'.join(map(str, fields))+'\n')

    def remote(self, index):
        try:
            lines = (self.clients[index]['directory'] / 'remote.tsv').read_text(encoding='utf-8').splitlines()
            header = lines[0].split('\t')
            rows = [line.split('\t') for line in lines[1:]]
            if len(header) != 4 or header[0] != 'AHGR6' or int(header[3]) != len(rows):
                return None
            if any(len(row) != 38 for row in rows):
                return None
            return rows
        except (OSError, ValueError, IndexError):
            return None

    def menu(self, index):
        try:
            text = (self.clients[index]['directory'] / 'gui_status.tsv').read_text(encoding='utf-8')
            return text.splitlines()[1].split('\t')
        except (OSError, IndexError):
            return []

    def rejected(self, index):
        try:
            text = (self.clients[index]['directory'] / 'gui_status.tsv').read_text(encoding='utf-8')
            return '\u0421\u0435\u0440\u0432\u0435\u0440 \u043e\u0442\u043a\u043b\u043e\u043d\u0438\u043b' in text
        except OSError:
            return False

    def wait_for(self, predicate, *, timeout=8, step=None):
        deadline = time.monotonic()+timeout
        while time.monotonic() < deadline:
            self.publish()
            for client in self.clients.values():
                if client['active']:
                    process = client['process']
                    if process.poll() is not None:
                        self.fail(f'Native client exited ({process.returncode}): {process.stderr.read()!r}')
            if step:
                step()
            if predicate():
                return
            time.sleep(.03)
        self.fail('Native sessions did not reach expected state: '+str({
            i: self.menu(i) for i, c in self.clients.items() if c['active']}))

    def count_is(self, indices, count):
        return all((rows := self.remote(i)) is not None and len(rows) == count for i in indices)

    def stop(self, index):
        client = self.clients[index]
        atomic_write(client['directory'] / 'harness.stop', 'stop\n')
        client['active'] = False
        self.assertEqual(client['process'].wait(timeout=3), 0, 'Native session failed to shut down cleanly')

    def test_released_ahg6_packet_and_native_signature(self):
        golden = checked_json(GOLDEN.read_bytes(), b'wire-key')
        native = checked_json(subprocess.check_output([str(EXE), '--emit']), b'wire-key')
        self.assertEqual(native, golden)
        self.assertIs(type(native['version']), int)
        self.assertEqual(native['state']['grip'], GRIP)
        self.assertEqual((native['state']['weapon'], native['state']['skin']), (15, 'rafik'))

    def test_live_skins_nickname_stale_pawn_disconnect_and_rejoin(self):
        self.spawn(0, host=True)
        self.spawn(1)
        self.wait_for(lambda: self.count_is((0, 1), 1))
        for index in (0, 1):
            row = self.remote(index)[0]
            self.assertEqual(int(row[12]), self.clients[1-index]['weapon'])
            self.assertEqual(float(row[13]), -89)
            self.assertEqual(list(map(int, row[14:18])), [255, 8, 4294967295, 7])
            self.assertEqual(list(map(float, row[19:37])), GRIP)
            self.assertEqual(row[37], self.clients[1-index]['skin'])
        identity = self.remote(0)[0][0]
        self.clients[0]['skin'] = 'larisa'
        self.clients[1]['skin'] = 'rafik'
        self.clients[1]['weapon'] = 14
        renamed = '\u0421\u043e\u0432\u0435\u0442\u0441\u043a\u0438\u0439 \u0420\u0430\u0444\u0438\u043a'
        atomic_write(self.clients[1]['directory'] / 'gui_command.tsv', f'AHGUI1\tfixture\t1\tset_name\t{renamed}\t\t\n')
        self.wait_for(lambda: self.count_is((0, 1), 1) and self.remote(0)[0][1] == renamed and
            self.remote(0)[0][37] == 'rafik' and int(self.remote(0)[0][12]) == 14 and self.remote(1)[0][37] == 'larisa')
        self.assertEqual(self.remote(0)[0][0], identity, 'Live nickname change replaced the network identity')
        profile = json.loads((self.clients[1]['directory'] / 'profile.json').read_bytes())
        self.assertEqual(profile, dict(version=1, name=renamed))
        self.clients[1]['producing'] = False
        self.wait_for(lambda: self.count_is((0,), 0))
        self.assertEqual(self.menu(0)[3:6], ['2', '0', '1'], 'Missing pawn removed room membership')
        self.clients[1]['producing'] = True
        self.wait_for(lambda: self.count_is((0,), 1))
        self.stop(1)
        self.assertEqual(self.remote(1), [], 'Clean shutdown left its remote snapshot populated')
        self.wait_for(lambda: self.count_is((0,), 0) and self.menu(0)[3] == '1')
        self.spawn(1, name='')
        self.wait_for(lambda: self.count_is((0, 1), 1))
        self.assertEqual(self.remote(0)[0][1], renamed, 'Saved nickname lost after process restart')
        self.assertNotEqual(self.remote(0)[0][0], identity, 'Restart reused a stale connection identity')

    def test_all_dlc_weapon_ids_survive_live_equipment_switches(self):
        self.spawn(0, host=True)
        self.spawn(1)
        self.wait_for(lambda: self.count_is((0, 1), 1))
        for weapon in (2, 3, *range(14, 28)):
            with self.subTest(weapon=weapon):
                self.clients[1]['weapon'] = weapon
                self.wait_for(lambda: self.count_is((0,), 1) and int(self.remote(0)[0][12]) == weapon)
                self.assertEqual(list(map(float, self.remote(0)[0][19:37])), GRIP)
                self.assertEqual(self.remote(0)[0][37], self.clients[1]['skin'])

    def test_eight_native_clients_reject_ninth_expire_and_rejoin(self):
        self.spawn(0, host=True)
        for i in range(1, 8):
            self.spawn(i)
        self.wait_for(lambda: self.count_is(range(8), 7) and all(self.menu(i)[3:6] == ['8', '7', '7'] for i in range(8)))
        for i in range(8):
            rows = self.remote(i)
            self.assertEqual(len({row[0] for row in rows}), 7, 'Equal display names merged players')
            self.assertEqual({int(row[12]) for row in rows}, {14, 15})
            self.assertEqual(self.menu(i)[3:6], ['8', '7', '7'])
        self.spawn(8)
        self.wait_for(lambda: self.rejected(8) and self.menu(8)[2:4] == ['waiting', '0'] and self.count_is(range(8), 7))
        self.stop(8)
        self.stop(7)
        self.wait_for(lambda: self.count_is(range(7), 6))
        self.spawn(9)
        self.wait_for(lambda: self.count_is([*range(7), 9], 7))

    def test_client_recovers_from_oversized_and_malformed_datagrams(self):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as peer:
            peer.bind(('127.0.0.1', 0))
            peer.settimeout(3)
            self.port = peer.getsockname()[1]
            self.spawn(0)
            request, endpoint = peer.recvfrom(32768)
            peer.settimeout(.1)
            message = checked_json(request, KEY)
            peer.sendto(b'x'*60000, endpoint)
            bad_bodies = [b'{"version":6,"ack":NaN}', b'{"version":6,"error":"\\ud800"}', b'{broken']
            for body in bad_bodies:
                peer.sendto(hmac.new(KEY, body, hashlib.sha256).hexdigest().encode()+b'\n'+body, endpoint)
            def respond():
                try:
                    raw, target = peer.recvfrom(32768)
                except socket.timeout:
                    return
                request = checked_json(raw, KEY)
                response = dict(version=6, type='roster', to=request['id'], ack=request['seq'], players=[])
                body = json.dumps(response, separators=(',', ':')).encode()
                peer.sendto(hmac.new(KEY, body, hashlib.sha256).hexdigest().encode()+b'\n'+body, target)
            self.assertEqual(message['version'], 6)
            self.wait_for(lambda: self.menu(0)[2:4] == ['connected', '1'], step=respond)

    def test_second_native_process_cannot_take_over_state_directory(self):
        host = self.spawn(0, host=True)
        self.wait_for(lambda: self.menu(0)[2:4] == ['connected', '1'])
        result = subprocess.run([str(EXE), '--lan-join', str(host['directory']), str(self.port), KEY.decode(),
            'Overwritten', '1'], capture_output=True, timeout=3)
        self.assertNotEqual(result.returncode, 0, 'Second process acquired an owned bridge lock')
        self.assertIsNone(host['process'].poll())
        self.assertEqual(self.menu(0)[2:4], ['connected', '1'])
        self.assertEqual(json.loads((host['directory'] / 'profile.json').read_bytes())['name'], 'SameName')


if __name__ == '__main__':
    unittest.main()
