# Putting this on GitHub, one branch per feature

Do the steps in this order. Each branch adds only new files, and the project builds after every step. Later branches need the earlier ones.

Unzip the project beside your clone of the repository, so that you have `VaultMount-sprint2/` and `VaultMount/`. Run everything inside `VaultMount/`.

Each member uses their own computer and their own GitHub account, so that the history shows who added what. Before you open a pull request, read the files of your feature, run the app, and be ready to explain them.

First define this helper in your terminal. It copies the listed files from the unzipped project:

```sh
take() { for f in "$@"; do mkdir -p "$(dirname "$f")"; cp -r "../VaultMount-sprint2/$f" "$f"; git add "$f"; done; }
```

## 1. Shared base (agree who does it)

```sh
git switch main && git pull && git switch -c feature/base
take .gitignore meson.build meson_options.txt data src/common src/cli README.md docs \
  src/daemon/{main.c,db.c,db.h,crypto.c,crypto.h,service.h,server.c,svc_auth.c} \
  src/gui/{app.c,ui.c,ui.h,page_login.c,page_profile.c,page_users.c} tests/test_crypto.c
git commit -m "Add database, accounts, roles and window" && git push -u origin feature/base
```

Open a pull request on GitHub, let another member review it, and merge it.

## 2. Access monitoring (Abdur Rehman)

```sh
git switch main && git pull && git switch -c feature/access-monitoring
take src/daemon/{accesslog.c,accesslog.h,svc_monitor.c} src/gui/{page_log.c,page_rules.c} tests/test_log.c
git commit -m "Add access log and alert rules" && git push -u origin feature/access-monitoring
```

Be ready to explain: the producer-consumer queue, merging of calls, the hash chain.

## 3. Vaults (Ahmed Yousaf)

```sh
git switch main && git pull && git switch -c feature/vaults
take src/daemon/{vaultfs.c,vaultfs.h,autolock.c,svc_vaults.c} src/gui/page_vaults.c tests/mock_logind.c
git commit -m "Add vaults, encrypted filesystem and auto-lock" && git push -u origin feature/vaults
```

Be ready to explain: what happens on `read()`, the readers-writer lock, the order of steps when a vault locks.

## 4. Vault files (Moazam Ayub)

```sh
git switch main && git pull && git switch -c feature/vault-files
take src/daemon/svc_files.c src/gui/page_files.c
git commit -m "Add vault files" && git push -u origin feature/vault-files
```

Be ready to explain: how the table is kept equal to the folder, and why an edit is written to a second file first. This is the smallest branch, so Moazam is a good choice for step 5 or for the shared base as well.

## 5. Dashboard, demo data and full test

```sh
git switch main && git pull && git switch -c feature/dashboard
take src/daemon/svc_dashboard.c src/gui/page_dashboard.c tools tests/acceptance.py
git commit -m "Add dashboard, demo data and acceptance tests" && git push -u origin feature/dashboard
```

## Check before you submit

- [ ] Correct "Who did what" in the README.
- [ ] Check your course's rule on AI help.
- [ ] Run `python3 tests/acceptance.py build` on a real Ubuntu machine.
- [ ] Lock the screen and suspend the laptop with a vault unlocked. Both must lock it.
- [ ] Measure T-15 (speed against libfuse's passthrough example). It has not been measured.
- [ ] Update the SRS, which this version goes beyond or changes:
  - Accounts and roles, vault files and alert rules are new.
  - The log also has the attempts `open`, `rename` and `delete`.
  - Reasons for a lock also include log out, service start, service stop and unmounted.

## Demo in five minutes

1. Run the demo data script, then log in as `ayesha`.
2. Vaults: unlock **Finance**. In a terminal, run `cat ~/VaultMountDemo/ayesha-finance/budget.csv`, then `ls ~/VaultMountDemo/.ayesha-finance.vault` to show the encrypted names.
3. Press **Lock now** and run the same `cat`. It is refused, and the refusal appears on the page within three seconds.
4. Files: choose **Thesis**, then add, edit and delete a file.
5. Access log: filter by **Denied**, select a row, press **Check log**.
6. Log out, log in as `admin`, and show the Users page.
