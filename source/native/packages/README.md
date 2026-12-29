# Native Store

Open **Store** to install Elapsed or Counter from the offline catalogue. **Open**
starts Elapsed and **Edit** opens the Counter source in Notepad. Running timers
keep their version until closed. Removing Elapsed restores the built-in version.
Save your own source and documents outside `/workspace/.native-apps`. A Live
session uses a RAM workspace, so copy out anything you intend to keep before
rebooting.

## Import an update

Copy the single binary file `native.cat` to the root of a USB drive, or upload it
to `/workspace/native.cat` over an already configured SFTP connection. Choose
**Import** or press **R**. The Store checks `/usb/native.cat` first and can read
it from read-only media. An invalid USB file blocks that import. Remove the
drive before importing from Workspace. After verification, choose **Install**
or **Update** for each app. Imports do not activate new app versions by themselves.

The local Console and authenticated SSH command sessions support the same operations.

```text
store list
store refresh
store install elapsed
store install counter
store update counter
store remove elapsed
```

The optional portable boot download uses firmware HTTPS to request
`https://terrafirma2026.github.io/nativeos/catalog/native.cat`. It depends on
firmware networking and an active Pages deployment. The input goes through
the same Store checks as a local import. The local **Import** action and
`store refresh` read files only.

## Verify or fetch a specific release on a host

Run from `source/native` with Python 3.10+ and the `cryptography` package.
Use the matching OS source revision or supply its trusted public header
with `--root FILE` before the subcommand. Choose a tag that actually has
a `native.cat` release asset and an independently known minimum generation.
Keep the staging directory across downloads to retain the previous version
checks. The example uses shell variables supplied by the operator.

```sh
python3 -B packages/catalog.py verify packages/seed/native.cat --minimum 2
python3 -B packages/catalog.py fetch "$TAG" "$STAGING/native.cat" --minimum "$MIN_GENERATION"
python3 -B packages/catalog.py verify "$STAGING/native.cat" --minimum "$MIN_GENERATION"
```

`fetch` requests `https://github.com/terrafirma2026/nativeos/releases/download/<tag>/native.cat`
using host TLS validation. It limits redirects to the listed GitHub HTTPS hosts,
bounds the response to 6,400 bytes, checks the signed metadata, current time,
digests and reviewed Elapsed v2 bytes, then replaces the output in the same
directory. A failed check leaves the prior file in place. An existing signed
catalogue adds generation and immutable-version checks even after expiry.
For a new destination, `--minimum` supplies the rollback floor. The host does
not compile Counter. The device validates it before accepting a catalogue.
A checked-in copy under `docs/catalog` does not establish availability on
Pages or GitHub Releases.

## Trust and limits

The bundled bootstrap catalogue is generation 2, with Elapsed v2 and Counter v1.
Its validity starts at 2026-01-01 00:00 UTC and ends just before 2029-01-01
00:00 UTC. Set the machine clock correctly. A missing clock, future issue time
or expired catalogue prevents fresh import and installation. Verified installed
apps can still open after expiry.

**The bootstrap private key was discarded.** Only its Ed25519 public key is in
`packages/release.h`. There is no second live signing key, private key on the
ISO or fallback signer. An image built with this bootstrap key cannot accept a newly
signed catalogue from a different owner. Deploy a rebuilt, trusted OS image
with an owner public key before distributing owner-signed updates. Key rotation
also requires an image update.

Each bundle contains a 192-byte manifest, a 64-byte Ed25519 signature over it
and two payloads in fixed order. The manifest specifies the generation, validity
window, versions, sizes, SHA-256 hashes, app kinds, architecture, ABI, required
services and dependency policy. The device checks all of these. It accepts only
two identifiers and no dependencies.

* `elapsed` is an x86-64 object of up to 4,096 bytes. The device requires a
  byte-for-byte match to the appropriate built-in object or the independently
  reviewed v2 pin in `packages/seed/elapsed_pin.h`. The host packer always uses
  this v2 pin so a compiler change cannot change the published bytes. A new
  executable needs review, new pins and a corresponding OS build.
* `counter` is up to 2,048 bytes of source for the bounded C evaluator. Signing
  a catalogue cannot authorize arbitrary ELF files, native drivers or new services.

The Store stages, closes and reads back files before activation. It alternates
catalogue copies and signed-manifest receipts under `/workspace/.native-apps`.
At startup it chooses the most recent intact installed version it can verify.
Removal records the change first and only unlinks an exact match to the active
payload. Edited copies, unrelated files and older inactive versions may remain.
This recovery scheme cannot prevent loss of a damaged FAT volume or rollback
by someone who can reset the workspace and clock. Maintain separate backups.

## Set up an owner release

Do this **before** shipping the first owner image. Generate the key once on an
isolated signing host. Set `VAULT` to a protected directory outside the checkout
and `STAGING` to an empty output directory. The packer reads an unencrypted
Ed25519 PEM, so protect and back up the vault offline. Never copy the private
key to the source tree, build service, release assets or ISO.

```sh
set -eu
umask 077
test ! -e "$VAULT/catalogue.pem"
openssl genpkey -algorithm ED25519 -out "$VAULT/catalogue.pem"
openssl pkey -in "$VAULT/catalogue.pem" -pubout -out "$VAULT/catalogue-public.pem"
python3 -B packages/catalog.py --root "$STAGING/release.h" pin "$VAULT/catalogue-public.pem"
python3 -B packages/catalog.py --root "$STAGING/release.h" pack \
  --key "$VAULT/catalogue.pem" --generation 2 --days 90 \
  --counter dev/examples/counter.c --counter-version 1 "$STAGING/native.cat"
python3 -B packages/catalog.py --root "$STAGING/release.h" verify "$STAGING/native.cat" --minimum 2
```

Transfer only the public `release.h` and signed `native.cat` to the build host.
Confirm the public key through a trusted channel. Replace `packages/release.h`
and `packages/seed/native.cat` with those files, and copy the same catalogue
bytes to `../../docs/catalog/native.cat`. Run the checks below and test the
resulting image before distribution.

For each later release, retain the same owner key and public header. Run only
the `pack` and `verify` steps with a higher generation, including for a validity
renewal. Keep the last signed catalogue at the output path for comparison.
Increment `--counter-version` when changing the source, update the example and
its expected test result together, and keep previously published versions
immutable. Pack accepts 1–365 days of validity. Publish the verified file as
`native.cat` on the selected release and mirror it in the Pages deployment.
Neither the packer nor the checks publish files.

## Local checks

```sh
bash packages/check.sh
```

The suite builds the local app objects and Rust verifier, compares the seed and
Pages copy, and tests the Store under ASan and UBSan in a temporary workspace.
Download responses are mocked and test signing keys exist only in memory.
To check the SSH command path on a Linux host with TUN and network namespace
permissions, run `unshare --net bash services/console/check.sh` after building
the same release library. The SSH harness uses an isolated test server.
