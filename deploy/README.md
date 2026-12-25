# NativeRDP one-step deployment

Target: Intel Mac, macOS Ventura 13.x, built-in 2304 × 1440 Retina display.
This package combines the FreeRDP desktop frame snapshot patch, UDP/VideoToolbox
build, NativeRDP Keychain launcher, direct fullscreen and AWDL watchdog.
It is ad-hoc signed and built from the public source.

## Install after reinstalling macOS

Download `NativeRDP-Ventura.tar.gz` and its `.sha256` companion from the release
page to the same directory. Verify and extract, then run:

```sh
shasum -a 256 -c NativeRDP-Ventura.tar.gz.sha256
tar -xzf NativeRDP-Ventura.tar.gz
cd NativeRDP-Ventura
bash install.sh /path/to/rdp-profiles.plist
```

The profile file is your own private backup, kept outside this repository.
Use `bash install.sh --check /path/to/rdp-profiles.plist` for a read-only
preflight. The installer is intended for a clean machine and refuses to
overwrite existing installations. It installs the official standalone
Tailscale package if absent, verifies its Apple installer identity, and opens
Tailscale at the end. Sign in and approve the VPN/system extension in macOS.
The first connection for each credential group prompts for its Windows
password and saves it to the current user's login Keychain.

```sh
rdp s       # personal PC 1
rdp m       # personal PC 2
rdp p       # work primary
rdp b       # work backup
```

Right Shift+Enter toggles fullscreen, Right Shift+M minimizes,
and Right Shift+D disconnects. Hold Option when launching to update a password.
The launcher checks that the destination route uses the active Tailscale
interface before it retrieves credentials. Actual UDP and hardware decoding
depend on the Windows host and session negotiation.

## Private profiles

Copy `profiles.example.plist` to a location outside the source checkout,
replace the documentation IPs, username and fingerprint placeholders, and
set the microphone/camera options. The file contains four dictionaries
named s, m, p and b. Each supports RDPHost (IPv4), RDPUser, RDPDomain,
RDPCertificate (trusted 64-character SHA-256 certificate fingerprint),
RDPCredentialHost, RDPCredentialAccount, RDPMicrophone and RDPCamera.
Optional credential host/account values let two profiles share one
Keychain entry. Obtain trusted certificate fingerprints independently.
Do not place passwords, SSH private keys, Tailscale auth keys or personal
profile files in the public project or release artifacts.

From a working NativeRDP installation, export the non-password profiles:

```sh
umask 077
plutil -extract RDPProfiles xml1 -o ~/rdp-profiles.plist /Applications/NativeRDP.app/Contents/Info.plist
```

Keep the file in your private backup along with the public release checksum.
The installer copies only the supported configuration fields into the signed
local app bundle. Tailscale registration, tailnet permissions and password
restoration remain interactive. Camera and microphone may require macOS
permission prompts.

## Verify and remove

`rdp --check s` verifies the route for profile s after Tailscale login.
Use the AWDL checks and removal procedure in the packaged `awdl/README.md` to verify the
event listener and health job. To remove NativeRDP, first disconnect, remove
the AWDL services using that procedure, then remove
`/Applications/NativeRDP.app` and `/usr/local/bin/rdp` as administrator.
Keychain entries can be removed individually in Keychain Access.

System-wide thermal limits, SIP, remote login, and static IP configuration
are outside the remote desktop deployment.
