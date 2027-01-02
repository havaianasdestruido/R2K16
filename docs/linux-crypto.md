# Linux crypto and machine identity (Phase 24)

`Base/rbx/Unix/Crypt.cpp` is compiled into `Base` on every UNIX
build (`Base/CMakeLists.txt`), but its platform guard only enabled
the implementation for 32-bit Apple and Android and hit
`#error Unsupported platform.` everywhere else -- so the Linux
`Base` object library could not compile at all, which blocks the
Studio and core executables that link it. Phase 24 closes that:

- Linux (`__linux__`, not Android) now builds the same
  `RBX::Crypt::verifySignatureBase64` as Android. No CMake change
  was needed: the root target already links system OpenSSL on Linux
  (`RBX_OPENSSL_LINK_LIBRARIES` from `cmake/Modules/SSL.cmake`,
  Phase 11).
- Verification runs on the OpenSSL EVP API
  (`PEM_read_bio_PUBKEY` + `EVP_DigestVerify*`) instead of the
  deprecated low-level `SHA1_Init`/`RSA_verify`/
  `PEM_read_bio_RSA_PUBKEY` trio, which OpenSSL 3 marks deprecated.
  The vendored Android OpenSSL 1.0.2c keeps working through the
  `EVP_MD_CTX_create`/`destroy` spelling behind a version guard.
- The digest stays SHA-1 with RSA PKCS#1 v1.5, deliberately: that is
  the scheme existing Roblox signatures were produced with, and
  changing the digest would make every existing signature fail.
  This code only verifies; it never signs new data. There is no
  MD5 or DES path anywhere in it.
- Failure is closed everywhere: malformed base64 (empty, bad
  alphabet, misplaced padding, whitespace-only), an unparseable
  key, a signature of the wrong length, a tampered message, and
  platforms built without crypto all reject. The previous
  no-crypto branch returned success, silently accepting every
  signature; the previous base64 helper could also write one byte
  past its buffer (or at `buffer[-1]` on a failed read).
- The signed message is length-aware (`message.size()`, as the
  Windows implementation already was), so embedded NUL bytes are
  part of the verified data instead of truncating it.
- OpenSSL errors are no longer printed to stdout.

## Machine identity

No code in the tree consumes a machine identity on Linux today
(the Phase 20 `SystemUtil` Linux helpers expose host/user/process
info, no machine id), so none was invented here. If a consumer
appears, do not expose the raw `/etc/machine-id` (or the D-Bus
copy at `/var/lib/dbus/machine-id`): systemd documents it as a
confidential, stable host identifier that applications must hash
with an application-specific key before use. The right shape is an
app-specific HMAC of the machine-id, computed on demand, never the
raw value in logs, settings, or network traffic.

## Gate status

Sandbox-verified only: the real `Crypt.cpp` compiles warning-clean
against system OpenSSL 3.0.13 (`-Wall -Wextra -Werror`, including
deprecated-declaration errors) and a harness checks that a genuine
RSA-SHA1 signature under a test key verifies while tampered,
truncated, malformed, and empty inputs all reject. The full repo
build is still pending (no `linux.yml` CI run yet), so the Phase 24
gate -- crypto unit tests in the real build -- stays open until CI
or a local full build runs.
