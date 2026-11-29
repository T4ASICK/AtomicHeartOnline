# Running the tests

From the repository root on Windows with MSVC x64 installed:

```powershell
powershell -File tools/build_native.ps1 -Test
$env:AHG_REQUIRE_NATIVE_TESTS = '1'
python -B -m unittest discover -s tests -v
powershell -File tests/test_package.ps1
```

Python drives the process tests and resource-tooling checks; it is not a mod
runtime dependency. A source-only Python job skips the process tests if the
native harness has not been built. The native CI job requires that harness.

| Coverage | Tests |
| --- | --- |
| AHG6 types, malformed values, signatures, exact released packet bytes, maximum roster | `native/network_protocol_tests.cpp` |
| Packet loss, reordered replies, expiry/recovery, malformed traffic, bounded local reads | `native/network_resilience_tests.cpp` |
| Unicode profile persistence, failed saves, GUI commands, LAN admission, ownership and recovery | `native/network_session_tests.cpp` |
| Worker lifetime and real eight-client UDP exchange | `native/native_network_tests.cpp` |
| Separate native client processes, live customization and weapon switches, stale pawns, restart, ninth-player rejection | `test_native_network.py` |

Process tests use temporary directories and ephemeral loopback ports; they do
not access or stop the installed game. `native/fixtures/ahg6-wire.txt` is a frozen,
authenticated packet from AHG6, kept byte for byte to detect wire-format drift.
The former Python networking implementation is not part of the test suite.
