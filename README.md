# VaultMount

An encrypted folder for Linux that locks itself when you walk away and records which program tried to read or write each file. OS Lab project, section V4.

![Vaults page](docs/vaults.png)

## Run it (Ubuntu 24.04)

```sh
sudo apt install build-essential meson pkg-config fuse3 libfuse3-dev libsodium-dev \
     libsqlite3-dev libsystemd-dev libjson-c-dev libgtk-4-dev
meson setup build
ninja -C build
./build/vaultmount-gui
```

The window starts the background service by itself. The first account you create becomes the administrator.

To install it for all users: `sudo ninja -C build install`. To start the service at login: `systemctl --user enable --now vaultmountd`.

### Demo data

On an empty VaultMount, with the service running (`./build/vaultmountd`):

```sh
python3 tools/seed.py
```

This adds 12 users, 12 vaults, 20 files and 12 alert rules in `~/VaultMountDemo`. It then runs real programs on the vaults, so the access log and dashboard show true numbers. The script prints the demo passwords.

To start again from nothing, stop the service, then delete `~/.local/share/vaultmount` and `~/VaultMountDemo`. **This erases every account and the log.**

### Command line

```sh
export PATH="$PWD/build:$PATH"
vaultmount login
vaultmount init ~/.private.vault ~/Private
vaultmount unlock ~/Private
vaultmount status
vaultmount log --denied
vaultmount log --verify
```

## Core features

| Feature | What a user can do |
|---|---|
| Vaults | Create, view, edit and delete encrypted folders; lock, unlock, change password, set auto-lock |
| Vault files | Add, open, edit, rename and delete files; category and note for each |
| Access monitoring | Search, check and export the access log; add, edit and delete alert rules |

The access log cannot be edited or deleted on purpose. A log that can be changed proves nothing.

**Roles.** An *owner* sees only their own vaults, files, rules and log. An *admin* manages users and sees all vaults and all logs, but cannot open or unlock another person's vault.

## How it works

```
any program --> kernel --> FUSE --> vaultmountd --> encrypted folder on disk
                                       |  ^
                                 SQLite   Unix socket <-- window, command-line tool
```

| File | Job |
|---|---|
| `src/daemon/crypto.c` | Password to key (Argon2id), block and name encryption (XChaCha20-Poly1305) |
| `src/daemon/vaultfs.c` | The filesystem, and the lock state of each vault |
| `src/daemon/accesslog.c` | Bounded queue, log thread, hash chain |
| `src/daemon/autolock.c` | Idle time, screen lock, suspend |
| `src/daemon/server.c` | Socket, login check, role check |
| `src/daemon/svc_*.c` | The commands of each feature |
| `src/gui/page_*.c` | One file for each page of the window |

**Database.** `users`, `sessions`, `vaults`, `vault_files`, `access_log`, `lock_events` and `alert_rules`, linked by foreign keys, plus `log_head`, which holds the hash of the last log entry.

## Tests

```sh
meson test -C build                    # encryption and log modules
python3 tests/acceptance.py build      # real service, real mount; about 2.5 minutes
```

The acceptance test needs `dbus-daemon` for the screen-lock and suspend checks. It uses a stand-in for logind, so also try T-05 and T-06 on a real desktop.

## Known limits

- Accounts are checked by the service. All of them run under one Linux user, and a program of that Linux user can read any vault that is unlocked, and the database file.
- File names, notes and log paths are plain text in the database (mode 0600), as section 6.1 of the SRS says for the log.
- While a vault is locked, Linux stops at the first part of a path. An attempt on `/thesis/ch3.odt` is logged as `open /thesis`.
- Equal file names in different folders look equal in the encrypted folder.
- Links, extended attributes and shared writable memory maps are not supported inside a vault.
- A forgotten vault password cannot be recovered.

## Who did what

| Member | Roll number | Core feature |
|---|---|---|
| Ahmed Yousaf | F2024266949 | Vaults |
| Moazam Ayub | F2024266972 | Vault files |
| Abdur Rehman | F2024266035 | Access monitoring |

TODO before submitting: correct this table so that it says what each member really did, including the shared base and the dashboard.

The first version of the code was written with the help of Claude, an AI assistant.

MIT License.
