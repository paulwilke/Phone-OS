# Configuration loader and writer

`ConfigLoader` reads the three configuration files from the SD card into a `Profile`.
`ConfigWriter` writes a profile back to the card atomically.

## Files on the card

| File | Contains |
|---|---|
| `/config/settings.toml` | device behaviour: child name, the modem's APN, the battery size, features, school times, call targets, radio, timezone, log level, Wi-Fi idle time |
| `/config/contacts.toml` | who may call and write, and which contacts are parents |
| `/config/secrets.toml` | SIM PIN, web password, Wi-Fi access point and home networks |

The layout of each file is described in [docs/configuration-reference.md](../configuration-reference.md).

## Loading

```cpp
ConfigLoader loader(store);
ConfigLoader::Result r = loader.load();
// r.profile        — all device settings
// r.simPin         — secret; not stored in Profile
// r.webPassword    — secret; not stored in Profile
// r.diagnostics    — problems found while loading
// r.settingsMayBeSaved — whether settings.toml may be written from r.profile
```

A missing file means defaults and one `MissingFile` diagnostic for that file. A file that
is present but broken still gives defaults for that file; the other files load normally.

### A card that refuses a read

The card of the device refuses about one access in thirty and answers the next
([hardware-lessons.md](../hardware/hardware-lessons.md)). So each file is tried
`ConfigLoader::kReadTries` (3) times. A file that is still not given is `MissingFile` only
when the card lists `/config` without it (or lists `/` without `/config`). If the card
lists it, or cannot list at all, it is `UnreadableFile`.

The listing only words the diagnostic. On the device, a listing that the card cuts short
still succeeds: `Esp32SdVolume` stops at the first refused entry. So `settingsMayBeSaved` is
true only when `settings.toml` was read and parsed. In every other case the runtime never
writes it, because a file written from the defaults would replace the parents' settings.
This happened on the device on 2026-12-20: one refused open at the start, then a change of
language, wiped them (issue 113). A change the child makes meanwhile applies until the
restart. On a card without `settings.toml`, the child's changes are therefore not saved
until the parents' page has made the file and the phone has restarted.

`ConfigLoader::readFile` is the same read with retries. The web page uses it as well, so
that a refused file is never shown as an empty one
([web-interface.md](../web/web-interface.md)).

### Size limit

Files larger than `ConfigLoader::kMaxFileBytes` (4096 bytes) are skipped with an
`OversizedFile` diagnostic. This matches the limit the web interface enforces on incoming
files (rule 6 of the security rules in the brief).

### Previous firmware layout

The loader accepts `[mesh]` as an alias for `[radio]` so that a card from a device running
the previous firmware loads without a manual edit. A `MeshAlias` diagnostic is added when
the alias is used; `[radio]` is used on every write.

### School-time windows: `enabled` and the default window

A `[[quiet_hours]]` window may carry `enabled = true|false`; without the key it is enabled, so a card written before the key existed locks as before. A value that is not a boolean is reported (`WrongType settings quiet_hours.enabled bool`) and the window stays **enabled**: a typo must not quietly end school time.

A card without any window gets the schema's built-in window, Monday to Friday, 08:00 to 12:30, disabled. The loader adds it when `settings.toml` is missing, does not parse, has no `quiet_hours` key, has `quiet_hours = []` (what the parents' page writes for an empty list) or anything that is not a list of tables. It does not add it when the file lists windows, including when every listed window was refused. The values come from `default_entry` of the `quiet_hours` section in `config/schema.toml` (generated into `kDefaultEntries` of `src/config/schema_generated.h`), the same place the generated `config/examples/settings.toml` and the page's form description take them from. `ConfigWriter` writes `enabled` for every window, so saving from the page puts the default window on the card, still switched off.

### Non-call tiles

`[[tiles]]` entries with `action` other than `call` are accepted but ignored with a
`NonCallTile` diagnostic. The home screen currently supports call targets only; other
actions from the previous firmware (compose, light, status, sos, messages) are not ported.

## Diagnostics

Each diagnostic has a `code` and a `args` vector. The host logs them in English; the web
status page words them from the catalogs in PR 3.

| Code | args | Meaning |
|---|---|---|
| `MissingFile` | file | File not on card; defaults apply. |
| `UnreadableFile` | file | The card lists the file (or cannot list), but did not give it in three tries; defaults apply for this run. |
| `OversizedFile` | file | File larger than 4 KB; defaults apply for that file. |
| `SyntaxError` | file, line, error-code | TOML parse error; the line number and error code name identify the problem. |
| `UnknownKey` | file, key-path | A key not in the schema (likely a typo). |
| `WrongType` | file, key-path, expected | A value of the wrong TOML type. |
| `OutOfRange` | file, key-path | An integer or string length outside the allowed range. |
| `BadEnum` | file, key-path, value | A string not in the allowed set. |
| `BadCatalogCode` | file, key-path, code | The interface language or a set SMS language (empty is allowed: the interface language is used) is a code no catalog has (`ConfigLoader::checkLanguages`, called by the host once shipped and user catalogs are together; the interface then stays in English). |
| `ContactNoNumber` | entry-index | A `[[contact]]` entry without a `number` field. Skipped. |
| `UnknownRole` | role | A contact role other than `parent` or `family`. Treated as `family`. |
| `BadQuietHours` | result-name | A `[[quiet_hours]]` entry refused by `QuietHours::add`. |
| `NonCallTile` | action | A `[[tiles]]` entry with an action other than `call`. Ignored. |
| `TileNoTarget` | — | A `[[tiles]]` `call` entry without a `target`. Skipped. |
| `MeshAlias` | — | `[mesh]` section accepted as `[radio]` alias. |
| `UserCatalogError` | file, first-error | A user catalog from `/lang/` was rejected. |

## User catalogs

```cpp
std::vector<config::Diagnostic> diags;
ConfigLoader::loadUserCatalogs(store, translator, diags);
```

`loadUserCatalogs` lists `/lang/` on the card and calls `Translator::addUser()` for each
`.toml` file found there. A catalog that fails validation is skipped with a
`UserCatalogError` diagnostic; the rest are loaded. Call this before `load()` so that
the language codes the config sets can be selected from the Translator afterwards.

`ConfigLoader::checkLanguages(profile, translator, diags)` then compares the profile's interface and SMS
language with the catalogs that are installed, shipped and user's together, and adds a `BadCatalogCode`
diagnostic for each code nobody has. It returns whether the interface language is installed; the host selects
it only then ([runtime.md](runtime.md)). The loader cannot do this itself: it does not know the catalogs.

`loadUserWebCatalogs(store, translator, diags)` does the same for `/lang/web/*.toml` with `Translator::addUserWeb()`, under the same limit for each file. It is not called at start: the runtime gives it to the translator as the source of the page's user catalogs, so it runs when the page's catalogs are loaded, and a rejected file is logged in the same words ([i18n.md](i18n.md), [runtime.md](runtime.md)).

## Writing

```cpp
ConfigWriter writer(store);
writer.writeSettings(profile);
writer.writeContacts(profile);
writer.writeSecrets(profile, simPin, webPassword);
```

Each method renders a fresh TOML file from the given data and writes it atomically through
the store. A failed write (full or missing card) returns `false` and leaves the old file
intact.

### Settings that change at run time

The child may change two settings on the device without a restart: message vibration and
remote-query visibility. `AppCore::setMessageVibration()` and `AppCore::setCommandNotice()`
set a `settingsNeedWrite()` flag. The host checks this flag on each main-loop pass and, when
it is set, calls `ConfigWriter::writeSettings(core.profile())` then `core.clearSettingsWrite()`.

```cpp
if (core.settingsNeedWrite()) {
    writer.writeSettings(core.profile());
    core.clearSettingsWrite();
}
```

## `[modem] apn`

The access point name of the modem's data context 1 ([modem-driver.md](../modem/modem-driver.md)), at most 100 characters of letters, digits, dots, hyphens and underscores. It ends up inside an AT command, so a quote, a space, a semicolon, a line break or a non-ASCII character is refused with `out-of-range` and the profile keeps an empty APN. **An empty APN is the normal case** (decision D-9): the driver then asks the SIM for its operator code and takes the APN from its built-in list ([apn-table.md](../modem/apn-table.md)); only an operator that is not in the list leaves the modem's own contexts alone. A configured APN always wins. The APN is not a secret and stands in `settings.toml`; it is not an account (no user name, no password).

## `sim_pin`

Four to eight digits, or empty (the SIM has no PIN). The PIN goes into `AT+CPIN="..."` as it is, so a letter, a blank, a quote or a shorter PIN is refused with `out-of-range` and the modem is never asked. The rule is the loader's, so it holds whichever way the file arrives: the card in a computer, the USB console or the parents' page (until 4.2.3 only the page checked the digits; `test_config_loader`).

## `[battery] capacity_mah`

The size of the battery in mAh, 100 to 10000, default 1400 (D-72). The device writes it into the fuel gauge at start when the gauge holds another one ([device-power.md](../hardware/device-power.md)); a value outside the range is refused with `out-of-range` and the profile keeps the default, so a typo can never put a nonsense size into the chip.
