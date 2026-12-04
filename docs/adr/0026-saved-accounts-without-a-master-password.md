# 0026 — Saved accounts without a master password: a scrambled file on the card

Date: 2026-12-03. Status: accepted (the owner's decision, 2026-12-03).
Replaces ADR 0012's master password. Inputs: ADR 0012, `nx2_keyring.py`
(Phase 4), upstream's keyring path (`helper.add_keyring_account`,
`get_keyring_password`, `remove_keyring_account`).

## Context

ADR 0012 encrypted saved accounts with a master password (upstream's
Argon2id + Fernet), so every login with a saved account asked for it. The
owner asked to remove the master password and just save the accounts.
Without a secret the user types, any key that opens the saved passwords has
to be on the card too, so **nothing on the card is protected from someone
who has it**: any homebrew app, anyone who takes the card out, and anyone on
the same Wi-Fi while OunceShell's FTP is open could read them. The owner was
told this in those words and chose among three options.

## Options

1. **A scrambled file**: the passwords in one Fernet-encrypted file
   (`data/launcher/accounts.nx2`), its random key beside it
   (`accounts.key`). Not a lock; keeps passwords out of `launcher.json`,
   logs, reports and a glance over FTP.
2. **In clear in `launcher.json`**: upstream's "encryption off" mode.
3. **Username only**: no password on the card; typed at each login.

## Decision

Option 1, the owner's choice. How:

- Upstream's own **OS-keyring path** (`use-os-keyring` on, encryption off):
  `launcher.json` holds `KEYRING_PASS`, and every keyring call goes to
  `nx2_keyring.NX2Keyring`, set explicitly by the adapter (on the Mac the
  tests never touch the user's keychain). The launcher source is unchanged
  (rule 3).
- The key is 32 random bytes, so Argon2id runs at its smallest cost (8 KiB,
  one pass): stretching a random key buys nothing.
- A password read from the file is registered as a secret before upstream
  sees it (rule 4); the leak scan of `tests/adapter` covers the new files.
- **Moving old accounts**: launcher.json from an ADR 0012 build is
  detected at start. The master password is asked **one last time** and the
  accounts are moved into the file. A cancel, three wrong passwords or a
  damaged entry rename `launcher.json` to `launcher.json.old` (kept, never
  deleted) and start with no saved accounts. Accounts in clear (a desktop's
  file) move without a question; ones in a desktop's own keyring cannot be
  read here and are set aside the same way.
- A missing or damaged account file or key: the accounts whose password
  cannot be read leave the list with a message (the file is renamed `.old`),
  rather than a login with no password.
- `set_setting` still refuses `use-password-encryption` and
  `use-os-keyring`. The first-run notice says plainly that saved passwords
  can be read by anyone with the card; its version goes to 2, so it is shown
  again. The settings screen's "Master password" row becomes "How saved
  passwords are kept", which says the same.

## Consequences

- A saved account logs in with no question at all. That is what the owner
  asked for.
- **A card that leaves the owner's hands leaks their TTR password.** The
  owner has accepted this. The defence is TTR's own ToonGuard or 2FA, and
  not saving accounts at all ("Save accounts on this console" off, accounts
  removed).
- The `settings` message loses its `encrypted` field (protocol, adapter
  0.7.0).
- A question asked while the launcher starts now returns the UI to the
  starting screen, not the busy one (it waited for a result that never
  came). This was found with the new one-time prompt.
- ADR 0012's open item (changing the master password) is moot.
