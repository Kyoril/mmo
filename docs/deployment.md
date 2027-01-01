# Nightly deployment

Design: [docs/superpowers/specs/2026-10-06-nightly-deploy-design.md](superpowers/specs/2026-10-06-nightly-deploy-design.md)

## 1. Overview

1. 23:00 (Europe/Berlin, `NIGHTLY_AT`): the deployer starts the nightly workflow on `develop` through `workflow_dispatch`. The gate may take up to 180 min, the client build up to 120 min, then staging follows, so the release is staged before 04:45. The workflow's own GitHub schedule (22:00 UTC) stays as a fallback only: GitHub starts scheduled runs hours late on busy nights (up to 4 h 49 min observed), which once left nothing staged at 04:45. When both run, the second finds develop's head already released and skips (if develop moved in between, it releases the newer head, like any nightly). The workflow (`.github/workflows/nightly-release.yml`) gates `develop` on Linux (full gate incl. E2E), builds the images and client patch, writes player patch notes, and publishes a `nightly-<version>` release (with `release.json`). Versions, patch notes and the launcher's own release cycle are described in [versioning.md](versioning.md).
2. The `mmo-deployer` container on the root server polls GitHub and stages the newest green release (patch files, data, `update_compiler`). The stager refuses a release whose `release.json` gate is not green. It ships the newest `launcher-v*` release's `Launcher.exe` instead of the nightly's build (`LAUNCHER_RELEASE_PREFIX`, default `launcher-v`), and that release's `Launcher.app` for macOS (`launcher-macos.zip`, since 1.1.1).
3. 04:45 (Europe/Berlin): maintenance. Preflight (login, realms, Portainer token), 15-minute realm shutdown countdown, DB backup, patch `current` flip, Portainer redeploy with `MMO_TAG=<sha>`. The stack update request may take up to 45 min (it stops the old containers, pulls every image and runs `data-service` first). If it times out anyway, the deployer does not give up: Portainer finishes the update on its own, so the deployer waits up to another 30 min for the stack to report the new `MMO_TAG` and then verifies as usual.
4. Verify: within 300 s there must be two consecutive rounds in which login and every realm answer `/uptime` and Portainer reports every `WAIT_SERVICES` container (`realm_server_01,world_node_01,world_node_02` in `deploy/deployer/compose.yml`, so the world nodes too) as `running`. Otherwise the deployer rolls back to the previous release. A further world node must be added to `WAIT_SERVICES`, see [world-shards.md](world-shards.md). A node that was retired (`POST /nodes/retire`) starts again with the next deployment unless it is taken out of the stack and of `WAIT_SERVICES`.
5. Notify: every step posts to `NOTIFY_WEBHOOK` (the URL itself is never included in a message).

## 2. One-time server setup

`compose.yml` is the stack of production as a template: MySQL, login server, realm server and two world nodes. Its values are variables of the Portainer stack, explained at the top of the file.

Order matters: the game stack is redeployed with the new `compose.yml` FIRST (it creates the named network `mmo_game_servers`), then the deployer stack (which joins it as an external network).

1. **Patch root**
   ```bash
   sudo mkdir -p /srv/mmo-patch/releases /srv/mmo-patch/launcher
   sudo mv <old docroot> /srv/mmo-patch/releases/legacy
   sudo ln -s releases/legacy /srv/mmo-patch/current
   sudo mv /srv/mmo-patch/releases/legacy/launcher/* /srv/mmo-patch/launcher/
   ```
2. **nginx**: in the patch vhost use `root /srv/mmo-patch/current;` and `location /launcher/ { alias /srv/mmo-patch/launcher/; }`. Then:
   ```bash
   sudo nginx -t && sudo systemctl reload nginx
   curl -fsS https://patch.mmo-dev.net/list.txt | head -3
   curl -fsSI https://patch.mmo-dev.net/launcher/launcher.json
   ```
   Both requests must still answer.
3. **Game stack**
   - Paste the new `compose.yml` into the Portainer web editor.
   - Set the variables listed at the top of `compose.yml` as stack env. `REALM_MYSQL_DATABASE` must name the database the realm already uses.
   - Add stack env `MMO_TAG=<sha of the currently running images>`, or `latest` for the very first time.
   - Note the stack ID and endpoint ID from the Portainer URL (`#!/<endpoint>/docker/stacks/<name>?id=<stack>`).
   - The stack must be a web-editor stack, not a Git-backed one.
4. **Portainer API token**: My account, Access tokens, add `mmo-deployer`. The deployer pings an authenticated endpoint in preflight, so a wrong token aborts the night before any shutdown.
5. **GitHub token** (`GITHUB_TOKEN`): fine-grained, repository `Kyoril/mmo`, permissions *Contents: read* and *Actions: read and write* (the latter to start the nightly at `NIGHTLY_AT`). Without `NIGHTLY_AT` only *Contents: read* is needed, and no token at all if the repo is public.
6. **MySQL backup user**
   ```sql
   CREATE USER 'deployer'@'%' IDENTIFIED BY '<pw>';
   GRANT SELECT, SHOW VIEW, TRIGGER, LOCK TABLES, EVENT ON mmo_login.* TO 'deployer'@'%';
   GRANT SELECT, SHOW VIEW, TRIGGER, LOCK TABLES, EVENT ON <REALM_MYSQL_DATABASE>.* TO 'deployer'@'%';
   ```
   The dump runs with `--no-tablespaces`, so these grants suffice on MySQL 8.0.21+ (no global `PROCESS` privilege needed).
   The world server does not use a database yet. If that changes, add it to `BACKUP_DATABASES` and grant it.
7. **First clone of mmo-data**: the first staging run clones about 830 MB and checks out 8 GB into the `deployer-state` volume. Expect the first stage to take a while. `DATA_REPO_URL` must be an HTTPS URL (the image has no ssh client).
8. **Deployer stack**
   - Paste `deploy/deployer/compose.yml` into a new Portainer stack and set its env: `DEPLOYER_TAG`, `GITHUB_TOKEN`, `PORTAINER_URL`, `PORTAINER_TOKEN`, `PORTAINER_STACK_ID`, `PORTAINER_ENDPOINT_ID`, `REALMS`, `LOGIN_PASSWORD` (the login server's REST API password, i.e. `LOGIN_API_PASSWORD` of the game stack), `REALM_MYSQL_DATABASE` (as in the game stack; a wrong name means that the characters are not backed up), `MYSQL_USER`, `MYSQL_PASSWORD`, `NOTIFY_WEBHOOK`, `DRY_RUN`.
   - `DEPLOYER_TAG=<sha>` of a green nightly.
   - `REALMS=[{"name":"realm01","url":"http://mmo-dev-realm-01:8092","password":"<LOGIN_API_PASSWORD>"}]`
   - Keep `DRY_RUN=1` (also the default in the compose file). Other defaults (maintenance time, countdown, retention `KEEP_RELEASES=3` / `KEEP_BACKUPS=7`) live in `deploy/deployer/mmo_deployer/config.py`.

The patch is built from `deploy/patch/source.txt`, which packs every `data/client` folder the client loads, including `Particles` (`Particles.hpak`) and `Kits` (`Kits.hpak`). A new top-level folder needs an entry there and in the client's archive list in `src/mmo_client/console/console.cpp`; `tools/tests/test_client_data_packing.py` fails the gate when either is missing. `Cache` (a runtime cache the client fills itself) and `Editor` (editor-only assets) are intentionally not packed.

Every top-level entry of `source.txt` is downloaded into the player's install folder, so it must
also be listed in `[UninstallDelete]` of `deploy/installer/setup.iss`
(`tools/tests/test_installer_uninstall_list.py` enforces this).

The website's client downloads link to the installers of the newest launcher release:
`https://github.com/Kyoril/mmo/releases/latest/download/AlestiaOnline-Setup.exe` (Windows) and
`https://github.com/Kyoril/mmo/releases/latest/download/AlestiaOnline.dmg` (macOS). That URL
resolves to the newest non-prerelease, so every release other than `launcher-v*` must stay a
prerelease (the nightly workflow publishes with `--prerelease`).

## 3. Going live

1. Watch at least one dry-run night: a "Staged ..." message, then a "[dry-run] would deploy ..." message at 04:45. Dry-run nights take a real database backup (and read the container states from Portainer), so that message must end in `backup OK`; `backup FAILED: <error>` means the MySQL user, its grants or the network path to MySQL needs fixing before going live. Dry-run backups land in `/state/backups/` like real ones and share the `KEEP_BACKUPS` retention.
2. Then do the first real deploy by hand and while watching: set `DRY_RUN=0`, redeploy the deployer stack, then
   ```bash
   docker exec mmo-deployer deployer deploy-now
   ```
3. From the second successful deploy on, automatic rollback has a previous release to return to. Before that, a failed first deploy has nothing to roll back to and ends in MANUAL INTERVENTION.

## 4. Daily operation

```bash
docker exec mmo-deployer deployer status | pause | resume | stage-now | deploy-now [sha] | rollback | unbad <sha>
```

(Pick one command per call.) Commands are queued as request files and applied within one tick. A request that crashes is dropped, never retried, and reported by notification.

- `pause` / `resume`: skip or resume staging and maintenance. Starting the nightly at `NIGHTLY_AT` continues while paused; it changes nothing on the live stack.
- `stage-now`: poll GitHub on the next tick.
- `deploy-now [sha]`: run the maintenance now with the countdown. It runs even when paused and counts as that day's maintenance (no second run at 04:45).
- `rollback`: return to the previous live release immediately.
- `unbad <sha>`: allow a release marked bad to be staged again.

Notifications:

| Message | Meaning |
|---|---|
| `Deployer started (...)` | Service (re)started; shows live/staged/dry-run. |
| `Could not start the nightly build (...)` | Dispatching the nightly workflow at `NIGHTLY_AT` failed (once a night); it retries every poll for an hour. A 403/404 usually means the token lacks *Actions: read and write*. Start it by hand in GitHub (Actions, Nightly Release, Run workflow) if it is still failing. |
| `Staged <tag> (N changes)` | New release staged, goes live at the next 04:45. |
| `Staging <tag> failed; retrying` | Staging error (once per release); live release unchanged. |
| `[dry-run] would deploy ...; backup OK` / `backup FAILED: <error>` | Dry run; nothing changed on the stack, but a real backup was attempted. |
| `Maintenance for <sha> aborted, nothing changed` | Preflight failed or a realm shutdown could not be scheduled. |
| `Maintenance started` | Countdown running, servers go down in 15 min. |
| `Database backup failed ... restarting` | Backup failed after the shutdown; stack is restarted on the live release. |
| `Manual rollback from X to Y: servers restart now.` / `Rollback done: Y is live.` | A manual `rollback` started / finished. |
| `rollback: there is no previous release to return to` | `rollback` requested but `previous_live` is empty. |
| `deploy-now: ...` | Reply to `deploy-now`: could not list releases, no release for that sha, or nothing new is staged. |
| `post-deploy cleanup step failed: ...` | Pruning releases/backups or the patch note failed after a successful deploy; harmless. |
| `post-stage cleanup failed: ...` | Pruning old releases after staging failed; the staged release is fine, check the patch disk. |
| `Release <sha> failed its health check; rolling back` | Verify failed, rolling back. |
| `Release <sha> could not be deployed (<error>); rolling back` | Portainer refused or failed the stack update; the release never ran. |
| `Release <sha> never finished its redeploy (...); rolling back` | The stack update timed out and the stack still had the old tag 30 min later. Look at Portainer and the containers' stop times before blaming the release; `unbad <sha>` retries it. |
| `Release <sha> was rolled back` | Rollback healthy; release marked bad. |
| `Release <sha> is live` | Success, with the change list. The launcher gets a `Patch <version>` entry with the player patch notes. |
| `MANUAL INTERVENTION REQUIRED` | Deployer paused; see the playbook. |
| `MANUAL INTERVENTION REQUIRED: the deployer restarted during maintenance for <sha>` | The deployer process died mid-maintenance (container restart, host reboot); the stack may be down. Paused, nothing done automatically; see the playbook. |
| `Request <cmd> failed` | A CLI request crashed and was dropped. |
| `state.json unreadable: <error>; deployer idle until fixed` | `/state/state.json` is corrupt or unreadable. The deployer does nothing (no staging, maintenance or requests) until it can read the file again; sent once. Fix or restore the file (it is plain JSON); the deployer picks it up on the next tick. |

Backups: `/state/backups/<timestamp>-<sha8>/` in the `deployer-state` volume, one `<db>.sql.gz` per database. Restore with `gunzip -c <db>.sql.gz | mysql <db>`.

### Restoring the login database

Accounts that were created after the backup are gone, but the realms still have their characters, and the login server would give their ids to new accounts.
Before it starts again:

1. Take the highest account id that any realm knows: `SELECT GREATEST(COALESCE(MAX(account_id), 0), COALESCE(MAX(deleted_account), 0)) FROM characters;`
2. In the login database: `ALTER TABLE account AUTO_INCREMENT = <that id + 1>;` (MySQL ignores a value below the ids in use).

If accounts were deleted after the backup, the realms notice that the list of deletions is an older one and stop removing accounts. The admin panel shows this on the
realm page. "Start again" is right there, as long as it is a backup of the same login database. The accounts deleted after the backup exist again, without characters.

Disk budget: plan for roughly `KEEP_RELEASES + 1` compressed client data sets under `/srv/mmo-patch/releases` (old releases are pruned after every stage and every deploy; live, previous live and staged are never pruned), plus the ~9 GB `mmo-data` checkout in the `deployer-state` volume, plus `KEEP_BACKUPS` (7) DB backups.

## 5. Failure playbook

- **Gate red**: nothing shipped, the live release keeps running. Open the `gate-report` artifact of the failed `Nightly Release` run and fix on develop; the next night ships.
- **Staging failed**: the data commit was not pushed to `mmo-data`, or the `deployer-state` volume or patch disk is full. The deployer retries every poll and notifies once; fix the cause, or run `stage-now`.
- **Aborted** (notification `... aborted, nothing changed`): a realm, the login server or Portainer was unreachable at 04:45 (or a shutdown could not be scheduled). Nothing changed. Fix the service, then `deploy-now`, or wait for the next night. If the DB backup fails after the shutdown, the deployer restarts the stack on the live release and notifies "Database backup failed (...); restarting the stack ..."; the staged release is retried the next night. Only if that restart also fails (or there is no live release yet) it escalates to MANUAL INTERVENTION.
- **Rolled back**: the release failed its health check (or could not be deployed at all, see the message) and the previous release is live again. The release is marked bad and not staged again. Fix it on develop; the next night ships the fix. To retry the same commit use `unbad <sha>`.
- **Rolled back because of a database migration**: the login or realm server does not start when a statement of an update file fails. It exits with code 1 before it answers `/uptime`, so the health check fails and the previous release returns. The server log names the file, the statement and the error (`Database update <file> failed in statement <n>`). MySQL keeps table changes from before the error, and the file has no `history` entry, so it runs again from its first statement with the next release: write updates so that they can be repeated, or undo the first half by hand.
- **Paused after MANUAL INTERVENTION** (release failed and rollback failed, or backup failure with no working restart): the deployer is paused and the failed release is marked bad and cleared from staging; `live` still names the last good release. Restore it by hand (`deploy-now` and `rollback` cannot do this: `deploy-now <live sha>` answers "nothing new is staged", and `rollback` targets the older `previous_live`):
  1. `docker exec mmo-deployer deployer status`, read `live`.
  2. On the host: `sudo ln -sfn releases/<live> /srv/mmo-patch/current.new && sudo mv -T /srv/mmo-patch/current.new /srv/mmo-patch/current`
  3. In Portainer set the game stack env `MMO_TAG=<live>` and redeploy with "pull latest image".
  4. Check that login and realm come up.
  5. Optionally `docker exec mmo-deployer deployer unbad <failed sha>` if the release should be retried.
  6. `docker exec mmo-deployer deployer resume`.

- **Deployer restarted during maintenance** (notification `MANUAL INTERVENTION REQUIRED: the deployer restarted during maintenance for <sha>`): `state.json` still carried the in-progress marker at startup, so the deployer cannot know how far the night got (servers may be shut down, `current` may point at either release, the stack may run either tag). It pauses and does nothing else. The release is not marked bad and stays staged; `live` still names the last good release. Follow the manual recovery steps above (1 to 4) to bring the stack back on `live`, then `resume`: the staged release is retried at the next 04:45 (or `deploy-now` it while watching). If you suspect the release itself, stay paused until a newer nightly is published; after `resume` the next poll stages the newest release in its place.

- **A server crashed**: each tier writes `logs/<tier>_crash_<YYYYMMDD>_<HHMMSS>.txt` next to its log and
  exits non-zero, so `restart: on-failure` brings it back. That next start uploads the report together with the
  log tail to the crash API (`https://error.mmo-dev.net/api/reports`, the one the client's crash reporter uses)
  and leaves a `.sent` marker next to it; `/fix-crash` picks it up from there. The report's `Context N:` lines
  name the packet, character and world instance the crashing thread was on. `CRASH_REPORT_ENABLED=0` (or
  `crashReport.enabled = 0` in the config) turns uploading off; `CRASH_REPORT_API_URL` points it elsewhere.
  `compose.yml` keeps each server's `/app/logs` on a named volume (`login-logs`, `realm-01-logs`,
  `world-01-logs`), so a report survives the container being recreated before it restarted; paste the new
  `compose.yml` into the Portainer game stack once for that to take effect (without the volumes, recreating the
  container loses the report). Nothing prunes those volumes.
  The images ship stripped binaries. Each nightly release carries the unstripped ones as `server-symbols.zip`
  (laid out `<tier>.elf/<commit>/<tier>`); `tools\symbolicate_crash.ps1` fetches them on its own through
  `tools\fetch_server_symbols.ps1 -Commit <sha>`, keyed by the commit on the report's `Version:` line. Images
  built before this have `Commit: UNKNOWN` (the Docker context has no `.git`; the commit now goes in as a build
  arg) and cannot be matched.

## 6. Updating the deployer itself

Change `DEPLOYER_TAG` to a newer green SHA and redeploy its stack. It never updates itself.

## 7. CI notes

- The Linux gate runs on the runner's preinstalled MySQL (root/root). The CI run proving the pipeline has not happened yet; if Linux E2E fails, move the gate job to `windows-latest` and start MySQL 8.0 (root/root) with `shogo82148/actions-setup-mysql`.
- `launcher-release.yml` installs Inno Setup via Chocolatey if the runner lacks it, then builds and smoke-tests the setup (install, upgrade, foreign-file, all-users, uninstall). In parallel a `macos-15` job builds the macOS launcher and `AlestiaOnline.dmg` and smoke-tests it (deploy/installer/README.md). The release is published only once both passed. The DMG's launcher is signed ad-hoc until the `MACOS_*` signing secrets exist.
- `docker.yml` builds develop images only after "Linux Servers" passes.
- **Compiler cache:** "Linux Servers" (`ccpp.yml`) saves its ccache as the artifact `ccache-linux` after every push to `develop`; it and the nightly's gate restore the newest one (`tools/release/restore_ccache.sh`). Both jobs must keep the same Ubuntu, compiler, generator and CMake options, or the cache is never hit; the hit rate is in the steps "make" and "Compiler cache statistics". Without a cache the build only takes longer. It is an artifact because the Docker layers fill the 10 GB of `actions/cache`.
- `win-release.yml` (master) is unchanged.
- GitHub cancels a job that waits 15 minutes for a machine, which happens to `client-macos` on busy days ("not acquired by Runner"). `nightly-retry.yml` then repeats only the jobs that did not run, up to ten attempts, and the green gate is kept. A job that ran and failed is never repeated.
- The `client-macos` job builds the Apple Silicon client on `macos-15`: arm64 only, macOS 11 minimum (the first M1 release; the Metal 2.3 shaders need it too), OpenSSL built statically for that target and cached. It fails when the binary links anything outside `/System` and `/usr/lib` (a player has no Homebrew), then strips it, signs the bundle ad hoc and publishes `client-macos.zip` plus `symbols-macos.zip` (dSYM). The stager unpacks `client-macos.zip` next to the Windows binaries, and `source.txt` ships `mmo_client.app` to launchers with the `OSX` condition; the updater marks `Contents/MacOS/*` executable. Files the launcher downloads carry no quarantine flag, so the ad hoc signature is enough; only a downloaded launcher needs a Developer ID to open without a Gatekeeper prompt.
- When a release carries `client-overlay.zip` (the cooked material shaders for every platform, see [the cooking design](superpowers/specs/2026-10-31-content-cooking-design.md)), the stager lays it over the data checkout before compiling the patch: files replace their repository counterparts, `overlay.json` lists paths to delete and the cook warnings. It also carries the textures reduced to the limits in `deploy/patch/texture_limits.txt`, see [texture sizes](texture-limits.md). The staging notification shows the warning count and the first five. Releases without it stage from the repository data as before.
- The client jobs also cook their platform's material shaders (`mmo_cook shaders`, D3D11 on Windows, precompiled Metal libraries on macOS) from a sparse checkout of `data/client` (`*.hmat`, `*.hmf`). The `cook` job assembles both and the reduced textures into `client-overlay.zip` on Linux and lists the cook warnings as annotations; `publish` attaches it. Both client builds use `MMO_MATERIAL_RUNTIME_COMPILE=OFF`, so players never compile shaders. A manual run on a branch other than `develop` publishes as `test-nightly-*`, which the deployer never stages.
