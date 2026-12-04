# 0012 — Stored accounts: upstream's Argon2id + Fernet, never the keyring

Date: 2026-11-30. Status: **superseded by ADR 0026** (2026-12-03: no master
password; saved passwords in a scrambled file, the owner's decision). Was accepted (Phase 5). Inputs: architecture decision 8,
`prompts/phase-05-launcher-adapter.md` work item 3, ADR 0011 §9 (the Phase 4
keyring backend), `docs/recon/launcher-contract.md` §5.

## Context

Every homebrew on a kaiHEN console can read the SD card, and the card comes
out of the console. Stored accounts must therefore always be encrypted with a
secret only the user knows, and the UI must never offer plaintext storage.
The pinned launcher (4.0) has two places for a password: `launcher.json`
(plaintext, or a Fernet token when "password encryption" is on: Argon2id
t=3, m=64 MiB, p=4 from a master password, a salt per account, a
verification token) or the OS keyring (plaintext, or the same Fernet token).
Phase 4 built a keyring backend for the guest (`nx2_keyring.py`): one file on
`data/`, Fernet with an Argon2id key from a user secret.

## Options

1. **Upstream's own encryption, keyring off.** `use-password-encryption`
   on, `use-os-keyring` off: launcher.json holds a Fernet token per account,
   made by `encrypt.py` exactly as on a desktop.
2. **The Phase 4 keyring backend, keyring on.** Upstream stores the
   plaintext (or its own token) in "the keyring", which is our encrypted
   file; the user unlocks it with a secret the adapter asks for outside
   upstream's flow.

## Decision

Option 1. Reasons:

- It is the launcher's own, tested path (`tests/launcher`, and now
  `tests/adapter` through the protocol): adding, changing, removing an
  account and three wrong master passwords behave as upstream wrote them,
  with upstream's prompts and messages. Option 2 needs an unlock step
  upstream knows nothing of, a second secret to explain, and a second
  format on the card.
- One encrypted value per account, each with its own salt; a stolen card
  yields Fernet tokens and the Argon2id parameters, nothing else.
- Upstream already refuses to store accounts with neither keyring nor
  encryption (`toggle_account_storage` asks for a master password), so the
  policy follows its grain.

The adapter holds the policy over `launcher.json` (`nx2_launcher.py`,
`Adapter.policy`), at start and after every command:

- first run: our own `launcher.json` (storage off, encryption off, keyring
  off, install directory = the game folder), before upstream would write its
  defaults (keyring on, install directory beside the source);
- `use-os-keyring` is always false, and every keyring call fails (a refusing
  backend: on the Mac the tests never touch the user's keychain);
- storage is never on without encryption: the first `add_account` creates
  the master password first; a cancelled set-up (upstream turns storage on
  *before* asking for the password) is turned back off, or the next account
  would be stored in clear;
- `set_setting` refuses `use-password-encryption`, `use-os-keyring`,
  `ttr-dir` and `display-logging`;
- a `launcher.json` brought from elsewhere with plaintext accounts: the
  adapter asks for a master password and encrypts them (upstream's
  `manage_password_encryption`) before anything else; refused, it stops
  (`fatal`). One that keeps passwords in an OS keyring cannot be used here.

## Consequences

- No unattended auto-login from the card: every stored-account login asks
  for the master password (upstream's behaviour; architecture decision 8).
- The master password is asked twice when the first account is added
  (create, then upstream's verify before encrypting): upstream's flow, kept.
- `nx2_keyring.py` stays in the image, unused by the launcher; nothing
  depends on it. It can go when nothing else needs a guest keyring.
- Argon2id costs about 0.11 s and 75 MB per derivation on the console
  (Phase 4); adding an account derives twice.
